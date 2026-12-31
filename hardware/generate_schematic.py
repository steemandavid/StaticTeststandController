#!/usr/bin/env python3
"""Generates hardware/logger/logger.kicad_sch (KiCad 10) from the circuit described below.

Run:  python3 hardware/generate_schematic.py
Coordinates are in units of 2.54 mm. Do not edit the .kicad_sch by hand while this script is in use.
"""
import math, os, re, uuid

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'logger')
SYMDIR = '/usr/share/kicad/symbols'
PROJECT = 'logger'
U = 2.54
OFF = 1  # page margin offset, units
NS = uuid.UUID('6f1c7c1e-52b5-4d0b-9f0e-7e57ab1e0001')
_n = [0]


def uid():
    _n[0] += 1
    return str(uuid.uuid5(NS, str(_n[0])))


ROOT = str(uuid.uuid5(NS, 'root'))


# ---------------------------------------------------------------- s-expressions
def parse(text):
    tok = re.compile(r'"(?:[^"\\]|\\.)*"|[()]|[^\s()]+')
    stack = [[]]
    for t in tok.findall(text):
        if t == '(':
            stack.append([])
        elif t == ')':
            x = stack.pop()
            stack[-1].append(x)
        else:
            stack[-1].append(t)
    return stack[0][0]


def dump(x, ind=0):
    if isinstance(x, str):
        return x
    if all(isinstance(i, str) for i in x):
        return '(' + ' '.join(x) + ')'
    pad = '\n' + '\t' * (ind + 1)
    s = '('
    for i, e in enumerate(x):
        s += e if (isinstance(e, str) and i == 0) else (' ' + e if isinstance(e, str) else pad + dump(e, ind + 1))
    return s + '\n' + '\t' * ind + ')'


def q(s):
    return '"' + str(s).replace('\\', '\\\\').replace('"', '\\"') + '"'


_libs = {}


def lib(name):
    if name not in _libs:
        with open(f'{SYMDIR}/{name}.kicad_sym', encoding='utf8') as f:
            _libs[name] = {s[1].strip('"'): s for s in parse(f.read()) if isinstance(s, list) and s[0] == 'symbol'}
    return _libs[name]


def copy(x):
    return x if isinstance(x, str) else [copy(i) for i in x]


def flat(libname, sym):
    s = copy(lib(libname)[sym])
    ext = [e for e in s if isinstance(e, list) and e[0] == 'extends']
    if ext:
        parent = ext[0][1].strip('"')
        p = flat(libname, parent)
        props = {e[1]: e for e in s if isinstance(e, list) and e[0] == 'property'}
        r = []
        for e in p:
            if isinstance(e, list) and e[0] == 'property' and e[1] in props:
                r.append(props.pop(e[1]))
            elif isinstance(e, list) and e[0] == 'symbol':
                e[1] = q(e[1].strip('"').replace(parent, sym, 1))
                r.append(e)
            else:
                r.append(e)
        r[1] = q(sym)
        return r
    return s


# ---------------------------------------------------------------- own module symbols
CUSTOM = {}


def module(name, left, right, width, ref='U', desc=''):
    """left/right: lists of (number, name, type) or None for a gap. Width in units."""
    n = max(len(left), len(right))
    top = (n - 1) / 2
    top = math.ceil(top)
    h1, h2 = (top + 1) * U, -(n - top) * U
    w = width / 2 * U
    pins = []
    for side, lst in ((-1, left), (1, right)):
        for i, p in enumerate(lst):
            if p is None:
                continue
            num, nm, typ = p
            pins.append(['pin', typ, 'line', ['at', f'{side * (w + U):g}', f'{(top - i) * U:g}', '0' if side < 0 else '180'],
                         ['length', f'{U:g}'],
                         ['name', q(nm), ['effects', ['font', ['size', '1.27', '1.27']]]],
                         ['number', q(num), ['effects', ['font', ['size', '1.0', '1.0']]]]])

    def prop(k, v, y, hide=False):
        p = ['property', q(k), q(v), ['at', '0', f'{y:g}', '0']]
        if hide:
            p.append(['hide', 'yes'])
        return p + [['effects', ['font', ['size', '1.27', '1.27']]]]
    s = ['symbol', q(name), ['pin_names', ['offset', '0.762']], ['exclude_from_sim', 'no'], ['in_bom', 'yes'], ['on_board', 'yes'],
         prop('Reference', ref, h1 + 1.27), prop('Value', name, h2 - 1.27), prop('Footprint', '', 0, True),
         prop('Datasheet', '', 0, True), prop('Description', desc, 0, True),
         ['symbol', q(name + '_0_1'), ['rectangle', ['start', f'{-w:g}', f'{h1:g}'], ['end', f'{w:g}', f'{h2:g}'],
                                       ['stroke', ['width', '0.254'], ['type', 'default']], ['fill', ['type', 'background']]]],
         ['symbol', q(name + '_1_1')] + pins]
    CUSTOM[name] = s


