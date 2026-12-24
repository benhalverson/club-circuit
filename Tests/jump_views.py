"""Capture the six fresh Nor-Cal sections in PIE with -CarpetTest -RenderOffscreen.

The stand views are unmodified Test jump views. Use -JumpMenus -FlyskyFixture
for the separate docked and immersive Slate readability checks.
"""
import math
from pathlib import Path
import struct
import traceback

import unreal as ue

assert "-CarpetTest" in ue.SystemLibrary.get_command_line()
editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics
out = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_dir())) / "Saved" / "Jump62"
out.mkdir(parents=True, exist_ok=True)


def frames(count):
    for _ in range(count):
        yield


def shot(name, ui=False):
    yield from frames(32)
    path = out / (name + ".png")
    last = path.stat().st_mtime_ns if path.exists() else 0
    ui_flag = "ShowUI" if ui else ""
    ue.SystemLibrary.execute_console_command(editor.get_game_world(),
                                            f'Shot {ui_flag} filename="{path.as_posix()}" -nosuffix')
    for _ in range(90):
        yield
        if path.exists() and path.stat().st_size > 1024 and path.stat().st_mtime_ns != last:
            with path.open("rb") as f:
                w, h = struct.unpack(">II", f.read(24)[16:24])
            ue.log(f"J62 captured {name} {w}x{h}")
            return
    raise RuntimeError(f"Missing screenshot {path}")


def at(x, y, z):
    return ue.Vector((x-45.5)*30.48, (y-21.75)*30.48, z*30.48)


def perspective(camera, eye, target, fov=60):
    lens = camera.get_component_by_class(ue.CameraComponent)
    lens.set_projection_mode(ue.CameraProjectionMode.PERSPECTIVE)
    lens.set_field_of_view(fov)
    p, q = at(*eye), at(*target)
    dx, dy, dz = q.x-p.x, q.y-p.y, q.z-p.z
    angle = ue.Rotator(roll=0, pitch=math.degrees(math.atan2(dz, math.hypot(dx, dy))),
                       yaw=math.degrees(math.atan2(dy, dx)))
    camera.set_actor_location_and_rotation(p, angle, False, True)


def menus(tool, pc, executor, prefix):
    """Check Slate's actual desktop-pixel bounds, including the game's DPI scale."""
    finder = ue.get_engine_subsystem(ue.WidgetFinderSubsystem)

    def find(query):
        for _ in range(240):
            result = finder.query(ue.WidgetFinderQueryRequest(query=query))
            assert result.success, result.error_message
            visible = [w for w in result.results if w.visible and w.width > 0 and w.height > 0]
            if visible:
                return visible[-1]
            yield
        raise AssertionError(query)

    viewport = yield from find("type(SCarpetOverlay)")
    width, height = pc.get_viewport_size()
    assert abs(viewport.width-width) < 2 and abs(viewport.height-height) < 2

    def readable(text, overlay="SCarpetOverlay", lines=1):
        w = yield from find(f"sel(//type({overlay})//text({text}))")
        ue.log(f"J62 {prefix} {text} {w.width:.0f}x{w.height:.0f} px")
        assert w.height >= 18*lines-.1, (text, w.height)
        assert viewport.x-1 <= w.x and w.x+w.width <= viewport.x+width+1, text
        assert viewport.y-1 <= w.y and w.y+w.height <= viewport.y+height+1, text

    def click(label):
        w = yield from find(f"and(type(SButton),has(text({label})),under(type(SCarpetOverlay)))")
        executor.click(ue.WidgetExecutorClickRequest(ref=w.ref))
        yield from frames(32)

    yield from shot(prefix+"-editor", True)
    yield from readable("Open")
    yield from readable("Drive")
    yield from click("Open")
    yield from readable("Preset*Nor-Cal*")
    yield from shot(prefix+"-layouts", True)
    yield from click("Cancel")
    assert tool.open_jump_profile(0)
    yield from shot(prefix+"-profile", True)
    yield from readable("Deck length*")
    yield from readable("Apply")
    yield from click("Cancel")
    yield from shot(prefix+"-jumps", True)
    yield from readable("Test jump")
    assert tool.test_jump(2)
    yield from frames(60)
    drive = game.get_player_pawn(editor.get_game_world(), 0).get_component_by_class(ue.BuggyDrive)
    yield from readable("Retry*T*")
    yield from readable("*Radio setup*Help*", "SStandOverlay")
    for key in ("N", "C"):
        ue.SystemLibrary.execute_console_command(editor.get_game_world(), "Input.+key "+key)
        yield from frames(2)
        ue.SystemLibrary.execute_console_command(editor.get_game_world(), "Input.-key "+key)
        yield from frames(10)
    assert "Calibrating" in drive.radio_panel()
    yield from shot(prefix+"-radio", True)
    yield from readable("*Release the trigger*", "SStandOverlay")
    yield from readable("*Capture position*", "SStandOverlay", 9)
    yield from readable("*Simulated*", "SStandOverlay", 6)
    tool.return_to_editor()
    yield from frames(30)


