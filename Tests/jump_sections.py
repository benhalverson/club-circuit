"""PIE checks for Nor-Cal's six CCW jumps. Run with -CarpetTest, then -JumpSectionsReopen.

-JumpPreset drives the untouched preset without writing. Combine with -JumpLegacy
in a v6 -CarpetTest directory containing the old barriers.py Nor-Cal practice copy.
-JumpEdges drives both sides of each straight and the outside of the tabletop.
No teleporting, suspension overrides or collision changes during driving.
"""
import math
import traceback

import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics
args = ue.SystemLibrary.get_command_line()
assert "-CarpetTest" in args
REOPEN = "-JumpSectionsReopen" in args
PRESET = "-JumpPreset" in args
NAME = "Nor-Cal jump sections"
EXTENDED = "Nor-Cal extended tabletop rail"
MOUNTS = "Jump surface collision"
CM = 30.48
APPROACHES = [(0, 11.4, 24.15, -90), (3, 42.75, 38.7, 0), (4, 59.75, 38.7, 0)]
CUSTOM = [(0, 11.4, 24.4, -90), (3, 43., 38.7, 0), (4, 58., 38.7, 0)]
DOUBLES = [(-914.0658257545552, -300.1879995702794, 3.0),
           (-168.1597342365639, -12.548758761953335, -176.0), (213.36, -294.132, 0.0)]


def frames(n):
    for _ in range(n):
        yield


def command(value):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), value)


def floor(x, y):
    return ue.Vector2D((x-45.5)*CM, (y-21.75)*CM)


def feet(location):
    return location.x/CM+45.5, location.y/CM+21.75


def library_entry(name):
    versions = [game.load_game_from_slot(f"CarpetTest_{i}", 0) for i in range(2)]
    library = max((v for v in versions if v), key=lambda v: v.get_editor_property("revision"))
    return next(item for item in reversed(list(library.get_editor_property("layouts")))
                if item.get_editor_property("name") == name)


def check_pose(tool, index, position):
    transform = tool.get_jump_pose(index, True)
    at, yaw = transform.translation, transform.rotation.rotator().yaw
    assert math.dist((at.x, at.y), position[:2]) < .001 and abs(yaw-position[2]) < .001, (index, at, yaw)


def check_fitted_rail(tool):
    # The last six inches sit on the deck extension produced by the floor rails.
    # Rejecting this generation would also hide other layouts saved with it.
    length = 78 * 2.54
    if not REOPEN:
        tool.load_nor_cal_ccw()
        table = tool.get_corner_tabletop_profile(0)
        assert length > table.deck_length
        table.rail_extension = length
        assert tool.set_corner_tabletop_profile(0, table)
        assert tool.can_drive() and tool.save_layout(EXTENDED)
        tool.load_demo()
    assert tool.open_layout(library_entry(EXTENDED).get_editor_property("id")), "Lost fitted rail on load"
    assert tool.can_drive() and abs(tool.get_corner_tabletop_profile(0).rail_extension - length) < .001
    ue.log("J62 fitted tabletop rail survives reopening the library")


def check_saved(tool):
    if "-JumpLegacy" in args:
        legacy = library_entry("Nor-Cal practice copy")
        assert tool.open_layout(legacy.get_editor_property("id"))
        assert tool.jump_count() == 3 and tool.can_drive()
        for i, pose in enumerate(DOUBLES):
            check_pose(tool, i, pose)
            assert tool.get_jump_type(i) == ue.CarpetJumpType.DOUBLE
        previous = [tool.get_jump_profile(i) for i in range(3)]
    if PRESET:
        tool.load_nor_cal_ccw()
    elif REOPEN:
        assert tool.open_layout(library_entry(NAME).get_editor_property("id"))
    else:
        tool.load_nor_cal_ccw()
        for index, x, y, yaw in CUSTOM:
            tool.set_approach(index, floor(x, y), yaw)
        assert tool.can_drive() and tool.save_layout(NAME)
        saved = tool.layout_id()
        tool.load_demo()
        assert tool.open_layout(saved)
    assert tool.can_drive() and tool.jump_count() == 6
    types = [tool.get_jump_type(i) for i in range(6)]
    kind = ue.CarpetJumpType
    assert types == [kind.CORNER_TABLETOP, kind.DOUBLE, kind.DOUBLE, kind.DROP_OFF, kind.DROP_OFF, kind.DOUBLE], types
    for i, section in enumerate((1, 2, 5)):
        check_pose(tool, section, DOUBLES[i])
        if "-JumpLegacy" in args:
            current = tool.get_jump_profile(section)
            if section == 2:
                # Only the return landing height, front slope and crest shape change.
                assert not previous[i].rounded_landing and current.rounded_landing
                previous[i].rounded_landing = True
                previous[i].front_degrees = current.front_degrees
                previous[i].landing_height = current.landing_height
            assert previous[i].export_text() == current.export_text()
    for index, x, y, yaw in APPROACHES if PRESET else CUSTOM:
        point = floor(x, y)
        check_pose(tool, index, (point.x, point.y, yaw))
    table = tool.get_corner_tabletop_profile(0)
    assert table.right and table.inside_rail and table.turn_degrees == 90
    assert abs(table.entry_width-table.deck_width) < .001
    assert not tool.get_drop_off_profile(3).red_face and tool.get_drop_off_profile(4).red_face
    ue.log(f"J62 approaches and profiles checked, legacy={'-JumpLegacy' in args}, restart={REOPEN}, preset={PRESET}")


