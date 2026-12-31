#!/usr/bin/env python3
"""Builds the carrier board: footprints, placement, isolated nets, zones, net classes.
usage: generate_pcb.py place   -> logger/logger.kicad_pcb (unrouted) and a Specctra .dsn for freerouting
       generate_pcb.py finish  -> imports the .ses, fills the zones
Run export.sh first. Coordinates in mm, origin top left."""
import json, math, os, re, sys
import pcbnew
import modules3d
from pcbnew import F_Cu, B_Cu, F_SilkS, F_CrtYd, F_Fab, Edge_Cuts, VECTOR2I, FromMM, ToMM

HERE = os.path.dirname(os.path.abspath(__file__)); OUT = HERE + '/logger'
PCB = OUT + '/logger.kicad_pcb'
WORK = os.environ.get('WORK', '/tmp'); DSN, SES = WORK + '/logger.dsn', WORK + '/logger.ses'
# Hammond 1455T1601 with the extrusion sawn to 120 mm: slots 160.48 +/-1.2 apart, board 1 mm shorter than the extrusion. RAIL = side strips without copper or parts
W, H, RAIL = 159.2, 119, 3.2
V = lambda x, y: VECTOR2I(FromMM(x), FromMM(y))

# ------------------------------------------------------------------ module footprints
def rect(fp, x1, y1, x2, y2, layer, w=.12):
    s = pcbnew.PCB_SHAPE(fp, pcbnew.SHAPE_T_RECT); s.SetStart(V(x1, y1)); s.SetEnd(V(x2, y2)); s.SetLayer(layer); s.SetWidth(FromMM(w)); fp.Add(s)

def pad(fp, num, x, y, size, drill, square=False, slot=0, round=False):
    p = pcbnew.PAD(fp); p.SetNumber(str(num)); p.SetAttribute(pcbnew.PAD_ATTRIB_PTH); p.SetLayerSet(pcbnew.PAD.PTHMask())
    p.SetShape(pcbnew.PAD_SHAPE_RECT if square else pcbnew.PAD_SHAPE_OVAL if slot else pcbnew.PAD_SHAPE_CIRCLE)
    p.SetSize(V(size, size + slot)); p.SetDrillSize(V(drill, drill + (0 if round else slot)))
    if slot and not round: p.SetDrillShape(pcbnew.PAD_DRILL_SHAPE_OBLONG)
    p.SetPosition(V(x, y)); fp.Add(p)

def module(name, pads, box, court=None, descr='', pegs=(), silk=None):
    fp = pcbnew.FOOTPRINT(None); fp.SetFPID(pcbnew.LIB_ID('logger', name)); fp.SetLibDescription(descr)
    fp.SetAttributes(pcbnew.FP_THROUGH_HOLE)
    for a in pads: pad(fp, *a[:6], **(a[6] if len(a) > 6 else {}))
    for x, y, d in pegs:
        p = pcbnew.PAD(fp); p.SetAttribute(pcbnew.PAD_ATTRIB_NPTH); p.SetLayerSet(pcbnew.PAD.UnplatedHoleMask()); p.SetShape(pcbnew.PAD_SHAPE_CIRCLE); p.SetSize(V(d, d)); p.SetDrillSize(V(d, d)); p.SetPosition(V(x, y)); fp.Add(p)
    rect(fp, *(silk or box), F_SilkS); rect(fp, *box, F_Fab, .1); 
    for c in court or [box]: rect(fp, *c, F_CrtYd, .05)
    model(fp, name)
    fp.Reference().SetPosition(V((box[0] + box[2]) / 2, (box[1] + box[3]) / 2)); fp.Value().SetPosition(V((box[0] + box[2]) / 2, box[3] + 1)); fp.Value().SetLayer(F_Fab)
    return fp

def model(fp, name):
    m = pcbnew.FP_3DMODEL(); m.m_Filename = '${KIPRJMOD}/models/' + name + '.wrl'; fp.Models().clear(); fp.Models().push_back(m)

def corner(dx, dy):
    return [(1, dx, -dy, 3, 1.6, True), (2, -dx, -dy, 3, 1.6), (3, dx, dy, 3, 1.6), (4, -dx, dy, 3, 1.6)]
