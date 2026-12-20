"""Run with -CarpetTest -BoardFixture in offscreen PIE."""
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
    slots = ("B74BoardTest", "B74BoardTest_GeometryA", "B74BoardTest_GeometryB")
    for slot in slots:
        game.delete_game_in_slot(slot, 0)
    command("t.OverrideFPS 60")
    assert tool.new_layout("Geometry", ue.Vector2D(85, 40), 8)
    tool.add_center(ue.Vector2D(-1000, 0))
    tool.add_center(ue.Vector2D(1000, 0))
    tool.place_start(ue.Vector2D(0, 0), 0)
    assert tool.open_board()
    original = list(tool.board_readings())
    assert tool.package_set(6, 0, True)
    assert not tool.change_power("FL A up", "3")
    assert not tool.change_power("RL Outer hole", "1.5")
    assert not tool.change_power("Front diff height", "1")
    changes = {"FL A up": "1", "FL Inner stack mm": "1", "FR Hex mm": "5.5",
               "Front bar mm": "0", "Rear arm ID": "#92298", "RL Outer face": "Reverse",
               "RL Toe trim °": "1", "RR Toe trim °": "1"}
    for key, value in changes.items():
        assert tool.change_power(key, value), key
    yield from frames(10)
    edited = list(tool.board_readings())
    assert edited[2] != original[2] and edited[25] == 1
    assert tool.package_set(6, 1, True)
    assert tool.change_power("Rear shock Oil wt", "40")
    assert tool.package_set(6, 0, False)
    assert tool.power_value("Rear shock Oil wt") == "40"
    assert tool.power_value("RL Toe trim °") == "0"
    assert tool.board_readings()[25] == 0
    assert tool.package_set(6, 1, False)
    assert tool.power_value("Rear shock Oil wt") == "40"
    assert tool.close_board(True)
    yield from frames(60)
    car = game.get_player_pawn(world, 0)
    wheels = car.vehicle_movement_component.get_editor_property("wheels")
    angles = [w.get_steer_angle() for w in wheels]
    ue.log(f"Geometry wheel angles {angles}")
    assert abs(angles[2]-1) < .01 and abs(angles[3]+1) < .01, angles
    start = car.get_actor_location()
    command("Input.+key W")
    yield from frames(30)
    command("Input.-key W")
    assert (car.get_actor_location()-start).length() > 5
    tool.return_to_editor()
    yield from frames(5)
    assert tool.open_board()
    for key, value in changes.items():
        assert tool.power_value(key) == value, key
    reopened = list(tool.board_readings())
    for i in range(4):
        assert reopened[6*i:6*i+4] == edited[6*i:6*i+4]
    assert reopened[24:] == edited[24:]
    assert tool.preview_geometry(True)
    assert tool.power_value("Plate ID") == "#92376 FT +2"
    assert tool.power_value("Front bar mm") == "1.7"
    assert tool.power_value("Rear bar mm") == "1.9"
    assert tool.power_value("RL C up") == "2"
    assert tool.power_value("RL Toe trim °") == "1"
    assert tool.power_value("Rear shock Oil wt") == "40"
    island = list(tool.board_readings())
    for i in range(4):
        assert island[6*i:6*i+2] == edited[6*i:6*i+2]
    yield from frames(15)
    if "-GeometryCapture" in ue.SystemLibrary.get_command_line():
        command("Shot ShowUI")
        yield from frames(8)
    assert tool.close_board(True)
    yield from frames(40)
    car = game.get_player_pawn(world, 0)
    drive = car.get_component_by_class(ue.BuggyDrive)
    start = car.get_actor_location()
    command("Input.+key Gamepad_RightTriggerAxis 0.3")
    for steer in (.25, -.25, -.25, .25):
        command(f"Input.+key Gamepad_LeftX {steer}")
        yield from frames(12)
        assert not drive.steering_telemetry()[6]
    command("Input.-key Gamepad_LeftX")
    command("Input.-key Gamepad_RightTriggerAxis")
    assert (car.get_actor_location()-start).length() > 5
    tool.return_to_editor()
    yield from frames(5)
    assert tool.open_board()
    settled = list(tool.board_readings())
    for i in range(4):
        assert settled[6*i:6*i+4] == island[6*i:6*i+4]
    assert tool.preview_geometry(False)
    assert tool.power_value("Front bar mm") == "?"
    assert tool.close_board(False)
    for slot in slots:
        game.delete_game_in_slot(slot, 0)
    command("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("B74 GEOMETRY PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("B74 GEOMETRY FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
