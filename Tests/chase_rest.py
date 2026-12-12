"""Check visible B74 wheel and body stability through the chase camera in PIE."""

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


def span(values):
    return max(values) - min(values)


def measure(world, car, label, failures):
    pc = game.get_player_controller(world, 0)
    assert pc.get_view_target() == car
    mesh = car.mesh
    movement = car.vehicle_movement_component
    assert all(mesh.does_socket_exist(name) for name in bones)
    body = []
    wheels = [[] for _ in bones[1:]]
    screen = []
    elapsed = 0
    while elapsed < 6:
        yield
        elapsed += game.get_world_delta_seconds(world)
        if elapsed < .5:
            continue
        bone = mesh.get_socket_transform("Chassis")
        rotation = mesh.get_socket_rotation("Chassis")
        origin = mesh.get_socket_location("Chassis")
        body.append((rotation.roll, rotation.pitch, rotation.yaw, origin.x, origin.y, origin.z))
        centers = [origin]
        for i, name in enumerate(bones[1:]):
            center = mesh.get_socket_location(name)
            centers.append(center)
            local = bone.inverse_transform_location(center)
            state = movement.break_wheel_status(movement.get_wheel_state(i))
            assert state[0], f"{label}: {name} lost contact"
            wheels[i].append((local.z, center.z))
        # The chase camera eases into the new heading after a turn.
        # Check physical movement throughout, then check the settled view too.
        if elapsed >= 4:
            pixels = [pc.project_world_location_to_screen(c, False) for c in centers]
            screen.append([v for p in pixels for v in (p.x, p.y)])
    b = list(map(span, zip(*body)))
    w = [max(x) for x in zip(*(list(map(span, zip(*rows))) for rows in wheels))]
    px = list(map(span, zip(*screen)))
    result = (f"{label}: body xy {px[0]:.3f}/{px[1]:.3f} px, roll {b[0]:.4f} pitch {b[1]:.4f} yaw {b[2]:.4f} deg, "
              f"wheel xy {max(px[2::2]):.3f}/{max(px[3::2]):.3f} px, local/world z {w[0]:.4f}/{w[1]:.4f} cm, "
              f"body drift {max(b[3:]):.4f} cm")
    ue.log("CHASE REST " + result)
    if max(px) > .5 or max(b[:3]) > .05 or max(w) > .02 or max(b[3:]) > .2:
        failures.append(result)


def check():
    assert "-CarpetTest" in ue.SystemLibrary.get_command_line()
    failures = []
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
    tool.add_center(ue.Vector2D(-950, 0))
    tool.add_center(ue.Vector2D(950, 0))
    for fps, steer in [(60, ""), (60, "D"), (60, "A"), (0, "D"), (30, "D"), (120, "D"), (24, "D")]:
        command(f"t.OverrideFPS {fps}")
        tool.place_start(ue.Vector2D(-150, 0), 17)
        assert tool.drive()
        yield from frames(10)
        car = game.get_player_pawn(world, 0)
        command("Input.+key Tab")
        yield from frames(2)
        command("Input.-key Tab")
        yield from frames(60)
        if fps:
            assert abs(game.get_world_delta_seconds(world) - 1/fps) < .0001
        m = car.vehicle_movement_component
        start_yaw = car.get_actor_rotation().yaw
        if steer:
            command(f"Input.+key {steer}")
        command("Input.+key W")
        for _ in range(300):
            yield
            if m.get_forward_speed() > 210:
                break
        assert m.get_forward_speed() > 150
        command("Input.-key W")
        command("Input.+key S")
        for _ in range(300):
            yield
            if abs(m.get_forward_speed()) < 3:
                break
        assert abs(m.get_forward_speed()) < 3
        if steer:
            assert abs(car.get_actor_rotation().yaw - start_yaw) > 5
            command(f"Input.-key {steer}")
        hold = steer == "A"
        if not hold:
            command("Input.-key S")
        label = f"{fps or 'real'} fps {steer or 'straight'} {'hold' if hold else 'release'}"
        yield from measure(world, car, label, failures)
        if hold:
            command("Input.-key S")
        tool.return_to_editor()
        yield from frames(4)
    command("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    assert not failures, failures
    ue.log("CHASE REST CHECK PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("CHASE REST CHECK FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