HD = (1.7, 1.0)
MODULES = {
    'LM2596HVS_HW732': module('LM2596HVS_HW732', [(1, 9.8, -21.75, 3, 1.6, True), (2, -10.32, -22.28, 3, 1.6), (3, 9.95, 21.9, 3, 1.6), (4, -9.9, 21.9, 3, 1.6)], (-12, -24, 12, 24), descr='LM2596HVS module HW-732, solder on pins'),
    'BuckBoost02': module('BuckBoost02', corner(10.35, 20.95), (-13, -24, 13, 24), descr='Joy-IT SBC-BuckBoost02, solder on pins'),
    'ESP32-S3_44pin': module('ESP32-S3_44pin', [(i + 1, -12.7, -26.67 + 2.54 * i, *HD, i == 0) for i in range(22)] + [(i + 23, 12.7, -26.67 + 2.54 * i, *HD) for i in range(22)],
                             (-14, -28.2, 14, 28.2), [(-14, -28.2, -11.4, 28.2), (11.4, -28.2, 14, 28.2)], descr='ESP32-S3 dev board, 2x22, rows 25.4 mm, on female headers. Antenna end extends 6 mm past pin 1'),
    # 1x8 row has slots: the row distance of 50.3 mm was measured from photos
    'ADS1256_Module': module('ADS1256_Module', [(i + 1, -8.89 + 2.54 * i, -25.15, 1.7, 1.0, i == 0, {'slot': .8}) for i in range(8)] +
                             [(9 + i, -8.89 + 2.54 * i, 27.69, *HD) for i in range(8)] + [(17, -8.89 + 2.54 * i, 25.15, *HD) for i in range(8)],
                             (-17.3, -29.2, 17.3, 29.55), [(-10.3, -27, 10.3, -23.4), (-10.3, 23.8, 10.3, 29.2)], descr='ADS1256 module on female headers, AIN row at the board edge'),
    # Same Sky SDS-50J drawing, top view, front towards +y; front face at y = 12.5
    'DIN5_SDS-50J': module('DIN5_SDS-50J', [(1, 7.5, 0, 2.1, 1.3, True), (2, 0, 0, 2.1, 1.3), (3, -7.5, 0, 2.1, 1.3), (4, 5, -2.5, 2.1, 1.3), (5, -5, -2.5, 2.1, 1.3), ('SH', -2.5, 10, 2, 1.3), ('SH', 2.5, 10, 2, 1.3)],
                           (-10, -4.1, 10, 12.5), descr='5-pin DIN socket 180 degrees, right angle, Same Sky SDS-50J', pegs=[(-7.5, 5, 2.4), (7.5, 5, 2.4)]),
    # E-Switch 100 series drawing, termination M6: origin = support pins at the front of the body, lever towards -y, its axis 3.4 mm above the board.
    # The pin away from the lever is closed: pad 1 on when the lever points to -x. Bushing 7.1 mm, lever 5.1 mm
    'Toggle_100SP1-M6': module('Toggle_100SP1-M6', [(1, 4.7, 12.7, 2.7, 1.85, True), (2, 0, 12.7, 2.7, 1.85), (3, -4.7, 12.7, 2.7, 1.85), ('', -2.54, 0, 2.7, 1.85), ('', 2.54, 0, 2.7, 1.85)],
                               (-6.4, -1.8, 6.4, 14.5), descr='Right angle miniature toggle switch, E-Switch 100SP1T2B4M6QE'),
    'MicroSD_Module': module('MicroSD_Module', [(i + 1, 0, 2.54 * i, *HD, i == 0) for i in range(6)], (-1.3, -2.5, 16.3, 15.2), descr='Bare microSD module, card slot up, card leaves to the right'),
}
# Phoenix MSTBA 2,5/n-G-5,08: body from 2 mm behind to 10 mm in front of the pin row, closed ends 3.54 mm outside the outer pins
for n in (2, 3, 5):
    k = f'MSTBA-5.08-{n}P'; e = 5.08 * (n - 1) + 3.54; MODULES[k] = module(k, [(i + 1, 5.08 * i, 0, 2.4, 1.6, i == 0, {'slot': 1.2, 'round': True}) for i in range(n)], (-3.54, -2, e, 10), silk=(-3.54, 2.1, e, 10), descr=f'Pluggable terminal header, right angle, {n} poles, Phoenix MSTBA 2,5/{n}-G-5,08')
# rotated placement keeps local coordinates