def trace(world, x, y):
    return trace_at(world, floor(x, y))


def trace_at(world, p):
    hit = ue.SystemLibrary.line_trace_single(world, ue.Vector(p.x, p.y, 100), ue.Vector(p.x, p.y, -10),
                                            ue.TraceTypeQuery.ECC_VISIBILITY, True, [],
                                            ue.DrawDebugTrace.NONE, True)
    assert hit, p
    return hit.to_tuple()[5].z


def check_edges(world, tool):
    # Find the inner faces of the actual blocking bodies, independently of
    # jump widths. The return is skewed and the outbound lane widens.
    boxes = []
    for component in tool.get_components_by_class(ue.InstancedStaticMeshComponent):
        if component.get_name() not in ("Track rails", "Perimeter containment"):
            continue
        for i in range(component.get_instance_count()):
            body = component.get_instance_transform(i, world_space=True)
            if body.translation.z >= 5.01 and component.get_name() == "Track rails":
                continue  # Mounted on the corner.
            boxes.append(body)

    def face(start, direction):
        distances = []
        for body in boxes:
            a = body.inverse_transform_location(start)
            b = body.inverse_transform_location(start + direction * 100.)
            low, high = 0., 8*CM
            for p, q in ((a.x, b.x), (a.y, b.y)):
                if abs(q-p) < .000001:
                    if abs(p) > 50:
                        high = -1
                    continue
                ends = [(limit-p)*100/(q-p) for limit in (-50, 50)]
                low, high = max(low, min(ends)), min(high, max(ends))
            if high >= low:
                distances.append(low)
        assert distances, (start, direction)
        return min(distances)

    missed = []
    count = 0
    for index in (1, 2, 3, 4, 5):
        pose = tool.get_jump_pose(index, False)
        if index in (3, 4):
            length = tool.get_drop_off_profile(index).length
            stations = [-length*t for t in (.98, .93, .9, .85, .8, .75, .7, .5, .25, .01)]
        else:
            p = tool.get_jump_profile(index)
            stations = [-p.takeoff_length*t for t in (.7, .4, .1, .01)]
            stations += [p.gap+p.landing_length*t for t in (0., .2, .5, .75)]
        for station in stations:
            middle = pose.transform_location(ue.Vector(station, 0, 0))
            height = trace_at(world, middle)
            assert height > .1
            for side in (-1, 1):
                axis = pose.transform_location(ue.Vector(station, side, 0))-middle
                distance = face(middle, axis)
                for inset in (.25, 5., 13.):
                    probe = middle + axis*(distance-inset)
                    z = trace_at(world, probe)
                    count += 1
                    if abs(z-height) > .08:
                        missed.append((index, feet(probe), inset, height, z))
    # The outside of the right-hand turn runs alongside the upright and
    # horizontal dividers. Probe its entry, level deck and short exit.
    for x, y, dx, dy in [(11.4, 17., -1, 0), (11.4, 14., -1, 0), (11.4, 11., -1, 0),
                         (11.4, 11., 0, -1), (13., 11., 0, -1), (14., 11., 0, -1)]:
        start = floor(x, y)
        at, axis = ue.Vector(start.x, start.y, 0), ue.Vector(dx, dy, 0)
        edge = at+axis*(face(at, axis)-.25)
        z, height = trace_at(world, edge), trace_at(world, at)
        count += 1
        if abs(z-height) > .08:
            missed.append((0, feet(edge), .25, height, z))
    ue.log(f"J62 edge probes={count}, misses={len(missed)}, sections={sorted(set(v[0] for v in missed))}")
    assert not missed, missed[:4]


