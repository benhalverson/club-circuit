"""Measure the B74 steering chain in UE 5.9 PIE with -CarpetTest."""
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


def axle_angle(basis, pose):
    # Wheel spin leaves the axle direction invariant, even at 90 degrees pitch.
    origin = basis.inverse_transform_location(pose.transform_location(ue.Vector()))
    axis = basis.inverse_transform_location(pose.transform_location(ue.Vector(0, 1, 0))) - origin
    return math.degrees(math.atan2(-axis.x, axis.y))


STICK = "Gamepad_LeftX"
FRONT = ("FL", "FR")
TRACE = "-SteeringTrace" in ue.SystemLibrary.get_command_line()


def start(world, tool, fps):
    command(f"t.OverrideFPS {fps}")
    tool.place_start(ue.Vector2D(0, 0), 0)
    assert tool.drive()
    yield from frames(fps + 8)
    car = game.get_player_pawn(world, 0)
    command("Input.+key Tab")
    yield from frames(2)
    command("Input.-key Tab")
    yield from frames(4)
    assert game.get_player_controller(world, 0).get_view_target() == car
    assert abs(game.get_world_delta_seconds(world) - 1/fps) < .0001
    return car


def captures(world, tool):
    output = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())) / "B74Steering"
    output.mkdir(parents=True, exist_ok=True)
    for side, value in (("Left", -1), ("Right", 1)):
        car = yield from start(world, tool, 60)
        command(f"Input.+key {STICK} {value}")
        yield from frames(40)
        hero = car.get_component_by_class(ue.B74PresentationComponent)
        hero.toggle_inspection()
        assert hero.inspecting
        for view, yaw, pitch in (("Rear", -130, 14), ("Overhead", 0, 52)):
            hero.orbit(yaw, pitch, 0)
            yield from frames(40)
            path = output / f"{view}{side}.png"
            old = path.stat().st_mtime_ns if path.exists() else 0
            command(f'Shot filename="{path.as_posix()}" -nosuffix')
            for _ in range(90):
                yield
                if path.exists() and path.stat().st_mtime_ns != old and path.stat().st_size > 1024:
                    break
            else:
                raise RuntimeError(f"Missing capture {path}")
        hero.toggle_inspection()
        command(f"Input.-key {STICK}")
        tool.return_to_editor()
        yield from frames(5)


def sample(car, drive, parts, wheels):
    steps = drive.consume_jump_steps()
    basis = car.mesh.get_socket_transform("Chassis")
    bones = [car.mesh.get_socket_transform("Phys_Wheel_" + c) for c in FRONT]
    visible = [parts["B74_" + group + "_" + c].get_world_transform()
               for group in ("Wheel", "Hub") for c in FRONT]
    for i, side in enumerate((-1, 1)):
        center = ue.Vector(14.15, side*11.715, 3.25)
        # Both the wheel center and its vertical spin component must follow
        # the bone, even when the post-physics yaw differs from the bone yaw.
        wheel = visible[i]
        offset = (wheel.transform_location(center) - bones[i].transform_location(ue.Vector())).length()
        # Allow 0.2 mm at the rim pivot while the tire spins through vertical.
        assert offset < .02, (FRONT[i], offset)
        spoke = ue.Vector(1, 0, 0)
        tip = basis.inverse_transform_location(wheel.transform_location(center + spoke))
        target = basis.inverse_transform_location(bones[i].transform_location(spoke))
        assert abs(tip.z - target.z) < .01
        ball = ue.Vector(12.6395, side*9.452, 3.014)
        tie = parts["B74_Tie_" + FRONT[i]].get_world_transform()
        assert (tie.transform_location(ball) - visible[i+2].transform_location(ball)).length() < .01
    return (steps[-1].steering if steps else None,
            [round(w.get_steer_angle(), 4) for w in wheels],
            [round(axle_angle(basis, p), 4) for p in bones + visible])


def cruise(movement, fps):
    # A 30 fps throttle pulse lasts twice as long. Use a partial trigger
    # there to keep the whole turn below the 2 m/s steering taper.
    if fps == 30:
        command("Input.+key Gamepad_RightTriggerAxis 0.45" if movement.get_forward_speed() < 140
                else "Input.-key Gamepad_RightTriggerAxis")
    else:
        command("Input.+key W" if movement.get_forward_speed() < 140 else "Input.-key W")