# ------------------------------------------------------------------ placement: ref -> x, y, rotation
# Front half mirrored about the centre line x = CX. Back edge, left to right (also as seen from outside): load cell, pressure, break wires 1-4, temperature, igniter tap, RLC.
CX = W / 2
RX, TAP, TC = 145.9, 126.06, 110.93     # centre of the RLC socket, pin 1 of the igniter tap and of the thermocouple terminal
BWX = [58.12 + 12.56 * i for i in range(4)]   # pin 1 of the break wire terminals, bodies 0.4 mm apart
P = {
    # centre column; ADC a quarter turn, AIN row towards the centre
    'U6': (CX, 28.5, 180), 'J5': (RX, 107.4, 0), 'U7': (32.7, 79.4, 90),
    # converter pair
    'U1': (33, 47, 90), 'U2': (W - 33, 47, 90),
    # front edge: battery, switch, buzzer, status LED | clock LED, SD card, antenna (panel only)
    'J1': (17.5, 12, 0), 'SW1': (31, 2.5, 0), 'BZ1': (42.2, 10, 0), 'D16': (CX - 22, 1.4, 0), 'D15': (CX + 22 + 1.27, 4.1, 180), 'U8': (113.95, 14.8, 90),
    'C25': (CX - 22, 5, 0), 'R33': (CX - 22, 7.8, 0), 'R32': (CX + 22, 7.8, 0),
    # power entry
    'F1': (12.5, 20.2, 0), 'D2': (22, 20.1, 90), 'Q2': (29.5, 21.4, 90), 'D1': (35, 21.4, 90), 'R28': (29.5, 25.4, 0), 'C1': (17, 28.6, 0),
    'R1': (7.5, 24.4, 90), 'R2': (7.5, 28.9, 90), 'C2': (10.5, 28.9, 90), 'C3': (44, 29.2, 0), 'C4': (53, 29, 90),
    'D13': (54.6, 15.4, 90), 'Q1': (58.8, 15.4, 180), 'R24': (62.9, 15.4, 90),
    # 5 V for the ADC
    'U4': (47, 20.8, 0), 'C6': (38.8, 20.8, 90), 'C7': (54.5, 22.2, 90),
    # clock
    'U9': (112, 25.5, 0), 'C23': (112, 21.1, 0), 'C24': (112, 29.9, 0), 'R29': (119, 25.5, 90), 'R30': (121.5, 25.5, 90), 'R31': (124, 25.5, 90), 'BT1': (142.6, 28.75, 90),
    # 24 V loop limiter and load cell supply
    'R3': (69.4, 90, 90), 'U3': (74, 90, 0), 'C5': (78.8, 90, 90), 'C8': (88.4, 90, 90), 'U5': (93, 90, 0), 'C9': (97.7, 90, 90),
    # sensors
    'J2': (7.54, 110.4, 0), 'J3': (37.91, 110.4, 0), 'J4': (90, 65, 0),
    'R10': (CX + 5, 35, 0), 'R11': (CX + 5, 12, 0), 'R12': (CX + 5, 19.5, 0), 'C15': (CX + 5, 52.5, 0),
    # thermocouple converter next to its terminal, so both have the same temperature
    'J14': (TC, 110.4, 0), 'U13': (112.5, 99.3, 90), 'C27': (113.4, 104.4, 0), 'C26': (117, 101.5, 90), 'R34': (107.6, 99.3, 90),
    # launch controller: RLC in the corner, igniter tap next to it
    'U10': (RX + 4.8, 91, 90), 'U11': (RX - 5.2, 91, 90), 'D6': (RX + 4.8, 101, 0), 'D7': (RX - 5.2, 101, 0),
    'R14': (RX - 11.2, 86, 90), 'C17': (RX - 14, 86, 90), 'R13': (149, 80.8, 90), 'C16': (151.8, 80.8, 90),
    'U12': (TAP + 1.4, 97.6, 90), 'D8': (TAP + 1.4, 105, 0), 'D14': (TAP - 2.9, 105.3, 90), 'J13': (TAP, 110.4, 0), 'R15': (TAP - 4.4, 91.4, 90), 'C18': (TAP + 7, 91.4, 90),
}
# input filters next to the AIN row: pressure above, load cell below
for r, (x, y, a) in {'R4': (63, 80.8, 90), 'R5': (70.3, 80.8, 90), 'C10': (66.6, 76, 0), 'C12': (62, 76, 90), 'C11': (71.5, 76, 90), 'D3': (58.5, 76.3, 0), 'D4': (75.3, 76.3, 0)}.items(): P[r] = (x + 8, y, a)
for r, (x, y, a) in {'R8': (89.5, 70.9, 90), 'R9': (86.5, 70.9, 90), 'C14': (83.8, 70.9, 90), 'D5': (80.3, 70.7, 0), 'R6': (81, 66, 90), 'R7': (84, 66, 90), 'C13': (87, 66, 90)}.items(): P[r] = (x - 11.5, y, a)
for x, j, rp, rs, c, d in zip(BWX, ('J7', 'J8', 'J9', 'J10'), ('R16', 'R18', 'R20', 'R22'), ('R17', 'R19', 'R21', 'R23'), ('C19', 'C20', 'C21', 'C22'), ('D9', 'D10', 'D11', 'D12')):
    P[j] = (x, 110.4, 0); x -= 1; P[rp] = (x - 1, 102.1, 90); P[rs] = (x + 1.6, 102.1, 90); P[c] = (x + 4.3, 102.1, 90); P[d] = (x + 8.1, 102.1, 90)

