"""Windows PIE containment and barrier persistence check. Run with -CarpetTest.

-CarpetBarrierReopen drives the saved chicane and verifies the barrier fixture.
"""
import hashlib
import math
import traceback
from enum import IntEnum
import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics
args = ue.SystemLibrary.get_command_line()
assert "-CarpetTest" in args, "Use a dedicated carpet test session"


def frames(n):
    for _ in range(n):
        yield


def command(value):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), value)


def straight(tool, name, yaw=0):
    assert tool.new_layout(name, ue.Vector2D(85, 40), 8)
    tool.add_center(ue.Vector2D(-1000, 0))
    tool.add_center(ue.Vector2D(1000, 0))
    tool.place_start(ue.Vector2D(0, 0), yaw)


class Kind(IntEnum):
    FOUR_FEET = 0
    EIGHT_FEET = 1
    BEND_90 = 3
    DOT = 5


# First two rails are instances 0 and 1. Each bend owns 18 consecutive boxes.
FIRST_BEND_INSTANCES = range(2, 20)
pieces = [(Kind.EIGHT_FEET, 0, -126.92, 0, False), (Kind.EIGHT_FEET, 0, 126.92, 0, False),
          (Kind.BEND_90, 400, 126.92, -90, False), (Kind.DOT, 200, 100, 0, False),
          (Kind.BEND_90, -550, 120, 27, True)]


def saved_fixture(prefix="Barrier fixture "):
    slots = [game.load_game_from_slot(f"CarpetTest_{i}", 0) for i in range(2)]
    library = max((s for s in slots if s), key=lambda s: s.get_editor_property("revision"))
    return next(x for x in reversed(list(library.get_editor_property("layouts")))
                if x.get_editor_property("name").startswith(prefix))


def identities(layout):
    items = layout.get_editor_property("barriers")
    assert len(items) == len(pieces)
    ids = []
    for item, expected in zip(items, pieces):
        p = item.get_editor_property("position")
        actual = (item.get_editor_property("kind"), p.x, p.y, item.get_editor_property("yaw"),
                  item.get_editor_property("mirror"))
        assert actual == expected, (actual, expected)
        ids.append(item.get_editor_property("id").export_text())
    assert len(set(ids)) == len(pieces)
    return "Barrier fixture " + hashlib.sha256(" ".join(ids).encode()).hexdigest()


def fixture(tool):
    straight(tool, "Barrier fixture source")
    for kind, x, y, yaw, mirror in pieces:
        index = tool.place_barrier(Kind.DOT if kind == Kind.DOT else Kind.FOUR_FEET, ue.Vector2D(0, 0), 0, False)
        assert tool.edit_barrier(index, kind, ue.Vector2D(x, y), yaw, mirror)
    assert tool.save_layout("")
    # Carry the expected IDs across processes independently of the saved array.
    assert tool.save_layout(identities(saved_fixture()))


def watch(pawn, tool):
    hits = []

    def on_hit(component, other_actor, other_component, impulse, hit):
        if other_actor == tool and other_component.get_name() != "Office carpet":
            # BreakHitResult exposes the instance index as HitItem.
            data = hit.to_tuple()
            point, instance = data[5], data[13]
            hits.append((other_component.get_name(), instance, round(point.x, 2), round(point.y, 2)))

    pawn.mesh.set_notify_rigid_body_collision(True)
    # Keep the delegate wrapper alive for the entire drive. Otherwise Unreal
    # can collect the Python callback proxy between frames and hide a hit.
    listener = pawn.mesh.on_component_hit
    listener.add_callable(on_hit)
    return hits, listener


