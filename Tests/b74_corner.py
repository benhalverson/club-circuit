"""Nor-Cal flat 90 and hairpin. Run with -CarpetTest -BoardFixture."""
import csv
from typing import NamedTuple
import math
from pathlib import Path
import sys
import traceback

import unreal as ue

sys.path.insert(0, str(Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_dir())) / "Tests"))
try:
    from b74_corner_metrics import nor_cal
finally:
    sys.path.pop(0)

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics


def frames(count):
    for _ in range(count):
        yield


def command(value):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), value)


def watch(pawn, tool):
    hits = []

    def on_hit(component, other_actor, other_component, impulse, hit):
        if other_actor == tool and other_component.get_name() != "Office carpet":
            # BreakHitResult exposes the instance index as HitItem.
            data = hit.to_tuple()
            point, instance = data[5], data[13]
            hits.append((other_component.get_name(), instance, round(point.x, 2), round(point.y, 2)))

    pawn.mesh.set_notify_rigid_body_collision(True)
    pawn.mesh.on_component_hit.add_callable(on_hit)
    return hits


def follow_line(pawn, x, y, target, speed, paced):
    dx, dy = target[0]-x, target[1]-y
    yaw = math.radians(pawn.get_actor_rotation().yaw)
    curvature = 2 * (dy*math.cos(yaw) - dx*math.sin(yaw)) / max(1, dx*dx + dy*dy)
    # Pure pursuit in feet, with the inside wheel 0.384 ft from center.
    steer = math.atan2(.929 * curvature, 1 - .384 * abs(curvature)) / math.radians(28)
    command(f"Input.+key Gamepad_LeftX {max(-1, min(1, steer)):.4f}")
    gas = "Gamepad_RightTriggerAxis"
    error = speed - pawn.vehicle_movement_component.get_forward_speed()
    trigger = min(1, .1 + error/110) if paced else 1
    command(f"Input.+key {gas} {trigger}" if error > 0 else f"Input.-key {gas}")
    if paced:
        command("Input.+key S" if error < -40 else "Input.-key S")


def release_controls():
    for key in ("A", "D", "W", "S", "Gamepad_LeftX", "Gamepad_RightTriggerAxis"):
        command(f"Input.-key {key}")


def bar_trial(world, tool, diameter):
    # Restart on the same flat straight with the fixture's stock tires and
    # rear setup. Only the front bar changes. Coast through a fixed turn-in.
    assert tool.open_board()
    assert tool.change_power("Front bar mm", str(diameter))
    assert tool.close_board(True)
    pawn = game.get_player_pawn(world, 0)
    drive = pawn.get_component_by_class(ue.BuggyDrive)
    hits = watch(pawn, tool)
    try:
        yield from frames(45)
        command("Input.+key Gamepad_RightTriggerAxis 0.45")
        for _ in range(180):
            yield
            if pawn.vehicle_movement_component.get_forward_speed() >= 180:
                break
        else:
            raise AssertionError(f"Bar {diameter} mm failed to reach entry speed")
        command("Input.-key Gamepad_RightTriggerAxis")
        drive.consume_jump_steps()
        command("Input.+key Gamepad_LeftX 0.5")
        yield from frames(24)
        steps = [s for s in drive.consume_jump_steps() if abs(s.steering-.5) < .001]
        assert steps and not hits, (diameter, len(steps), hits)
    finally:
        release_controls()
        tool.return_to_editor()
    yield from frames(4)
    return steps