ISO_PARTS = [(RX - 12.6, 88.3, W, H), (TAP - 6.6, 94.2, TAP + 8.4, H)]  # freerouting ignores concave areas
ISO_NETS = ['RLC_TRIG+', 'RLC_COM', 'RLC_ARM+', 'IGN_TAP+', 'IGN_TAP-', 'IGN_LED+']
# hand-routed isolated nets: net, layer, points
SHELL = 'unconnected-(J5-SHELL-PadSH)'
ISO_TRACKS = [
    ('RLC_ARM+', F_Cu, [(122.73, 135.76), (122.35, 141), (121.7, 141.65), (121.7, 147.4)]),
    ('RLC_COM', F_Cu, [(125.27, 135.76), (125.65, 141), (129.2, 144.55), (129.2, 147.4)]),
    ('RLC_TRIG+', F_Cu, [(132.73, 135.76), (132.35, 141), (132.35, 146), (133.75, 147.4), (136.7, 147.4)]),
    ('RLC_COM', F_Cu, [(135.27, 135.76), (135.65, 141), (135.65, 143)]),
    ('RLC_COM', B_Cu, [(135.65, 143), (133.6, 143), (129.2, 147.4)]),
    (SHELL, F_Cu, [(126.7, 157.4), (131.7, 157.4)]),
    ('IGN_LED+', F_Cu, [(146.73, 142.36), (146.35, 145), (145, 143.65), (143.7, 143.65)]),
    ('IGN_TAP+', F_Cu, [(143.7, 146.95), (143.7, 147.5), (146.6, 150.4)]),
    ('IGN_TAP-', F_Cu, [(149.27, 142.36), (149.65, 145), (149.65, 148.37), (151.68, 150.4)]),
]
ISO_VIA = [('RLC_COM', 135.65, 143)]

ISO_TRACKS = [(n, l, [(x + (RX - 129.2 if n.startswith('RLC') or n == SHELL else TAP - 146.6), y - 40) for x, y in p]) for n, l, p in ISO_TRACKS]   # drawn for RLC at (129.2, 147.4), tap at (146.6, 150.4)
ISO_VIA = [(n, x + RX - 129.2, y - 40) for n, x, y in ISO_VIA]

POWER = ['+BATT', '+5V', 'Net-(J1-Pin_2)', 'Net-(SW1-A)', 'Net-(SW1-B)', 'Net-(Q2-D)']
MEDIUM = ['+3V3', '+5VA', '+24V', 'EXC+', 'LOOP+', 'Net-(U3-VO)', 'Net-(BZ1--)']


def project():
    f = OUT + '/logger.kicad_pro'; d = json.load(open(f))
    base = dict(bus_width=12, diff_pair_gap=.25, diff_pair_via_gap=.25, diff_pair_width=.2, line_style=0, microvia_diameter=.3, microvia_drill=.1, pcb_color='rgba(0, 0, 0, 0.000)', schematic_color='rgba(0, 0, 0, 0.000)', wire_width=6)
    cl = lambda n, w, c, vd, vh, p: dict(base, name=n, track_width=w, clearance=c, via_diameter=vd, via_drill=vh, priority=p)
    d['net_settings'] = {'classes': [cl('Default', .25, .2, .7, .35, 2147483647), cl('Power', 1.0, .25, 1.0, .5, 0), cl('Medium', .5, .2, .8, .4, 1), cl('Isolated', .5, .25, .8, .4, 2)],
                         'meta': {'version': 4}, 'net_colors': None, 'netclass_assignments': None,
                         'netclass_patterns': [{'netclass': c, 'pattern': n} for c, l in (('Power', POWER), ('Medium', MEDIUM), ('Isolated', ISO_NETS + ['unconnected-*J5*'])) for n in l]}
    d.setdefault('board', {}).setdefault('design_settings', {})['rules'] = dict(min_clearance=.15, min_track_width=.18, min_via_diameter=.6, min_through_hole_diameter=.3, min_copper_edge_clearance=.4, min_hole_to_hole=.25, min_hole_clearance=.25, min_via_annular_width=.15, min_resolved_spokes=1)
    # connectors stick out over the board edge on purpose
    d['board']['design_settings'].setdefault('rule_severities', {})['silk_edge_clearance'] = 'ignore'
    json.dump(d, open(f, 'w'), indent=2)
    names = ' || '.join(f"A.NetName == '/{n}' || A.NetName == '{n}'" for n in ISO_NETS); namesb = names.replace('A.', 'B.')
    open(OUT + '/logger.kicad_dru', 'w').write(f'(version 1)\n(rule "Launch controller isolation"\n\t(condition "A.NetClass == \'Isolated\' && B.NetClass != \'Isolated\'")\n\t(constraint clearance (min 4mm)))\n')


