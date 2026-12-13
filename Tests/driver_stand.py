"""Run offscreen in a fresh UE editor checkout with -ExecutePythonScript."""

import csv
import math
import pathlib
import traceback

import unreal as ue


LEVEL = "/Game/ClubCircuit/Lvl_B74_NorCal_Test"
editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
output = pathlib.Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())) / "StandCheck"
output.mkdir(exist_ok=True)


def frames(count):
    for _ in range(count):
        yield


def command(value):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), value)


def keys(previous, requested):
    for key in sorted(set(previous) ^ set(requested)):
        command(f"Input.{'+' if key in requested else '-'}key {key}")
    return requested


def play(path=None):
    if path:
        assert levels.load_level(path)
    levels.editor_request_begin_play()
    for _ in range(300):
        world = editor.get_game_world()
        if world and ue.GameplayStatics.get_player_pawn(world, 0):
            break
        yield
    else:
        raise RuntimeError("Timed out waiting for possession")
    command("t.OverrideFPS 60")
    yield from frames(90)
    return (ue.GameplayStatics.get_player_controller(world, 0),
            ue.GameplayStatics.get_player_pawn(world, 0))


def stop():
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    yield from frames(3)


def angle_change(current, previous):
    return (current - previous + 180) % 360 - 180


def tap(key):
    command(f"Input.+key {key}")
    yield from frames(2)
    command(f"Input.-key {key}")
    yield from frames(2)


def check_controls(controller, pawn, stand):
    yield from tap("F2")
    assert controller.show_mouse_cursor
    command("Input.+key Gamepad_RightTriggerAxis 0.8")
    command("Input.+key Gamepad_LeftX -0.8")
    yield from frames(24)
    movement = pawn.vehicle_movement_component
    assert movement.get_throttle_input() > .3 and movement.get_steering_input() < -.3
    command("Input.-key Gamepad_RightTriggerAxis")
    command("Input.-key Gamepad_LeftX")
    yield from tap("Tab")
    assert controller.get_view_target() == pawn
    yield from tap("Tab")
    assert controller.get_view_target() == stand
    yield from tap("F2")
    assert not controller.show_mouse_cursor


def drive_course(pawn, stand, lane, writer, screenshot=False):
    """Drive both sides of the straight, then follow the 2 m bend away from the stand."""
    movement = pawn.vehicle_movement_component
    start = pawn.get_actor_location()
    pawn.set_actor_location(ue.Vector(start.x, lane, start.z), False, True)
    origin = stand.get_actor_location()
    held = ""
    lane_samples = []
    for tick in range(1200):
        location = pawn.get_actor_location()
        speed = movement.get_forward_speed()
        heading = pawn.get_actor_rotation().yaw
        rotation = stand.get_actor_rotation()
        position = stand.get_actor_location()
        writer.writerow([lane, tick, location.x, location.y, position.x, position.y,
                         position.z, rotation.pitch, rotation.yaw, rotation.roll])
        assert (position-origin).length() < .0001 and abs(rotation.roll) < .0001
        if 400 < location.x < 650:
            lane_samples.append(location.y)
        if screenshot and location.x > 700:
            command("Shot")
            screenshot = False
        if location.x < 1000:
            target_x = location.x + 52
            target_y = lane * min((1000-location.x) / 250, 1)
        elif location.y < 200:
            angle = min(math.atan2(location.x - 1000, 200 - location.y) + .24, math.pi/2)
            target_x, target_y = 1000 + 200*math.sin(angle), 200 - 200*math.cos(angle)
        else:
            target_x, target_y = 1200, location.y + 52
        error = angle_change(math.degrees(math.atan2(target_y-location.y, target_x-location.x)), heading)
        throttle = "W" if speed < 230 else "S" if speed > 280 else ""
        steer = "D" if error > 3 else "A" if error < -3 else ""
        held = keys(held, throttle + steer)
        if location.y > 350 and location.x > 1000:
            break
        yield
    else:
        raise RuntimeError(f"Course timed out at {location}")
    assert lane_samples and abs(sum(lane_samples)/len(lane_samples)-lane) < 20
    entry = movement.get_forward_speed()
    held = keys(held, "S")
    for _ in range(50):
        yield
        if movement.get_brake_input() > .8 and abs(movement.get_forward_speed()) < 40:
            break
    exit_speed = movement.get_forward_speed()
    keys(held, "")
    assert entry > 100 and abs(exit_speed) < 40, (entry, exit_speed)
    ue.log(f"STAND lane {lane} cm, mean Y {sum(lane_samples)/len(lane_samples):.1f}, "
           f"braked {entry:.1f} to {exit_speed:.1f} cm/s")


