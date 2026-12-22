"""UE 5.9 offscreen PIE test for the Nor-Cal buggy. Add -B74Benchmark for timings."""

import math
from pathlib import Path
import statistics
import struct
import time
import traceback

import unreal as ue


LEVEL = "/Game/ClubCircuit/Lvl_B74_NorCal_Test"
BENCHMARK = "-B74Benchmark" in ue.SystemLibrary.get_command_line()
SAVED = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir()))
OUTPUT = SAVED / "B74Hero"
OUTPUT.mkdir(parents=True, exist_ok=True)
editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics
centers = {
    "FL": ue.Vector(14.15, -11.715, 3.25), "FR": ue.Vector(14.15, 11.715, 3.25),
    "BL": ue.Vector(-14.15, -10.43, 3.25), "BR": ue.Vector(-14.15, 10.43, 3.25),
}


def frames(count):
    for _ in range(count):
        yield


def command(value):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), value)


def tap(key):
    command("Input.+key " + key)
    yield from frames(2)
    command("Input.-key " + key)
    yield from frames(3)


def shot(name):
    # Let the exposure, streaming and temporal antialiasing settle after each camera cut.
    yield from frames(40)
    path = OUTPUT / (name + ".png")
    old_time = path.stat().st_mtime_ns if path.exists() else 0
    ui = "-showui" if name == "Steering" else ""
    command(f'Shot filename="{path.as_posix()}" -nosuffix {ui}')
    for _ in range(90):
        yield
        if path.exists() and path.stat().st_mtime_ns != old_time and path.stat().st_size > 1024:
            with path.open("rb") as stream:
                w, h = struct.unpack(">II", stream.read(24)[16:24])
            ue.log(f"B74 HERO capture {name} {w}x{h} at {path}")
            return
    raise RuntimeError(f"Screenshot was not saved to {path}")


def benchmark(label, controller, movement=None):
    """Report real wall times between Slate frames, including during inspection pause."""
    if not BENCHMARK:
        return
    throttle = False
    intervals = []
    for index in range(240):
        if movement:
            # Keep a slow straight line so both driving cameras see the moving car.
            accelerate = movement.get_forward_speed() < 70.
            if accelerate != throttle:
                command("Input.+key W" if accelerate else "Input.-key W")
                throttle = accelerate
        yield
        now = time.perf_counter()
        if index >= 60:
            intervals.append((now - last) * 1000.)
        last = now
    if throttle:
        command("Input.-key W")
    width, height = controller.get_viewport_size()
    fps = 1000. / statistics.mean(intervals)
    p95 = sorted(intervals)[math.ceil(.95 * len(intervals)) - 1]
    target = 120 if movement else 60
    ue.log(f"B74 HERO benchmark {label} {width}x{height}, {len(intervals)} frames, "
           f"{fps:.1f} fps, median {statistics.median(intervals):.2f} ms, "
           f"p95 {p95:.2f} ms, target {target} fps")
    with (OUTPUT / (label + "_frame_ms.csv")).open("w", encoding="utf-8") as stream:
        stream.write("frame_ms\n")
        stream.writelines(f"{value:.5f}\n" for value in intervals)


def check_fit(parts, hero, custom, shell):
    assert hero.custom_aero == custom and hero.shell_on == shell
    for suffix, active in (("Custom", custom), ("Stock", not custom)):
        assert parts["Shell" + suffix].hidden_in_game == (not (active and shell)), suffix
        assert parts["Wing" + suffix].hidden_in_game == (not active), suffix
    assert not parts["Electronics"].hidden_in_game


def wheel_check(parts, car):
    # Each wheel is authored relative to the chassis origin. A free-running
    # offset or an incorrect rotation pivot is visible in the socket error.
    for corner, pivot in centers.items():
        pose = parts["Wheel_" + corner].get_world_transform()
        target = parts["Hub_" + corner].get_world_transform().transform_location(pivot)
        error = (pose.transform_location(pivot) - target).length()
        assert error < .01, f"{corner} wheel offset {error * 10:.4f} mm"
    pose = parts["Wheel_FL"].get_world_transform()
    hub = parts["Hub_FL"].get_world_transform()
    basis = car.mesh.get_socket_transform("Chassis")
    def forward(transform):
        return basis.inverse_transform_location(transform.transform_location(ue.Vector(1, 0, 0))) - (
            basis.inverse_transform_location(transform.transform_location(ue.Vector(0, 0, 0))))
    return forward(pose), forward(hub)


