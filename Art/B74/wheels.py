"""Procedural 1/10 carpet wheels. All coordinates are millimetres, +X forward, +Y left.

The simulation's nominal tire envelope, including the tops of the carpet pins,
takes priority over free-standing tire diameters. Tread profiles are visual
approximations based on JConcepts 4062 and Schumacher U6891.
"""

from math import cos, sin, tau


def _lathe(section, segments, phase=0):
    """Revolve a closed clockwise (outboard distance, radius) profile."""
    points, faces = [], []
    for i, (out, radius) in enumerate(section):
        for j in range(segments):
            t = tau * j / segments + phase
            points.append((radius * cos(t), out, radius * sin(t)))
            a, b = i * segments, ((i + 1) % len(section)) * segments
            k = (j + 1) % segments
            faces.append((a + j, b + j, b + k, a + k))
    return points, faces


def _tread(front, lod):
    """Build independent molded pins, narrow split ribs and sweeping shoulder lugs."""
    points, faces = [], []

    def row(count, stagger, offset, tip, width, length, kind, yaw=0, lean=0):
        # Ordered cross sections from the embedded root to the contact flat.
        if lod == 2:
            ring = [(1., 0.), (0., 1.), (-1., 0.), (0., -1.)]
            sections = [(31.55, 1.)]
        elif kind == 'pin':
            resolution = 6 if lod == 0 else 4
            ring = [(cos(tau * i / resolution), sin(tau * i / resolution))
                    for i in range(resolution)]
            sections = [(30.70, 1.), (tip, .32)]
            if lod == 0:
                sections.insert(1, (tip - .42, .67))
        else:
            # Trapezoidal paddle, with a chamfer to catch light on close-ups.
            ring = [(1., .68), (-.72, 1.), (-1., -.74), (.87, -1.)]
            sections = [(30.45, 1.), (tip, .61)]
            if lod == 0:
                sections.insert(1, (tip - .20, .76))
        n = len(ring)
        for j in range(count):
            t = tau * (j + stagger) / count
            c, s = cos(t), sin(t)
            start = len(points)
            for k, (radius, scale) in enumerate(sections):
                for a, b in ring:
                    u = width * .5 * a * scale
                    v = length * .5 * b * scale
                    out = offset + u * cos(yaw) - v * sin(yaw) + lean * k / max(1, len(sections) - 1)
                    tangent = v * cos(yaw) + u * sin(yaw)
                    # Wrap each row onto the cylinder so no lug exceeds the tire OD.
                    r = (radius ** 2 - tangent ** 2) ** .5
                    points.append((c * r - s * tangent, out, s * r + c * tangent))
            faces.append(tuple(reversed(range(start, start + n))))
            for k in range(len(sections) - 1):
                v0 = start + k * n
                for i in range(n):
                    a, b = v0 + i, v0 + (i + 1) % n
                    faces.append((a, b, b + n, a + n))
            if lod == 2:
                points.append((c * tip, offset, s * tip))
                for i in range(n):
                    faces.append((start + i, start + (i + 1) % n, len(points) - 1))
            else:
                end = start + n * (len(sections) - 1)
                faces.append(tuple(range(end, end + n)))

    if lod == 2:
        for i in range(6):
            row(24, .5 * (i % 2), (i - 2.5) * (3.85 if front else 5.8),
                32.5, 3.5 if front else 5.2, 5.2, 'pin')
    elif front:
        for sign in (-1, 1):
            for i, offset in enumerate((1.33, 3.67, 6.01)):
                row(56, .5 * (i % 2), sign * offset, 32.5 - .05 * i,
                    1.99, 2.12, 'pin')
            row(44, .5, sign * 8.25, 32.2, 1.37, 2.72, 'bar', sign * .23)
            row(44, 0, sign * 10.07, 31.92, 2.3, 2.15, 'bar', -sign * .32, sign * .35)
    else:
        for sign in (-1, 1):
            for i, offset in enumerate((1.42, 4.17, 6.92, 9.67, 12.42, 15.17)):
                # Alternate pointed center pins with wider lateral paddles.
                bar = i in (1, 4, 5)
                row(48 if i < 5 else 36, .5 * (i % 2), sign * offset,
                    (32.5, 32.5, 32.46, 32.42, 32.28, 31.95)[i],
                    2.15 if bar else 2.45, 2.8 if bar else 2.5,
                    'bar' if bar else 'pin', sign * (.36 if i == 5 else -.12 if bar else 0),
                    sign * .36 if i == 5 else 0)
    return points, faces


