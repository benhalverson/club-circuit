"""Run with -CarpetTest -BoardFixture in offscreen PIE."""
import math
import traceback
import unreal as ue

editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
game = ue.GameplayStatics


def frames(count):
    for _ in range(count):
        yield


def command(value):
    ue.SystemLibrary.execute_console_command(editor.get_game_world(), value)


def verify_meshes(car, island=False):
    meshes = {part.get_name(): part for part in car.get_components_by_class(ue.StaticMeshComponent)}
    parts = {key: part.get_world_transform() for key, part in meshes.items()}
    assert meshes["B74_Spacer"].get_instance_count() == (4 if island else 13)
    basis = car.mesh.get_socket_transform("Chassis")

    def point(name, ref):
        return parts["B74_"+name].transform_location(ref)

    def attached(a, b, ref, other=None):
        gap = (point(a, ref)-point(b, ref if other is None else other)).length()*10
        assert gap < .1, (a, b, gap)

    def cad(right, forward, height):
        return ue.Vector((forward-172.565)*.1, right*.1, (height+8.5)*.1)

    # The cups, studs, axles and hub are separate imported meshes. Compare
    # their sockets after applying the live component transforms.
    for tag, inner, outer, rack, plate in (
            ("FL", -23.75, -88.25, (-28.25, 286.49), -94.67),
            ("FR", 23.68, 87.94, (27.84, 287.17), 94.36)):
        attached("Tie_"+tag, "RackStud_"+tag, cad(*rack, 21.75))
        attached("Tie_"+tag, "PlateStud_"+tag, cad(plate, 295.95, 30.79))
        ball = cad(plate, 295.95, 30.79)
        axis = ue.Vector(-.30573, 0, 1)
        height = .1 if tag == "FR" and not island else 0.
        attached("PlateStud_"+tag, "Plate_"+tag, ball, ball+axis*(height/axis.length()))
        attached("Link_"+tag, "Stud_"+tag, cad(inner, 300.83, 31.09))
        attached("Link_"+tag, "OuterStud_"+tag, cad(outer, 304.43, 42.06))
    # Use each occurrence from B74_cad.npz. The left and right CVA pins
    # and rear cup centers in the export are not exact mirror images.
    for tag, side, drive, joint in (
            ("FL", -1, (-26.5932, 316.0012, 21.8389), (-100.5093, 314.0517, 24.7717)),
            ("FR", 1, (26.2845, 316.0012, 21.8389), (100.2007, 314.0517, 24.7717)),
            ("BL", -1, (-26.7299, 25.9346, 19), (-92.4321, 30.5507, 23.2316)),
            ("BR", 1, (26.6931, 25.9346, 19), (92.4075, 30.3743, 23.2317))):
        front = tag.startswith("F")
        attached("Shaft_"+tag, "Outdrive_"+tag[0], cad(*drive))
        attached("Shaft_"+tag, "Axle_"+tag, cad(*joint))
        center = ue.Vector(14.15, 11.715*side, 3.25) if front else ue.Vector(-14.15, 10.43*side, 3.25)
        offset = 0 if island else {"FR": 4, "BL": 3}.get(tag, 0)
        delta = point("Wheel_"+tag, center)-point("Axle_"+tag, center)
        assert abs(delta.length()*10-offset) < .1, (tag, delta)
        if front:
            continue
        if tag == "BL":
            inner, outer = cad(-22.5234, 33.3346, 22.8013), cad(-87.573, 29.6581, 41.3206)
            hinge, lower = cad(-22.247, 26.518, 7.613), cad(-95.1086, 31.0608, 12.7379)
            pin = ue.Vector(.99796, .05358, .03485)
        else:
            inner, outer = cad(22.5029, 33.3346, 22.8013), cad(87.5461, 29.4941, 41.3207)
            hinge, lower = cad(22.213, 26.518, 7.613), cad(95.0853, 30.8777, 12.738)
            pin = ue.Vector(.99809, -.05103, .03485)
        attached("Link_"+tag, "Stud_"+tag, inner)
        attached("Link_"+tag, "OuterStud_"+tag, outer)
        seat = lower-pin*(.1/pin.length()) if island else lower
        attached("Arm_"+tag, "Hub_"+tag, seat, lower)
        if island:
            attached("Wheel_"+tag, "Hub_"+tag, center)
            attached("OuterStud_"+tag, "LinkMount_"+tag, outer)
            # A 1 mm shim and opposing C/D inserts install the whole rigid
            # arm. Both ends of its pin must stay on the board markers.
            pin = pin*(1./pin.length())
            fitted = pin+ue.Vector(0, side*.05, .05)
            for end in (-2., 2.):
                actual = basis.inverse_transform_location(point("Arm_"+tag, hinge+pin*end))
                marker = hinge+ue.Vector(.1, 0, 0)+fitted*(end/fitted.length())
                assert (actual-marker).length() < .01, (tag, actual, marker)
            continue
        expected = -side
        pose = parts["B74_Wheel_"+tag]
        origin = basis.inverse_transform_location(pose.transform_location(ue.Vector()))
        axis = basis.inverse_transform_location(pose.transform_location(ue.Vector(0, 1, 0)))-origin
        assert abs(math.degrees(math.atan2(-axis.x, axis.y))-expected) < .01, (tag, axis)