def netlist():
    t = open(OUT + '/logger.net').read(); comps, nets = {}, {}
    for c in re.split(r'\n\t\t\(comp\n', t)[1:]:
        c = c.split('\n\t\t)')[0]
        ref = re.search(r'\(ref "([^"]+)"', c)[1]; fp = re.search(r'^\t\t\t\(footprint "([^"]*)"', c, re.M); val = re.search(r'\(value "([^"]*)"', c)[1]
        comps[ref] = (fp[1] if fp else '', val, re.search(r'\n\t\t\t\(tstamps "([^"]+)"', c)[1], (re.search(r'\n\t\t\t\(description "([^"]*)"', c) or [0, ''])[1])
    for m in re.finditer(r'\(net\s+\(code "\d+"\)\s+\(name "([^"]*)"\)(.*?)(?=\(net\s+\(code|\Z)', t, re.S):
        for a, b in re.findall(r'\(ref "([^"]+)"\)\s+\(pin "([^"]+)"', m[2]): nets[a, b] = m[1]
    return comps, nets


def text(b, s, x, y, size=1.2, rot=0, just=0, layer=F_SilkS):
    t = pcbnew.PCB_TEXT(b); t.SetText(s); t.SetPosition(V(x, y)); t.SetTextSize(V(size, size)); t.SetTextThickness(FromMM(size * .15)); t.SetLayer(layer); t.SetTextAngleDegrees(rot); t.SetHorizJustify([pcbnew.GR_TEXT_H_ALIGN_CENTER, pcbnew.GR_TEXT_H_ALIGN_LEFT, pcbnew.GR_TEXT_H_ALIGN_RIGHT][just]); b.Add(t)


def track(b, net, layer, pts, w=.5):
    for a, c in zip(pts, pts[1:]):
        t = pcbnew.PCB_TRACK(b); t.SetStart(V(*a)); t.SetEnd(V(*c)); t.SetLayer(layer); t.SetWidth(FromMM(w)); t.SetNet(b.FindNet(net)); t.SetLocked(True); b.Add(t)


def area(b, pts, tracks, name):
    z = pcbnew.ZONE(b); z.SetIsRuleArea(True); z.SetDoNotAllowZoneFills(True); z.SetDoNotAllowTracks(tracks); z.SetDoNotAllowVias(tracks); z.SetDoNotAllowPads(False); z.SetDoNotAllowFootprints(False)
    ls = pcbnew.LSET(); ls.AddLayer(F_Cu); ls.AddLayer(B_Cu); z.SetLayerSet(ls); z.SetZoneName(name)
    z.AddPolygon(pcbnew.VECTOR_VECTOR2I([V(*p) for p in pts])); b.Add(z); return z


