"""UE PIE, -CarpetTest -BoardFixture. Compare the same Nor-Cal flat 90."""
import math
import traceback

import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics
MEZZO = "Mezzo yellow U6891"
DART = "Mini Dart yellow U6835"
FUZZ = "Fuzz Bite LP pink 3152-101021"
PIN = "Pin Swag LP Wide pink 4062-101011"


def frames(count):
    for _ in range(count):
        yield


def corner(world, tool, tread):
    assert tool.open_board()
    assert tool.change_power("Rear tread", tread)
    assert tool.power_value("Front tread") == PIN
    assert tool.power_value("Rear preparation") == "Fresh"
    assert tool.close_board(True)
    car = game.get_player_pawn(world, 0)
    movement = car.vehicle_movement_component
    command = lambda text: ue.SystemLibrary.execute_console_command(world, text)
    hits = []

    def hit(component, actor, other, impulse, result):
        if actor == tool and other.get_name() != "Office carpet":
            hits.append(other.get_name())

    car.mesh.set_notify_rigid_body_collision(True)
    car.mesh.on_component_hit.add_callable(hit)
    yield from frames(45)
    # Follow the flat line in feet from the back-left corner. Keep a
    # straight approach and compare only between turn-in and the exit.
    path = [(13,4), (10,4), (7,5), (5,7), (4,11), (4,16), (4,21)]
    index = 0
    angles = []
    entry = None
    for _ in range(300):
        yield
        p = car.get_actor_location()
        x, y = p.x/30.48+45.5, p.y/30.48+21.75
        speed = movement.get_forward_speed()
        assert not hits and p.z < 2, (tread, hits, p)
        if x < 14 and entry is None:
            entry = (y, speed)
        if y >= 13:
            assert 2 < x < 6, (tread, x, y)
            break
        if x < 10:
            for i in (2,3):
                state = movement.break_wheel_status(movement.get_wheel_state(i))
                assert state[0], (tread, i, p)
                angles.append(abs(math.degrees(state[5])))
        while index < len(path)-1 and math.dist((x,y), path[index]) < 3.5:
            index += 1
        dx, dy = path[index][0]-x, path[index][1]-y
        yaw = math.radians(car.get_actor_rotation().yaw)
        curvature = 2*(dy*math.cos(yaw)-dx*math.sin(yaw))/max(1, dx*dx+dy*dy)
        steer = math.atan2(.929*curvature, 1-.384*abs(curvature))/math.radians(28)
        command(f"Input.+key Gamepad_LeftX {max(-1, min(1, steer)):.4f}")
        gas = "Gamepad_RightTriggerAxis"
        command(f"Input.+key {gas} 1" if speed < (310 if index >= 2 else 185) else f"Input.-key {gas}")
    else:
        raise AssertionError("Missed the 90 exit")
    command("Input.-key Gamepad_RightTriggerAxis")
    command("Input.-key Gamepad_LeftX")
    assert entry and abs(entry[0]-4) < .1 and 165 < entry[1] < 225, entry
    assert len(angles) > 20
    mean = sum(angles)/len(angles)
    ue.log(f"TIRE PASS {tread} approach={entry} rear mean absolute slip={mean:.5f} deg")
    tool.return_to_editor()
    yield from frames(4)
    return mean


def check():
    args = ue.SystemLibrary.get_command_line()
    assert "-CarpetTest" in args and "-BoardFixture" in args
    if game.does_save_game_exist("B74BoardTest", 0):
        assert game.delete_game_in_slot("B74BoardTest", 0)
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
    ue.SystemLibrary.execute_console_command(world, "t.OverrideFPS 60")
    tool.load_nor_cal_ccw()
    tool.place_start(ue.Vector2D((22-45.5)*30.48, (4-21.75)*30.48), 180)
    assert tool.open_board()
    assert not tool.change_power("Rear tread", PIN)
    assert not tool.change_power("Front tread", MEZZO)
    assert tool.tire_set(0, True)
    assert tool.change_power("Front wheel", "3347W")
    assert tool.change_power("Rear insert", "Tubby")
    assert not tool.change_power("Rear wheel", "3353W")
    custom = {"Front tread": "Fuzz Bite LP 4WD pink 3108-101011", "Front sidewall glue": "On",
              "Front insert": "Closed cell", "Rear tread": DART, "Rear wheel": "Flex (sim)",
              "Rear preparation": "Scrubbed", "Rear compound": "Firm (sim)"}
    for key, value in custom.items():
        assert tool.change_power(key, value)
    assert tool.tire_set(1, True)
    assert tool.close_board(True)
    yield from frames(15)
    tool.return_to_editor()
    yield from frames(4)
    assert tool.open_board()
    for key, value in custom.items():
        assert tool.power_value(key) == value, key
    assert tool.power_value("Rear sidewall glue") == "Off"
    assert tool.change_power("Pinion T", "26")
    assert tool.tire_set(0, False)
    assert tool.power_value("Rear tread") == MEZZO and tool.power_value("Front tread") == PIN
    assert tool.tire_set(1, False) and tool.power_value("Pinion T") == "26"
    assert tool.power_value("Front wheel") == "3347W" and tool.power_value("Rear insert") == "Tubby"
    for key, value in custom.items():
        assert tool.power_value(key) == value, key
    for suffix in ("A", "B"):
        assert game.delete_game_in_slot("B74BoardTest_Tires"+suffix, 0)
    assert tool.close_board(False)
    assert game.delete_game_in_slot("B74BoardTest", 0)
    slip = {}
    for tread in (MEZZO, FUZZ, DART, FUZZ, MEZZO):
        angle = yield from corner(world, tool, tread)
        slip.setdefault(tread, []).append(angle)
    assert min(slip[FUZZ]) > max(slip[MEZZO]), slip
    assert game.delete_game_in_slot("B74BoardTest", 0)
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("B74 TIRES PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("B74 TIRES FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