def check_bar_transfer(world, tool):
    diameters = (0, 1.7, 1.9)
    trials = []
    for diameter in diameters:
        steps = yield from bar_trial(world, tool, diameter)
        trials.append(steps)
    speeds = [trial[0].speed for trial in trials]
    assert max(speeds)-min(speeds) < 5, ("Bar entry speeds (cm/s)", speeds)

    # Match substeps from the first full steering sample. Divide out the
    # stock demand because the bar itself changes the next suspension pose.
    ratios = {diameter: [] for diameter in diameters}
    for group in zip(*trials):
        elapsed = [s.time-trial[0].time for s, trial in zip(group, trials)]
        assert max(elapsed)-min(elapsed) < .0001, elapsed
        for s in group:
            for i, bar in ((0, s.front_bar), (2, s.rear_bar)):
                left, right = s.load_n[i], s.load_n[i+1]
                assert min(left, right) >= 0, (s.time, i, left, right)
                assert abs(left-bar.left_before_n-bar.applied_n) < 1e-5, (s.time, i, left, bar)
                assert abs(right-bar.right_before_n+bar.applied_n) < 1e-5, (s.time, i, right, bar)
        # A genuine clamp unloads a wheel. Trust measured loads here because
        # an incorrect transfer can also set the runtime's limited flag.
        if any(s.contacts != 15 or min(s.load_n) <= 0 or
               abs(s.front_bar.requested_n) < .01 for s in group):
            continue
        for diameter, s in zip(diameters, group):
            rear = s.rear_bar
            assert abs(rear.applied_n-rear.requested_n) < 1e-5, ("Rear bar changed", diameter, rear)
            bar = s.front_bar
            ratio = bar.applied_n/bar.requested_n
            expected = (diameter/1.7)**4
            assert math.isclose(ratio, expected, rel_tol=.02, abs_tol=1e-5), (
                "Front bar transfer", diameter, ratio, expected, bar.applied_n, bar.requested_n)
            ratios[diameter].append(ratio)
    assert len(ratios[0]) >= 20, ("Insufficient matched bar samples", len(ratios[0]))
    means = {diameter: sum(values)/len(values) for diameter, values in ratios.items()}
    ue.log(f"B74 BAR TRANSFER PASSED samples={len(ratios[0])} entry_cm_s={speeds} multipliers={means}")


def wheel_measurements(parts):
    # The mesh pivots use the same nominal 32.5 mm tire as the suspension.
    # A spinning wheel preserves its local +Y axle. Project its radius onto Z.
    for name, x, y in (("FL",14.15,-11.715), ("FR",14.15,11.715),
                       ("BL",-14.15,-10.43), ("BR",-14.15,10.43)):
        transform = parts["B74_Wheel_"+name].get_world_transform()
        pivot = ue.Vector(x,y,3.25)
        center = transform.transform_location(pivot)
        hub = parts["B74_Hub_"+name].get_world_transform().transform_location(pivot)
        residual_mm = (center-hub).length()*10
        assert residual_mm < .1, (name, residual_mm, center, hub, parts["B74_Wheel_"+name].get_relative_transform())
        axis = transform.transform_location(pivot+ue.Vector(0,1,0))-center
        yield 10*(center.z-3.25*math.hypot(axis.x,axis.y)), residual_mm


class Scenario(NamedTuple):
    side: int
    speed: int
    brush: bool = False
    trial: int = 1
    fps: int = 60
    paced: bool = False


def scenarios():
    for speed in (185,310,500):
        for side in ((-1,0,1,2) if speed==185 else (-1,0)):
            yield Scenario(side,speed)
    for side in (-1,0):
        yield Scenario(side,500,trial=2)
        for speed in (550,600,650,700):
            yield Scenario(side,speed)
    yield Scenario(-1,185,brush=True)
    for fps in (30,60,120):
        for speed in ((500,550,600,650,700) if fps==60 else (500,700)):
            for side in (-1,0):
                yield Scenario(side,speed,fps=fps,paced=True)


def check_car(drive, readings):
    # Verify the settings actually loaded by the pawn, independently of the
    # board draft. The two spacer stacks are the only permitted differences.
    hardware = dict(drive.applied_setup_snapshot())
    assert hardware["Front tread"] == "Pin Swag LP Wide pink 4062-101011"
    assert hardware["Rear tread"] == "Mezzo yellow U6891"
    for i, name in enumerate(("FL","FR")):
        assert int(hardware.pop(name+" spacers")) == readings[25+2*i]
        assert int(hardware[name+" hole"]) == readings[24+2*i]+1
    settled = drive.consume_jump_steps()[-1]
    assert settled.suspension_fitted and min(settled.load_n) > 0
    for i, camber in enumerate(settled.camber_degrees):
        assert abs(camber-readings[6*i+3]) < .05, (i, camber, readings)
    grip = tuple(settled.effective_grip)
    assert len(grip) == 4 and min(grip) > 0, grip
    return hardware, grip