def place():
    project(); comps, nets = netlist()
    if os.path.exists(PCB): os.remove(PCB)
    b = pcbnew.NewBoard(PCB)
    for n in sorted(set(nets.values())): b.Add(pcbnew.NETINFO_ITEM(b, n))
    for ref, (fpid, val, uid, desc) in comps.items():
        if not fpid: assert ref in ('J12', 'R26', 'R27'), ref; continue
        lib, name = fpid.split(':')
        fp = pcbnew.FOOTPRINT(MODULES[name]) if lib == 'logger' else pcbnew.FootprintLoad('/usr/share/kicad/footprints/' + lib + '.pretty', name)
        fp.SetFPID(pcbnew.LIB_ID(lib, name)); fp.SetReference(ref); fp.SetValue(val); fp.SetPath(pcbnew.KIID_PATH('/' + uid)); fp.GetField(pcbnew.FIELD_T_DESCRIPTION).SetText(desc)
        if ref in modules3d.EXTRA: model(fp, modules3d.EXTRA[ref])
        b.Add(fp); x, y, r = P[ref]; fp.SetPosition(V(x, y)); fp.SetOrientationDegrees(r)
        fp.Reference().SetTextSize(V(.8, .8)); fp.Reference().SetTextThickness(FromMM(.15))
        for p in fp.Pads():
            if (ref, p.GetNumber()) in nets: p.SetNet(b.FindNet(nets[ref, p.GetNumber()]))
    missing = set(P) - set(comps); assert not missing, missing
    s = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_RECT); s.SetStart(V(0, 0)); s.SetEnd(V(W, H)); s.SetLayer(Edge_Cuts); s.SetWidth(FromMM(.1)); b.Add(s)
    for n, l, pts in ISO_TRACKS: track(b, n, l, pts)
    for n, x, y in ISO_VIA:
        v = pcbnew.PCB_VIA(b); v.SetPosition(V(x, y)); v.SetWidth(FromMM(.8)); v.SetDrill(FromMM(.4)); v.SetNet(b.FindNet(n)); v.SetLocked(True); b.Add(v)
    for l in (F_Cu, B_Cu):
        z = pcbnew.ZONE(b); z.SetLayer(l); z.SetNet(b.FindNet('GND')); z.SetLocalClearance(FromMM(.3)); z.SetMinThickness(FromMM(.25)); z.SetThermalReliefGap(FromMM(.3)); z.SetThermalReliefSpokeWidth(FromMM(.5)); z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
        z.AddPolygon(pcbnew.VECTOR_VECTOR2I([V(RAIL, .5), V(W - RAIL, .5), V(W - RAIL, H - .5), V(RAIL, H - .5)])); b.Add(z)
    silk(b)
    for x1, y1, x2, y2 in ISO_PARTS: area(b, [(x1, y1), (x2, y1), (x2, y2), (x1, y2)], True, 'ISOLATED')
    for n, x in (('RAIL_LEFT', 0), ('RAIL_RIGHT', W - RAIL)): area(b, [(x, 0), (x + RAIL, 0), (x + RAIL, H), (x, H)], True, n)
    for n, y in (('EDGE_FRONT', 0), ('EDGE_BACK', H - .5)): area(b, [(RAIL, y), (W - RAIL, y), (W - RAIL, y + .5), (RAIL, y + .5)], True, n)
    pcbnew.SaveBoard(PCB, b); b = pcbnew.LoadBoard(PCB)
    assert pcbnew.ExportSpecctraDSN(b, DSN)
    # freerouting does not respect the keep-out reliably: give it the 4 mm rule as class clearance too
    t = open(DSN).read(); t, n = re.subn(r'(\(class Isolated.*?\(clearance )[\d.]+', r'\g<1>4050', t, count=1, flags=re.S); assert n == 1; open(DSN, 'w').write(t)
    for z in b.Zones():
        if z.GetZoneName() == 'ISOLATED': z.SetDoNotAllowTracks(False); z.SetDoNotAllowVias(False)
    pcbnew.SaveBoard(PCB, b)
    modules3d.write(OUT + '/models')
    lib = OUT + '/logger.pretty'; os.makedirs(lib, exist_ok=True)
    plug = pcbnew.PCB_IO_MGR.FindPlugin(pcbnew.PCB_IO_MGR.KICAD_SEXP)
    for n, fp in MODULES.items(): plug.FootprintSave(lib, fp)
    open(OUT + '/fp-lib-table', 'w').write('(fp_lib_table\n\t(version 7)\n\t(lib (name "logger") (type "KiCad") (uri "${KIPRJMOD}/logger.pretty") (options "") (descr "Logger modules"))\n)\n')


def silk(b):
    for s, x, y, *k in SILK: text(b, s, x, y, *k)
    art(b, W - 42 - 11 * 1.6, 81, 1.6)


SILK = [('STATIC TEST STAND LOGGER', W - 45, 84.2, 1.6), ('2027  www.steeman.be', W - 42, 86.8, 1.2), ('REV. N', 103, 86.8, 1.0), ('Hammond 1455T1601, cut to 120 mm', 154, 74, .9, 90), ('BATTERY 3S', 17.5, 15.7, 1.0), ('POWER', 31, 18, .9),
        ('FRONT', 107.2, 2, .9), ('BACK', 32.9, 116, 1.0, 90), ('STATUS', 57.6, 10.4, .9), ('CLOCK', 101.6, 10.4, .9),
        ('LM2596HVS: SET TO 5.0 V', 33, 41, 1.4), ('IN', 14.3, 47, 1.2), ('5 V OUT', 51, 47, 1.2), ('BUCKBOOST02: SET TO 24 V', 126.2, 41, 1.4), ('IN', 107.5, 47, 1.2), ('24 V OUT', 144.2, 47, 1.2),
        ('ADS1256', 32.7, 74, 1.4), ('ESP32-S3', CX, 25, 1.4), ('USB', CX, 2.5, 1.2), ('SD CARD', 120.3, 6, 1.2), ('ISOLATED', RX - .2, 96, 1.0, 90),
        ('24 V LOOP, 27 mA', 74, 86, .9), ('LOAD CELL 5 V', 93, 86, .9)]