def hairpin(world, tool):
    tool.load_demo()
    # First demo hairpin turns from +X to -X around (940, -300).
    for kind, x, y, yaw in [(Kind.EIGHT_FEET, 812, -575, 0), (Kind.EIGHT_FEET, 1216, -300, 90),
                            (Kind.BEND_90, 940, -330, 0), (Kind.BEND_90, 970, -300, 90)]:
        assert tool.place_barrier(kind, ue.Vector2D(x, y), yaw, False) >= 0
    for brush in (False, True):
        tool.place_start(ue.Vector2D(650, -450), 0)
        assert tool.drive()
        pawn = game.get_player_pawn(world, 0)
        hits, _listener = watch(pawn, tool)
        yield from frames(60)
        turning = False
        exiting = False
        for _ in range(360):
            yield
            p = pawn.get_actor_location()
            yaw = pawn.get_actor_rotation().yaw % 360
            speed = pawn.vehicle_movement_component.get_forward_speed()
            command("Input.+key W" if speed < 180 else "Input.-key W")
            if not turning and p.x >= 902:
                command("Input.+key Gamepad_LeftX 1" if brush else "Input.+key Gamepad_LeftX 0.45")
                turning = True
            if turning and not exiting and 172 <= yaw < 250:
                command("Input.-key Gamepad_LeftX")
                exiting = True
            if (exiting and p.x < 800) or hits:
                break
        command("Input.-key W")
        command("Input.-key Gamepad_LeftX")
        ue.log(f"HAIRPIN brush={brush} exit={exiting} pos={p} yaw={yaw} hits={hits[:3]}")
        if brush:
            assert hits and hits[0][0] == "Track rails" and hits[0][1] in FIRST_BEND_INSTANCES, hits
        else:
            assert exiting and p.x < 800 and abs(p.y + 150) < 105 and abs(yaw - 180) < 25 and not hits
        tool.return_to_editor()
        yield from frames(5)


def follow_line(pawn, x, y, target, speed, keyboard, current):
    dx, dy = target[0]-x, target[1]-y
    yaw = math.radians(pawn.get_actor_rotation().yaw)
    curvature = 2 * (dy*math.cos(yaw) - dx*math.sin(yaw)) / max(1, dx*dx + dy*dy)
    # Pure pursuit in feet, with the inside wheel 0.384 ft from center.
    steer = math.atan2(.929 * curvature, 1 - .384 * abs(curvature)) / math.radians(28)
    if keyboard:
        # Pulse the digital keys around the target using measured servo travel.
        command("Input.+key D" if steer > max(.03, current) else "Input.-key D")
        command("Input.+key A" if steer < min(-.03, current) else "Input.-key A")
    else:
        command(f"Input.+key Gamepad_LeftX {max(-1, min(1, steer)):.4f}")
    gas = "W" if keyboard else "Gamepad_RightTriggerAxis"
    command(f"Input.+key {gas} 1" if pawn.vehicle_movement_component.get_forward_speed() < speed else f"Input.-key {gas}")


def release_controls():
    for key in ("A", "D", "W", "Gamepad_LeftX", "Gamepad_RightTriggerAxis"):
        command(f"Input.-key {key}")


def floor(x, y):
    """Nor-Cal feet from the back left to Unreal centimeters from room center."""
    return ue.Vector2D((x - 45.5) * 30.48, (y - 21.75) * 30.48)


def feet(p):
    return p.x / 30.48 + 45.5, p.y / 30.48 + 21.75


def left_hairpin(world, tool, high, keyboard=False):
    # Feet from the back left of the flat floor. Negative X is up the wall.
    if high:
        line = [(13, 4), (7, 4.4), (2, 5), (-1.6, 7), (-3.6, 10), (-4, 14),
                (-4, 19), (-4, 24), (-4, 28), (-3, 31), (-1, 34), (2.5, 35.6), (5, 36)]
    else:
        line = [(13, 4), (10, 4), (7, 5), (5, 7), (4, 11), (4, 16),
                (4, 21), (4, 26), (4, 31), (4.8, 34), (6, 35.5)]
    line += [(8.15, 36), (10.5, 35.3), (12, 33), (12.2, 29), (12.2, 24), (12.2, 18), (12.2, 15)]
    tool.place_start(floor(22, 4), 180)
    assert tool.drive()
    pawn = game.get_player_pawn(world, 0)
    drive = pawn.get_component_by_class(ue.BuggyDrive)
    hits, _listener = watch(pawn, tool)
    current = 0.
    yield from frames(60)
    drive.consume_jump_steps()
    index = 0
    height = 0
    captured = False
    rounded = False
    exited = False
    for _ in range(1000):
        yield
        p = pawn.get_actor_location()
        x, y = feet(p)
        for step in drive.consume_jump_steps():
            current = step.steering
            if not high:
                assert abs(step.position.z) < 2, step
            # Require a four-tire climb beyond the old 26.6 ft wall end.
            if step.contacts == 15 and feet(step.position)[1] > 27:
                height = max(height, step.position.z)
        if not captured and y >= 30:
            command("Shot ShowUI")
            captured = True
        rounded |= 7 < x < 9 and 34.5 < y < 38.5
        if rounded and 10 < x < 15 and y < 19 and abs(p.z) < 2:
            exited = True
            break
        # Pure pursuit steering. Target a point a few feet ahead through the turn.
        while index < len(line)-1 and math.dist((x, y), line[index]) < 3.5:
            index += 1
        target = 310 if high and not rounded and y < 28 else 185
        follow_line(pawn, x, y, line[index], target, keyboard, current)
    release_controls()
    ue.log(f"NORCAL left keyboard={keyboard} high={high} height={height:.2f} cm exit={exited} at {x:.2f},{y:.2f} hits={hits[:3]}")
    if not high:
        assert not hits, hits[:3]
    assert exited and (height > 15 if high else height < 2)
    tool.return_to_editor()
    yield from frames(5)