def _profiles(half_width, lod):
    """Return independent carcass and white dish profiles with stepped tire beads."""
    w = half_width
    lip = w - .46
    nut = w - 4.28
    if lod == 0:
        # The two sidewall mold lines are part of the profile to avoid depth fighting.
        shoulder = [(w - 3.0, 31.17), (w - 1.98, 31.08), (w - .97, 30.8),
                    (w - .37, 30.4), (w - .11, 30.03), (w - .09, 29.87),
                    (w, 29.78), (w, 29.67), (w - .08, 29.59),
                    (w - .12, 28.89), (w - .08, 28.81), (w - .11, 28.72),
                    (w - .19, 28.63), (w - .31, 28.07), (w - .65, 27.62),
                    (w - 1.46, 27.25)]
        dish = [(-lip, 27.88), (-lip + .48, 27.99), (lip - .34, 27.99),
                (lip + .04, 27.88), (lip + .20, 27.63), (lip + .20, 27.12),
                (lip + .13, 26.88), (lip - .22, 26.74), (lip - .45, 26.59),
                (lip - .52, 26.28), (lip - .50, 25.89), (lip - .39, 25.55),
                (lip - .62, 22.65), (lip - .96, 19.50), (lip - 1.50, 15.0),
                (lip - 2.08, 11.27), (nut + 1.00, 7.41), (nut + .77, 6.42),
                (nut + .54, 6.11), (nut + .20, 5.95), (nut, 5.62), (nut, 2.05),
                (1.95, 2.05), (1.95, 6.91), (2.16, 7.19), (nut - 1.65, 7.19),
                (nut - 1.38, 7.45), (lip - 3.46, 11.54), (lip - 2.31, 20.42),
                (lip - 1.82, 25.5), (lip - 1.99, 26.33), (lip - 2.46, 26.67),
                (-lip + .38, 26.67), (-lip, 26.95)]
    elif lod == 1:
        shoulder = [(w - 2.8, 31.19), (w - .90, 30.81), (w - .13, 30.1),
                    (w, 29.45), (w - .30, 28.13), (w - .82, 27.5)]
        dish = [(-lip, 27.91), (lip, 27.91), (lip + .19, 27.61),
                (lip + .12, 26.93), (lip - .50, 26.38), (lip - .85, 20.5),
                (nut + 1., 7.5), (nut, 5.6), (nut, 2.), (2., 2.), (2., 7.1),
                (nut - 1.45, 7.1), (lip - 1.9, 26.6), (-lip, 26.6)]
    else:
        shoulder = [(w - 2., 31.94 if lod == 2 else 32.50), (w, 30.02), (w - .54, 27.4)]
        dish = [(-lip, 27.90), (lip, 27.90), (lip - .46, 26.47),
                (nut, 4.02), (nut - 1.65, 4.02), (lip - 1.9, 26.65), (-lip, 26.65)]
    return [(-u, r) for u, r in reversed(shoulder)] + shoulder, dish


def _gussets(w):
    """Eight tapered radial supports on the inboard side of the dish."""
    verts, faces = [], []
    section = [(6.91, 2.85), (14., w - 6.82), (26.85, w - 4.13),
               (26.85, w - 2.28), (14., w - 3.09), (6.91, w - 5.48)]
    for i in range(8):
        angle = tau * (i + .5) / 8
        c, s = cos(angle), sin(angle)
        start = len(verts)
        for sign in (-1., 1.):
            for radius, out in section:
                tangent = sign * (.64 - .009 * radius)
                verts.append((radius * c - tangent * s, out, radius * s + tangent * c))
        n = len(section)
        for k in range(n):
            a, b = start + k, start + (k + 1) % n
            faces.append((a, b, b + n, a + n))
        for a, b, c, d in ((0, 1, 4, 5), (1, 2, 3, 4)):
            faces.append(tuple(start + j for j in (d, c, b, a)))
            faces.append(tuple(start + n + j for j in (a, b, c, d)))
    return verts, faces


def _parts(front, lod):
    w = 12.5 if front else 18.
    nut = w - 4.28
    segments = (88, 56, 36, 24)[lod]
    tire, dish = _profiles(w, lod)
    yield 'Carcass', *_lathe(tire, segments), 'Rubber', True
    yield 'Dish', *_lathe(dish, segments), 'Rim', True
    if lod < 3:
        yield 'PinSwag' if front else 'Mezzo', *_tread(front, lod), 'RubberDark', False
    if lod == 0:
        yield 'Gussets', *_gussets(w), 'Rim', False
    if lod == 0 and front:
        for i in (-1, 1):
            ridge = [(i * 7.37 + d, r) for d, r in
                     ((-.17, 31.0), (-.11, 31.82), (.11, 31.82), (.17, 31.0))]
            yield 'Rib' + str(i), *_lathe(ridge, segments), 'RubberDark', True
    if lod <= 1:
        flange = [(nut + d, r) for d, r in ((-.02, 4.72), (.12, 4.93),
                  (.55, 4.93), (.89, 4.36), (.89, 2.02), (-.02, 2.02))]
        yield 'Flange', *_lathe(flange, 24 if lod == 0 else 12), 'BlackMetal', True
        lock = [(nut + d, r) for d, r in ((.76, 4.04), (3.2, 4.04), (3.57, 3.59),
                (3.57, 2.44), (3.26, 2.12), (.76, 2.12))]
        yield 'M4Hex', *_lathe(lock, 6, tau / 12), 'BlackMetal', False
        stub = [(nut + d, r) for d, r in ((-1., 2.04), (3.82, 2.04),
                (4.04, 1.78), (4.04, .39), (3.86, .18), (-1., .18))]
        yield 'SteelAxle', *_lathe(stub, 20 if lod == 0 else 10), 'Steel', True
    else:
        hub = [(nut - 2., 4.76), (nut + 3.8, 4.76), (nut + 3.8, .22), (nut - 2., .22)]
        yield 'Hub', *_lathe(hub, 6), 'BlackMetal', False


def create_wheels(add, lod):
    """Emit a mirrored pair of each wheel. Each group shares one axle pivot."""
    if lod not in (0, 1, 2, 3):
        raise ValueError("Wheel LOD must be between 0 and 3")
    for front, axle, x, y in ((True, 'F', 141.5, 117.15), (False, 'B', -141.5, 104.30)):
        for name, local, faces, material, smooth in _parts(front, lod):
            for sign, corner in ((1, axle + 'L'), (-1, axle + 'R')):
                points = [(x + u, sign * (y + v), 32.5 + h) for u, v, h in local]
                winding = faces if sign == 1 else [f[::-1] for f in faces]
                add('Wheel_' + corner, corner + '_' + name, points, winding, material, smooth)
