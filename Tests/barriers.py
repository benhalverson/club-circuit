"""Windows PIE containment and barrier persistence check. Run with -CarpetTest.

-CarpetBarrierReopen verifies a prior launch's saved barrier fixture.
"""
import traceback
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


def fixture(tool):
    assert tool.new_layout("Barrier fixture", ue.Vector2D(85, 40), 8)
    tool.add_center(ue.Vector2D(-1000, 0))
    tool.add_center(ue.Vector2D(1000, 0))
    tool.place_start(ue.Vector2D(0, 0), 0)
    for kind, x, y, yaw in [(1, 0, -126.92, 0), (1, 0, 126.92, 0), (3, 400, 126.92, -90), (5, 200, 100, 0)]:
        assert tool.place_barrier(kind, ue.Vector2D(x, y), yaw, False) >= 0
    assert tool.save_layout("")
    assert tool.open_layout(tool.layout_id())


def check():
    assert "-CarpetTest" in args
    levels.editor_request_begin_play()
    yield from frames(90)
    world = editor.get_game_world()
    tool = game.get_actor_of_class(world, ue.CarpetEditor)
    assert tool
    command("t.OverrideFPS 60")
    if "-CarpetBarrierReopen" in args:
        slots = [game.load_game_from_slot(f"CarpetTest_{i}", 0) for i in range(2)]
        library = max((s for s in slots if s), key=lambda s: s.get_editor_property("revision"))
        layout = next(x for x in reversed(list(library.get_editor_property("layouts"))) if x.get_editor_property("name") == "Barrier fixture")
        assert tool.open_layout(layout.get_editor_property("id"))
    else:
        # Hit all four sides and all four corners at full throttle, then oblique approaches.
        approaches = [] if "-BarrierFixtureOnly" in args else [0, 90, 180, -90, 25.201, 154.799, -25.201, -154.799, 35, -145]
        for yaw in approaches:
            assert tool.new_layout("Containment check", ue.Vector2D(85, 40), 8)
            tool.add_center(ue.Vector2D(-1000, 0))
            tool.add_center(ue.Vector2D(1000, 0))
            tool.place_start(ue.Vector2D(0, 0), yaw)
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
    components = {c.get_name(): c for c in tool.get_components_by_class(ue.InstancedStaticMeshComponent)}
    assert components["Perimeter walls"].get_instance_count() == 4
    assert components["Perimeter containment"].get_instance_count() == 4
    assert components["Track rails"].get_instance_count() == 20  # two straights + 18 bend segments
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
    for label, start, yaw, expected in [
        ("straight brush", (-300, 70), 12, "Track rails"),
        ("rounded bend", (250, 90), 0, "Track rails"),
        ("green dot", (50, 80), 7.6, "Track dots"),
    ]:
        tool.place_start(ue.Vector2D(*start), yaw)
        assert tool.drive(), label
        pawn = game.get_player_pawn(world, 0)
        hits = []
        def on_hit(component, other_actor, other_component, impulse, hit):
            if other_actor == tool:
                hits.append(other_component.get_name())
        pawn.mesh.set_notify_rigid_body_collision(True)
        pawn.mesh.on_component_hit.add_callable(on_hit)
        yield from frames(60)
        command("Input.+key W")
        yield from frames(120)
        command("Input.-key W")
        assert expected in hits, (label, hits, pawn.get_actor_location())
        ue.log(f"BARRIER contact {label}: {expected}")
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