def right_chicane(world, tool, keyboard, capture=False):
    # Drive an independent line from the front straight to the double.
    line = [(68, 38.7), (74, 38.7), (77, 38.3), (79, 37), (82, 34), (85, 31),
            (86.4, 28.5), (86, 26.5), (84, 24.5), (81, 23.8), (79, 25),
            (76, 27.7), (73, 29), (70, 28.3), (68, 26), (66.5, 23),
            (65, 21.5), (62.7, 20.7), (60, 21.5), (58.5, 23.5), (58, 26),
            (56.5, 28.6), (53.7, 29.6), (51, 28.5), (49.8, 25), (49.8, 21),
            (49.8, 17), (50.7, 14.3), (53, 12.5), (56, 12.1), (59, 12.1)]
    # Pass outside the single marker, through the diagonal opening, around
    # the island nose, above the short rail and beyond the last divider.
    gates = [(75, 38.7), (86, 28.5), (81.5, 24), (77.5, 26.3), (72.6, 28.8),
             (67.5, 25.5), (62.8, 21), (58, 25.5), (53.7, 29.4), (49.8, 20)]
    tool.place_start(floor(62, 38.7), 0)
    assert tool.drive()
    pawn = game.get_player_pawn(world, 0)
    drive = pawn.get_component_by_class(ue.BuggyDrive)
    hits, _listener = watch(pawn, tool)
    yield from frames(60)
    index = passed = 0
    current = 0.
    climbed = False
    for _ in range(1500):
        yield
        x, y = feet(pawn.get_actor_location())
        for step in drive.consume_jump_steps():
            current = step.steering
            sx, sy = feet(step.position)
            # The straight now climbs the red drop before gate one. Check the
            # wedge separately and require a flat run through all ten gates.
            if sy > 36 and 63.25 <= sx < 67.25:
                assert abs(step.position.z - (sx-63.25)*4.75*2.54/4.5) < 2, step
                climbed |= step.position.z > 9
            elif sy > 36 and 67.25 <= sx < 70:
                assert -2 < step.position.z < 16, step
            else:
                assert abs(step.position.z) < 2, step
        if passed < len(gates) and math.dist((x, y), gates[passed]) < 2:
            passed += 1
            if capture and passed in (2, 4, 6):
                command("Shot")
        if hits or (passed == len(gates) and x >= 55):
            break
        while index < len(line)-1 and math.dist((x, y), line[index]) < 3.5:
            index += 1
        # Carry the buggy over the exposed red edge, then coast back down to
        # the original chicane speed well before the first turn.
        speed = 245 if y > 36 and x < 68.5 else 165
        follow_line(pawn, x, y, line[index], speed, keyboard, current)
    release_controls()
    ue.log(f"NORCAL chicane keyboard={keyboard} gates={passed} exit={x:.2f},{y:.2f} hits={hits[:3]}")
    assert climbed and not hits and passed == len(gates) and x >= 55 and abs(y - 12.1) < 1.5
    assert abs(pawn.get_actor_rotation().yaw) < 25
    tool.return_to_editor()
    yield from frames(5)
    tool.undo()