def check():
    assert levels.load_level(LEVEL)
    levels.editor_request_begin_play()
    for _ in range(600):
        world = editor.get_game_world()
        car = world and game.get_player_pawn(world, 0)
        if car:
            break
        yield
    assert car and "B74_NorCal" in car.get_name()
    if BENCHMARK:
        for cmd in ("t.MaxFPS 0", "r.VSync 0", "r.DynamicRes.OperationMode 0", "r.ScreenPercentage 100"):
            command(cmd)
    yield from frames(120)
    controller = game.get_player_controller(world, 0)
    stand = game.get_actor_of_class(world, ue.DriverStand)
    assert stand and controller.get_view_target() == stand
    hero = car.get_component_by_class(ue.B74PresentationComponent)
    assert hero and not hero.inspecting, "B74 presentation did not attach"
    parts = {}
    for part in car.get_components_by_class(ue.StaticMeshComponent):
        mesh = part.get_editor_property("static_mesh")
        if mesh and mesh.get_name().startswith("SM_B74_"):
            name = mesh.get_name()[len("SM_B74_"):]
            assert name not in parts and part.get_collision_enabled() == ue.CollisionEnabled.NO_COLLISION, name
            parts[name] = part
    expected = {"Chassis", "Electronics", "ShellCustom", "WingCustom", "ShellStock", "WingStock", "Tie_FL", "Tie_FR"}
    expected.update({"Outdrive_F", "Outdrive_B", "Spacer", "Battery", "PackLeads"})
    expected.update({"Horn", "HornBall", "ServoLink", "CrankL", "CrankR", "Rack", "Caster_FL", "Caster_FR"})
    for corner in centers:
        mounts = ("RackStud", "Plate", "PlateStud") if corner.startswith("F") else ("LinkMount",)
        for group in ("Wheel", "Arm", "Hub", "Link", "Shaft", "Spring", "Shock", "Rod", "Collar",
                      "Axle", "Stud", "OuterStud", "Nut", *mounts):
            expected.add(group + "_" + corner)
    assert expected == set(parts), f"Unexpected or missing meshes {expected.symmetric_difference(parts)}"
    # Validate imported geometry itself as well as the animated transforms.
    for corner, pivot in centers.items():
        mesh = parts["Wheel_" + corner].get_editor_property("static_mesh")
        box = mesh.get_bounding_box()
        size = ue.Vector(6.5, 2.5 if corner.startswith("F") else 3.6, 6.5)
        assert ((box.max + box.min) * .5 - pivot).length() < .01, f"{corner} imported center {box}"
        assert (box.max - box.min - size).length() < .01, f"{corner} imported size {box}"
    assert car.mesh.hidden_in_game and car.mesh.is_simulating_physics()
    check_fit(parts, hero, True, True)
    wheel_check(parts, car)
    if "-CarpetTest" in ue.SystemLibrary.get_command_line():
        drive = car.get_component_by_class(ue.BuggyDrive)
        yield from tap("K")
        assert not game.is_game_paused(world) and controller.get_view_target() != stand
        check_fit(parts, hero, True, False)
        for key in ("One", "Three", "Five"):
            yield from tap(key)
        yield from frames(6)
        assert list(drive.steering_telemetry()[8:]) == [99., 99., 1.], drive.steering_telemetry()
        yield from tap("Zero")
        yield from frames(6)
        assert list(drive.steering_telemetry()[8:]) == [100., 100., 0.]
        command("Input.+key Gamepad_LeftX 1")
        yield from shot("Steering")
        assert drive.steering_telemetry()[4] > 0
        command("Input.-key Gamepad_LeftX")
        yield from tap("K")
        assert controller.get_view_target() == stand
        check_fit(parts, hero, True, True)
    yield from shot("Stand")
    yield from tap("I")
    assert hero.inspecting and game.is_game_paused(world), "I did not enter inspection"
    camera = controller.get_view_target()
    assert camera != car and camera != stand
    origin = camera.get_actor_location()
    yield from shot("Custom")
    yield from benchmark("Inspection", controller)
    hero.orbit(-86., -5., 0.)
    yield from frames(4)
    assert (camera.get_actor_location() - origin).length() > 10.
    yield from shot("Rear")
    hero.orbit(86., 5., 0.)
    yield from tap("V")
    check_fit(parts, hero, False, True)
    yield from shot("Stock")
    yield from tap("B")
    check_fit(parts, hero, False, False)
    hero.orbit(-14., 22., -1.)
    yield from shot("BodyOff")
    yield from tap("I")
    assert not hero.inspecting and not game.is_game_paused(world)
    assert controller.get_view_target() == stand
    check_fit(parts, hero, False, True)

    yield from tap("Tab")
    assert controller.get_view_target() == car
    yield from tap("I")
    assert hero.inspecting
    yield from tap("V")
    yield from tap("I")
    assert not hero.inspecting and controller.get_view_target() == car
    check_fit(parts, hero, True, True)
    yield from shot("Chase")
    movement = car.vehicle_movement_component
    yield from benchmark("Chase", controller, movement)
    yield from tap("Tab")
    assert controller.get_view_target() == stand
    yield from benchmark("Stand", controller, movement)

    start = car.get_actor_location()
    wheel0, hub0 = wheel_check(parts, car)
    command("Input.+key W")
    command("Input.+key D")
    spin = steer = 0.
    for _ in range(300):
        yield
        wheel, hub = wheel_check(parts, car)
        spin = max(spin, (wheel - wheel0).length())
        steer = max(steer, (hub - hub0).length())
        if (car.get_actor_location() - start).length() > 15 and spin > .5 and steer > .05:
            break
    command("Input.-key D")
    assert spin > .5 and steer > .05, f"Wheel spin or steering missing ({spin:.3f}, {steer:.3f})"
    assert (car.get_actor_location() - start).length() > 15 and movement.get_forward_speed() > 10
    yield from tap("I")
    command("Input.-key W")
    assert not hero.inspecting and not game.is_game_paused(world), "Entered inspection at speed"
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("B74 HERO CHECK PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("B74 HERO CHECK FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
