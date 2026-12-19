"""Nor-Cal 10 m acceleration checks. Run PIE with -CarpetTest -BoardFixture -FlyskyFixture."""
import traceback

import unreal as ue

game = ue.GameplayStatics
editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)


def frames(count):
    for _ in range(count):
        yield


def activate_radio(command, calibrate):
    def tap(key):
        command("Input.+key " + key)
        yield from frames(2)
        command("Input.-key " + key)
        yield from frames(5)

    if calibrate:
        yield from tap("N")
        yield from tap("C")
        for x, y in ((0, 0), (-1, 0), (1, 0), (0, 1), (0, -1), (0, 0)):
            for axis, value in (("Gamepad_RightX", x), ("Gamepad_RightY", y)):
                command(f"Input.+key {axis} {value}" if value else "Input.-key " + axis)
            yield from frames(10)
            yield from tap("Enter")
        yield from tap("N")
    yield from tap("U")
    yield from frames(15)


def values(seq):
    return ",".join(f"{v:.3f}" for v in seq)


def run_pass(world, board, source, percent, calibrate=False, lift=False):
    command = lambda s: ue.SystemLibrary.execute_console_command(world, s)
    radio = source == "Flysky"
    # W is digital. Limit local throttle at the endpoint. Radio bypasses local EPA.
    assert board.change_power("Throttle EPA %", "100" if radio else str(percent))
    assert board.powertrain_test(0)
    yield from frames(65)
    car = game.get_player_pawn(world, 0)
    drive = car.get_component_by_class(ue.BuggyDrive)
    wheels = car.vehicle_movement_component.get_editor_property("wheels")
    if radio:
        yield from activate_radio(command, calibrate)
    drive.consume_jump_steps()
    key = "Gamepad_RightY" if radio else "W"
    previous = car.get_actor_location()
    heading = car.get_actor_rotation().yaw
    assert abs(previous.x) < 2 and abs(previous.y) < 1 and abs(heading) < .1
    marks = [100, 300, 500, 700, 1000]
    distances = []
    released = False
    demand = 0
    command(f"Input.+key {key} {percent / 100 if radio else 1}")
    try:
        for _ in range(1900):
            yield
            if board.board_readings():
                break
            pos = car.get_actor_location()
            yaw = car.get_actor_rotation().yaw
            steps = drive.consume_jump_steps()
            for step in steps:
                assert abs(step.steering) < .0001, step.steering
                demand = max(demand, step.throttle)
            if marks and pos.x >= marks[0]:
                mark = marks.pop(0)
                fraction = (mark - previous.x) / (pos.x - previous.x)
                lateral = previous.y + fraction * (pos.y - previous.y)
                angle = heading + fraction * (yaw - heading)
                distances.append(lateral)
                steering = drive.steering_telemetry()
                assert not steering[6] and max(abs(v) for v in list(steering)[:3]) < .0001
                front = [wheels[i].get_steer_angle() for i in range(2)]
                assert all(abs(front[i] - steering[3 + i]) < .1 for i in range(2))
                step = steps[-1]
                ue.log(f"STRAIGHT {source} {percent}% {mark}cm y={lateral:.3f}cm yaw={angle:.3f} "
                       f"gas={step.throttle:.3f} front={values(front)} loadN={values(step.load_n)} "
                       f"slipDeg={values(step.slip_degrees)} omega={values(step.omega)} "
                       f"peakDiffNm={values(list(drive.drive_metrics())[6:8])}")
                if lift and mark == 300:
                    command("Input.-key " + key)
                    released = True
                if released and mark == 500:
                    assert step.throttle < .001
            previous, heading = pos, yaw
    finally:
        command("Input.-key " + key)
    assert board.board_readings(), "Pass timed out"
    rows = board.power_comparison().splitlines()
    assert rows[3].split("|")[2].strip() == source, rows[3]
    assert abs(demand - percent / 100) < .005, demand
    status = rows[2].split("|")[2].strip()
    ue.log(f"STRAIGHT result {source} {percent}% lift={lift} {status} cm={values(distances)}")
    return status, distances


def straight_checks(world, board):
    flags = ue.SystemLibrary.get_command_line().split()
    assert all(flag in flags for flag in ("-CarpetTest", "-BoardFixture", "-FlyskyFixture"))
    if game.does_save_game_exist("B74BoardTest", 0):
        assert game.delete_game_in_slot("B74BoardTest", 0)
    assert board.open_board()
    for source in ("Keyboard", "Flysky"):
        for percent in (25, 50, 75, 100):
            for trial in range(5):
                status, offsets = yield from run_pass(world, board, source, percent, percent == 25 and trial == 0)
                assert status == "Done" and len(offsets) == 5, (source, percent, offsets)
                assert max(map(abs, offsets)) < 5, (source, percent, offsets)
        _, offsets = yield from run_pass(world, board, source, 100, lift=True)
        assert len(offsets) >= 3 and max(map(abs, offsets)) < 5, offsets
    assert board.close_board(False)
    ue.log("STRAIGHT CHECK PASSED")


def check():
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
    ue.SystemLibrary.execute_console_command(world, "t.OverrideFPS 60")
    yield from straight_checks(world, board)
    levels.editor_request_end_play()
    yield from frames(10)


if __name__ == "__main__":
    sequence = check()

    def tick(delta):
        try:
            next(sequence)
            return
        except StopIteration:
            pass
        except Exception:
            ue.log_error("STRAIGHT CHECK FAILED\n" + traceback.format_exc())
        ue.unregister_slate_post_tick_callback(handle)
        ue.EditorPythonScripting.set_keep_python_script_alive(False)
        ue.SystemLibrary.quit_editor()

    handle = ue.register_slate_post_tick_callback(tick)
    ue.EditorPythonScripting.set_keep_python_script_alive(True)