def collision(world, tool):
    check_edges(world, tool)
    pose = tool.get_jump_pose(2, False)
    p = tool.get_jump_profile(2)
    # The return speed bump stretches three feet on each side of the tape.
    assert abs(p.landing_height-11.43) < .001 and abs(p.landing_length-3*CM) < .001
    # Trace both shoulders, the crown, and the two carpet transitions.
    for offset in (-50., 0., 50.):
        for part, ratio in [(0, 1), (.25, .84375), (.5, .5), (.75, .15625), (1, 0)]:
            for sign in (-1, 1):
                local = ue.Vector(p.gap+sign*part*3*CM, offset, 0)
                at = pose.transform_location(local)
                z = trace_at(world, ue.Vector2D(at.x, at.y))
                assert abs(z-p.landing_height*ratio) < .05, (part, sign, z, p.landing_height*ratio)
    ue.log("J62 rounded return landing matches the sampled collision on both shoulders")
    for index, lip in [(3, 51.), (4, 67.75)]:
        ramp = tool.get_drop_off_profile(index)
        for offset in (-2.8, 0, 2.8):
            for t in (0., .25, .5, .75, .99, .9999):
                x = lip - (1.-t)*ramp.length/CM
                z = trace(world, x, 38.7+offset)
                assert abs(z-t*ramp.rise) < .05, (index, t, z, ramp.rise)
            for dx in (.003, .05, .25, .5, 1., 2., 4.):
                z = trace(world, lip+dx, 38.7+offset)
                assert abs(z) < .05, (index, dx, z)
            face = floor(lip, 38.7+offset)
            for fraction in (.05, .5, .95):
                at = ue.Vector(face.x, face.y, fraction*ramp.rise)
                span = ue.Vector(15, 0, 0)
                hit = ue.SystemLibrary.line_trace_single(world, at+span, at-span,
                                                          ue.TraceTypeQuery.ECC_VISIBILITY, True, [],
                                                          ue.DrawDebugTrace.NONE, True)
                assert hit and abs(hit.to_tuple()[5].x-face.x) < .05, (index, fraction, hit)
        ue.log(f"J62 drop {index} collision follows wedge and returns to flat within 1 mm of lip")
    deck = tool.get_corner_tabletop_profile(0).height
    assert abs(trace(world, 9.2, 9.05)-deck-3) < .1
    for x, y in [(11.4, 15.55), (11.4, 14), (12, 12.65), (13.4, 12.65), (15.51, 11.90)]:
        assert abs(trace(world, x, y)-deck) < .05, (x, y)
    # Probe the same two tire lines at the toe, mid-ramp and deck. The
    # inside rail must continue vertically in plan all the way up the slope.
    for y in [20., 18.45, 18.35, 18., 17.5, 17., 16.5, 16., 15.85]:
        center = trace(world, 11.4, y)
        assert trace(world, 16.2, y) > center+8, y
        for x in (8.34, 16.01):
            assert abs(trace(world, x, y)-center) < .05, (x,y,center,trace(world,x,y))
    ue.log("J62 elevated marker, inside rail and level deck collision checked")


def mounted_collision(world, tool):
    # Two independently editable assemblies. Inspect their actual collision
    # after duplicating, moving and rotating a parent, including after restart.
    if not REOPEN:
        tool.load_double_practice()
        tool.delete_jump(0)
        V = ue.Vector2D
        assert tool.place_jump(ue.CarpetJumpType.DROP_OFF, V(0, 0), True) == 0
        assert tool.place_barrier(0, V(-76.2, 50), 0, False) == 0
        assert tool.place_barrier(5, V(-76.2, -50), 0, False) == 1
        assert tool.can_drive()
        assert tool.duplicate_jump(0, V(-400, 0)) == 1
        tool.set_jump_position(0, V(120, 0))
        tool.set_jump_yaw(0, 90)
        drop = tool.get_drop_off_profile(0)
        drop.rise = 25.4
        drop.length = 182.88
        assert tool.set_drop_off_profile(0, drop)
        tool.undo()
        assert tool.get_drop_off_profile(0).length == 152.4
        tool.redo()
        assert tool.can_drive() and tool.save_layout(MOUNTS)
        tool.load_demo()
    assert tool.open_layout(library_entry(MOUNTS).get_editor_property("id"))
    yield from frames(8)
    for i, origin, heading in [(0, (120, 0), 90), (1, (-400, 0), 0)]:
        drop = tool.get_drop_off_profile(i)
        angle = math.radians(heading)
        for y, height in [(50, 10), (-50, 3), (0, 0)]:
            x = -drop.length*.5
            p = ue.Vector2D(origin[0]+x*math.cos(angle)-y*math.sin(angle),
                            origin[1]+x*math.sin(angle)+y*math.cos(angle))
            z = trace_at(world, p)
            expected = drop.rise*.5+height*math.hypot(1, drop.rise/drop.length)
            assert abs(z-expected) < .05, (i, p, z, expected)
    ue.log("J62 collision on tilted catalog rails and markers matches both saved parents")


