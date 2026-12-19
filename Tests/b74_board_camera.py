"""UE PIE with -CarpetTest -BoardFixture. Exercise F3 across both setup board exits."""
import traceback
from pathlib import Path

import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics


def frames(count):
    for _ in range(count):
        yield


def check():
    args = ue.SystemLibrary.get_command_line()
    assert "-CarpetTest" in args and "-BoardFixture" in args
    assert levels.load_level("/Game/ClubCircuit/Lvl_Carpet_Editor")
    levels.editor_request_begin_play()
    for _ in range(600):
        world = editor.get_game_world()
        board = world and game.get_actor_of_class(world, ue.CarpetEditor)
        if board:
            break
        yield
    assert board
    yield from frames(15)
    pc = game.get_player_controller(world, 0)
    camera = game.get_player_camera_manager(world, 0)
    finder = ue.get_engine_subsystem(ue.WidgetFinderSubsystem)
    executor = ue.get_engine_subsystem(ue.WidgetExecutorSubsystem)
    finder.start_service()
    f3 = ue.WidgetExecutorKeyRequest(key="F3")
    f4 = ue.WidgetExecutorKeyRequest(key="F4")

    # PIE logs each debug view-mode command, even when F3 sets Lit over Lit.
    options = ue.SystemLibrary.parse_command_line(args)[2]
    default_log = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_log_dir())) / "RCRacingPractice.log"
    log = Path(options.get("abslog", str(default_log)))
    ue.log_flush()
    start = log.stat().st_size

    def click(label):
        for _ in range(60):
            query = finder.query(ue.WidgetFinderQueryRequest(query=f"text({label})"))
            matches = [hit for hit in query.results if "SB74Board" in hit.path and "SButton" in hit.path]
            if len(matches) == 1:
                break
            yield
        assert len(matches) == 1, (label, query.error_message, len(matches))
        down = executor.mouse_down(ue.WidgetExecutorMouseDownRequest(ref=matches[0].ref))
        assert down.result == ue.WidgetExecutorInputResult.HANDLED, (label, down.error_message)
        yield from frames(2)
        up = executor.mouse_up(ue.WidgetExecutorMouseUpRequest())
        assert up.result == ue.WidgetExecutorInputResult.HANDLED, (label, up.error_message)
        yield from frames(5)

    def check_driving(action):
        target = pc.get_view_target()
        eye = camera.get_camera_location()
        assert not game.is_game_paused(world) and not board.board_readings(), (
            action, "board still open", target.get_name(), eye
        )
        assert isinstance(target, ue.DriverStand) and (eye - target.get_actor_location()).length() < 1, (
            action, target.get_name(), eye
        )
        return target

    def check_view(bench):
        assert game.is_game_paused(world) and board.board_readings()
        target = pc.get_view_target()
        eye = camera.get_camera_location()
        assert target == bench and eye.z > 780 and (eye - bench.get_actor_location()).length() < 1, (
            target.get_name(), bench.get_name(), eye
        )

    def open_driving_board():
        yield from frames(20)
        stand = check_driving("before F3")
        # Route through Slate so key-up lands on the newly focused board.
        assert executor.key_down(f3).result == ue.WidgetExecutorInputResult.HANDLED
        yield from frames(2)
        executor.key_up(f3)
        yield from frames(5)
        bench = pc.get_view_target()
        assert isinstance(bench, ue.CameraActor) and bench != stand
        check_view(bench)
        # Simulate the stand assigning its view after F3, without a viewport resize.
        pc.set_view_target_with_blend(stand)
        board.board_view(0, True)
        yield from frames(3)
        check_view(bench)
        pc.set_view_target_with_blend(stand)
        yield from frames(3)
        check_view(bench)
        return stand

    board.load_double_practice()
    assert board.drive()
    for action in ("Save & Drive", "Start / Repeat Pass", "Start / Repeat Pass"):
        yield from open_driving_board()
        if action == "Start / Repeat Pass":
            yield from click("Test")
            yield from click("Brake")
        yield from click(action)
        yield from frames(20)
        stand = check_driving(action)
        executor.key_down(f4)
        yield from frames(2)
        executor.key_up(f4)
        yield from frames(5)
        assert check_driving("F4") == stand
    stand = yield from open_driving_board()
    yield from click("Cancel")
    assert check_driving("Cancel") == stand
    stand = yield from open_driving_board()
    executor.key_down(f3)
    yield from frames(2)
    executor.key_up(f3)
    yield from frames(5)
    assert check_driving("F3 close") == stand
    ue.log_flush()
    with log.open("rb") as stream:
        stream.seek(start)
        changes = [line for line in stream if b"Set new viewmode:" in line]
    assert not changes, changes
    board.return_to_editor()
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("BOARD CAMERA PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("BOARD CAMERA FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
