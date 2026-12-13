"""PIE matched flight test. Use -CarpetTest and optionally -JumpReopen or -JumpBaseline."""
from dataclasses import dataclass
import math
import traceback

import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics
args = ue.SystemLibrary.get_command_line()
assert "-CarpetTest" in args
fixture = "Saved double test"


def command(value):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), value)


def frames(n):
    for _ in range(n):
        yield


@dataclass
class Sample:
    time: float
    speed: float
    pitch: float
    rate: float
    omega: tuple
    contacts: tuple
    throttle: float
    brake: float
    x: float
    z: float
    impact: tuple


def steps(car):
    drive = car.get_component_by_class(ue.BuggyDrive)
    for step in drive.consume_jump_steps():
        contacts = tuple(bool(step.contacts & (1 << i)) for i in range(4))
        yield Sample(step.time, step.speed, step.pitch, step.pitch_rate, tuple(step.omega),
                     contacts, step.throttle, step.brake, step.position.x, step.position.z,
                     (step.impact.x, step.impact.y, step.impact.z))


@dataclass
class FJumpAttempt:
    mode: str
    flight: list
    landing: Sample

    @property
    def duration(self):
        return self.landing.time - self.flight[0].time

    def pitch(self, elapsed):
        t = self.flight[0].time + elapsed
        for a, b in zip(self.flight, self.flight[1:]):
            if b.time >= t:
                delta = (b.pitch - a.pitch + 180) % 360 - 180
                return a.pitch + delta * (t - a.time) / (b.time - a.time)
        raise AssertionError("No common airborne sample")


def attempt(world, tool, fps, mode, retry, release=-230):
    if retry:
        old = game.get_player_pawn(world, 0)
        tool.retry_jump()
        assert game.get_player_pawn(world, 0) != old
    else:
        assert tool.test_jump(0)
    yield from frames(fps)
    car = game.get_player_pawn(world, 0)
    start = list(steps(car))[-1]
    assert abs(start.x + 500) < .5 and all(start.contacts) and max(map(abs, start.omega)) < 1, start
    # Chaos commands auto-brake at rest. Check driver inputs separately.
    movement = car.vehicle_movement_component
    assert movement.get_throttle_input() < .01 and movement.get_brake_input() < .01
    assert abs(movement.get_steering_input()) < .01
    command("Input.+key W")
    flight = []
    powering = True
    released = False
    for _ in range(4 * fps):
        yield
        if powering and car.get_actor_location().x >= release:
            command("Input.-key W")
            powering = False
        for s in steps(car):
            if not flight:
                if s.x < -30 or any(s.contacts):
                    continue
                assert s.x < 65 and s.z > 20 and not powering, s
                if mode == "pulse":
                    command("Input.+key Gamepad_RightTriggerAxis 0.25")
                elif mode != "coast":
                    command("Input.+key S" if mode == "brake" else "Input.+key W")
            if mode == "pulse" and flight and not released and s.time - flight[0].time >= .05:
                command("Input.-key Gamepad_RightTriggerAxis")
                released = True
            if any(s.contacts):
                command("Input.-key S")
                command("Input.-key W")
                result = FJumpAttempt(mode, flight, s)
                ue.log(f"JUMP {fps} {mode} launch={flight[0]} airtime={result.duration:.5f} landing={s}")
                assert len(flight) >= 4, flight
                ue.log(f"JUMP flight sample {mode} {min(flight, key=lambda a: abs(a.time-flight[0].time-.2))}")
                if mode == "pulse":
                    assert released and .05 < max(x.throttle for x in flight) < .6
                    assert flight[-1].throttle < .01
                elif mode != "coast":
                    assert max(getattr(x, mode) for x in flight) > .05
                return result
            flight.append(s)
    raise AssertionError(f"No complete flight {fps} {mode} {s}")


def matched(ref, x):
    return (math.isclose(x.speed, ref.speed, rel_tol=.01)
            and abs(x.pitch - ref.pitch) <= .25 and abs(x.rate - ref.rate) <= 1
            and len(x.omega) == 4
            and all(math.isclose(a, b, rel_tol=.01) for a, b in zip(x.omega, ref.omega)))


