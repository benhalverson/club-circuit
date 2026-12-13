"""Windows PIE containment and barrier persistence check. Run with -CarpetTest.

-CarpetBarrierReopen verifies a prior launch's saved barrier fixture.
"""
import hashlib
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


def saved_fixture():
    slots = [game.load_game_from_slot(f"CarpetTest_{i}", 0) for i in range(2)]
    library = max((s for s in slots if s), key=lambda s: s.get_editor_property("revision"))
    return next(x for x in reversed(list(library.get_editor_property("layouts")))
                if x.get_editor_property("name").startswith("Barrier fixture "))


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
    pawn.mesh.on_component_hit.add_callable(on_hit)
    return hits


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
        hits = watch(pawn, tool)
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
                command("Input.+key Gamepad_LeftX 0.6" if brush else "Input.+key Gamepad_LeftX 0.32")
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


def nor_cal(world, tool):
    tool.load_nor_cal_ccw()
    assert tool.can_drive()
    assert tool.save_layout("Nor-Cal practice copy") and tool.open_layout(tool.layout_id())
    components = {c.get_name(): c for c in tool.get_components_by_class(ue.InstancedStaticMeshComponent)}
    assert components["Track dots"].get_instance_count() == 22
    assert components["Track rails"].get_instance_count() > 70
    yield from frames(20)
    command("Shot ShowUI")
    yield from frames(12)
    assert tool.drive()
    yield from frames(60)
    command("Shot ShowUI")
    yield from frames(12)
    tool.return_to_editor()
    for index in range(3):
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
    # Climb the left bank on four tires. Drive through the former right bank
    # on the flat, crossing the back tangent at 77 ft.
    for x, y, yaw in [(22, 5.8, -167), (73, 2, 0)]:
        tool.place_start(ue.Vector2D((x-42.5)*30.48, (y-20)*30.48), yaw)
        assert tool.drive()
        yield from frames(60)
        drive = game.get_player_pawn(world, 0).get_component_by_class(ue.BuggyDrive)
        drive.consume_jump_steps()
        command("Input.+key W")
        height = 0
        on_right = yaw == 0
        reached = False
        for _ in range(100):
            yield
            for step in drive.consume_jump_steps():
                if on_right:
                    assert abs(step.position.z) < 2 and step.contacts == 15, step
                    reached = step.position.x >= (80-42.5)*30.48
                elif step.contacts == 15 and step.position.z > 15:
                    reached = True
                if step.contacts == 15:
                    height = max(height, step.position.z)
            if reached:
                break
        command("Input.-key W")
        ue.log(f"NORCAL corner yaw={yaw} height={height:.2f} cm")
        assert reached, (yaw, height)
        tool.return_to_editor()
    ue.log("NORCAL jumps, full-width left wall ride and flat right turn PASSED")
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
    hits = watch(pawn, tool)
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
        hits = watch(pawn, tool)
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