def release():
    for key in ("W", "Gamepad_LeftX", "Gamepad_RightTriggerAxis"):
        command("Input.-key "+key)


def practice(world, tool, index):
    assert tool.test_jump(index), index
    yield from frames(60)
    previous = game.get_player_pawn(world, 0)
    # Exercise the actual mapped key after driving off the pose.
    command("Input.+key W")
    yield from frames(15)
    command("Input.-key W")
    command("Input.+key T")
    yield from frames(2)
    command("Input.-key T")
    yield from frames(60)
    pawn = game.get_player_pawn(world, 0)
    assert pawn != previous
    pose = tool.get_jump_pose(index, True)
    assert math.dist(feet(pawn.get_actor_location()), feet(pose.translation)) < .02
    assert abs(pawn.get_actor_rotation().yaw-pose.rotation.rotator().yaw) < .1
    if index == 1:
        assert abs(pawn.get_actor_location().z-tool.get_corner_tabletop_profile(0).height) < 1.5
    drive = pawn.get_component_by_class(ue.BuggyDrive)
    assert drive.consume_jump_steps()[-1].contacts == 15
    ue.log(f"J62 T retry {index} at {feet(pawn.get_actor_location())}")
    return pawn, drive


def watch(pawn, tool):
    hits = []

    def contact(component, actor, other, impulse, hit):
        if actor == tool and other.get_name() != "Office carpet":
            details = hit.to_tuple()
            point = details[5]
            hits.append((other.get_name(), details[13], *feet(point), point.z))

    pawn.mesh.set_notify_rigid_body_collision(True)
    listener = pawn.mesh.on_component_hit
    listener.add_callable(contact)
    return hits, listener


def throttle(pawn, speed):
    if pawn.vehicle_movement_component.get_forward_speed() < speed:
        command("Input.+key Gamepad_RightTriggerAxis 0.6")
    else:
        command("Input.-key Gamepad_RightTriggerAxis")


def corner(world, tool, cut, outside=False):
    if outside:
        # Put the outside tires in the former slot between the entry ramp and rail.
        tool.set_approach(0, floor(8.91, 24.15), -90)
    pawn, drive = yield from practice(world, tool, 0)
    hits, listener = watch(pawn, tool)
    path = [(11.4, 20), (11.35, 17.1), (11.25, 15.8), (11.25, 14.45),
            (11.7, 13.4), (12.5, 12.8), (13.5, 12.55), (15.4, 12.15), (18, 12.1), (22, 12.1)]
    if outside:
        path = [(8.91, 20), (8.91, 17), (8.91, 16), (8.94, 14.75), (9.35, 13.6),
                (10.2, 12.7), (11.5, 12.3), (13.5, 12.1), (15.4, 12.1), (18, 12.1), (22, 12.1)]
    target = 0
    crossing = []
    samples = []
    for frame in range(480):
        yield
        at = pawn.get_actor_location()
        x, y = feet(at)
        yaw = pawn.get_actor_rotation().yaw
        for step in drive.consume_jump_steps():
            sx, sy = feet(step.position)
            if step.contacts == 15 and abs(step.position.z-17.78) < 1.5:
                crossing.append((sx, sy, yaw))
        if frame % 10 == 0:
            samples.append(tuple(round(n, 2) for n in (x, y, at.z, yaw)))
        if x > 19.5 or (cut and any(h[0] == "Track rails" for h in hits)) or y < 9 or x < 8:
            break
        while target < len(path)-1 and math.dist((x, y), path[target]) < 2.05:
            target += 1
        dx, dy = path[target][0]-x, path[target][1]-y
        heading = math.radians(yaw)
        curvature = 2*(dy*math.cos(heading)-dx*math.sin(heading))/max(.5, dx*dx+dy*dy)
        steer = math.atan2(.929*curvature, 1-.384*abs(curvature))/math.radians(28)
        if cut:
            steer = .78 if y < 19 and yaw < -5 else 0.
        command(f"Input.+key Gamepad_LeftX {max(-1, min(1, steer)):.4f}")
        throttle(pawn, 160 if outside and x > 10.5 else 120)
    release()
    ue.log(f"J62 corner cut={cut} outside={outside} contacts={hits[:5]} deck_samples={len(crossing)} path={samples[:30]}")
    if cut:
        assert any(name == "Track rails" and abs(hx-16.2) < .2 and 15.7 < hy < 18.4 and z > 7
                   for name, _, hx, hy, z in hits), hits
    else:
        assert not hits and len(crossing) > 8, hits
        assert x > 19.5 and abs(y-12.1) < 1.2 and abs(yaw) < 25 and abs(at.z) < 2, (x, y, at.z, yaw)
    tool.return_to_editor()
    yield from frames(8)
    if outside:
        tool.undo()
        yield from frames(8)


