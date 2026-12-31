"""Simple 3D bodies of the modules, for the pictures only. Heights are estimates (module on 8.5 mm female header).
Body = (kind, colour, x1, y1, z1, x2, y2, z2) in footprint coordinates (mm, y down, z up from the PCB top).
kind 'b' = box, 'c' = cylinder standing in the box."""
import math, os
BLK, BLU, GRN, YEL, SIL, WHT, GLD, RED, PBL, ORA = (.08, .08, .09), (.05, .15, .5), (.05, .4, .2), (.95, .75, .1), (.75, .76, .78), (.92, .92, .92), (.85, .68, .25), (.75, .1, .08), (.1, .3, .75), (.9, .6, .1)
PIN = lambda x, y, z=8: ('b', GLD, x - .4, y - .4, -2, x + .4, y + .4, z)
cap = lambda x, y, d, z, h: [('c', SIL, x - d / 2, y - d / 2, z, x + d / 2, y + d / 2, z + h), ('b', BLK, x - d / 2, y - d / 2, z, x + d / 2, y + d / 2, z + 1)]
Z = 11.0   # underside of a module on a female header
MODELS = {
    'ESP32-S3_44pin': [('b', BLK, s * 12.7 - 1.27, -27.9, 0, s * 12.7 + 1.27, 27.9, 8.5) for s in (-1, 1)] + [('b', BLK, s * 12.7 - 1.27, -27.9, 8.5, s * 12.7 + 1.27, 27.9, Z) for s in (-1, 1)] +
        [('b', (.03, .04, .08), -14, -28.2, Z, 14, 28.2, Z + 1.6), ('b', (.03, .04, .08), -9, -34.2, Z + 1.6, 9, -8.7, Z + 2.4), ('b', SIL, -7.9, -27.5, Z + 2.4, 7.9, -10, Z + 4.6)] +
        [('b', SIL, x - 4.5, 22.1, Z + 1.6, x + 4.5, 29.4, Z + 4.8) for x in (-5.5, 5.5)] + [('b', BLK, x - 3.3, 29.35, Z + 2.2, x + 3.3, 29.5, Z + 4.2) for x in (-5.5, 5.5)] +
        [('b', WHT, -8, 8, Z + 1.6, -3, 13, Z + 3.2), ('b', BLK, 4, -5, Z + 1.6, 8, -1, Z + 3.5), ('b', BLK, 4, 1, Z + 1.6, 8, 5, Z + 3.5), ('c', GLD, 4.8, -29.5, Z + 2.4, 7.8, -26.5, Z + 4.4)],
    'ADS1256_Module': [('b', BLK, -10.2, -26.4, 0, 10.2, -23.9, Z), ('b', BLK, -10.2, 23.9, 0, 10.2, 29, Z), ('b', ORA, -17.3, -29.2, Z, 17.3, 29.5, Z + 1.6), ('b', BLK, -4, -9, Z + 1.6, 2, 1, Z + 3.4),
        ('b', SIL, 9, -11, Z + 1.6, 14, 0, Z + 5), ('b', BLK, -14, -3, Z + 1.6, -9, 2, Z + 3.2), ('b', WHT, -9, 14, Z + 1.6, 10, 18, Z + 2.2)],
    'LM2596HVS_HW732': [PIN(x, y, 6.6) for x, y in ((9.8, -21.75), (-10.32, -22.28), (9.95, 21.9), (-9.9, 21.9))] + [('b', GRN, -12, -24, 5, 12, 24, 6.6), ('b', BLK, -9, -11, 6.6, 1, -1, 11), ('b', BLK, -10, 1, 6.6, 2, 13, 14),
        ('b', PBL, 6.5, -13, 6.6, 11.5, -3, 16.6), ('b', PBL, 6.5, 8, 6.6, 11.5, 18, 16.6)] + cap(-1, -17, 10, 6.6, 10.5) + cap(-4, 18, 8, 6.6, 10.5),
    'BuckBoost02': [PIN(s * 10.35, t * 20.95, 6.6) for s in (-1, 1) for t in (-1, 1)] + [('b', GRN, -13, -24, 5, 13, 24, 6.6), ('b', BLK, 0, -10, 6.6, 11, 2, 13), ('b', PBL, -12.5, 3, 6.6, -7.5, 13, 16.6), ('b', BLK, -2, 4, 6.6, 7, 13, 11)] + cap(0, -17, 10, 6.6, 10.5) + cap(0, 18, 10, 6.6, 10.5),
    'DIN5_SDS-50J': [('b', BLK, -10, 10.7, 0, 10, 12.5, 21.1), ('b', BLK, -9.5, -3.3, 0, 9.5, 10.7, 18), ('y', SIL, -7, 12.5, 3, 7, 12.7, 17), ('y', (.02, .02, .02), -6.2, 12.6, 3.8, 6.2, 12.8, 16.2), ('b', BLK, -1, 12.6, 14.6, 1, 13, 17)] +
        [('y', GLD, x - .8, 12.7, z - .8, x + .8, 12.95, z + .8) for x, z in ((3.5, 10), (0, 6.5), (-3.5, 10), (2.5, 7.5), (-2.5, 7.5))],
    'Toggle_100SP1-M6': [('b', RED, -6.35, .25, .1, 6.35, 9.1, 6.9), ('b', SIL, -6.35, -.25, 0, 6.35, .25, 6.9), ('y', SIL, -3.15, -7.35, .28, 3.15, -.25, 6.58), ('t', SIL, -1.45, -12.4, 1.98, 1.45, -6.5, 4.88)] +
        [('b', SIL, x - .4, y - .6, -2, x + .4, y + .6, 3.4 if y else 1) for x, y in ((-4.7, 12.7), (0, 12.7), (4.7, 12.7), (-2.54, 0), (2.54, 0))] + [('b', SIL, x - .4, 9, 2.8, x + .4, 13.1, 4) for x in (-4.7, 0, 4.7)],
    'MicroSD_Module': [('b', BLK, -1.27, -1.27, 0, 1.27, 13.97, 2.5), ('b', BLU, -1.3, -2.5, 2.5, 16.3, 15.2, 3.7), ('b', SIL, 3.5, -.8, 3.7, 16.3, 13.6, 5.4), ('b', BLK, 12, .8, 4.2, 24.3, 11.8, 4.9)],
    'XT30': [('b', YEL, -7.7, -13.15, 0, 2.7, -4, 6), ('b', BLK, -6.7, -13.2, 1, 1.7, -13.1, 5), ('b', GLD, -5.9, -13, 2, -4.1, 0, 4), ('b', GLD, -.9, -13, 2, .9, 0, 4), ('b', GLD, -5.9, -1, -2, -4.1, 1, 4), ('b', GLD, -.9, -1, -2, .9, 1, 4)],
    'CR2032': [('b', BLK, -2.15, -3, 1, 6, 3, 6), ('c', BLK, 3.85, -11.4, 1, 26.65, 11.4, 5), ('c', SIL, 5.2, -10, 5, 25.2, 10, 5.6), ('b', SIL, -1.5, -1.3, 5.6, 17, 1.3, 6.3)],
    'LED5_RGB_Horizontal': [('y', WHT, -2.93, -4.5, 0, 2.93, -3.5, 5.86), ('y', WHT, -2.5, -10.2, .43, 2.5, -4.5, 5.43), ('y', WHT, -1.9, -12.15, 1.03, 1.9, -10.2, 4.83)] +
        [('b', SIL, -3.81 + 2.54 * i - .25, -.25, -2, -3.81 + 2.54 * i + .25, .25, 3.2) for i in range(4)] + [('b', SIL, -3.81 + 2.54 * i - .25, -2.5, 2.7, -3.81 + 2.54 * i + .25, .25, 3.2) for i in range(4)] + [('b', SIL, -3.9, -3.5, 2.7, 3.9, -2.4, 3.2)],
    'LED3_RED': [('b', RED, -.25, 1.27, .5, 2.8, 5.6, 3.5), ('b', RED, .1, 5.6, .9, 2.45, 6.6, 3.1), ('b', SIL, -.25, -.25, -2, .25, 1.3, 2.2), ('b', SIL, 2.29, -.25, -2, 2.79, 1.3, 2.2)],
}
for _n in (2, 3, 5):
    _g = (.1, .5, .2)
    _e = 5.08 * (_n - 1) + 3.54
    MODELS[f'MSTBA-5.08-{_n}P'] = [('b', _g, -3.54, -2, 0, _e, 1, 8.6), ('b', _g, -3.54, 1, 0, _e, 10, 1.2), ('b', _g, -3.54, 1, 7.4, _e, 10, 8.6), ('b', _g, -3.54, 1, 1.2, -2.6, 10, 7.4), ('b', _g, _e - .94, 1, 1.2, _e, 10, 7.4)] + \
        [('b', SIL, 5.08 * i - .5, 1, 3.7, 5.08 * i + .5, 8.5, 4.7) for i in range(_n)] + [('b', SIL, 5.08 * i - .5, -.5, -3, 5.08 * i + .5, .5, 0) for i in range(_n)]