SILK += [(s, P['J2'][0] + 5.08 * i, 106.8, .9) for i, s in enumerate(('E+', 'E-', 'S+', 'S-', 'SH'))] + [(s, P['J3'][0] + 5.08 * i, 106.8, .9) for i, s in enumerate(('+24V', 'SIG', 'SH'))]
SILK += [('LOAD CELL', P['J2'][0] + 10.16, 104.6, 1.0), ('PRESSURE', P['J3'][0] + 5.08, 104.6, 1.0), ('IGN TAP', TAP + 7.2, 102.3, .9, 90), ('RLC', RX, 102.2, 1.0), ('+', TAP, 106.7, .8), ('-', TAP + 5.6, 106.7, .8), ('TEMP K', 112.5, 92.6, 1.0), ('+', TC, 106.7, .8), ('-', TC + 5.08, 106.7, .8)]
SILK += [(s, 92.2, 65 + 2.54 * i, .8, 0, 1) for i, s in enumerate(('A4', 'A5', 'A6', 'A7', 'GND'))] + [(f'BW{i + 1}', P[f'J{7 + i}'][0] + 2.54, 98.4, 1.0) for i in range(4)]


def art(b, x0, y0, k=1.0, layer=F_SilkS):
    """thrust curve of a static test, 25 x 12 mm at k = 1; x0, y0 = origin of the axes"""
    q = lambda p: V(x0 + k * p[0], y0 + k * p[1])
    def line(*pts, w=.25):
        for a, c in zip(pts, pts[1:]): s = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_SEGMENT); s.SetLayer(layer); s.SetWidth(FromMM(w)); s.SetStart(q(a)); s.SetEnd(q(c)); b.Add(s)
    def poly(*pts): s = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_POLY); s.SetLayer(layer); s.SetWidth(FromMM(.2)); s.SetFilled(True); s.SetPolyPoints(pcbnew.VECTOR_VECTOR2I([q(p) for p in pts])); b.Add(s)
    line((0, -10.4), (0, 0), (22.5, 0), w=.35); poly((-.5, -10.2), (0, -11.4), (.5, -10.2)); poly((22.3, -.5), (23.6, 0), (22.3, .5))
    line((0, 0), (1.3, -.2), (1.9, -7.8), (2.6, -9.1), (3.6, -8.5), (6, -8.9), (10, -9.1), (13.5, -8.5), (15.6, -7.2), (16.6, -3.8), (17.8, -1.4), (19.6, -.3), (21.6, 0), w=.6)
    for x in (4.5, 9, 13.5, 18): line((x, 0), (x, .6), w=.25)
    text(b, 'F', x0 - k * 1.3, y0 - k * 9.8, 1.6, layer=layer); text(b, 't', x0 + k * 23, y0 - k * 1.5, 1.6, layer=layer)


def tidy_refs(b):
    """put each reference where it touches no pad, hole or other text"""
    box = lambda i, m=0: (lambda q: (ToMM(q.GetLeft()) - m, ToMM(q.GetTop()) - m, ToMM(q.GetRight()) + m, ToMM(q.GetBottom()) + m))(i.GetBoundingBox())
    hit = lambda a, c: a[0] < c[2] and c[0] < a[2] and a[1] < c[3] and c[1] < a[3]
    busy = [box(p, .15) for f in b.Footprints() for p in f.Pads()] + [box(d) for d in b.Drawings() if d.GetLayer() == F_SilkS]
    for f in b.Footprints():
        for g in f.GraphicalItems():
            if g.GetLayer() == F_SilkS:
                q = box(g)
                if (q[2] - q[0]) * (q[3] - q[1]) < 30: busy.append(q)
                else: busy += [(q[0], q[1], q[2], q[1] + .2), (q[0], q[3] - .2, q[2], q[3]), (q[0], q[1], q[0] + .2, q[3]), (q[2] - .2, q[1], q[2], q[3])]
    left = []
    for f in sorted(b.Footprints(), key=lambda f: f.GetArea()):
        rf = f.Reference()
        if not rf.IsVisible(): continue
        c = f.GetCourtyard(F_CrtYd).BBox(); l, tp, rr, bt = [ToMM(v) for v in (c.GetLeft(), c.GetTop(), c.GetRight(), c.GetBottom())]; cx, cy = (l + rr) / 2, (tp + bt) / 2
        cand = []
        for d in (.5, .9, 1.4, 2):
            cand += [(cx, tp - d, 0), (cx, bt + d, 0), (l - d, cy, 90), (rr + d, cy, 90)] + [(x, y, a) for s in (-1.2, 1.2) for x, y, a in ((cx + s, tp - d, 0), (cx + s, bt + d, 0), (l - d, cy + s, 90), (rr + d, cy + s, 90))]
        cand = ([(cx, cy, 0), (cx, cy + 5, 0), (cx + 5, cy, 0), (cx, cy - 5, 0)] if (rr - l) > 9 else []) + cand
        for x, y, a in cand:
            rf.SetTextAngleDegrees(a); rf.SetKeepUpright(True); rf.SetPosition(V(x, y)); q = box(rf)
            if q[0] > RAIL and q[1] > .5 and q[2] < W - RAIL and q[3] < H - .5 and not any(hit(q, o) for o in busy): busy.append(q); break
        else: left.append(f.GetReference()); rf.SetVisible(False)
    if left: print('no room for reference:', left)


