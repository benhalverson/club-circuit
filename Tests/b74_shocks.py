"""Run with -CarpetTest -BoardFixture in offscreen PIE."""
import traceback
import re
import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics


def frames(count):
    for _ in range(count):
        yield


def command(value):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), value)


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
    assert "-BoardFixture" in ue.SystemLibrary.get_command_line()
    game.delete_game_in_slot("B74BoardTest", 0)
    tool.load_double_practice()
    assert tool.open_board()
    key = "Front shock Oil wt"
    assert tool.change_power(key, "37.5")
    assert tool.package_set(4, 0, True)
    assert tool.change_power(key, "40")
    assert tool.package_set(4, 1, True)
    assert tool.change_power("Pinion T", "26")
    assert tool.package_set(4, 0, False)
    assert tool.power_value("Pinion T") == "26" and tool.power_value(key) == "37.5"
    assert tool.change_power("Pinion T", "25")
    assert tool.close_board(False)
    for fps in (30, 60, 120):
        command(f"t.OverrideFPS {fps}")
        for slot in (0, 1):
            assert tool.new_layout("Shot", ue.Vector2D(85, 40), 8)
            assert tool.open_board() and tool.package_set(4, slot, False)
            assert not tool.change_power(key, "-1")
            assert tool.close_board(True)
            tool.load_double_practice()
            assert tool.test_jump(0)
            yield from frames(fps)
            car = game.get_player_pawn(world, 0)
            command("Input.+key W")
            for _ in range(4*fps):
                yield
                if car.get_actor_location().x >= -385:
                    break
            command("Input.-key W")
            yield from frames(4*fps)
            ue.log(f"End position {car.get_actor_location()}")
            tool.return_to_editor()
            report = tool.landing_report()
            ue.log(f"SHOCK {fps} slot {slot} {report}")
            assert "Front mm" in report, report
            measurements = re.findall(r"(?:Front mm|Rear mm|Peak g) +[^/]+/ ([0-9.]+)", report)
            assert len(measurements) == 3 and max(map(float, measurements)) > 0, report
            if slot:
                assert f"{key}: 37.5 → 40" in report, report
                assert "Multiple setup changes" not in report, report
                assert "Jump, speed or grip differs" not in report, report
            yield from frames(5)
    game.delete_game_in_slot("B74BoardTest", 0)
    command("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("B74 SHOCKS PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("B74 SHOCKS FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
