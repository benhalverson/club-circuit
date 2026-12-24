"""Run with -CarpetTest. Use -CarpetReopen on a subsequent launch to test persistence."""

import pathlib
import runpy
import traceback

import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
args = ue.SystemLibrary.get_command_line()
assert "-CarpetTest" in args
level = "/Game/ClubCircuit/Lvl_Carpet_Editor"
vec = ue.Vector2D
game = ue.GameplayStatics


def frames(count):
    for _ in range(count):
        yield


def command(value):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), value)


def press(key, ticks=3):
    command("Input.+key " + key)
    yield from frames(ticks)
    command("Input.-key " + key)
    yield from frames(4)


def check_room(tool, length, width):
    floor = next(c for c in tool.get_components_by_class(ue.StaticMeshComponent)
                 if "Office carpet" in c.get_name())
    size = floor.get_world_scale()
    assert abs(size.x - length/100) < .0001 and abs(size.y - width/100) < .0001


def verify_custom(tool, pc, world):
    check_room(tool, 2133.6, 1158.24)
    curves = {s.get_name(): s for s in tool.get_components_by_class(ue.SplineComponent)}
    assert [curves[k].get_number_of_spline_points() for k in ("Center", "Left", "Right")] == [2]*3
    for name, y in [("Left", -137.16), ("Right", 137.16)]:
        p = curves[name].get_location_at_spline_point(1, ue.SplineCoordinateSpace.LOCAL)
        assert abs(p.x - 800) < .001 and abs(p.y - y) < .001
    assert tool.drive()
    buggy = game.get_player_pawn(world, 0)
    assert "B74_NorCal" in buggy.get_name()
    pos = buggy.get_actor_location()
    assert abs(pos.x + 500) < .1 and abs(pos.y - 15) < .1
    assert abs(buggy.get_actor_rotation().yaw - 7) < .01
    assert abs(buggy.vehicle_movement_component.get_forward_speed()) < 1
    yield from frames(60)
    stand = game.get_actor_of_class(world, ue.DriverStand)
    assert pc.get_view_target() == stand
    assert stand.settings.eye_height > 175
    yield from press("E")
    assert not game.get_player_pawn(world, 0)


