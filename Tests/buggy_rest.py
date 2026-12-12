"""Run in Unreal Editor with -CarpetTest -ExecutePythonScript=.../Tests/buggy_rest.py."""

import traceback

import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics
bones = ["Chassis", "Phys_Wheel_FL", "Phys_Wheel_FR", "Phys_Wheel_BL", "Phys_Wheel_BR"]


def frames(count):
    for _ in range(count):
        yield


def command(value):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), value)


def measure(pawn, label, fps, failures):
    movement = pawn.vehicle_movement_component
    mesh = pawn.mesh
    assert all(mesh.does_socket_exist(b) for b in bones)
    samples = []
    for frame in range(fps * 4):
        yield
        positions = [mesh.get_socket_location(b) for b in bones]
        contacts = sum(movement.break_wheel_status(movement.get_wheel_state(i))[0] for i in range(4))
        samples.append(([p.z for p in positions], contacts, positions[0], movement.get_forward_speed()))
    settled = samples[fps:]
    spans = [max(series)-min(series) for series in zip(*(s[0] for s in settled))]
    lost = sum(s[1] != 4 for s in settled)
    displacement = max((s[2]-settled[0][2]).length() for s in settled)
    speed = max(abs(s[3]) for s in settled)
    backward = min(s[3] for s in samples)
    result = (f"{label} {fps} fps, chassis Z span {spans[0]:.4f} cm, max wheel Z span "
              f"{max(spans[1:]):.4f} cm, lost contact {lost}/{len(settled)}, "
              f"drift {displacement:.3f} cm, peak speed {speed:.3f} cm/s, minimum {backward:.3f} cm/s")
    ue.log("B74 REST " + result)
    if max(spans) > .1 or lost or displacement > .2 or speed > 1 or backward < -1:
        failures.append(result)


def drive_and_stop(pawn, fps, hold, failures):
    movement = pawn.vehicle_movement_component
    yield from frames(fps)
    command("Input.+key W")
    for _ in range(fps * 2):
        yield
        if movement.get_forward_speed() > 180:
            break
    command("Input.-key W")
    entry = movement.get_forward_speed()
    assert entry > 120, entry
    command("Input.+key S")
    for _ in range(fps):
        yield
        if movement.get_forward_speed() < 20:
            break
    assert movement.get_brake_input() > .8 and movement.get_forward_speed() < 20
    if hold:
        for _ in range(fps):
            yield
            if movement.get_forward_speed() < -1 or movement.get_current_gear() < 0:
                failures.append(f"S engaged reverse while braking at {fps} fps")
                break
    command("Input.-key S")


def check_reverse(pawn, fps):
    movement = pawn.vehicle_movement_component
    # Braking a second time from rest must never select reverse.
    command("Input.+key S")
    yield from frames(fps // 2)
    command("Input.-key S")
    assert abs(movement.get_forward_speed()) < 1 and movement.get_current_gear() >= 0
    yield from frames(5)
    command("Input.+key R")
    yield from frames(5)
    command("Input.-key R")
    yield from frames(5)
    assert abs(movement.get_forward_speed()) < 1
    command("Input.+key S")
    yield from frames(fps // 4)
    command("Input.-key S")
    reverse_speed = movement.get_forward_speed()
    assert reverse_speed < -30 and movement.get_current_gear() == -1, reverse_speed
    command("Input.+key W")
    yield from frames(fps)
    command("Input.-key W")
    assert abs(movement.get_forward_speed()) < 1
    command("Input.+key R")
    yield from frames(5)
    command("Input.-key R")
    yield from frames(5)
    command("Input.+key W")
    yield from frames(fps // 4)
    command("Input.-key W")
    assert movement.get_forward_speed() > 30 and movement.get_current_gear() == 1
    ue.log(f"B74 REST reverse {reverse_speed:.1f} cm/s, W stopped, forward restored")


def check():
    assert "-CarpetTest" in ue.SystemLibrary.get_command_line()
    failures = []
    for level in ("Lvl_Carpet_Editor", "Lvl_B74_NorCal_Test"):
        assert levels.load_level("/Game/ClubCircuit/" + level)
        for fps, hold, chase in [(60, False, False), (60, False, True), (60, True, False),
                                 (30, False, False), (120, False, False), (24, False, False)]:
            command_world = editor.get_editor_world()
            ue.SystemLibrary.execute_console_command(command_world, f"t.OverrideFPS {fps}")
            levels.editor_request_begin_play()
            for _ in range(600):
                world = editor.get_game_world()
                if world and game.get_player_controller(world, 0):
                    break
                yield
            else:
                raise RuntimeError("PIE did not start")
            tool = game.get_actor_of_class(world, ue.CarpetEditor)
            if level == "Lvl_Carpet_Editor":
                yield from frames(8)
                tool.add_center(ue.Vector2D(-700, 0))
                tool.add_center(ue.Vector2D(700, 0))
                tool.place_start(ue.Vector2D(0, 0), 0)
                assert tool.drive()
            pawn = game.get_player_pawn(world, 0)
            assert pawn and "B74_NorCal" in pawn.get_name()
            if chase:
                yield from frames(5)
                command("Input.+key Tab")
                yield from frames(2)
                command("Input.-key Tab")
                assert game.get_player_controller(world, 0).get_view_target() == pawn
            yield from drive_and_stop(pawn, fps, hold, failures)
            label = f"{level} {'hold' if hold else 'release'} {'chase' if chase else 'stand'}"
            yield from measure(pawn, label, fps, failures)
            if hold:
                yield from check_reverse(pawn, fps)
            assert abs(game.get_world_delta_seconds(world) - 1/fps) < .0001
            levels.editor_request_end_play()
            while levels.is_in_play_in_editor():
                yield
            yield from frames(4)
    command_world = editor.get_editor_world()
    ue.SystemLibrary.execute_console_command(command_world, "t.OverrideFPS 0")
    assert not failures, failures
    ue.log("B74 REST CHECK PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("B74 REST CHECK FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
