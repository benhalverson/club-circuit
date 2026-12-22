"""CAD pieces that move independently on the setup board and in the car."""

GEOMETRY_GROUPS = {"Chassis", "Rack", "Outdrive_F", "Outdrive_B"}
for corner in ("FL", "FR", "BL", "BR"):
    groups = ("Arm", "Hub", "Axle", "OuterStud", "Shock", "Rod")
    if corner.startswith("F"):
        groups += ("Caster", "RackStud", "Plate", "PlateStud")
    else:
        groups += ("LinkMount", "Stud", "Nut")
    GEOMETRY_GROUPS.update(f"{group}_{corner}" for group in groups)


def runtime_group(n, k, corner, original):
    """Keep the Blender preview rig intact. Split these occurrences for UE."""
    if n == 64:
        return "Outdrive_" + corner[0]
    if n in (21, 27, 28, 87) or (n in (183, 184) and k in (8, 9)):
        return "Arm_" + corner
    if n == 106 or (n in (185, 186) and k in (1, 2, 3, 5)):
        return "Shock_" + corner
    if n in (107, 188) or (n == 180 and k in (3, 4)) or (n in (185, 186) and k in (4, 6)):
        return "Rod_" + corner
    if n in (98, 108, 109, 111, 112, 113, 182) or (n in (115, 116) and k >= 3):
        return "Axle_" + corner
    if n == 91:
        return "LinkMount_" + corner
    if n in (96, 97) or (n in (183, 184) and k in (6, 7)):
        return "Plate_" + corner
    if n in (183, 184) and k in (1, 2):
        return "Nut_" + corner
    if n == 146:
        if k in (3, 7):
            return "RackStud_" + corner
        if k in (4, 8):
            return "PlateStud_" + corner
        return "Stud_" + corner
    if n == 147 and k != 5:
        return "OuterStud_" + corner
    if n == 145 or (n == 144 and k != 11):
        # Adjustable stacks use instances of the existing 31382 mesh.
        return None
    return original
