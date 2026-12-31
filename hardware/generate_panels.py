#!/usr/bin/env python3
"""Front and back panel for the Hammond 1455T1601 as PCBs (1.6 mm, black). Front side of the PCB = outside of the box.
Horizontal positions come from the placement in generate_pcb.py. Heights are estimates until the board is assembled."""
import os, re
import pcbnew
from pcbnew import F_SilkS, B_SilkS, Edge_Cuts, FromMM
from generate_pcb import P, V, W, HERE

OUT = HERE + '/panels'
PW, PH, R = 164.8, 50.9, 4.5         # Hammond end plate 165 x 51.13, a little play for the PCB tolerance
SX, SZ = 155.52, 43.51               # screw positions
ZTOP = PH / 2 + 13.3                 # panel y of the carrier PCB top, board in the second slot from below
D5 = P['D15'][0] - 1.27


def conn(ref, n):                    # opening for a pluggable terminal block
    return P[ref][0] + 2.54 * (n - 1), 5.08 * (n - 1) + 8.3, -.5, 16

# openings: x centre on the carrier PCB, width, z from, z to (above the carrier PCB top); holes: x, z, diameter; texts: string, x, z, size
FRONT = dict(
    cut=[(P['J1'][0] - 2.5, 15, -.5, 8), (P['U6'][0], 26, 9.2, 19.2), (P['U8'][0] + 6.35, 18, .5, 9)],
    hole=[(P['SW1'][0], 3.4, 7.2), (144.2, 23, 6.5), (P['D16'][0], 3, 5.6), (D5, 2, 3.6)] + [(P['BZ1'][0] + 3.8 + dx, 6 + dz, 1.5) for dx, dz in ((0, 0), (3, 0), (-3, 0), (0, 3), (0, -3))],
    text=[('BATTERY 3S', P['J1'][0] - 2.5, 10, 1.6), ('11.1 V  XT30', P['J1'][0] - 2.5, -3, 1.2), ('POWER', P['SW1'][0], 10.4, 1.6), ('ON', P['SW1'][0] - 6, 3.4, 1.2), ('OFF', P['SW1'][0] + 5.8, 3.4, 1.2), ('USB', P['U6'][0], 21.2, 1.6), ('SD CARD', P['U8'][0] + 6.35, 11, 1.6),
          ('ANTENNA', 144.2, 29, 1.6), ('STATUS', P['D16'][0], 7.3, 1.3), ('CLOCK', D5, 5, 1.3), ('STATIC TEST STAND LOGGER', 79.6, -3.4, 2.2), ('2027  www.steeman.be', 79.6, -7.2, 1.6)])
BW = ((P['J7'][0] + P['J10'][0]) / 2 + 2.54, P['J10'][0] - P['J7'][0] + 5.08 + 8.3, -.5, 16)   # one opening for the four break wire terminals
BACK = dict(
    cut=[conn('J3', 3), conn('J2', 5), BW, conn('J14', 2), conn('J13', 2)], hole=[(P['J5'][0], 10, 18)],
    text=[('PRESSURE', P['J3'][0] + 5.08, 22, 1.6), ('4-20 mA', P['J3'][0] + 5.08, 25, 1.2), ('LOAD CELL', P['J2'][0] + 10.16, 22, 1.6), ('RLC', P['J5'][0], 22, 1.6), ('IGN', P['J13'][0] + 2.54, 24.5, 1.6), ('TAP', P['J13'][0] + 2.54, 22, 1.6),
          ('BREAK WIRES', BW[0], 22, 1.6), ('TEMP', P['J14'][0] + 2.54, 22, 1.6), ('TYPE K', P['J14'][0] + 2.54, 25, 1.2), ('STATIC TEST STAND LOGGER', 79.6, -6.5, 2.2)] +
         [(s, P['J3'][0] + 5.08 * i, 18.2, 1.1) for i, s in enumerate(('+24V', 'SIG', 'SH'))] + [(s, P['J2'][0] + 5.08 * i, 18.2, 1.1) for i, s in enumerate(('E+', 'E-', 'S+', 'S-', 'SH'))] +
         [(s, P[j][0] + 5.08 * i, 18.2, 1.3) for j in ('J13', 'J14') for i, s in enumerate('+-')] +
         [(str(i + 1), P[f'J{7 + i}'][0] + 2.54, 18.4, 1.6) for i in range(4)])


