"""Exercise the setup board with -BoardFixture in UE 5.9 PIE with -CarpetTest."""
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


def tap(key):
    command("Input.+key " + key)
    yield from frames(2)
    command("Input.-key " + key)
    yield from frames(8)


def check_driving_hud(world):
    # The stand attaches on tick, after Drive has already returned.
    yield from frames(10)
    car = game.get_player_pawn(world, 0)
    assert car and isinstance(game.get_player_controller(world, 0).get_view_target(), ue.DriverStand)
    drive = car.get_component_by_class(ue.BuggyDrive)
    yield from tap("F1")
    assert drive.driving_help_visible()
    yield from tap("F1")
    assert not drive.driving_help_visible()
    return car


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
    assert "-BoardFixture" in ue.SystemLibrary.get_command_line()
    # A blank layout must allow saving a setup without starting a drive.
    assert not tool.can_drive()
    assert tool.open_board()
    original = list(tool.board_readings())
    assert tool.change_board(0, 1, 0, .5 if original[0] != .5 else 0., False)
    draft = list(tool.board_readings())
    assert draft[0] != original[0]
    assert tool.close_board(True)
    yield from frames(3)
    assert not tool.board_readings() and not game.get_player_pawn(world, 0)
    assert not tool.drive()
    assert tool.open_board()
    assert tool.board_readings()[0] == draft[0]
    assert tool.change_board(0, 1, 0, original[0], False)
    assert tool.close_board(False)
    assert tool.open_board()
    assert tool.board_readings()[0] == draft[0]
    assert tool.change_board(0, 1, 0, original[0], False)
    assert tool.close_board(True)
    tool.add_center(ue.Vector2D(-1000, 0))
    tool.add_center(ue.Vector2D(1000, 0))
    tool.place_start(ue.Vector2D(0, 0), 0)
    # Save Setup followed by a separate Drive must also construct the HUD.
    assert tool.drive()
    yield from check_driving_hud(world)
    tool.return_to_editor()
    yield from frames(5)
    assert tool.open_board()
    yield from frames(20)
    if "-BoardReopen" in ue.SystemLibrary.get_command_line():
        last = tool.board_readings()
        assert abs(last[2]-13.5) < .01 and abs(last[15]+2) < .01, last
    tool.board_view(0, True)
    for i in range(4):
        assert tool.change_board(i//2, i%2+1, 0, 0., False)
    assert tool.change_board(0, 1, 0, .5, False)
    assert tool.change_board(0, 0, 2, 13.5, False)
    assert tool.change_board(1, 0, 3, -2, False)
    # Camber changes the effective contact height. Recheck both targets.
    assert tool.change_board(0, 0, 2, 13.5, False)
    assert tool.change_board(1, 0, 3, -2, False)
    target = list(tool.board_readings())
    assert abs(target[2]-13.5)<.01 and abs(target[15]+2)<.01, target
    assert not tool.change_board(1, 0, 2, 250., False)
    assert list(tool.board_readings()) == target
    assert tool.change_board(0, 0, 0, 0, True)
    output = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())) / "B74Board"
    output.mkdir(parents=True, exist_ok=True)
    for view, body in ((0,True),(4,False)):
        tool.board_view(view, body)
        yield from frames(25)
        path = output / f"Board{view}.png"
        old = path.stat().st_mtime_ns if path.exists() else 0
        command(f'Shot ShowUI filename="{path.as_posix()}" -nosuffix')
        yield from frames(12)
        assert path.exists() and path.stat().st_mtime_ns!=old, path
    assert tool.close_board(True)
    yield from frames(100)
    car = game.get_player_pawn(world, 0)
    assert car and car.get_actor_location().length()<3
    assert isinstance(game.get_player_controller(world,0).get_view_target(),ue.DriverStand)
    for i in range(4):
        p=car.mesh.get_socket_transform("Chassis").transform_location(ue.Vector(
            14.15 if i<2 else -14.15,3.2 if i%2 else -3.2,.85))
        ue.log(f"B74 SETTLED {i} board={target[6*i+2]} track={10*p.z}")
        assert abs(10*p.z-target[6*i+2])<.5
    assert tool.open_board()
    assert all(abs(a-b)<1.e-6 for i,(a,b) in enumerate(zip(target,tool.board_readings())) if i%6<4)
    assert tool.change_board(0, 1, 1, .1, True)
    assert tool.close_board(False)
    yield from frames(5)
    assert game.get_player_pawn(world,0)==car
    yield from tap("F3")
    assert tool.board_readings(), "F3 did not open the setup board"
    assert abs(tool.board_readings()[1]-target[1])<1.e-6
    assert tool.close_board(True)
    restarted = yield from check_driving_hud(world)
    assert restarted != car
    tool.return_to_editor()
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("B74 BOARD PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("B74 BOARD FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