def run():
    levels.editor_request_begin_play()
    yield from frames(90)
    world = editor.get_game_world()
    tool = game.get_actor_of_class(world, ue.CarpetEditor)
    tool.load_nor_cal_ccw()
    assert tool.jump_count() == 6 and tool.can_drive()
    pc = game.get_player_controller(world, 0)
    camera = pc.get_view_target()
    lens = camera.get_component_by_class(ue.CameraComponent)
    # Maximize the PIE viewport so the graph is readable in the comparison.
    executor = ue.get_engine_subsystem(ue.WidgetExecutorSubsystem)
    check_menus = "-JumpMenus" in ue.SystemLibrary.get_command_line()
    if check_menus:
        assert "-FlyskyFixture" in ue.SystemLibrary.get_command_line()
        finder = ue.get_engine_subsystem(ue.WidgetFinderSubsystem)
        finder.start_service()
        yield from frames(80)
        yield from menus(tool, pc, executor, "window")
    key = ue.WidgetExecutorKeyRequest(key="F11")
    executor.key_down(key)
    executor.key_up(key)
    yield from frames(36)
    width, height = pc.get_viewport_size()
    ue.log(f"J62 viewport {width}x{height}")
    if check_menus:
        yield from frames(80)
        yield from menus(tool, pc, executor, "full")
        finder.stop_service()
        ue.log("JUMP MENUS PASSED")
        levels.editor_request_end_play()
        yield from frames(10)
        return
    yield from shot("editor", True)
    # Target, horizontal span in feet and detail eye, all in the preset's floor coordinates.
    sections = [
        ("table", (13.8, 13.6, .36), 23, (20.4, 23.1, 4.8)),
        ("outbound", (27.5, 12.53, .55), 23, (34.5, 30.5, 4.5)),
        ("return", (30.75, 20.7, .38), 19, (25.5, 33.9, 3.7)),
        ("white", (48.7, 38.7, .21), 17, (57.4, 43.1, 2.7)),
        ("red", (65.6, 38.7, .22), 17, (74.7, 43.1, 2.7)),
        ("far", (66.5, 12.1, .55), 23, (73.5, 30.2, 4.8)),
    ]
    for index, (name, target, span, eye) in enumerate(sections):
        assert tool.open_jump_profile(index)
        yield from shot(name+"-profile", True)
        tool.cancel_jump_profile()
        assert tool.test_jump(index)
        yield from frames(60)
        assert isinstance(pc.get_view_target(), ue.DriverStand)
        yield from shot(name+"-stand")
        pc.set_view_target_with_blend(camera)
        if index == 0:
            # A fixed overhead framing keeps the HTML gallery's map pins aligned
            # regardless of the screen space taken up by editor controls.
            lens.set_ortho_width(max((91+7.25)*1.12, 43.5*1.38*width/height)*30.48)
            camera.set_actor_location_and_rotation(at(45.5-7.25/2, 21.75, 60),
                                                  ue.Rotator(roll=0, pitch=-90, yaw=-90), False, True)
            yield from shot("course")
        # Leave both rail faces and the perimeter wall in frame even on wide displays.
        lens.set_ortho_width(max(span, 12.5*width/height)*30.48)
        camera.set_actor_location_and_rotation(at(*target[:2], 60),
                                               ue.Rotator(roll=0, pitch=-90, yaw=-90), False, True)
        yield from shot(name+"-overhead")
        perspective(camera, eye, target)
        yield from shot(name+"-detail")
        if index == 0:
            # Match IMG_4794's viewpoint using the toe, both ends of the
            # tape, and the center of the green marker as landmarks.
            perspective(camera, (24.43, 40.06, 5.13), (19.34, 28.06, 2.32), 25.6)
            yield from shot("table-approach")
        if index == 4:
            perspective(camera, (78, 42.9, 6), (54, 38.7, .25))
            yield from shot("straight")
        assert pc.get_view_target() == camera
        lens.set_projection_mode(ue.CameraProjectionMode.ORTHOGRAPHIC)
        tool.return_to_editor()
        yield from frames(12)
    ue.log("JUMP VIEWS PASSED")
    executor.key_down(key)
    executor.key_up(key)
    levels.editor_request_end_play()
    yield from frames(10)


sequence = run()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("JUMP VIEWS FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