def vents(z1, z2, xs):               # upright cooling slots of 2 mm, too narrow for a finger
    return [(79.6 + s * x, 2, z1, z2) for x in xs for s in (-1, 1)]

LOW = vents(-9, -4.5, [27 + 4 * i for i in range(11)])     # air in, under the carrier PCB, on both sides of the title
FRONT['cut'] += LOW + [v for v in vents(26, 35, [2 + 4 * i for i in range(16)]) if v[0] < 134]   # air out, clear of the antenna
BACK['cut'] += LOW + vents(28, 35, [2 + 4 * i for i in range(17)])


def build(name, d, mirror):
    f = f'{OUT}/{name}.kicad_pcb'
    for e in ('pcb', 'pro', 'prl'):
        if os.path.exists(f'{OUT}/{name}.kicad_{e}'): os.remove(f'{OUT}/{name}.kicad_{e}')
    b = pcbnew.NewBoard(f); X = lambda x: PW / 2 + (W / 2 - x if mirror else x - W / 2)
    def rect(x1, y1, x2, y2, r):
        s = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_RECT); s.SetStart(V(x1, y1)); s.SetEnd(V(x2, y2)); s.SetCornerRadius(FromMM(r)); s.SetLayer(Edge_Cuts); s.SetWidth(FromMM(.1)); b.Add(s)
    def text(s, x, y, size, layer=F_SilkS):
        t = pcbnew.PCB_TEXT(b); t.SetText(s); t.SetPosition(V(x, y)); t.SetTextSize(V(size, size)); t.SetTextThickness(FromMM(max(.15, size * .16))); t.SetLayer(layer); t.SetMirrored(layer == B_SilkS); b.Add(t)
    rect(0, 0, PW, PH, R)
    for x, w, z1, z2 in d['cut']: rect(X(x) - w / 2, ZTOP - z2, X(x) + w / 2, ZTOP - z1, min(1, w / 2 - .05))
    holes = [(X(x), ZTOP - z, dia) for x, z, dia in d['hole']] + [(PW / 2 + i * SX / 2, PH / 2 + j * SZ / 2, 4.2) for i in (-1, 1) for j in (-1, 1)]
    for n, (x, y, dia) in enumerate(holes):
        if dia > 6.3:
            s = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_CIRCLE); s.SetCenter(V(x, y)); s.SetEnd(V(x + dia / 2, y)); s.SetLayer(Edge_Cuts); s.SetWidth(FromMM(.1)); b.Add(s); continue
        fp = pcbnew.FOOTPRINT(b); fp.SetReference(f'H{n + 1}'); fp.Reference().SetVisible(False); fp.Value().SetVisible(False); fp.SetAttributes(pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_EXCLUDE_FROM_POS_FILES | pcbnew.FP_BOARD_ONLY)
        p = pcbnew.PAD(fp); p.SetAttribute(pcbnew.PAD_ATTRIB_NPTH); p.SetLayerSet(pcbnew.PAD.UnplatedHoleMask()); p.SetShape(pcbnew.PAD_SHAPE_CIRCLE); p.SetSize(V(dia, dia)); p.SetDrillSize(V(dia, dia)); fp.Add(p); b.Add(fp); fp.SetPosition(V(x, y))
    for s, x, z, size in d['text']: text(s, X(x), ZTOP - z, size)
    text(f'{name}  rev O  Hammond 1455T1601  INSIDE', PW / 2, PH - 5.5 if mirror else PH - 5.5, 1.2, B_SilkS)
    pcbnew.SaveBoard(f, b)
    t = open(f).read()               # black mask, white text
    st = '(stackup (layer "F.SilkS" (type "Top Silk Screen") (color "White")) (layer "F.Mask" (type "Top Solder Mask") (color "Black") (thickness 0.01)) (layer "F.Cu" (type "copper") (thickness 0.035)) (layer "dielectric 1" (type "core") (thickness 1.51) (material "FR4") (epsilon_r 4.5) (loss_tangent 0.02)) (layer "B.Cu" (type "copper") (thickness 0.035)) (layer "B.Mask" (type "Bottom Solder Mask") (color "Black") (thickness 0.01)) (layer "B.SilkS" (type "Bottom Silk Screen") (color "White")) (copper_finish "None") (dielectric_constraints no))'
    assert '(stackup' not in t; t = re.sub(r'\(setup\b', '(setup ' + st, t, count=1); open(f, 'w').write(t)


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True); build('front_panel', FRONT, True); build('back_panel', BACK, False)
