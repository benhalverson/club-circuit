"""Nor-Cal flat 90 and hairpin. Run with -CarpetTest -BoardFixture."""
import csv
import math
from pathlib import Path
import traceback

import unreal as ue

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


def follow_line(pawn, x, y, target, speed):
    dx, dy = target[0]-x, target[1]-y
    yaw = math.radians(pawn.get_actor_rotation().yaw)
    curvature = 2 * (dy*math.cos(yaw) - dx*math.sin(yaw)) / max(1, dx*dx + dy*dy)
    # Pure pursuit in feet, with the inside wheel 0.384 ft from center.
    steer = math.atan2(.929 * curvature, 1 - .384 * abs(curvature)) / math.radians(28)
    command(f"Input.+key Gamepad_LeftX {max(-1, min(1, steer)):.4f}")
    gas = "Gamepad_RightTriggerAxis"
    command(f"Input.+key {gas} 1" if pawn.vehicle_movement_component.get_forward_speed() < speed else f"Input.-key {gas}")


def release_controls():
    for key in ("A", "D", "W", "Gamepad_LeftX", "Gamepad_RightTriggerAxis"):
        command(f"Input.-key {key}")


def lap(world, tool, side, speed, writer, brush=False, trial=1):
    # Feet from the back-left corner. Both turns use the flat line.
    path = [(13,4),(10,4),(7,5),(5,7),(4,11),(4,16),(4,21),(4,26),
            (4,31),(4.8,34),(6,35.5),(8.15,36),(10.5,35.3),(12,33),
            (12.2,29),(12.2,24),(12.2,18),(12.2,15)]
    assert tool.open_board()
    assert tool.change_board(0, 0, 4, 0, False)
    assert tool.change_board(0, 0, 5, 0, False)
    stock = list(tool.board_readings())
    if side >= 0:
        assert tool.change_board(0, side, 5, 1, True)
    current = list(tool.board_readings())
    assert current[25] == int(side in (0,1)) and current[27] == int(side in (0,2)), current
    for i in range(4):
        assert current[6*i:6*i+2] == stock[6*i:6*i+2]
    if side==0 and speed==185:
        tool.board_view(4, False)
        yield from frames(25)
        command("Shot ShowUI")
        yield from frames(4)
    assert tool.close_board(True)
    pawn=game.get_player_pawn(world,0)
    drive=pawn.get_component_by_class(ue.BuggyDrive)
    hits=watch(pawn,tool)
    yield from frames(45)
    assert tool.open_board()
    assert list(tool.board_readings())[24:] == current[24:]
    assert tool.close_board(False)
    drive.consume_jump_steps()
    passed90=exited=lifted=recovered=rolled=False
    index=0
    snapshots=set()
    maxroll=0.
    height=0.
    gaps=[0]*4
    down=0
    entry=None
    last_time=None
    # The baseline requires about 660 frames to reach the exit.
    for tick in range(850):
        yield
        p=pawn.get_actor_location()
        x,y=p.x/30.48+42.5,p.y/30.48+20
        for s in drive.consume_jump_steps():
            assert len(s.load_n)==4 and (last_time is None or 0<s.time-last_time<.02)
            last_time=s.time
            if entry is None and s.position.x/30.48+42.5<14:
                entry=(s.position.y/30.48+20,s.speed)
            writer.writerow([side,speed,brush,trial,s.time,s.position.x,s.position.y,s.position.z,s.speed,s.roll,
                             s.steering,s.throttle,s.contacts,len(hits),*s.travel_mm,*s.load_n,
                             *s.camber_degrees,*s.roll_center_mm])
            if hits:
                continue
            maxroll=max(maxroll,abs(s.roll))
            height=max(height,s.position.z)
            if not (index in range(2,6) or index in range(9,16)):
                continue
            # Reject trace chatter. A tire must stay off the surface for
            # at least 25 ms with another corner supporting the car.
            for i in range(4):
                gaps[i]=gaps[i]+1 if s.contacts and not (s.contacts & (1<<i)) else 0
            down=down+1 if s.contacts==15 else 0
            if (not lifted and max(gaps)>=6) or (lifted and not recovered and down>=6) or abs(s.roll)>=90:
                command("Shot ShowUI")
            rolled |= abs(s.roll)>=90
            lifted |= max(gaps)>=6
            recovered |= lifted and down>=6 and not rolled
        passed90 |= 2<x<6 and 11<y<20
        exited |= passed90 and 10<x<15 and y<19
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
        follow_line(pawn,x,y,target,speed if index>=2 else 185)
    release_controls()
    # Match the flat route criterion in barriers.py. A bank excursion
    # can unload a wheel before the first rail hit.
    clean=passed90 and exited and not hits and height<2 and not brush
    ue.log(f"B74 EXIT trial={trial} side={side} speed={speed} brush={brush} quarter={passed90} hairpin={exited} "
           f"clean={clean} height={height:.2f} lift={lifted} recovery={recovered} roll={rolled} peak={maxroll:.2f} hit={hits[:1]}")
    if brush:
        assert hits
    elif speed<=500:
        assert entry and abs(entry[0]-4)<.1 and 165<entry[1]<225, entry
        assert clean or (rolled and not hits), (hits,x,y,height)
    elif not clean:
        ue.log_warning("B74 Stress attempt excluded from clean exits")
    tool.return_to_editor()
    yield from frames(4)


def check():
    assert "-CarpetTest" in ue.SystemLibrary.get_command_line()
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
    assert "-BoardFixture" in ue.SystemLibrary.get_command_line()
    command("t.OverrideFPS 60")
    tool.load_nor_cal_ccw()
    tool.place_start(ue.Vector2D((22-42.5)*30.48, (4-20)*30.48), 180)
    assert tool.open_board()
    assert tool.change_board(0,0,4,2,False)
    assert tool.change_board(0,0,5,1,True)
    assert not tool.change_board(0,0,5,3,True)
    assert tool.close_board(False)
    output=Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())) / "CornerExits.csv"
    with output.open("w",newline="") as f:
        writer=csv.writer(f)
        writer.writerow(["side","speed_target","brush","trial","time","x","y","z","speed","roll","steering",
                         "throttle","contacts","hits"]+
                        [key+"_"+c for key in ("travel_mm","load_n","camber_deg","center_mm")
                         for c in ("FL","FR","RL","RR")])
        for speed in (185,310,500):
            for side in ((-1,0,1,2) if speed==185 else (-1,0)):
                yield from lap(world,tool,side,speed,writer)
        for side in (-1,0):
            yield from lap(world,tool,side,500,writer,trial=2)
            for speed in (550,600,650,700):
                yield from lap(world,tool,side,speed,writer)
        yield from lap(world,tool,-1,185,writer,True)
    command("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("B74 CORNER PASSED")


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