def iso(b):
    for t in list(b.GetTracks()):
        if t.GetNetname() in ISO_NETS + [SHELL]: b.Delete(t)
    for n, l, pts in ISO_TRACKS: track(b, n, l, pts)
    for n, x, y in ISO_VIA: via(b, n, x, y, .8, .4)


def via(b, n, x, y, d=.7, h=.35):
    v = pcbnew.PCB_VIA(b); v.SetPosition(V(x, y)); v.SetWidth(FromMM(d)); v.SetDrill(FromMM(h)); v.SetNet(b.FindNet(n)); v.SetLocked(True); b.Add(v)


def stitch(b):
    """GND vias on a grid, and next to every GND SMD pad, wherever there is room"""
    items = [(i, i.GetNetname()) for i in list(b.GetTracks()) + [p for f in b.Footprints() for p in f.Pads()]]
    done = []
    def ok(x, y, near):
        if not (RAIL + .6 < x < W - RAIL - .6 and 1.2 < y < H - 1.2) or any(a - 1 < x < c + 1 and e - 1 < y < g + 1 for a, e, c, g in ISO_PARTS): return False
        if any((x - a) ** 2 + (y - c) ** 2 < near ** 2 for a, c in done): return False
        s = pcbnew.SHAPE_CIRCLE(V(x, y), FromMM(.35))
        for i, n in items:
            for l in (F_Cu, B_Cu):
                if i.IsOnLayer(l) and i.GetEffectiveShape(l).Collide(s, FromMM(.28)): return False
        return True
    n = 0
    for f in b.Footprints():
        for p in f.Pads():
            if p.GetNetname() == 'GND' and p.GetAttribute() == pcbnew.PAD_ATTRIB_SMD:
                q = p.GetPosition(); px, py = ToMM(q.x), ToMM(q.y)
                c = sorted(((dx * dx + dy * dy, px + dx, py + dy) for dx in [k * .2 for k in range(-13, 14)] for dy in [k * .2 for k in range(-13, 14)]))
                for _, x, y in c:
                    if ok(x, y, .9):
                        via(b, 'GND', x, y); done.append((x, y)); track(b, 'GND', F_Cu, [(px, py), (x, y)], .4) if clear(b, items, px, py, x, y) else None; n += 1; break
    for i in range(1, int(W / 6)):
        for j in range(int(H / 6)):
            x, y = 3 + 6 * i, 3 + 6 * j
            if ok(x, y, 3): via(b, 'GND', x, y); done.append((x, y)); n += 1
    print(n, 'GND vias')


def clear(b, items, x1, y1, x2, y2):
    s = pcbnew.SHAPE_SEGMENT(V(x1, y1), V(x2, y2), FromMM(.4))
    return not any(n != 'GND' and i.IsOnLayer(F_Cu) and i.GetEffectiveShape(F_Cu).Collide(s, FromMM(.21)) for i, n in items)


def clean(b):
    """remove GND ends that go nowhere (the zones connect GND) and widen the router's 0.15 mm necks"""
    for t in b.GetTracks():
        if t.GetClass() == 'PCB_TRACK' and t.GetWidth() < FromMM(.2): t.SetWidth(FromMM(.2))
        if t.GetClass() == 'PCB_VIA' and t.GetWidth(F_Cu) - t.GetDrillValue() < FromMM(.3): t.SetWidth(t.GetDrillValue() + FromMM(.3))   # the router sometimes mixes via sizes
    while True:
        b.BuildConnectivity(); gnd = [t for t in b.GetTracks() if t.GetNetname() == 'GND']; pads = [p for p in b.GetPads() if p.GetNetname() == 'GND']
        free = lambda t, e: not any(o.m_Uuid != t.m_Uuid and (o.IsOnLayer(t.GetLayer())) and o.HitTest(e) for o in gnd) and not any(p.IsOnLayer(t.GetLayer()) and p.HitTest(e) for p in pads)
        dead = [t for t in gnd if t.GetClass() == 'PCB_TRACK' and (free(t, t.GetStart()) or free(t, t.GetEnd()))]
        if not dead: return
        for t in dead: b.Delete(t)

def finish():
    b = pcbnew.LoadBoard(PCB); assert pcbnew.ImportSpecctraSES(b, SES)
    clean(b); iso(b); stitch(b); tidy_refs(b)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones()); pcbnew.SaveBoard(PCB, b)


if __name__ == '__main__': {'place': place, 'finish': finish}[sys.argv[1]]()
