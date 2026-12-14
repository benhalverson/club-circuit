"""PIE USB radio calibration with virtual DirectInput samples. Run with -CarpetTest -FlyskyFixture."""
import traceback
from pathlib import Path
import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics


def frames(n):
    for _ in range(n):
        yield


def command(value):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), value)


def tap(key):
    command("Input.+key " + key)
    yield from frames(2)
    command("Input.-key " + key)
    yield from frames(8)


def axes(x=0, y=0):
    for suffix, value in (("X", x), ("Y", y)):
        key = "Gamepad_Right" + suffix
        command(f"Input.+key {key} {value}" if value else "Input.-key " + key)
    yield from frames(10)


def check():
    args = ue.SystemLibrary.get_command_line()
    assert "-CarpetTest" in args and "-FlyskyFixture" in args
    assert levels.load_level("/Game/ClubCircuit/Lvl_B74_NorCal_Test")
    levels.editor_request_begin_play()
    for _ in range(600):
        world = editor.get_game_world()
        car = world and game.get_player_pawn(world, 0)
        if car and car.get_component_by_class(ue.BuggyDrive):
            break
        yield
    drive = car.get_component_by_class(ue.BuggyDrive)
    command("t.OverrideFPS 60")
    yield from frames(60)
    drive.set_steering_setup(20, 20, False)
    if "-FlyskyReopen" in args:
        yield from axes(.6)
        assert abs(drive.steering_telemetry()[0]-.6)<.001, drive.steering_telemetry()
        yield from axes()
        ue.log("FLYSKY profile restored on startup")
    yield from tap("N")
    yield from tap("C")
    for x,y in ((0,0),(-1,0),(1,0),(0,1),(0,-1),(0,0)):
        yield from axes(x,y)
        yield from tap("Enter")
        step = drive.consume_jump_steps()[-1]
        assert abs(step.steering)+step.throttle+step.brake < .01
    yield from axes(1)
    full = drive.steering_telemetry()
    ue.log(f"FLYSKY lock {full}")
    assert full[0] > .99 and full[4] > 20, full
    yield from axes(.5, .25)
    half = drive.steering_telemetry()
    step = drive.consume_jump_steps()[-1]
    assert abs(half[2]-.5*full[2]) < .01 and 0 < half[4] < full[4], half
    assert abs(step.throttle-.25) < .001 and step.brake == 0, step.throttle
    path = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())) / "Flysky.png"
    command(f'Shot filename="{path.as_posix()}" -nosuffix -showui')
    yield from frames(8)
    yield from axes(-.5,-.75)
    step = drive.consume_jump_steps()[-1]
    assert abs(step.steering+.5) < .001 and step.throttle == 0 and abs(step.brake-.75)<.001
    yield from axes()
    yield from tap("N")
    yield from axes(.5)
    assert abs(drive.steering_telemetry()[0]-.5)<.001
    yield from axes()
    yield from tap("N")
    yield from tap("U")
    yield from axes(1)
    assert abs(drive.steering_telemetry()[0])<.001
    yield from axes()
    # Calibrate the second model with the opposite polarity, then switch back.
    yield from tap("P")
    yield from tap("C")
    for x,y in ((0,0),(1,0),(-1,0),(0,-1),(0,1),(0,0)):
        yield from axes(x,y)
        yield from tap("Enter")
    yield from axes(.4)
    assert abs(drive.steering_telemetry()[0]+.4)<.001
    yield from axes()
    yield from tap("P")
    yield from tap("U")
    yield from tap("N")
    yield from axes(.4)
    assert abs(drive.steering_telemetry()[0]-.4)<.001
    # A reconnect with the wheel turned must wait for a neutral sample.
    command("Input.+key J")
    yield from frames(8)
    assert abs(drive.steering_telemetry()[0])<.001
    command("Input.-key J")
    yield from frames(8)
    assert abs(drive.steering_telemetry()[0])<.001
    yield from axes()
    yield from axes(.4)
    assert abs(drive.steering_telemetry()[0]-.4)<.001
    yield from axes()
    # Verify a calibrated trigger actually moves a resting car, including
    # after Chaos has had time to put the chassis to sleep.
    yield from frames(240)
    start = car.get_actor_location()
    yield from axes(0, .65)
    yield from frames(35)
    end = car.get_actor_location()
    travel = ((end.x-start.x)**2 + (end.y-start.y)**2)**.5
    ue.log(f"FLYSKY throttle travel {travel:.1f} cm")
    assert travel > 25, travel
    yield from axes()
    command("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("FLYSKY CHECK PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("FLYSKY CHECK FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