def check_edges(controller, pawn, stand, fps):
    command(f"t.OverrideFPS {fps}")
    yield from frames(3)
    assert abs(ue.GameplayStatics.get_world_delta_seconds(editor.get_game_world()) - 1/fps) < .0001
    pawn.mesh.set_simulate_physics(False)
    width, height = controller.get_viewport_size()

    def center():
        return pawn.mesh.get_socket_transform("Chassis").transform_location(ue.Vector(0, 0, 4))

    def place(x, y):
        origin, ray = controller.deproject_screen_position_to_world(x*width, y*height)
        pawn.set_actor_location(pawn.get_actor_location() + (origin + ray*650 - center()), False, True)

    settings = stand.settings
    for axis, size, pixels in [(0, settings.region_width, width), (1, settings.region_height, height)]:
        for side in [-1, 1]:
            place(.5, .5)
            yield from frames(2)
            initial = stand.get_actor_rotation()
            place(.51, .51)
            yield from frames(5)
            assert stand.get_actor_rotation() == initial
            edge = .5 + side * size/2
            target = [.5, .5]
            target[axis] = edge + side*.12
            place(*target)
            last = .121
            for tick in range(fps*2):
                yield
                point = controller.project_world_location_to_screen(center(), False)
                distance = ((point.x, point.y)[axis] / pixels - edge) * side
                if tick == 0:
                    assert distance > .02, "Snapped directly to the edge"
                assert -.0003 < distance <= last+.0001, (fps, axis, side, last, distance)
                last = distance
            assert abs(last) < .0003
            place(.5, .5)
            yield from frames(1)
            stopped = stand.get_actor_rotation()
            yield from frames(8)
            assert stand.get_actor_rotation() == stopped
            ue.log(f"STAND {fps} fps, axis {axis}, side {side}, edge error {last*pixels:.3f} px")


def check():
    assert levels.load_level("/Game/VehicleTemplate/Maps/Lvl_VehicleBasic")
    assert "Lvl_VehicleBasic" in editor.get_editor_world().get_path_name()
    _, template = yield from play()
    assert "SportsCar" in template.get_name()
    assert not ue.GameplayStatics.get_actor_of_class(editor.get_game_world(), ue.DriverStand)
    yield from stop()
    with (output/"transforms.csv").open("w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["lane_cm", "tick", "car_x", "car_y", "eye_x", "eye_y", "eye_z", "pitch", "yaw", "roll"])
        for lane, fps in [(-65, 30), (65, 60)]:
            controller, pawn = yield from play(LEVEL)
            stand = ue.GameplayStatics.get_actor_of_class(editor.get_game_world(), ue.DriverStand)
            assert controller.get_view_target() == stand and "B74_NorCal" in pawn.get_name()
            yield from drive_course(pawn, stand, lane, writer, screenshot=(lane < 0))
            if lane < 0:
                yield from check_controls(controller, pawn, stand)
            yield from check_edges(controller, pawn, stand, fps)
            yield from stop()
    ue.log("DRIVER STAND CHECK PASSED")


sequence = check()


def tick(delta_seconds):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("DRIVER STAND CHECK FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