def return_bump(world, tool):
    pawn, drive = yield from practice(world, tool, 2)
    hits, listener = watch(pawn, tool)
    pose = tool.get_jump_pose(2, False)
    airborne = False
    touchdown = None
    settled = False
    for _ in range(300):
        yield
        for step in drive.consume_jump_steps():
            local = pose.inverse_transform_location(step.position)
            x = local.x / CM
            if -.9 < x < 1 and not step.contacts:
                airborne = True
            if airborne and not touchdown and step.contacts:
                touchdown = (x, local.z, step.pitch)
            if x > 8 and step.contacts == 15 and abs(local.z) < 1.5:
                settled = True
        if settled or x > 11 or abs(local.y) > 50:
            break
        if x < -.65:
            throttle(pawn, 480)
        else:
            command("Input.-key Gamepad_RightTriggerAxis")
    release()
    ue.log(f"J62 return double touchdown_ft_cm_deg={touchdown} settled={settled} contacts={hits[:3]}")
    assert touchdown and 3.8 < touchdown[0] < 5.2 and touchdown[1] > 12, touchdown
    assert settled and not hits, hits
    tool.return_to_editor()
    yield from frames(8)


def drive_edges(world, tool):
    # Run parallel to the rail instead of the lip. An 18 cm center offset
    # leaves about 5 cm at the tire. Clear the green cap on the return.
    half, bend = 5/CM, 30/CM
    back = 9-bend+half

    def along(x, origin, y, side):
        a = math.radians(3)
        return y+(x-origin)*math.tan(a)+side*half/math.cos(a)

    routes = [
        (1, 15.6, back, 0, 18),
        (1, 15.6, along(15.6,16+bend,16.9-bend,-1), 3, -18),
        (2, 39.9, along(39.9,16+bend,16.9-bend,1), -177, 26),
        (2, 39.9, along(39.9,22.1,23.95,-1), -177, -18),
        (3, 42.75, 34.39194+half, 0, 18),
        (3, 42.75, 43.5, 0, -18),
        (5, 52.5, back, 0, 18),
        (5, 52.5, 17.15-bend-half, 0, -18),
    ]
    for index, x, rail, yaw, offset in routes:
        angle = math.radians(yaw)
        y = rail+offset/CM/abs(math.cos(angle))
        original = tool.get_jump_pose(index, True)
        tool.set_approach(index, floor(x,y), yaw)
        assert tool.test_jump(index), index
        yield from frames(65)
        pawn = game.get_player_pawn(world,0)
        drive = pawn.get_component_by_class(ue.BuggyDrive)
        drive.consume_jump_steps()
        hits, listener = watch(pawn,tool)
        pose = tool.get_jump_pose(index, False)
        settled = False
        drift = 0.
        air = False
        peaks = [0.,0.]
        landing = None
        end = {1: 12.5, 2: 8., 3: 18.5, 5: 12.5}[index]
        for _ in range(480):
            yield
            for step in drive.consume_jump_steps():
                local = pose.inverse_transform_location(step.position)
                station = local.x/CM
                part = int(station > (8. if index == 3 else 2.))
                peaks[part] = max(peaks[part],local.z)
                if not step.contacts and station < 1:
                    air = True
                if air and landing is None and step.contacts:
                    landing = station
                px,py = feet(step.position)
                lateral = (py-y)*math.cos(angle)-(px-x)*math.sin(angle)
                drift = max(drift,abs(lateral*CM))
                if station > end and step.contacts == 15 and abs(local.z) < 1.6:
                    settled = True
            if settled or station > end+2. or drift > 15:
                break
            if index == 3:
                throttle(pawn,245)
            elif index == 2 and station < -.65:
                throttle(pawn,480)
            elif index in (1,5) and station < -.4:
                # The outbound run now accelerates down the tabletop exit.
                # Its back edge approaches at three degrees, the divider head-on.
                gas = .54 if index == 5 else (.58 if offset > 0 else .588)
                command(f"Input.+key Gamepad_RightTriggerAxis {gas}")
            elif index in (1,5) and station < 0:
                command("Input.+key Gamepad_RightTriggerAxis 1.0")
            else:
                command("Input.-key Gamepad_RightTriggerAxis")
        release()
        ue.log(f"J62 edge {index} offset={offset} drift={drift:.2f} cm landing={landing} "
               f"settled={settled} contacts={set(h[0] for h in hits)}")
        assert not hits, hits[:3]
        assert settled and drift < 8 and min(peaks) > 8, (station, drift, peaks)
        if index != 3:
            low, high = (3.,7.5) if index == 2 else (6.,12.)
            assert landing and low < landing < high, (index,landing)
        tool.return_to_editor()
        yield from frames(8)
        tool.undo()
        check_pose(tool,index,(original.translation.x,original.translation.y,original.rotation.rotator().yaw))