def lap(world, tool, writer, scenario):
    side,speed,brush,trial,fps,paced = scenario
    # Feet from the back-left corner. Both turns use the flat line.
    path = [(13,4),(10,4),(7,5),(5,7),(4,11),(4,16),(4,21),(4,26),
            (4,31),(4.8,34),(6,35.5),(8.15,36),(10.5,35.3),(12,33),
            (12.2,29),(12.2,24),(12.2,18),(12.2,15)]
    assert tool.open_board()
    if "-GeometryMatrix" in ue.SystemLibrary.get_command_line():
        toe, bar = geometry_cases[trial]
        for end in ("RL", "RR"):
            assert tool.change_power(end+" Toe trim °", str(toe))
        assert tool.change_power("Front bar mm", bar)
        ue.log(f"GEOMETRY trial={trial} rear toe={toe} front bar={bar}")
    if "-DiffMatrix" in ue.SystemLibrary.get_command_line():
        front, rear = matrix[trial]
        assert tool.change_power("Front diff oil", f"{front}K")
        assert tool.change_power("Rear diff oil", str(rear))
    assert tool.change_board(0, 0, 4, 0, False)
    assert tool.change_board(0, 0, 5, 0, False)
    stock = list(tool.board_readings())
    if side >= 0:
        assert tool.change_board(0, side, 5, 1, True)
    current = list(tool.board_readings())
    assert current[25] == int(side in (0,1)) and current[27] == int(side in (0,2)), current
    for i in range(4):
        assert current[6*i:6*i+2] == stock[6*i:6*i+2]
        if side>=0:
            assert current[6*i+4:6*i+6]==stock[6*i+2:6*i+4]
    if side==0 and speed==185:
        tool.board_view(4, False)
        yield from frames(25)
        command("Shot ShowUI")
        yield from frames(4)
    assert tool.close_board(True)
    pawn=game.get_player_pawn(world,0)
    drive=pawn.get_component_by_class(ue.BuggyDrive)
    parts={part.get_name():part for part in pawn.get_components_by_class(ue.StaticMeshComponent)}
    hits=watch(pawn,tool)
    yield from frames(45)
    assert abs(game.get_world_delta_seconds(world)-1/fps)<.0001
    assert tool.open_board()
    restored = list(tool.board_readings())
    assert restored[24:] == current[24:]
    for i in range(4):
        assert restored[6*i:6*i+4] == current[6*i:6*i+4]
    assert tool.close_board(False)
    hardware, grip = check_car(drive, current)
    passed90=apex=exited=rolled=False
    index=0
    snapshots=set()
    maxroll=0.
    height=0.
    turns=nor_cal()
    previous=None
    fitted=True
    fixed_grip=True
    peak_g=peak_slope=peak_slip=peak_speed=0.
    max_gap=max_residual=0.
    entry=None
    last_time=None
    # The baseline requires about 660 frames to reach the exit.
    for tick in range(15*fps):
        yield
        p=pawn.get_actor_location()
        x,y=p.x/30.48+42.5,p.y/30.48+20
        samples=drive.consume_jump_steps()
        mesh=None
        if samples and not hits:
            mesh,residuals=zip(*wheel_measurements(parts))
            max_residual=max(max_residual,*residuals)
            if samples[-1].contacts==15:
                max_gap=max(max_gap,*(abs(mm) for mm in mesh))
        for s in samples:
            assert len(s.load_n)==len(s.slip_degrees)==len(s.wheel_bottom_mm)==len(s.effective_grip)==4
            assert last_time is None or 0<s.time-last_time<.02
            assert all(math.isfinite(v) for v in [s.time,s.speed,s.roll,s.position.x,s.position.y,s.position.z,
                                                   s.lateral_g,s.max_surface_slope_degrees,*s.slip_degrees,
                                                   *s.wheel_bottom_mm,*s.effective_grip])
            last_time=s.time
            if entry is None and s.position.x/30.48+42.5<14:
                entry=(s.position.y/30.48+20,s.speed)
            visible=mesh if s.time==samples[-1].time else None
            writer.writerow([side,speed,brush,trial,s.time,s.position.x,s.position.y,s.position.z,s.speed,s.roll,
                             s.steering,s.throttle,s.contacts,len(hits),*s.travel_mm,*s.load_n,
                             *s.camber_degrees,*s.roll_center_mm, fps, paced, s.brake, s.lateral_g,
                             s.max_surface_slope_degrees,*s.slip_degrees,s.suspension_fitted,*s.effective_grip,
                             *s.wheel_bottom_mm,*(visible or [None]*4)])
            assert all(v>=0 and (s.contacts & (1<<i) or v==0) for i,v in enumerate(s.load_n))
            if hits:
                continue
            maxroll=max(maxroll,abs(s.roll))
            height=max(height,s.position.z)
            peak_slope=max(peak_slope,s.max_surface_slope_degrees)
            peak_speed=max(peak_speed,s.speed)
            peak_g=max(peak_g,abs(s.lateral_g))
            if s.speed>100:
                peak_slip=max(peak_slip,abs(s.slip_degrees[2]),abs(s.slip_degrees[3]))
            fitted &= s.suspension_fitted
            fixed_grip &= all(force<=0 or g==ref for force,g,ref in zip(s.load_n,s.effective_grip,grip))
            point=(s.position.x/30.48+42.5,s.position.y/30.48+20,s.speed,s.time)
            turn=turns[1] if turns[0].complete else turns[0]
            lifted=turn.lifted
            turn.step(previous,point,s,visible)
            previous=point
            if turn.lifted!=lifted:
                command("Shot ShowUI")
            if abs(s.roll)>=90 and not rolled:
                rolled=True
                command("Shot ShowUI")
        passed90 |= 2<x<6 and 11<y<20
        apex |= passed90 and 6<x<12 and y>31
        exited |= apex and 10<x<15 and y<19
        if speed>=500 and trial==1:
            for stage,ready in (("Quarter",y>=8),("Hairpin",y>=33),("Exit",y>24 and x>11)):
                if ready and stage not in snapshots:
                    snapshots.add(stage)
                    command("Shot ShowUI")
        if hits or exited or rolled:
            break
        while index<len(path)-1 and math.dist((x,y),path[index])<3.5:
            index+=1
        target=(15,12) if brush else path[index]
        demand=speed if index>=2 else 185
        if paced:
            # Vary the approach as well as the exit. The original 410/370
            # caps made most of the sweep accelerate only on the straights.
            delta=(speed-600)/2 if speed>=500 else 0
            if not passed90:
                demand=min(demand,410+delta)
            elif y>19 and not (apex and x>11 and y<33):
                demand=min(demand,370+delta)
        follow_line(pawn,x,y,target,demand,paced)
    release_controls()
    # The chassis can stay below 2 cm while a tire is already on the bank.
    flat=fitted and fixed_grip and not hits and peak_slope<1 and not brush and not any(t.left_exit for t in turns)
    clean=flat and exited and height<2 and not rolled and all(t.complete for t in turns)
    flat_roll=flat and rolled and any(t.rolled for t in turns)
    ue.log(f"B74 EXIT fps={fps} paced={paced} trial={trial} side={side} speed={speed} brush={brush} "
           f"quarter={passed90} hairpin={exited} clean={clean} height={height:.2f} slope={peak_slope:.2f} "
           f"fitted={fitted} grip={grip} fixedGrip={fixed_grip} lift={[t.lifts for t in turns]} "
           f"recovery={[t.recoveries for t in turns]} roll={rolled} flatRoll={flat_roll} peak={maxroll:.2f} hit={hits[:1]} "
           f"maxG={peak_g:.2f} rearSlip={peak_slip:.2f} speedPeak={peak_speed:.1f} meshGapMM={max_gap:.2f} "
           f"maxHubErrorMM={max_residual:.6f}")
    if brush:
        assert hits
    elif speed<=500 or paced:
        assert entry and abs(entry[0]-4)<.1 and 165<entry[1]<225, entry
        assert clean or (speed>500 and flat_roll), (hits,x,y,height,peak_slope)
        if clean:
            assert max_gap<3, max_gap
    elif not clean:
        ue.log_warning("B74 Stress attempt excluded from clean exits")
    if "-DiffMatrix" in ue.SystemLibrary.get_command_line():
        metrics=list(drive.drive_metrics())
        ue.log(f"DIFF {front}K/{rear}K fps={fps} entry={entry} {metrics}")
        assert all(math.isfinite(v) for v in metrics) and min(metrics[4:8]) > 0
    tool.return_to_editor()
    yield from frames(4)
    return hardware,grip,turns,clean,flat_roll