def response(car, key, value, duration, fps, moving):
    movement = car.vehicle_movement_component
    drive = car.get_component_by_class(ue.BuggyDrive)
    wheels = movement.get_editor_property("wheels")
    parts = {part.get_name(): part for part in car.get_components_by_class(ue.StaticMeshComponent)}
    sign = -1 if key == "A" or value < 0 else 1
    tag = f"{fps}fps moving={moving} {key} {value} {duration}s"
    drive.consume_jump_steps()
    command(f"Input.+key {key} {value}")
    first = [None] * 5
    distance = heading = peak = radius = 0.
    previous = car.get_actor_rotation().yaw
    release_yaw = None
    held = round(duration*fps)
    max_error = 0.
    reached = centered = None
    for i in range(1, held + round(.5*fps) + 1):
        if i == held + 1:
            command(f"Input.-key {key}")
        if moving:
            cruise(movement, fps)
        yield
        raw = drive.get_raw_steering()
        processed, angles, rig = sample(car, drive, parts, wheels)
        speed = movement.get_forward_speed()
        yaw = car.get_actor_rotation().yaw
        if TRACE:
            ue.log(f"B74 TRACE {tag} frame={i} keys={raw.x} stick={raw.y} processed={processed} "
                   f"wheels={angles} rig={rig} speed={speed} yaw={yaw}")
        # Discard turn-in. Arc length / accumulated heading also works for
        # a baseline car too wide to complete a full circle on the carpet.
        if fps < i <= held:
            distance += car.get_velocity().length()/fps
            heading += (yaw - previous + 180) % 360 - 180
        previous = yaw
        for j, val in enumerate((processed, *angles[:2], *rig[2:4])):
            if first[j] is None and val and abs(val) > .001:
                first[j] = i
        inside, outside = angles[:2] if sign < 0 else angles[1::-1]
        inside, outside = sign*inside, sign*outside
        assert angles[2:] == [0, 0] and 0 <= outside <= inside <= 28.01, (tag, i, angles)
        peak = max(peak, inside)
        max_error = max(max_error, *(abs(a-b) for a, b in zip(angles[:2]*2, rig[2:])))
        if reached is None and inside >= abs(value)*28 - .05:
            reached = i
        if i == held:
            radius = distance / math.radians(abs(heading)) if heading else 0.
            ue.log(f"B74 TURN {tag} keys={raw.x:.3f} stick={raw.y:.3f} mapped={movement.get_steering_input():.3f} "
                   f"processed={processed} physics={angles} rig={rig} speed={speed:.1f} "
                   f"yaw={yaw:.1f} heading={heading:.1f} radius={radius:.2f}cm")
            assert abs((raw.y if key == STICK else raw.x)-sign*abs(value)) < .01, tag
            assert abs(movement.get_steering_input()-sign*abs(value)) < .01, tag
            if duration >= 1:
                assert abs(processed-sign*abs(value)) < .01 and abs(inside-28*abs(value)) < .05, tag
                expected = math.degrees(math.atan(1/(1/math.tan(math.radians(inside)) + 23.43/28.3)))
                assert abs(outside-expected) < .05 and abs(inside-outside) > .1, tag
                assert max(abs(a-b) for a, b in zip(angles[:2], rig[:2])) < .05, (tag, rig)
            if duration > 1:
                assert sign*heading > 360 and 60 < radius < 85, (tag, heading, radius)
        if i > held and centered is None and peak > 0 and max(map(abs, angles + rig)) < .01:
            centered = i - held
        if i == held + round(.35*fps):
            release_yaw = yaw
        if release_yaw is not None:
            assert abs((yaw-release_yaw+180) % 360 - 180) < .5, (tag, yaw, release_yaw)
    def ms(n):
        return round(1000*n/fps, 1) if n else None
    ue.log(f"B74 RESPONSE {tag} first_ms={list(map(ms, first))} lock_ms={ms(reached)} "
           f"neutral_ms={ms(centered)} peak={peak:.2f} visual_error={max_error:.4f}")
    assert first[0] and first[0] <= 2 and first[1] and first[1] <= 4 and len(set(first[1:])) == 1, first
    assert max_error < .05, (tag, max_error)
    assert centered and centered <= .2*fps + 6 and max(map(abs, angles + rig)) < .01, tag
    if duration < 1:
        assert 8 < peak < 15, (tag, peak)
    else:
        assert reached and reached <= .25*fps + 5, (tag, reached)
    return radius


def measure(world, tool, fps, direction=0):
    car = yield from start(world, tool, fps)
    movement = car.vehicle_movement_component
    wheels = movement.get_editor_property("wheels")
    setups = movement.get_editor_property("wheel_setups")
    assert len(setups) == len(wheels) == 4
    for setup, wheel, corner in zip(setups, wheels, ("FL", "FR", "BL", "BR")):
        assert str(setup.get_editor_property("bone_name")) == "Phys_Wheel_" + corner
        assert wheel.get_editor_property("affected_by_steering") == (corner in FRONT)
    if direction:
        for _ in range(fps):
            cruise(movement, fps)
            yield
    cases = [("D", 1, .1), ("A", 1, .1), ("D", 1, 1), ("A", 1, 1)]
    cases += [(STICK, v*s/4, 1) for s in (1, -1) for v in range(1, 5)]
    if direction:
        cases = [(STICK, direction, 5)]
        if fps == 60:
            cases += [(STICK, v*direction/4, 1) for v in range(1, 4)]
            key = "A" if direction < 0 else "D"
            cases += [(key, 1, .1), (key, 1, 1)]
    radius = None
    for key, value, duration in cases:
        measured = yield from response(car, key, value, duration, fps, bool(direction))
        if duration > 1:
            radius = measured
    command("Input.-key W")
    command("Input.-key Gamepad_RightTriggerAxis")
    tool.return_to_editor()
    yield from frames(5)
    return radius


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
    assert tool.new_layout("Steering", ue.Vector2D(85, 40), 8)
    tool.add_center(ue.Vector2D(-1000, 0))
    tool.add_center(ue.Vector2D(1000, 0))
    if "-SteeringCapture" in ue.SystemLibrary.get_command_line():
        yield from captures(world, tool)
    for fps in (120, 30, 60):
        yield from measure(world, tool, fps)
        left = yield from measure(world, tool, fps, -1)
        right = yield from measure(world, tool, fps, 1)
        assert abs(left-right) < 3, (fps, left, right)
    command("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("B74 PER-WHEEL CHECK PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("B74 PER-WHEEL CHECK FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
