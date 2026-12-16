"""PIE with -CarpetTest -BoardFixture. Uses only test slots, repeat with -DriveReopen."""
import traceback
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
    if "-DriveReopen" not in args:
        for slot in ("B74BoardTest", "PowerPassTest"):
            if game.does_save_game_exist(slot, 0):
                assert game.delete_game_in_slot(slot, 0)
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
    command = lambda value: ue.SystemLibrary.execute_console_command(world, value)
    command("t.OverrideFPS 60")
    assert board.open_board()
    front, rear = "Front diff oil", "Rear diff oil"
    if "-DriveReopen" in args:
        assert board.power_value(front) == "200K" and board.power_value(rear) == "10K"
        assert "200K" in board.power_comparison()
        assert board.package_set(5, 0, False) and board.power_value(front) == "30K"
        assert board.power_value("Turns from locked") == "?"
        assert board.power_value("Pad stack") == "Two pads"
        assert board.change_power("Center drive", "Center diff")
        assert board.power_value("Center diff oil") == "20K"
        assert board.power_value("Turns from locked") == "N/A"
        assert board.package_set(5, 1, False) and board.power_value(front) == "200K"
        assert board.power_value("Center drive") == "Decoupled"
    else:
        assert board.power_value(front) == "?"
        assert board.power_value("Center diff oil") == "N/A"
        assert not board.change_power("Center diff oil", "25K")
        assert board.change_power("Center drive", "Center diff")
        assert board.change_power("Center diff oil", "20K")
        assert not board.change_power("Pad count", "4")
        assert board.change_power("Center drive", "Slipper")
        assert board.change_power("Pad stack", "Two pads")
        assert board.change_power("Turns from locked", "1.125")
        assert board.change_power("Center drive", "Decoupled")
        assert board.power_value("Turns from locked") == "1.125"
        assert board.change_power("Turns from locked", "?")
        for raw, expected in (("1","1K"),("200k","200K"),("12.5K","12.5K"),("30","30K")):
            assert board.change_power(front, raw) and board.power_value(front)==expected
        for invalid in ("0","200.1K","nan","30000","30KK"):
            assert not board.change_power(front, invalid)
            assert board.power_value(front)=="30K"
        for kind in ("Open", "Spool"):
            assert board.change_power("Front diff type", kind)
            assert board.power_value(front) == "N/A" and not board.change_power(front, "40K")
        assert board.change_power("Front diff type", "Gear") and board.power_value(front) == "30K"
        assert board.change_power(rear, "10K")
        assert board.package_set(5, 0, True)
        assert board.change_power(front, "200K")
        assert board.package_set(5, 1, True)
        assert board.change_power("Front shock Oil wt","40")
        for slot, oil in ((0,"30K"),(1,"200K")):
            assert board.package_set(5,slot,False)
            assert board.power_value("Front shock Oil wt")=="40"
            assert board.power_value(front)==oil and board.power_value(rear)=="10K"
            assert board.powertrain_test(0)
            yield from frames(65)
            command("Input.+key W")
            for _ in range(600):
                yield
                if board.board_readings():
                    break
            command("Input.-key W")
            yield from frames(5)
            report=board.power_comparison()
            ue.log(report)
            assert board.board_readings() and "Done" in report, report
            assert f"Front diff oil | {'30K' if slot else ''} | {oil} |" in report, report
            assert f"Rear diff oil | {'10K' if slot else ''} | 10K |" in report, report
    assert board.close_board(False)
    command("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("DRIVETRAIN CHECK PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("DRIVETRAIN CHECK FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