def compare(fps, runs):
    ref = runs[0].flight[0]
    assert len(ref.omega) == 4
    for run in runs:
        x = run.flight[0]
        assert matched(ref, x), x
    elapsed = min(.20, min(x.duration for x in runs) - 1.5 / fps)
    assert elapsed > 0
    values = {mode: [r.pitch(elapsed) for r in runs if r.mode == mode]
              for mode in ("coast", "brake", "throttle")}
    noise = max(max(v) - min(v) for v in values.values())
    ue.log(f"JUMP COMPARE {fps} fps t={elapsed:.5f} pitch={values} noise={noise:.6f}")
    if "-JumpBaseline" not in args:
        assert max(values["brake"]) + noise < min(values["coast"])
        assert min(values["throttle"]) - noise > max(values["coast"])


def check_pulse(pulse, full):
    # Compare angular impulse per unit trigger in the first unsaturated
    # steps, before changes in wheel RPM substantially alter motor torque.
    def gain(run):
        increments = []
        for a, b in zip(run.flight, run.flight[1:]):
            if a.throttle > .01 and max(b.omega) < 270:
                spin = sum(b.omega) - sum(a.omega)
                increments.append(spin / (a.throttle * (b.time - a.time)))
        assert increments
        return sum(increments[:4]) / len(increments[:4])

    low, high = gain(pulse), gain(full)
    ue.log(f"JUMP partial/full initial spin gains {low:.2f} / {high:.2f}")
    assert low > 0 and math.isclose(low, high, rel_tol=.12)
    last = max(i for i, s in enumerate(pulse.flight) if s.throttle > .01)
    a, b = pulse.flight[last+1:last+3]
    assert abs(a.rate) > 1 and a.rate * b.rate > 0
    assert all(abs(x-y) < .1 for x, y in zip(a.omega, b.omega))
    ue.log("JUMP PARTIAL AND RELEASE PASSED")


def scenarios(world, tool):
    command("t.OverrideFPS 60")
    yield from frames(5)
    # Release points calibrated on the saved demo. Use actual impact points,
    # since the chassis may already be beyond the face on the next game tick.
    for release, surface in ((-445, "gap"), (-425, "front"), (-385, "landing"), (-230, "overshoot")):
        tool.set_approach(0, ue.Vector2D(-500, 55), 0)
        assert tool.test_jump(0)
        yield from frames(60)
        car = game.get_player_pawn(world, 0)
        car.get_component_by_class(ue.BuggyDrive).consume_jump_steps()
        command("Input.+key W")
        powering = True
        airborne = False
        for _ in range(240):
            yield
            if powering and car.get_actor_location().x >= release:
                command("Input.-key W")
                powering = False
            landing = None
            for s in steps(car):
                if not airborne:
                    airborne = s.x > -25 and s.z > 20 and not any(s.contacts)
                    if airborne:
                        command("Input.+key W")
                elif any(s.contacts):
                    landing = s
                    break
            if landing:
                x, y, z = landing.impact
                ue.log(f"JUMP scenario release={release} landing={landing}")
                assert y > 30
                if surface == "gap":
                    assert 30.48 < x < 146.6 and abs(z) < .2
                    assert any(s.contacts[:2]) and not any(s.contacts[2:])
                    yield from frames(3)
                    assert car.get_actor_location().x > s.x
                elif surface == "front":
                    assert 146.6 < x < 182.88 and z > 0
                elif surface == "landing":
                    assert 182.88 < x < 335.28 and z > 0
                    assert not any(s.contacts[:2]) and any(s.contacts[2:])
                    yield from frames(30)
                    assert car.get_actor_location().x > 335 and abs(car.get_actor_rotation().roll) < 20
                else:
                    assert x > 335.28 and abs(z) < .2
                break
        else:
            raise AssertionError(f"No landing {release} {s}")
        command("Input.-key W")
        tool.return_to_editor()
        yield from frames(5)
    # Exercise the actual T binding while driving with a non-default stand.
    tool.set_approach(0, ue.Vector2D(-500, 0), 0)
    assert tool.test_jump(0)
    yield from frames(60)
    stand = game.get_actor_of_class(world, ue.DriverStand)
    initial_height = stand.settings.eye_height
    command("Input.+key F2")
    yield from frames(2)
    command("Input.-key F2")
    command("Input.+key PageUp")
    yield from frames(10)
    command("Input.-key PageUp")
    yield from frames(3)
    height = stand.settings.eye_height
    assert height > initial_height
    command("Input.+key F2")
    yield from frames(2)
    command("Input.-key F2")
    old = game.get_player_pawn(world, 0)
    command("Input.+key W")
    yield from frames(20)
    command("Input.-key W")
    command("Input.+key T")
    yield from frames(2)
    command("Input.-key T")
    yield from frames(60)
    car = game.get_player_pawn(world, 0)
    assert car != old and game.get_actor_of_class(world, ue.DriverStand) == stand
    assert stand.settings.eye_height == height and abs(car.get_actor_location().x + 500) < .5
    assert max(map(abs, list(steps(car))[-1].omega)) < 1
    tool.return_to_editor()
    yield from frames(5)
    ue.log("JUMP SCENARIOS PASSED")