def brush_island(world, tool, rails):
    # Approach the island's left rail at a shallow angle, clear of all dots.
    tool.place_start(floor(69.75, 25.75), -90)
    assert tool.drive()
    pawn = game.get_player_pawn(world, 0)
    hits, _listener = watch(pawn, tool)
    yield from frames(60)
    command("Input.+key W")
    for _ in range(120):
        yield
        if hits:
            break
    command("Input.-key W")
    assert hits and hits[0][0] == "Track rails", hits
    _, index, x, y = hits[0]
    assert 0 <= index < rails.get_instance_count(), hits[0]
    rail = rails.get_instance_transform(index, world_space=True)
    assert math.dist(feet(rail.translation), (70.21, 19.86)) < .1, hits[0]
    # The collision point must lie on the visible face of the 10 cm rail.
    impact = rail.inverse_transform_location(ue.Vector(x, y, 0))
    assert abs(impact.x) < 50 and abs(impact.y - 50) < 10, (hits[0], impact)
    ue.log(f"NORCAL island brush {hits[0]} local={impact}")
    tool.return_to_editor()
    yield from frames(5)
    tool.undo()


def nor_cal(world, tool):
    tool.load_nor_cal_ccw()
    assert tool.can_drive()
    components = {c.get_name(): c for c in tool.get_components_by_class(ue.InstancedStaticMeshComponent)}
    assert components["Track dots"].get_instance_count() == 21
    assert components["Track rails"].get_instance_count() > 70
    yield from frames(20)
    command("Shot ShowUI")
    yield from frames(12)
    yield from right_chicane(world, tool, False, capture=True)
    yield from brush_island(world, tool, components["Track rails"])
    assert tool.save_layout("Nor-Cal practice copy")
    saved = tool.layout_id()
    tool.load_demo()
    assert tool.open_layout(saved) and tool.can_drive()
    assert tool.drive()
    yield from frames(60)
    command("Shot ShowUI")
    yield from frames(12)
    tool.return_to_editor()
    for index in (1, 2, 5):  # Outbound, return, far-right doubles in CCW order.
        assert tool.test_jump(index), index
        yield from frames(60)
        drive = game.get_player_pawn(world, 0).get_component_by_class(ue.BuggyDrive)
        drive.consume_jump_steps()
        command("Input.+key W")
        airborne = False
        for _ in range(100):
            yield
            if any(s.position.z > 15 and not s.contacts for s in drive.consume_jump_steps()):
                airborne = True
                break
        command("Input.-key W")
        assert airborne, index
        tool.return_to_editor()
    for keyboard in (False, True):
        yield from left_hairpin(world, tool, False, keyboard)
        yield from right_chicane(world, tool, keyboard)
    yield from left_hairpin(world, tool, True)
    # The far right stays flat too.
    tool.place_start(floor(73, 2), 0)
    assert tool.drive()
    yield from frames(60)
    drive = game.get_player_pawn(world, 0).get_component_by_class(ue.BuggyDrive)
    drive.consume_jump_steps()
    command("Input.+key W")
    reached = False
    for _ in range(100):
        yield
        for step in drive.consume_jump_steps():
            assert abs(step.position.z) < 2 and step.contacts == 15, step
            reached = feet(step.position)[0] >= 80
        if reached:
            break
    command("Input.-key W")
    assert reached
    tool.return_to_editor()
    ue.log("NORCAL jumps, flat and high hairpin lines and flat right turn PASSED")
    tool.load_nor_cal_ccw()
    tool.preview_rails()
    assert not tool.can_drive() and not tool.save_layout("")
    if not tool.can_apply_rails():
        tool.connect_rails()
    assert tool.can_apply_rails()
    tool.apply_rails()
    assert tool.save_layout("") and tool.open_layout(tool.layout_id())
    assert tool.drive()
    pawn = game.get_player_pawn(world, 0)
    hits, _listener = watch(pawn, tool)
    yield from frames(60)
    start = pawn.get_actor_location()
    command("Input.+key W")
    yield from frames(45)
    command("Input.-key W")
    assert pawn.get_actor_location().x < start.x - 100 and not hits, hits
    tool.return_to_editor()
    ue.log("BARRIER Nor-Cal fit, connect, apply, save, reopen and drive passed")