EXTRA = {'J1': 'XT30', 'BT1': 'CR2032', 'D15': 'LED3_RED'}   # KiCad has no 3D model for these


def faces(b):
    k, c, x1, y1, z1, x2, y2, z2 = b
    if k in 'yt':   # cylinder along y; t = toggle lever, tilted to -x
        n = 36; a = [i * math.pi / 18 for i in range(n)]; p = [((x1 + x2) / 2 + (x2 - x1) / 2 * math.cos(t), (z1 + z2) / 2 + (z2 - z1) / 2 * math.sin(t)) for t in a]
        pts = [(x, -y1, z) for x, z in p] + [(x, -y2, z) for x, z in p]
        if k == 't': pts = [(x - (y - 3) * .21 if y > 3 else x, y, z) for x, y, z in pts]
        return pts, [list(range(n - 1, -1, -1)), list(range(n, 2 * n))] + [[i, (i + 1) % n, (i + 1) % n + n, i + n] for i in range(n)]
    ring = [(x1, y1), (x2, y1), (x2, y2), (x1, y2)] if k == 'b' else [((x1 + x2) / 2 + (x2 - x1) / 2 * math.cos(a), (y1 + y2) / 2 + (y2 - y1) / 2 * math.sin(a)) for a in [i * math.pi / 18 for i in range(36)]]
    ring = [(x, -y) for x, y in ring]; n = len(ring)
    pts = [(x, y, z1) for x, y in ring] + [(x, y, z2) for x, y in ring]
    # ring runs clockwise seen from above
    return pts, [list(range(n)), list(range(2 * n - 1, n - 1, -1))] + [[i, i + n, (i + 1) % n + n, (i + 1) % n] for i in range(n)]


def write(folder):
    os.makedirs(folder, exist_ok=True)
    for name, bodies in MODELS.items():
        out = ['#VRML V2.0 utf8']
        for b in bodies:
            p, f = faces(b); c = ' '.join(f'{v:.2f}' for v in b[1])
            out.append(f'Shape {{ appearance Appearance {{ material Material {{ diffuseColor {c} specularColor .2 .2 .2 shininess .3 }} }} geometry IndexedFaceSet {{ solid FALSE coord Coordinate {{ point [' +
                       ', '.join(' '.join(f'{v / 2.54:.4f}' for v in q) for q in p) + '] } coordIndex [' + ', '.join(' '.join(map(str, g)) + ' -1' if 0 else ', '.join(map(str, g)) + ', -1' for g in f) + '] } }')
        open(f'{folder}/{name}.wrl', 'w').write('\n'.join(out) + '\n')