def drops(world, tool, index, slow=False):
    pawn, drive = yield from practice(world, tool, index)
    hits, listener = watch(pawn, tool)
    lips = [51., 67.75] if index == 3 else [67.75]
    crest = [False]*len(lips)
    flat = [False]*len(lips)
    high = [0.]*len(lips)
    for _ in range(600):
        yield
        for step in drive.consume_jump_steps():
            x, y = feet(step.position)
            assert abs(y-38.7) < .5 and abs(step.pitch) < 35, (x, y, step.pitch)
            for i, lip in enumerate(lips):
                if -1 < x-lip < .8:
                    crest[i] |= step.position.z > 8
                if -2 < x-lip < 5:
                    high[i] = max(high[i], step.position.z)
                if 1 < x-lip < 6:
                    flat[i] |= step.contacts == 15 and abs(step.position.z) < 1.5
        if feet(pawn.get_actor_location())[0] > lips[-1]+5.8:
            break
        if slow:
            # Reproduce the original chicane test speed at the exposed lip.
            command("Input.+key Gamepad_RightTriggerAxis 1" if
                    pawn.vehicle_movement_component.get_forward_speed() < 165 else "Input.-key Gamepad_RightTriggerAxis")
        else:
            throttle(pawn, 245)
    release()
    ue.log(f"J62 drops {index} slow={slow} rises={crest} settled={flat} peaks_cm={high} hits={hits[:4]}")
    assert all(crest) and all(flat) and max(high) < 20, (crest, flat, high, hits)
    if slow:
        # At low speed the belly may touch the lip. Chaos reports the moving
        # contact manifold within a centimeter. The stricter face and floor
        # traces above measure the static collision directly.
        for name, _, x, y, z in hits:
            assert name == "Carpet doubles" and math.hypot((x-67.75)*CM, z-4.75*2.54) < 1, hits
    else:
        assert not hits, hits
    tool.return_to_editor()
    yield from frames(8)


def run():
    levels.editor_request_begin_play()
    yield from frames(90)
    world = editor.get_game_world()
    tool = game.get_actor_of_class(world, ue.CarpetEditor)
    command("t.OverrideFPS 60")
    if not PRESET:
        check_fitted_rail(tool)
    check_saved(tool)
    yield from frames(12)
    collision(world, tool)
    yield from corner(world, tool, False)
    yield from corner(world, tool, True)
    yield from return_bump(world, tool)
    yield from drops(world, tool, 3)
    yield from drops(world, tool, 4)
    if "-JumpEdges" in args:
        yield from corner(world, tool, False, outside=True)
        yield from drive_edges(world, tool)
    for index in (1, 5):
        yield from practice(world, tool, index)
        tool.return_to_editor()
        yield from frames(8)
    if not PRESET:
        tool.set_approach(4, floor(62, 38.7), 0)
        yield from drops(world, tool, 4, True)
        yield from mounted_collision(world, tool)
    ue.log("JUMP SECTIONS PASSED" + (" REOPEN" if REOPEN else ""))
    levels.editor_request_end_play()
    yield from frames(10)


sequence = run()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("JUMP SECTIONS FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