def check():
    assert "-CarpetTest" in args
    levels.editor_request_begin_play()
    yield from frames(90)
    world = editor.get_game_world()
    tool = game.get_actor_of_class(world, ue.CarpetEditor)
    assert tool
    command("t.OverrideFPS 60")
    if "-CarpetBarrierReopen" not in args:
        yield from nor_cal(world, tool)
        yield from hairpin(world, tool)
        # Hit all four sides and all four corners at full throttle, then oblique approaches.
        approaches = [] if "-BarrierFixtureOnly" in args else [0, 90, 180, -90, 25.201, 154.799, -25.201, -154.799, 35, -145]
        for yaw in approaches:
            straight(tool, "Containment check", yaw)
            assert tool.drive()
            pawn = game.get_player_pawn(world, 0)
            yield from frames(60)
            command("Input.+key W")
            approached = False
            peak = 0
            for _ in range(360):
                yield
                p = pawn.get_actor_location()
                peak = max(peak, abs(pawn.vehicle_movement_component.get_forward_speed()))
                assert abs(p.x) < 1315 and abs(p.y) < 630 and p.z > -30, (yaw, p)
                approached |= abs(p.x) > 1250 or abs(p.y) > 565
            command("Input.-key W")
            assert approached and peak > 200, (yaw, approached, peak)
            ue.log(f"BARRIER perimeter yaw={yaw} peak={peak:.1f} cm/s contained")
            tool.return_to_editor()
        fixture(tool)
    else:
        # Reopen the actual copy from disk without loading the built-in preset.
        saved = saved_fixture("Nor-Cal practice copy")
        assert tool.open_layout(saved.get_editor_property("id")) and tool.can_drive()
        yield from right_chicane(world, tool, False)
    layout = saved_fixture()
    assert identities(layout) == layout.get_editor_property("name")
    assert tool.open_layout(layout.get_editor_property("id"))
    assert tool.save_layout("")
    assert identities(saved_fixture()) == layout.get_editor_property("name")
    components = {c.get_name(): c for c in tool.get_components_by_class(ue.InstancedStaticMeshComponent)}
    assert components["Perimeter walls"].get_instance_count() == 4
    assert components["Perimeter containment"].get_instance_count() == 4
    assert components["Track rails"].get_instance_count() == 38  # two straights + two bends
    assert components["Track dots"].get_instance_count() == 1
    # A clean straight between both rail faces remains driveable.
    assert tool.drive()
    pawn = game.get_player_pawn(world, 0)
    yield from frames(60)
    command("Input.+key W")
    yield from frames(18)
    command("Input.-key W")
    assert pawn.get_actor_location().x > 20 and abs(pawn.get_actor_location().y) < 5
    tool.return_to_editor()
    for label, start, yaw, expected, instances in [
        ("straight brush", (-300, 70), 12, "Track rails", [1]),
        ("rounded bend", (250, 90), 0, "Track rails", FIRST_BEND_INSTANCES),
        ("green dot", (50, 80), 7.6, "Track dots", [0]),
    ]:
        tool.place_start(ue.Vector2D(*start), yaw)
        assert tool.drive(), label
        pawn = game.get_player_pawn(world, 0)
        hits, _listener = watch(pawn, tool)
        yield from frames(60)
        command("Input.+key W")
        yield from frames(120)
        command("Input.-key W")
        assert hits and hits[0][0] == expected and hits[0][1] in instances, (label, hits, pawn.get_actor_location())
        ue.log(f"BARRIER contact {label}: {hits[:3]}")
        tool.return_to_editor()
    tool.place_start(ue.Vector2D(0, 0), 0)
    assert tool.save_layout("")
    assert tool.drive()
    yield from frames(30)
    command("Shot ShowUI")
    yield from frames(12)
    tool.return_to_editor()
    command("Shot ShowUI")
    yield from frames(12)
    ue.log("BARRIER CHECK PASSED" + (" REOPEN" if "-CarpetBarrierReopen" in args else ""))
    levels.editor_request_end_play()
    yield from frames(12)


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("BARRIER CHECK FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