def check():
    assert "-CarpetTest" in ue.SystemLibrary.get_command_line()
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
    assert "-BoardFixture" in ue.SystemLibrary.get_command_line()
    slots = ("B74BoardTest", "B74BoardTest_GeometryA", "B74BoardTest_GeometryB")
    for slot in slots:
        game.delete_game_in_slot(slot, 0)
    command("t.OverrideFPS 60")
    assert tool.new_layout("Geometry", ue.Vector2D(85, 40), 8)
    tool.add_center(ue.Vector2D(-1000, 0))
    tool.add_center(ue.Vector2D(1000, 0))
    tool.place_start(ue.Vector2D(0, 0), 0)
    assert tool.open_board()
    assert tool.change_power("Plate offset mm", "-2")
    assert tool.close_board(True)
    yield from frames(40)
    drive = game.get_player_pawn(world, 0).get_component_by_class(ue.BuggyDrive)
    command("Input.+key Gamepad_LeftX -1")
    yield from frames(20)
    lock = drive.steering_telemetry()
    ue.log(f"Reduced steering travel {list(lock)}")
    assert lock[1] < lock[2] < -5 and not lock[6] and lock[7], lock
    command("Input.-key Gamepad_LeftX")
    yield from frames(20)
    assert abs(drive.steering_telemetry()[2]) < .01
    tool.return_to_editor()
    yield from frames(5)
    assert tool.open_board() and tool.preview_geometry(False)
    original = list(tool.board_readings())
    assert not tool.package_set(3, 0, True)
    assert tool.change_board(0, 0, 6, .5, False)
    assert all(abs(v-.5) < .005 for v in tool.board_readings()[28:30])
    assert not tool.change_board(0, 0, 6, 90, False)
    assert tool.preview_geometry(False)
    assert tool.package_set(6, 0, True)
    assert not tool.change_power("FL A up", "3")
    assert not tool.change_power("RL Outer hole", "1.5")
    assert not tool.change_power("Front diff height", "1")
    changes = {"FL A up": "1", "FL Inner stack mm": "1", "FR Hex mm": "9",
               "RL Hex mm": "9", "RL C up": "2", "RL D up": "-2",
               "Front bar mm": "0", "Rear arm ID": "#92298", "RL Outer face": "Reverse",
               "RL Link mount mm": "1", "Front arm drop mm": "0.5", "Rear tower lift mm": "0.5",
               "Front axle type": "DCV", "Rear diff height": "2", "FR Rack stack mm": "2",
               "FR Plate stack mm": "1", "RL Axle height": "2", "RL Inner stack mm": "1",
               "RL Toe trim °": "1", "RR Toe trim °": "1"}
    for key, value in changes.items():
        assert tool.change_power(key, value), key
    yield from frames(10)
    edited = list(tool.board_readings())
    assert edited[2] != original[2] and edited[25] == 1
    assert tool.package_set(6, 1, True)
    assert tool.change_power("Rear shock Oil wt", "40")
    assert tool.package_set(6, 0, False)
    assert tool.power_value("Rear shock Oil wt") == "40"
    assert tool.power_value("RL Toe trim °") == "0"
    assert tool.power_value("RL Link mount mm") == "2"
    assert tool.power_value("Front arm drop mm") == "0"
    assert tool.board_readings()[25] == 0
    assert tool.package_set(6, 1, False)
    assert tool.power_value("Rear shock Oil wt") == "40"
    assert tool.close_board(True)
    yield from frames(60)
    car = game.get_player_pawn(world, 0)
    wheels = car.vehicle_movement_component.get_editor_property("wheels")
    angles = [w.get_steer_angle() for w in wheels]
    ue.log(f"Geometry wheel angles {angles}")
    assert abs(angles[2]-1) < .01 and abs(angles[3]+1) < .01, angles
    verify_meshes(car)
    start = car.get_actor_location()
    command("Input.+key W")
    yield from frames(30)
    command("Input.-key W")
    assert (car.get_actor_location()-start).length() > 5
    tool.return_to_editor()
    yield from frames(5)
    assert tool.open_board()
    for key, value in changes.items():
        assert tool.power_value(key) == value, key
    reopened = list(tool.board_readings())
    for i in range(4):
        assert reopened[6*i:6*i+4] == edited[6*i:6*i+4]
    assert reopened[24:] == edited[24:]
    assert tool.preview_geometry(True)
    assert tool.power_value("Plate ID") == "#92376 FT +2"
    assert tool.power_value("Front bar mm") == "1.7"
    assert tool.power_value("Rear bar mm") == "1.9"
    assert tool.power_value("RL C up") == "2"
    assert tool.power_value("RL Toe trim °") == "1"
    assert tool.power_value("Rear shock Oil wt") == "40"
    island = list(tool.board_readings())
    for i in range(4):
        assert island[6*i:6*i+2] == edited[6*i:6*i+2]
    assert all(abs(v) < .005 for v in island[28:30])
    assert tool.power_value("RL Link mount mm") == "0"
    assert tool.power_value("RL Outer stack mm") == "2"
    assert tool.match_island_alignment()
    island = list(tool.board_readings())
    ue.log(f"Island height, camber and toe {[(island[i*6+2], island[i*6+3], island[28+i]) for i in range(4)]}")
    for i in range(4):
        assert abs(island[6*i+2]-11) < .005 and abs(island[6*i+3]+2) < .005
    assert all(abs(v) < .005 for v in island[28:30])
    assert tool.power_value("RL Toe trim °") == "1"
    yield from frames(15)
    if "-GeometryCapture" in ue.SystemLibrary.get_command_line():
        command("Shot ShowUI")
        yield from frames(8)
    assert tool.close_board(True)
    yield from frames(100)
    car = game.get_player_pawn(world, 0)
    drive = car.get_component_by_class(ue.BuggyDrive)
    verify_meshes(car, island=True)
    base = car.mesh.get_socket_transform("Chassis")
    heights = [10*base.transform_location(ue.Vector(x, y, .85)).z
               for x in (14.15, -14.15) for y in (-3.2, 3.2)]
    angles = [wheel.get_steer_angle() for wheel in car.vehicle_movement_component.get_editor_property("wheels")]
    ue.log(f"Island on carpet heights {heights} and wheel angles {angles}")
    assert all(abs(value-11) < .5 for value in heights), heights
    assert all(abs(value) < .25 for value in angles[:2]), angles
    start = car.get_actor_location()
    command("Input.+key Gamepad_RightTriggerAxis 0.3")
    for steer in (.25, -.25, -.25, .25):
        command(f"Input.+key Gamepad_LeftX {steer}")
        yield from frames(12)
        assert not drive.steering_telemetry()[6]
        verify_meshes(car, island=True)
    command("Input.-key Gamepad_LeftX")
    command("Input.-key Gamepad_RightTriggerAxis")
    assert (car.get_actor_location()-start).length() > 5
    tool.return_to_editor()
    yield from frames(5)
    assert tool.open_board()
    settled = list(tool.board_readings())
    assert settled[28:] == island[28:]
    for i in range(4):
        assert settled[6*i:6*i+4] == island[6*i:6*i+4]
    assert tool.preview_geometry(False)
    assert tool.power_value("Front bar mm") == "?"
    assert tool.close_board(False)
    for slot in slots:
        game.delete_game_in_slot(slot, 0)
    command("t.OverrideFPS 0")
    levels.editor_request_end_play()
    while levels.is_in_play_in_editor():
        yield
    ue.log("B74 GEOMETRY PASSED")


sequence = check()


def tick(delta):
    try:
        next(sequence)
        return
    except StopIteration:
        pass
    except Exception:
        ue.log_error("B74 GEOMETRY FAILED\n" + traceback.format_exc())
    ue.unregister_slate_post_tick_callback(handle)
    ue.EditorPythonScripting.set_keep_python_script_alive(False)
    ue.SystemLibrary.quit_editor()


handle = ue.register_slate_post_tick_callback(tick)
ue.EditorPythonScripting.set_keep_python_script_alive(True)