P, PO, PI, B, I, O = 'passive', 'power_out', 'power_in', 'bidirectional', 'input', 'output'
_l = ['3V3', '3V3', 'RST', '4', '5', '6', '7', '15', '16', '17', '18', '8', '3', '46', '9', '10', '11', '12', '13', '14', '5Vin', 'GND']
_r = ['GND', 'TX/43', 'RX/44', '1', '2', '42', '41', '40', '39', '38', '37', '36', '35', '0', '45', '48', '47', '21', '20', '19', 'GND', 'GND']


def _esp(names, first):
    r = []
    for i, n in enumerate(names):
        t = PO if (n == '3V3' and i == 0) else P if n in ('3V3', 'GND', 'RST') else PI if n == '5Vin' else B
        r.append((str(first + i), ('GPIO' + n) if n.isdigit() else n, t))
    return r


module('ESP32-S3-DevKitC-1U_N16R8', _esp(_l, 1), _esp(_r, 23), 12, desc='ESP32-S3 dev board, 44 pins, WROOM-1U N16R8, external antenna')
module('RGB_LED_5mm', [('1', 'B', P), None, None, ('2', 'R', P), None, None, ('4', 'G', P)], [None, None, None, ('3', 'K', P)], 4, ref='D', desc='5 mm RGB LED, common cathode, Luckylight LL-509RGBM2E-002')
module('DIN5_Socket', [], [('1', 'TRIG+', P), ('2', 'COM', P), ('3', 'ARM+', P), ('4', '4', P), ('5', '5', P), ('SH', 'SHELL', P)], 5, ref='J', desc='5-pin DIN socket 180 degrees, female, right angle, on the PCB')
module('ADS1256_Module',
       [('1', '5V', PI), ('2', 'GND', PI), ('3', 'SCLK', I), ('4', 'DIN', I), ('5', 'DOUT', 'tri_state'), ('6', 'DRDY', O), ('7', 'CS', I), ('8', 'RST', I)],
       [(str(9 + i), f'AIN{i}', P) for i in range(8)] + [('17', 'ACOM (8x)', P)], 9,
       desc='ADS1256 24-bit ADC module, 1x8 header and 2x8 analogue header (8x GND)')
module('MicroSD_Module', [('1', '3V3', PI), ('2', 'CS', I), ('3', 'MOSI', I), ('4', 'CLK', I), ('5', 'MISO', O), ('6', 'GND', PI)], [], 7,
       desc='Bare microSD module, 3.3 V only, no regulator')
module('Buck_5V_Module', [('1', 'IN+', PI), ('2', 'IN-', PI)], [('3', 'OUT+', PO), ('4', 'OUT-', P)], 7, desc='Adjustable buck module (LM2596HVS, HW-732), set to 5.0 V')
module('Boost_24V_Module', [('1', 'IN+', PI), ('2', 'IN-', PI)], [('3', 'OUT+', PO), ('4', 'OUT-', P)], 7, desc='Joy-IT SBC-BuckBoost02 buck-boost module, set to 24 V')

# ---------------------------------------------------------------- drawing
body, used, refs, BOM = [], {}, set(), []


def f(v):
    return f'{round(v, 4):g}'


def c_(v):
    return f((v + OFF) * U)


class Sym:
    pass


