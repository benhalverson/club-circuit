"""Offscreen PIE smoke test. Use the carpet editor arguments with -CarpetTest."""
import traceback
import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics


def frames(n):
    for _ in range(n):
        yield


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
    else:
        raise RuntimeError("No carpet editor")

    def cmd(text):
        ue.SystemLibrary.execute_console_command(world, text)

    cmd("t.OverrideFPS 60")
    yield from frames(30)
    tool.load_nor_cal_ccw()

    # Feet from the back-left corner. The stock start is at (64, 4) facing left.
    def back_straight(x):
        return ue.Vector2D((x-45.5)*30.48, (4-21.75)*30.48)

    assert not tool.has_timing_loop()
    assert tool.place_sector_line(back_straight(52)) == -1
    assert not tool.place_timing_loop(ue.Vector2D(4000,4000), False)
    assert tool.place_timing_loop(back_straight(59), False)
    assert tool.place_timing_loop(back_straight(58), False)
    tool.delete_timing_loop()
    assert not tool.has_timing_loop()
    tool.undo()
    assert tool.place_sector_line(back_straight(52)) == 0
    assert tool.place_sector_line(back_straight(58)) == -1
    assert tool.place_sector_line(ue.Vector2D(4000,4000)) == -1
    assert tool.delete_sector_line(0) and tool.sector_line_count() == 0
    tool.undo()
    assert tool.place_sector_line(back_straight(20)) == 1
    assert not tool.set_lap_range(0, 240)
    assert not tool.set_lap_range(240, 11)
    assert tool.set_lap_range(5, 70)
    assert tool.has_timing_loop() and tool.save_layout("")
    layout = tool.layout_id()
    tool.load_demo()
    assert tool.open_layout(layout) and tool.has_timing_loop()
    assert tool.sector_line_count() == 2
    assert tool.drive()
    assert not tool.delete_sector_line(0)
    assert tool.place_sector_line(back_straight(48)) == -1
    assert not tool.set_lap_range(4, 240)
    yield from frames(30)
    drive = game.get_player_pawn(world, 0).get_component_by_class(ue.BuggyDrive)
    before = list(drive.steering_telemetry())[8:]
    drive.set_steering_setup(70, 80, True)
    yield from frames(5)
    assert list(drive.steering_telemetry())[8:] == before
    assert "Out-lap" in tool.practice_status()
    cmd("Input.+key W")
    for _ in range(180):
        if "S1 " in tool.practice_status():
            break
        yield
    cmd("Input.-key W")
    assert "Lap 1" in tool.practice_status(), tool.practice_status()
    assert "S1 " in tool.practice_status(), tool.practice_status()
    cmd("Input.+key E")
    yield from frames(3)
    cmd("Input.-key E")
    yield from frames(4)
    assert not game.get_player_pawn(world, 0)
    assert "0 completed laps" in tool.run_summary()
    assert "Missed sector" not in tool.run_summary(), tool.run_summary()
    assert "unfinished" not in tool.run_summary(), tool.run_summary()
    assert "5–70 s" in tool.run_summary()
    assert "Best sectors" in tool.run_summary()
    slot = tool.last_run_slot()
    assert slot.startswith("CarpetTest_Run_") and game.load_game_from_slot(slot, 0)
    assert game.delete_game_in_slot(slot, 0)
    cmd("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("PRACTICE TIMING PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("PRACTICE TIMING FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