def check():
    assert editor.get_editor_world().get_path_name().startswith(level + "."), "Expected the carpet editor at startup"
    levels.editor_request_begin_play()
    for _ in range(600):
        world = editor.get_game_world()
        tool = world and game.get_actor_of_class(world, ue.CarpetEditor)
        if tool:
            break
        yield
    else:
        raise RuntimeError("No carpet editor")
    command("t.OverrideFPS 60")
    yield from frames(60)
    pc = game.get_player_controller(world, 0)
    overhead = pc.get_view_target()
    assert pc.show_mouse_cursor and not game.get_player_pawn(world, 0), (pc.show_mouse_cursor, game.get_player_pawn(world, 0))
    assert overhead.get_component_by_class(ue.CameraComponent).get_editor_property("projection_mode") == ue.CameraProjectionMode.ORTHOGRAPHIC
    check_room(tool, 2590.8, 1219.2)
    if "-CarpetReopen" in args:
        slots = [game.load_game_from_slot(f"CarpetTest_{i}", 0) for i in range(2)]
        library = max(slots, key=lambda s: s.get_editor_property("revision"))
        first = library.get_editor_property("layouts")[0]
        assert tool.open_layout(first.get_editor_property("id"))
        yield from verify_custom(tool, pc, world)
        ue.log("CARPET RESTART PASSED")
    else:
        for i in range(2):
            slot = f"CarpetTest_{i}"
            if game.does_save_game_exist(slot, 0):
                assert game.delete_game_in_slot(slot, 0)
        # The preset must drive without an existing save or a manually placed start.
        tool.load_nor_cal_ccw()
        check_room(tool, 91 * 30.48, 43.5 * 30.48)
        assert tool.drive()
        buggy = game.get_player_pawn(world, 0)
        assert abs(abs(buggy.get_actor_rotation().yaw) - 180) < .01
        yield from frames(10)
        stand = game.get_actor_of_class(world, ue.DriverStand)
        assert pc.get_view_target() == stand
        assert abs(stand.settings.eye_height - 342.5) < .01
        assert abs(stand.settings.horizontal_fov - 86) < .01
        tool.return_to_editor()
        assert pc.get_view_target() == overhead

        assert not tool.new_layout("Bad room", vec(-1, 40), 8)
        assert tool.new_layout("Open section", vec(70, 38), 9)
        original = tool.layout_id()
        tool.add_center(vec(-800, 0))
        assert tool.save_layout("") and not tool.drive()
        tool.add_center(vec(800, 0))
        assert not tool.drive()
        tool.place_start(vec(-500, 15), 7)
        assert tool.save_layout("")
        assert tool.drive()
        yield from frames(60)
        yield from press("F2")
        yield from press("PageUp", 15)
        yield from press("F2")
        yield from press("Tab")
        assert pc.get_view_target() == game.get_player_pawn(world, 0)
        yield from press("Tab")
        assert pc.get_view_target() == game.get_actor_of_class(world, ue.DriverStand)
        yield from press("W", 24)
        assert game.get_player_pawn(world, 0).vehicle_movement_component.get_forward_speed() > 30
        command("Input.+key Gamepad_LeftX -0.8")
        yield from frames(18)
        assert game.get_player_pawn(world, 0).vehicle_movement_component.get_steering_input() < -.3
        command("Input.-key Gamepad_LeftX")
        yield from press("E")
        assert pc.get_view_target() == overhead and not game.get_player_pawn(world, 0)
        tool.undo()
        assert not tool.drive()
        tool.redo()
        assert not tool.save_layout("  ") and tool.layout_id() == original
        assert tool.save_layout("Stand copy")
        assert tool.drive()
        yield from frames(30)
        yield from press("F2")
        yield from press("PageDown", 30)
        yield from press("F2")
        assert game.get_actor_of_class(world, ue.DriverStand).settings.eye_height < 170
        # Leave in reverse from chase. A new buggy must own only forward bindings.
        yield from press("Tab")
        yield from press("R")
        yield from press("S", 12)
        assert game.get_player_pawn(world, 0).vehicle_movement_component.get_forward_speed() < -30
        yield from press("E")
        assert tool.drive()
        yield from frames(45)
        yield from press("S", 12)
        assert abs(game.get_player_pawn(world, 0).vehicle_movement_component.get_forward_speed()) < 1
        yield from press("W", 12)
        assert game.get_player_pawn(world, 0).vehicle_movement_component.get_forward_speed() > 30
        yield from press("E")
        tool.add_center(vec(840, 260))
        tool.undo()
        tool.redo()
        assert tool.save_layout("Extended copy")
        copy = tool.layout_id()
        assert original != copy
        assert not tool.open_layout(ue.Guid()) and tool.layout_id() == copy
        assert tool.open_layout(original)
        yield from verify_custom(tool, pc, world)
        assert tool.open_layout(copy)
        assert all(s.get_number_of_spline_points() == 3 for s in tool.get_components_by_class(ue.SplineComponent))
        tool.load_demo()
        tool.toggle_loop()
        tool.undo()
        tool.redo()
        tool.toggle_loop()
        assert all(s.is_closed_loop() for s in tool.get_components_by_class(ue.SplineComponent))
        assert tool.save_layout("")
        yield from frames(90)
        command("Shot ShowUI")
        yield from frames(12)
        assert tool.drive()
        yield from frames(100)
        command("Shot ShowUI")
        yield from frames(12)
        tool.return_to_editor()
        assert pc.get_view_target() == overhead
        ue.log("CARPET EDITOR CHECK PASSED")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    yield from frames(6)


sequence = check()


def tick(delta_seconds):
    try:
        next(sequence)
        return
    except StopIteration:
        success = True
    except Exception:
        ue.log_error("CARPET CHECK FAILED\n" + traceback.format_exc())
        success = False
    ue.unregister_slate_post_tick_callback(handle)
    if success and "-CarpetReopen" in args:
        try:
            project = pathlib.Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_dir()))
            runpy.run_path(str(project / "Tests" / "driver_stand.py"))
            return
        except Exception:
            ue.log_error("DRIVER STAND CHECK FAILED\n" + traceback.format_exc())
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