def place(libid, ref, value, x, y, rot=0, mirror=False, fp='', rpos=None, vpos=None, just=None, board=True, show_value=True, note='', bom=True):
    ln, sn = libid.split(':')
    if libid not in used:
        s = copy(CUSTOM[sn]) if ln == PROJECT else flat(ln, sn)
        s[1] = q(libid)
        used[libid] = s
    s = used[libid]
    o = Sym()
    o.pins = {}
    th = math.radians(rot)
    c, si = round(math.cos(th)), round(math.sin(th))
    for unit in s:
        if isinstance(unit, list) and unit[0] == 'symbol':
            for p in unit:
                if isinstance(p, list) and p[0] == 'pin':
                    at = [e for e in p if isinstance(e, list) and e[0] == 'at'][0]
                    num = [e for e in p if isinstance(e, list) and e[0] == 'number'][0][1].strip('"')
                    px, py = float(at[1]) / U, float(at[2]) / U
                    rx, ry = px * c - py * si, px * si + py * c
                    if mirror:
                        rx = -rx
                    o.pins[num] = (x + rx, y - ry)
    power = ln == 'power'
    if not power:
        assert ref not in refs, ref
    refs.add(ref)
    if rpos is None:
        rpos, vpos = ((1, -.5), (1, .5)) if rot in (0, 180) else ((0, -1.7), (0, -.9))
        just = just or ('left' if rot in (0, 180) else None)

    def prop(k, v, dx, dy, hide=False, j=None):
        e = ['effects', ['font', ['size', '1.27', '1.27']]]
        if j:
            e.append(['justify', j])
        a = '90' if rot in (90, 270) else '0'
        r = ['property', q(k), q(v), ['at', c_(x + dx), c_(y + dy), a]]
        if hide:
            r.append(['hide', 'yes'])
        return r + [e]
    inst = ['symbol', ['lib_id', q(libid)], ['at', c_(x), c_(y), str(rot)]]
    if mirror:
        inst.append(['mirror', 'y'])
    inst += [['unit', '1'], ['exclude_from_sim', 'no'], ['in_bom', 'no' if power or not bom else 'yes'], ['on_board', 'yes' if board else 'no'], ['dnp', 'no'],
             ['uuid', q(uid())], prop('Reference', ref, *rpos, hide=power, j=just),
             prop('Value', value, *vpos, hide=not show_value, j=just), prop('Footprint', fp, 0, 0, True), prop('Datasheet', '', 0, 0, True),
             prop('Description', note, 0, 0, True)]
    for num in o.pins:
        inst.append(['pin', q(num), ['uuid', q(uid())]])
    inst.append(['instances', ['project', q(PROJECT), ['path', q('/' + ROOT), ['reference', q(ref)], ['unit', '1']]]])
    body.append(inst)
    if not power and bom:
        BOM.append((ref, value, fp, note, board))
    return o


_p = [0]


def pwr(name, x, y, rot=0):
    _p[0] += 1
    up = name not in ('GND',)
    vp = (0, -1.45) if up else (0, 1.5)
    if rot == 90:
        vp = (-1.4, 0)
    if rot == 270:
        vp = (1.4, 0)
    return place('power:' + name, f'#PWR{_p[0]:03d}', name, x, y, rot, rpos=(0, 0), vpos=vp, show_value=name != 'GND')


def flag(x, y, rot=0):
    _p[0] += 1
    place('power:PWR_FLAG', f'#FLG{_p[0]:03d}', 'PWR_FLAG', x, y, rot, rpos=(0, 0), vpos=(0, -1.5), show_value=False)


def wire(*pts):
    for a, b in zip(pts, pts[1:]):
        if a == b:
            continue
        assert abs(a[0] - b[0]) < 1e-6 or abs(a[1] - b[1]) < 1e-6, ('diagonal', a, b)
        body.append(['wire', ['pts', ['xy', c_(a[0]), c_(a[1])], ['xy', c_(b[0]), c_(b[1])]],
                     ['stroke', ['width', '0'], ['type', 'default']], ['uuid', q(uid())]])


def dot(x, y):
    body.append(['junction', ['at', c_(x), c_(y)], ['diameter', '0'], ['color', '0', '0', '0', '0'], ['uuid', q(uid())]])


def nc(p):
    body.append(['no_connect', ['at', c_(p[0]), c_(p[1])], ['uuid', q(uid())]])


