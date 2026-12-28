"""Nor-Cal preparation and measured-board experiments for the B74.2."""

from itertools import product, zip_longest
from math import isfinite

FRONT_BARS = ("1.3", "1.4", "1.5", "1.6", "1.7", "1.8", "1.9", "2", "2.1")
HEX_WIDTHS = ("4.5", "5", "5.5", "6", "6.5", "7")
AXLE_HEIGHTS = ("0", "1", "2", "3")
TIRE_PREP = {"Front sidewall glue": "On", "Rear sidewall glue": "Off"}
BLINKY = {"Boost °": "0", "Turbo °": "0"}
ESC_NAME = "Hobbywing XeRun XR10 Pro G3X Stock Spec"
ESC_MANUAL = "https://www.hobbywing.com/en/uploads/file/20241106/c7d3c7445c6c46a653755be1f5e0b710.pdf"
ESC_DEFAULTS = {"Max brake %": "100", "Drag brake %": "0", "Punch %": "100", "Response ms": "0"}
ESC_TRIALS = {
    "Max brake %": ("85", "70", "100", "95", "80", "90", "60"),
    "Drag brake %": ("3", "6", "0", "1", "2", "4", "8"),
    "Punch %": ("80", "60", "100", "40", "90", "95"),
    "Response ms": ("5", "10", "0", "20", "30"),
}
CORNERS = ("FL", "FR", "RL", "RR")


def norcal_prep(board):
    """Keep preparation and electronic timing fixed on controls and contenders."""
    required = {k: v for k, v in (TIRE_PREP | BLINKY).items() if k in board and board[k] != v}
    # The unmeasured bar already uses the 1.7 mm reference in B74Geometry.
    bar = board.get("Front bar mm")
    if bar == "?" or (bar not in (None, "N/A") and float(bar) <= 0):
        required["Front bar mm"] = "1.7"
    # The live Flysky channel saturates at full travel. The board also
    # allows local-input overtravel, which the USB radio cannot reproduce.
    for key in ("Left EPA %", "Right EPA %"):
        if key in board and float(board[key]) > 100:
            required[key] = "100"
    if board.get("ESC model") == "Hobbywing (unknown)":
        required["ESC model"] = ESC_NAME
        if not board.get("ESC reference") and "ESC reference" in board:
            required["ESC reference"] = "HWA30112620"
    return required


def starting_edits(board, setup):
    """Retime legacy targets with fitted hardware and zero electronic timing."""
    locked = {"Wind T", "ESC model", "ESC reference", *TIRE_PREP, *BLINKY}
    edits = {k: v for k, v in setup.items() if k not in locked}
    if "Front bar mm" in edits:
        value = edits["Front bar mm"]
        if value == "?" or value not in FRONT_BARS or value == board.get("Front bar mm"):
            del edits["Front bar mm"]
    for key in ("Left EPA %", "Right EPA %"):
        if key in edits and not 0 <= float(edits[key]) <= 100:
            del edits[key]
    for corner in CORNERS:
        key = corner + " Hex mm"
        if key in edits and edits[key] not in HEX_WIDTHS:
            del edits[key]
    return edits


def snapshot_edit(key, value):
    """Translate the two legacy front stud labels into serialized board fields."""
    if key[:2] in ("FL", "FR"):
        if key[2:] == " Inner stack mm":
            return key[:2] + " spacers", value
        if key[2:] == " Row 0 = top":
            return key[:2] + " hole", str(int(value) + 1)
    return key, value


def pair(axle, field, value):
    return {f"{axle}{side} {field}": str(value) for side in ("L", "R")}


def _both_ends(board, field):
    return all(f"{c} {field}" in board for c in CORNERS)


def hex_grid():
    for front, rear in product(HEX_WIDTHS, repeat=2):
        yield pair("F", "Hex mm", front) | pair("R", "Hex mm", rear)


def axle_grid(board, setup, match_height=True):
    """Sweep both insert orientations. Compensate ride height with the board solver."""
    for front, rear in product(reversed(AXLE_HEIGHTS), repeat=2):
        edits = {}
        for axle, value in (("Front", front), ("Rear", rear)):
            keys = pair(axle[0], "Axle height", value)
            edits.update(keys)
            gain = [float(value) - float(setup.get(k, board[k])) for k in keys]
            if match_height and gain[0] == gain[1]:
                key = axle + " height delta mm"
                adjustment = float(setup.get(key, 0)) + gain[0]
                if isfinite(adjustment) and gain[0]:
                    edits[key] = f"{adjustment:g}"
        yield edits


def pill_grid(board, full=False):
    """Arm-block grid coordinates, mirrored by the board on left and right."""
    for step in (1, -1, 2, -2):
        for axis in ("up", "out"):
            for block in "ABCD":
                keys = pair("F" if block in "AB" else "R", f"{block} {axis}", step)
                if keys.keys() <= board.keys():
                    yield keys
    if full:
        # Traverse both coordinates of each individual insert and the paired
        # changes that alter pin width, height, kick-up, toe and anti-squat.
        for block in "ABCD":
            axle = "F" if block in "AB" else "R"
            for out, up in product(range(-2, 3), repeat=2):
                edit = pair(axle, block + " out", out) | pair(axle, block + " up", up)
                if edit.keys() <= board.keys():
                    yield edit
        for axle, ends in (("F", "AB"), ("R", "CD")):
            for axis, step, sign in product(("out", "up"), (1, -1, 2, -2), (1, -1)):
                edit = pair(axle, ends[0] + " " + axis, step) | pair(axle, ends[1] + " " + axis, step*sign)
                if edit.keys() <= board.keys():
                    yield edit


def esc_grid(board):
    for values in zip_longest(*ESC_TRIALS.values()):
        for key, value in zip(ESC_TRIALS, values):
            if value is not None and key in board and board[key] != "N/A":
                yield {key: value}


def screening(board, setup):
    """Fixed-guide screens. Alternate the families to cover short budgets too."""
    groups = {
        "hex": hex_grid() if _both_ends(board, "Hex mm") else (),
        "axle": axle_grid(board, setup) if _both_ends(board, "Axle height") else (),
        "pills": pill_grid(board),
        "esc": esc_grid(board),
    }
    for row in zip_longest(*groups.values()):
        for label, edits in zip(groups, row):
            if edits is not None:
                yield label, setup | edits
