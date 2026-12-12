"""Replay B74 steering taps and held turns in PIE with -CarpetTest."""

import math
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


def steering_settings(movement):
    rate = movement.get_editor_property("steering_input_rate")
    return tuple(rate.get_editor_property(name) for name in ("rise_rate", "fall_rate", "input_curve_function"))


def turn(world, tool, fps, key, duration):
    command(f"t.OverrideFPS {fps}")
    assert tool.drive()
    yield from frames(8 + fps)
    car = game.get_player_pawn(world, 0)
    movement = car.vehicle_movement_component
    original = steering_settings(movement)
    command("Input.+key W")
    yield from frames(int(.45 * fps))
    assert movement.get_forward_speed() > 350
    heading = car.get_actor_rotation().yaw
    direction = -1 if key == "A" else 1
    previous = heading
    rates = [0.]
    command(f"Input.+key {key}")
    for _ in range(round(duration * fps)):
        yield
        current = car.get_actor_rotation().yaw
        rates.append(((current - previous + 180) % 360 - 180) * fps)
        previous = current
    peak_step = max(abs(a - b) for a, b in zip(rates, rates[1:]))
    command(f"Input.-key {key}")
    yield
    turn_angle = direction * ((car.get_actor_rotation().yaw - heading + 180) % 360 - 180)
    v = car.get_velocity()
    course = direction * ((math.degrees(math.atan2(v.y, v.x)) - heading + 180) % 360 - 180)
    yield from frames(int(.45 * fps) - 1)
    command("Input.-key W")
    final = direction * ((car.get_actor_rotation().yaw - heading + 180) % 360 - 180)
    ue.log(f"B74 STEERING {key} {fps} fps {duration}s heading={turn_angle:.2f} path={course:.2f} "
           f"final={final:.2f} peak yaw rate step={peak_step:.2f} deg/s")
    assert steering_settings(movement) == original
    if fps == 60 and duration == .1:
        command("Input.+key Gamepad_LeftX -0.6")
        yield from frames(5)
        assert movement.get_steering_input() < -.2 and steering_settings(movement) == original
        command("Input.-key Gamepad_LeftX")
    tool.return_to_editor()
    yield from frames(5)
    return turn_angle, course, final, peak_step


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
    tool.load_demo()
    taps = []
    for fps, key in [(60, "D"), (60, "A"), (30, "D"), (120, "D")]:
        taps.append((yield from turn(world, tool, fps, key, .1)))
    held = yield from turn(world, tool, 60, "D", .4)
    # The arrow keys keep the original curve. Compare the same full-throttle
    # turn to catch a delayed surge even if the final headings look similar.
    reference = yield from turn(world, tool, 60, "Right", .4)
    command("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    # At 60 fps the old 100 ms tap turned the path only 1.13 degrees.
    # A correction should register promptly without becoming a sharp turn.
    assert all(3 < angle < 9 and path > 1.5 and 4 < final < 15 for angle, path, final, _ in taps), taps
    assert abs(taps[0][0] - taps[1][0]) < 1
    assert held[1] > reference[1] > 20 and held[0] > taps[0][0], (held, reference)
    assert held[3] < reference[3], (held, reference)
    ue.log("B74 STEERING CHECK PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("B74 STEERING CHECK FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
