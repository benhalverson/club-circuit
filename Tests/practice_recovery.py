"""Offscreen PIE. Use -CarpetTest -FlyskyFixture, repeat with -RecoveryReopen."""
import traceback
import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics


def frames(n):
    for _ in range(n):
        yield


def command(text):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), text)


def tap(key):
    command("Input.+key " + key)
    yield from frames(3)
    command("Input.-key " + key)
    yield from frames(9)


def calibrate(drive):
    yield from tap("C")
    for x, y in ((0,0),(-1,0),(1,0),(0,1),(0,-1),(0,0)):
        for key, value in (("X", x), ("Y", y)):
            command(f"Input.+key Gamepad_Right{key} {value}" if value else f"Input.-key Gamepad_Right{key}")
        yield from frames(4)
        yield from tap("Enter")
    assert "U to activate" in drive.radio_panel(), drive.radio_panel()
    yield from tap("H")
    yield from tap("L")
    yield from tap("G")
    yield from tap("L")
    assert "Already assigned" in drive.radio_panel(), drive.radio_panel()
    yield from tap("O")
    yield from tap("G")
    yield from tap("Delete")
    assert "Assignment cleared" in drive.radio_panel()
    yield from tap("G")
    yield from tap("O")


def check():
    args = ue.SystemLibrary.get_command_line()
    assert "-CarpetTest" in args and "-FlyskyFixture" in args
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

    def car():
        return game.get_player_pawn(world, 0)

    def drive():
        return car().get_component_by_class(ue.BuggyDrive)

    command("t.OverrideFPS 60")
    yield from frames(30)
    if "-RecoveryReopen" in args:
        assert tool.marshal_delay() == .5
    else:
        for seconds, expected in ((-1,0),(31,30),(.49,.5)):
            assert tool.set_marshal_delay(seconds) and tool.marshal_delay() == expected
    tool.mark_section(ue.Vector2D(-288,72), 29)
    assert tool.test_section()
    yield from frames(15)
    yield from tap("N")
    if "-RecoveryReopen" not in args:
        yield from calibrate(drive())
    yield from tap("M")
    assert "Simulated Flysky" in drive().radio_panel(), drive().radio_panel()
    assert "Marshal  —" in drive().radio_panel() and "Retry  —" in drive().radio_panel(), drive().radio_panel()
    yield from tap("M")
    assert "Marshal  13" in drive().radio_panel() and "Retry  99" in drive().radio_panel(), drive().radio_panel()
    first = car()
    command("Input.+key O")
    yield from tap("U")
    assert car() == first, "Held at activation"
    command("Input.-key O")
    yield from tap("N")
    drive().set_steering_setup(70,80,True)
    yield from tap("Tab")
    yield from tap("L")
    assert car() == first and not tool.is_marshalling()
    command("Input.+key O")
    yield from frames(5)
    second = car()
    assert first != second
    yield from frames(18)
    assert car() == second, "Held retry repeated"
    command("Input.-key O")
    pos = car().get_actor_location()
    assert abs(pos.x+288)<.5 and abs(pos.y-72)<.5 and abs(car().get_actor_rotation().yaw-29)<.1
    assert game.get_player_controller(world, 0).get_view_target() == second
    assert list(drive().steering_telemetry())[8:10] == [70.,80.]
    yield from tap("O")
    assert car() != second, "Retry dropped authorized session"
    yield from tap("T")
    tool.return_to_editor()
    assert not tool.last_run_slot()
    tool.load_demo()
    tool.mark_section(ue.Vector2D(-240,450),180)
    assert tool.place_timing_loop(ue.Vector2D(-350,450),False)
    assert tool.save_layout("")
    layout = tool.layout_id()
    tool.load_demo()
    assert tool.open_layout(layout) and tool.test_section()
    yield from frames(10)
    assert "Untimed" in tool.practice_status()
    tool.return_to_editor()
    assert not tool.last_run_slot() and tool.drive()
    yield from frames(20)
    assert not tool.set_marshal_delay(3)
    yield from tap("U")
    timed = car()
    yield from tap("O")
    assert car() == timed
    command("Input.+key Gamepad_RightY .6")
    for _ in range(150):
        if "Lap 1" in tool.practice_status():
            break
        yield
    assert "Lap 1" in tool.practice_status(), tool.practice_status()
    yield from tap("L")
    assert tool.is_marshalling(), tool.practice_status()
    assert "Marshal" in tool.practice_status()
    yield from frames(40)
    assert tool.is_marshalling() and car() == timed, "Released under throttle"
    command("Input.-key Gamepad_RightY")
    yield from frames(15)
    assert not tool.is_marshalling() and car() != timed and "Lap 1" in tool.practice_status(), tool.practice_status()
    assert abs(abs(car().get_actor_rotation().yaw)-180)<.5
    yield from tap("L")
    assert tool.is_marshalling(), "Session did not survive marshal"
    yield from tap("Y")
    yield from frames(35)
    yield from tap("L")
    assert not tool.is_marshalling(), "Acquisition loss did not revoke authorization"
    tool.return_to_editor()
    assert "0 completed laps" in tool.run_summary()
    assert "2 recoveries" in tool.run_summary() and "delay 0.5 s" in tool.run_summary()
    assert game.delete_game_in_slot(tool.last_run_slot(),0)
    command("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("PRACTICE RECOVERY PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("PRACTICE RECOVERY FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
