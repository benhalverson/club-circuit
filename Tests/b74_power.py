"""PIE with -CarpetTest -BoardFixture. Uses only test slots, repeat with -PowerReopen."""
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
    if "-PowerReopen" not in args:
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
    if "-PowerReopen" in args:
        assert board.power_value("Offset mm") == "-4"
        assert board.power_value("Tile 1 g") == "8"
        assert "Coast" in board.power_comparison()
        assert board.power_value("Radio reference") == "NB4 Pro+ / Nor-Cal"
        assert board.powertrain_test(0)
        yield from frames(30)
        board.return_to_editor()
        yield from frames(3)
        assert board.open_board()
        assert "Result | Done | Aborted" in board.power_comparison(), board.power_comparison()
        assert board.close_board(False)
        ue.log("POWER REOPEN PASSED")
        return
    assert board.power_value("Pinion T") == "25"
    assert board.power_value("Mechanical °") == "30"
    assert board.power_value("Max brake %") == "?"
    assert not board.change_power("Pinion T", "25.5")
    assert not board.change_power("Offset mm", "1")
    assert not board.change_power("Offset mm", "-4.2")
    assert board.change_power("Radio reference", "Nor-Cal / NB4")
    assert board.change_power("Pinion T", "27")
    yield from frames(10)
    command("Shot ShowUI filename=P27PowerBoard.png -nosuffix")
    yield from frames(6)
    assert board.close_board(False) and board.open_board()
    assert board.power_value("Pinion T") == "25"
    assert board.power_value("Radio reference") == ""
    assert board.change_power("Radio reference", "NB4 Pro+ / Nor-Cal")
    inertia = []

    def run(mode, expected="Done"):
        weighted = board.power_value("Tile 1 g") == "8"
        assert board.powertrain_test(mode)
        yield from frames(65)
        car = game.get_player_pawn(world, 0)
        assert car and abs(car.get_actor_location().x)<2
        assert isinstance(game.get_player_controller(world,0).get_view_target(),ue.DriverStand)
        body = car.mesh
        center = body.get_socket_transform("Chassis").inverse_transform_location(body.get_center_of_mass("Chassis"))
        tensor = body.get_inertia_tensor("Chassis")
        mass = body.get_bone_mass("Chassis", False)
        pack = next(c for c in car.get_components_by_class(ue.StaticMeshComponent) if c.get_name()=="B74_Battery")
        offset = pack.get_editor_property("relative_location").x
        ue.log(f"POWER BODY {mass} kg, COM {center}, inertia {tensor}, pack offset {offset} cm")
        assert abs(mass-(1.632 if weighted else 1.62))<.0001
        if weighted:
            assert center.x < -.58 and center.y > .01 and tensor.y>inertia[0]
            assert abs(offset+.4)<.0001
        else:
            assert (center-ue.Vector(-.5,0,3)).length()<.001
            assert abs(offset)<.0001
            inertia.append(tensor.y)
        command("Input.+key W")
        for _ in range(1000):
            yield
            if board.board_readings():
                break
        command("Input.-key W")
        assert board.board_readings(), (board.practice_status(), car.get_actor_location())
        text = board.power_comparison()
        ue.log("POWER PASS " + text)
        assert text.splitlines()[2].split(" | ")[2] == expected, text
        yield from frames(4)

    yield from run(0)
    assert board.change_power("Pinion T","26")
    yield from run(0)
    command("Shot ShowUI filename=P27Comparison.png -nosuffix")
    yield from frames(6)
    text = board.power_comparison()
    assert "25 | 26 | +1" in text and "7.200 | 6.923 | -0.277" in text, text
    assert float(text.split("7 m · m/s | ")[1].splitlines()[0].split(" | ")[2])>0
    assert float(text.split("7 m · s | ")[1].splitlines()[0].split(" | ")[2])<0
    assert "Multiple settings" not in text
    assert board.change_power("Pinion T","25")
    yield from run(1)
    assert board.change_power("Max brake %","60")
    yield from run(1)
    text=board.power_comparison()
    assert "Max brake %" in text and "Entry speed differs" not in text, text
    first, second, delta = map(float, text.split("Brake · m | ")[1].splitlines()[0].split(" | "))
    assert second > first > 0 and delta > 0
    yield from run(2, "Partial")
    assert board.change_power("Throttle EPA %","30")
    assert board.change_power("Offset mm","-4")
    assert board.change_power("Tile 1 g","8")
    assert not board.change_power("Tile 2 g","4")
    assert board.change_power("Tile 2 chassis","1")
    assert board.change_power("Tile 2 g","4")
    assert board.change_power("Drag brake %","25")
    yield from run(2)
    assert "Multiple settings" in board.power_comparison()
    assert board.power_value("Tile 1 g") == "8"
    assert board.close_board(False)
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("POWER CHECK PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("POWER CHECK FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