def check():
    levels.editor_request_begin_play()
    yield from frames(90)
    world = editor.get_game_world()
    tool = game.get_actor_of_class(world, ue.CarpetEditor)
    if "-JumpScenarios" in args:
        tool.load_double_practice()
        yield from scenarios(world, tool)
        levels.editor_request_end_play()
        yield from frames(10)
        return
    if "-JumpReopen" not in args:
        tool.load_double_practice()
        assert tool.save_layout(fixture)
    slots = [game.load_game_from_slot(f"CarpetTest_{i}", 0) for i in range(2)]
    library = max((s for s in slots if s), key=lambda s: s.get_editor_property("revision"))
    saved = next(x for x in reversed(list(library.get_editor_property("layouts")))
                 if x.get_editor_property("name") == fixture)
    assert tool.open_layout(saved.get_editor_property("id"))
    for fps in (30, 60, 120):
        command(f"t.OverrideFPS {fps}")
        yield from frames(5)
        runs = []
        for mode in ("coast", "brake", "throttle") * 2:
            for trial in range(5):
                run = yield from attempt(world, tool, fps, mode, bool(runs))
                if not runs or matched(runs[0].flight[0], run.flight[0]):
                    runs.append(run)
                    break
                ue.log_warning(f"JUMP rejected mismatched takeoff {fps} {mode} attempt {trial+1}")
            else:
                raise AssertionError(f"Cannot match takeoff {fps} {mode}")
        compare(fps, runs)
        if fps == 60:
            runs60 = runs
            if "-JumpBaseline" not in args:
                pulse = yield from attempt(world, tool, fps, "pulse", True)
                assert matched(runs[0].flight[0], pulse.flight[0])
                check_pulse(pulse, runs[2])
        tool.return_to_editor()
        yield from frames(5)
    # Change just the landing on a layout that has already been saved and
    # driven. Save and read the new profile before retrying the same approach.
    if "-JumpBaseline" not in args:
        p = tool.get_jump_profile(0)
        target = 28.0 if p.landing_height != 28.0 else 25.4
        p.landing_height = target
        assert tool.set_jump_profile(0, p, 243.84)
        assert tool.save_layout("") and tool.open_layout(tool.layout_id())
        assert tool.get_jump_profile(0).landing_height == target
        command("t.OverrideFPS 60")
        yield from frames(5)
        for retry in (False, True):
            run = yield from attempt(world, tool, 60, "coast", retry)
            assert matched(runs60[0].flight[0], run.flight[0])
        tool.return_to_editor()
        ue.log("JUMP REVISED LANDING AND RETRY PASSED")
    ue.log("JUMP BASELINE COMPLETE" if "-JumpBaseline" in args else "JUMP CHECK PASSED")
    levels.editor_request_end_play()
    yield from frames(10)


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("JUMP CHECK FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
