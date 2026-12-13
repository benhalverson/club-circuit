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


def sample(world, car):
    m = car.vehicle_movement_component
    _, v, w, _, _, wheels = m.break_wheeled_snapshot(m.get_snapshot())
    omega = tuple(m.break_wheel_snapshot(w)[-1] for w in wheels)
    contacts = tuple(m.break_wheel_status(m.get_wheel_state(i))[0] for i in range(4))
    p = car.get_actor_location()
    # UE positive pitch rotates around negative local Y.
    rate = -math.degrees(w.dot(car.get_actor_right_vector()))
    return Sample(game.get_time_seconds(world), v.length(), car.get_actor_rotation().pitch, rate,
                  omega, contacts, m.get_throttle_input(), m.get_brake_input(), p.x, p.z)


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
    start = sample(world, car)
    assert abs(start.x + 500) < .5 and all(start.contacts) and max(map(abs, start.omega)) < 1, start
    assert start.throttle < .01 and start.brake < .01
    command("Input.+key W")
    flight = []
    powering = True
    for _ in range(4 * fps):
        yield
        s = sample(world, car)
        if powering and s.x >= release:
            command("Input.-key W")
            powering = False
        if not flight:
            if s.x < -30 or any(s.contacts):
                continue
            assert s.x < 65 and s.z > 20 and not powering, s
            if mode != "coast":
                command("Input.+key S" if mode == "brake" else "Input.+key W")
        if any(s.contacts):
            command("Input.-key S")
            command("Input.-key W")
            result = FJumpAttempt(mode, flight, s)
            ue.log(f"JUMP {fps} {mode} launch={flight[0]} airtime={result.duration:.5f} landing={s}")
            assert len(flight) >= 4, flight
            ue.log(f"JUMP flight sample {mode} {flight[min(len(flight)-1, round(.2*fps))]}")
            if mode != "coast":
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
        command("Input.+key W")
        powering = True
        airborne = False
        for _ in range(240):
            yield
            s = sample(world, car)
            if powering and s.x >= release:
                command("Input.-key W")
                powering = False
            if not airborne:
                airborne = s.x > -25 and s.z > 20 and not any(s.contacts)
                if airborne:
                    command("Input.+key W")
            elif any(s.contacts):
                m = car.vehicle_movement_component
                points = [m.break_wheel_status(m.get_wheel_state(i))[1] for i in range(4) if s.contacts[i]]
                ue.log(f"JUMP scenario release={release} landing={s} point={points[0]}")
                point = points[0]
                assert point.y > 30
                if surface == "gap":
                    assert 30.48 < point.x < 146.6 and abs(point.z) < .2
                    assert any(s.contacts[:2]) and not any(s.contacts[2:])
                    yield from frames(3)
                    assert car.get_actor_location().x > s.x
                elif surface == "front":
                    assert 146.6 < point.x < 182.88 and point.z > 0
                elif surface == "landing":
                    assert 182.88 < point.x < 335.28 and point.z > 0
                    assert not any(s.contacts[:2]) and any(s.contacts[2:])
                    yield from frames(30)
                    assert car.get_actor_location().x > 335 and abs(car.get_actor_rotation().roll) < 20
                else:
                    assert point.x > 335.28 and abs(point.z) < .2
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
    assert max(map(abs, sample(world, car).omega)) < 1
    tool.return_to_editor()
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
        tool.return_to_editor()
        yield from frames(5)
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