def gl(net, x, y, side='r', shape='passive'):
    body.append(['global_label', q(net), ['shape', shape], ['at', c_(x), c_(y), '0' if side == 'r' else '180'],
                 ['effects', ['font', ['size', '1.27', '1.27']], ['justify', 'left' if side == 'r' else 'right']], ['uuid', q(uid())]])


def label(net, x, y):
    body.append(['label', q(net), ['at', c_(x), c_(y), '0'], ['effects', ['font', ['size', '1.27', '1.27']], ['justify', 'left', 'bottom']],
                 ['uuid', q(uid())]])


def text(s, x, y, size=1.27, bold=False):
    fnt = ['font', ['size', f(size), f(size)]] + ([['bold', 'yes']] if bold else [])
    body.append(['text', q(s).replace('\n', '\\n'), ['exclude_from_sim', 'no'], ['at', c_(x), c_(y), '0'],
                 ['effects', fnt, ['justify', 'left', 'top']], ['uuid', q(uid())]])


def frame(title, x1, y1, x2, y2, dash=False):
    body.append(['rectangle', ['start', c_(x1), c_(y1)], ['end', c_(x2), c_(y2)],
                 ['stroke', ['width', '0.2'], ['type', 'dash' if dash else 'solid'], ['color', '120', '120', '120', '1']], ['fill', ['type', 'none']], ['uuid', q(uid())]])
    if title:
        text(title, x1 + .5, y1 + .5, 2.0, True)


R_, C_, CP = 'Device:R', 'Device:C', 'Device:C_Polarized'
R08, C08 = 'Resistor_SMD:R_0805_2012Metric', 'Capacitor_SMD:C_0805_2012Metric'
CE = 'Capacitor_THT:CP_Radial_D8.0mm_P3.50mm'
MSTB = 'logger:MSTBA-5.08-{0}P'


def term(n):
    return MSTB.format(n, n)


def gnd_at(p, d=1):
    wire(p, (p[0], p[1] + d))
    pwr('GND', p[0], p[1] + d)


exec(open(os.path.join(HERE, 'circuit.py'), encoding='utf8').read())

# ---------------------------------------------------------------- write files
os.makedirs(OUT, exist_ok=True)
libsyms = ['lib_symbols'] + list(used.values())
sch = ['kicad_sch', ['version', '20250114'], ['generator', q('logger_script')], ['generator_version', q('1.0')], ['uuid', q(ROOT)], ['paper', q('User'), '533.4', '297'],
       ['title_block', ['title', q('Static Test Stand Data Logger')], ['date', q(DATE)], ['rev', q(REV)], ['company', q('David Steeman')],
        ['comment', '1', q('Carrier board for modules. See StaticTeststandController_FSD_v3.1.md')]],
       libsyms] + body + [['sheet_instances', ['path', q('/'), ['page', q('1')]]], ['embedded_fonts', 'no']]
open(f'{OUT}/{PROJECT}.kicad_sch', 'w', encoding='utf8').write(dump(sch) + '\n')
libf = ['kicad_symbol_lib', ['version', '20241209'], ['generator', q('logger_script')], ['generator_version', q('1.0')]] + list(CUSTOM.values())
open(f'{OUT}/{PROJECT}.kicad_sym', 'w', encoding='utf8').write(dump(libf) + '\n')
open(f'{OUT}/sym-lib-table', 'w').write('(sym_lib_table\n\t(version 7)\n\t(lib (name "logger") (type "KiCad") (uri "${KIPRJMOD}/logger.kicad_sym") (options "") (descr "Logger modules"))\n)\n')
if not os.path.exists(f'{OUT}/{PROJECT}.kicad_pro'):
    open(f'{OUT}/{PROJECT}.kicad_pro', 'w').write('{\n  "meta": {"filename": "logger.kicad_pro", "version": 3},\n  "sheets": [["' + ROOT + '", "Root"]]\n}\n')
print(len(BOM), 'parts')
import csv
with open(f'{OUT}/{PROJECT}_bom.csv', 'w', newline='') as fh:
    w = csv.writer(fh); w.writerow(['Reference', 'Value', 'Footprint', 'Note', 'On PCB'])
    w.writerows((a, b, c, d, 'yes' if e else 'no') for a, b, c, d, e in sorted(BOM, key=lambda t: (re.sub(r'\d', '', t[0]), int(re.sub(r'\D', '', t[0])))))