geometry_cases=((0,"?"),(1,"?"),(0,"0"),(0,"1.9"))
matrix=((1,1),(30,10),(100,10),(30,100),(200,10),(30,200),(200,200))


def check():
    assert "-CarpetTest" in ue.SystemLibrary.get_command_line()
    assert "-BoardFixture" in ue.SystemLibrary.get_command_line()
    if game.does_save_game_exist("B74BoardTest", 0):
        assert game.delete_game_in_slot("B74BoardTest", 0)
    assert levels.load_level("/Game/ClubCircuit/Lvl_Carpet_Editor")
    levels.editor_request_begin_play()
    for _ in range(600):
        world = editor.get_game_world()
        tool = world and game.get_actor_of_class(world, ue.CarpetEditor)
        if tool:
            break
        yield
    assert tool
    yield from frames(15)
    command("t.OverrideFPS 60")
    tool.load_nor_cal_ccw()
    assert tool.can_drive(), "Nor-Cal Hobbies CCW preset unavailable"
    ue.log("B74 CORNERS Nor-Cal Hobbies CCW, flat 90 and first hairpin")
    tool.place_start(ue.Vector2D((22-42.5)*30.48, (4-20)*30.48), 180)
    assert tool.open_board()
    assert tool.change_board(0,0,4,2,False)
    assert tool.change_board(0,0,5,1,True)
    assert not tool.change_board(0,0,5,3,True)
    assert tool.close_board(False)
    geometry = "-GeometryMatrix" in ue.SystemLibrary.get_command_line()
    diff = "-DiffMatrix" in ue.SystemLibrary.get_command_line()
    if geometry:
        assert not diff
        yield from check_bar_transfer(world, tool)
    output=Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())) / "CornerExits.csv"
    with output.open("w",newline="") as f:
        writer=csv.writer(f)
        writer.writerow(["side","speed_target","brush","trial","time","x","y","z","speed","roll","steering",
                         "throttle","contacts","hits"]+
                        [key+"_"+c for key in ("travel_mm","load_n","camber_deg","center_mm")
                         for c in ("FL","FR","RL","RR")]+
                        ["fps","paced","brake","lateral_g","surface_deg","slip_FL","slip_FR","slip_RL","slip_RR","fitted"]+
                        [key+"_"+c for key in ("grip","bottom_mm","mesh_mm") for c in ("FL","FR","RL","RR")])
        conditions=None
        baseline={}
        clean_recoveries=[]
        flat_rolls=[]
        cases=(Scenario(-1,310,trial=i,fps=fps,paced=True) for fps in (30,60,120)
               for i in (range(len(matrix)) if fps==60 else [1]))
        if geometry:
            runs=(Scenario(-1,310,trial=i,fps=60,paced=True) for i in range(len(geometry_cases)))
        else:
            runs=cases if diff else scenarios()
        for scenario in runs:
            command(f"t.OverrideFPS {scenario.fps}")
            hardware,grip,turns,clean,flat_roll = yield from lap(world,tool,writer,scenario)
            if geometry or diff or scenario.brush:
                continue
            if conditions is None:
                conditions=(hardware,grip)
            assert conditions==(hardware,grip), ("Setup or grip changed",scenario)
            if scenario.paced or scenario.speed<=500:
                if scenario.side==-1:
                    baseline[scenario]=turns if clean else ()
                elif scenario.side==0:
                    stock=baseline.pop(scenario._replace(side=-1))
                    for a,b in zip(stock,turns if clean else ()):
                        assert a.matched_pair(b), (scenario,a.name,a.crossings,b.crossings)
                        ue.log(f"B74 MATCHED {a.name} {scenario} stock {a.report()} | +1 mm {b.report()}")
            approach=(scenario.side,scenario.fps,scenario.paced)
            for turn in turns:
                if clean and turn.recoveries and not turn.lifted:
                    clean_recoveries.append((approach,turn))
                if flat_roll and turn.rolled:
                    flat_rolls.append((approach,turn))
        assert not baseline, ("Missing +1 mm run",list(baseline))
    command("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("B74 CORNER REGRESSIONS PASSED")
    if geometry or diff:
        return
    matched=[(key,a.name,a.crossings[0].speed,b.crossings[0].speed)
             for key,a in clean_recoveries for other,b in flat_rolls if key==other and a.faster_roll(b)]
    ue.log(f"B74 matching setup, FPS, approach, corner and measured entry speeds (cm/s): {matched}")
    if matched:
        ue.log_warning("Verify actual entry speeds and trajectories in CornerExits.csv before crediting handling.")
    if not matched:
        ue.log_warning("B74 HANDLING INCONCLUSIVE: no matched flat lift, recovery and roll")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("B74 CORNER FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
