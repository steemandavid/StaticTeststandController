#!/usr/bin/env python3
"""JLCPCB production files in fab/: gerbers and drill (zip), BOM and placement (CPL) of the SMD parts; gerbers of both panels. Checks that fab/farnell_bom.csv has every hand-soldered part.
Run after generate_pcb.py finish, generate_panels.py and lcsc_parts.py."""
import collections, csv, math, os, shutil, subprocess, zipfile
import pcbnew
HERE = os.path.dirname(os.path.abspath(__file__)); PCB = f'{HERE}/logger/logger.kicad_pcb'; OUT = f'{HERE}/fab'
# JLCPCB places parts with its own footprints. Differences from KiCad, found by comparing the pads of each LCSC part
# with this board: extra rotation, and origin offset in the footprint (mm)
ROT = {'SOT-23': (180, 0, 0), 'SOT-89-3': (180, -.59, 0), 'TO-252-2': (0, -1.56, 0), 'LED_Xinglight_XL-4020RGBC-2812B_4x2mm_P0.85mm': (180, 0, .3), 'SOIC-8_3.9x4.9mm_P1.27mm': (270, 0, 0)}

run = lambda *a: subprocess.run(('kicad-cli', 'pcb') + a, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def gerbers(pcb, name):              # farnell_bom.csv in the same folder is written by hand
    t = OUT + '/gerbers'; shutil.rmtree(t, ignore_errors=True); os.makedirs(t)
    run('export', 'gerbers', '--layers', 'F.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts', '--subtract-soldermask', '--no-x2', '-o', t + '/', pcb)
    run('export', 'drill', '--format', 'excellon', '--excellon-separate-th', '--excellon-units', 'mm', '-o', t + '/', pcb)
    with zipfile.ZipFile(f'{OUT}/{name}_gerbers.zip', 'w', zipfile.ZIP_DEFLATED) as z:
        for f in sorted(os.listdir(t)):
            if not f.endswith('.gbrjob'): z.write(f'{t}/{f}', f)
    shutil.rmtree(t)
gerbers(PCB, 'logger')
for n in ('front_panel', 'back_panel'): gerbers(f'{HERE}/panels/{n}.kicad_pcb', n)

lcsc = {}
for r in csv.DictReader(open(f'{HERE}/logger/logger_parts_lcsc.csv')):
    for ref in r['References'].split(): lcsc[ref] = r
farnell = {ref for r in csv.DictReader(open(f'{OUT}/farnell_bom.csv')) for ref in r['Reference'].split(', ')}
b = pcbnew.LoadBoard(PCB); smd, hand, cpl = collections.OrderedDict(), [], []
key = lambda f: (f.GetReference().rstrip('0123456789'), int(f.GetReference().lstrip('ABCDEFGHIJKLMNOPQRSTUVWXYZ')))
for f in sorted(b.GetFootprints(), key=key):
    ref, name = f.GetReference(), str(f.GetFPID().GetLibItemName()); part = lcsc.get(ref)
    if name in ('ESP32-S3_44pin', 'ADS1256_Module', 'MicroSD_Module', 'LM2596HVS_HW732', 'BuckBoost02', 'TestPoint'): continue
    if any(p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH for p in f.Pads()): hand.append(ref); assert ref in farnell, ref; continue
    assert part, ref
    rot, dx, dy = ROT.get(name, (0, 0, 0)); a = math.radians(f.GetOrientationDegrees()); p = f.GetPosition()
    x = pcbnew.ToMM(p.x) + dx * math.cos(a) + dy * math.sin(a); y = pcbnew.ToMM(p.y) - dx * math.sin(a) + dy * math.cos(a)
    cpl.append((ref, f'{x:.3f}mm', f'{-y:.3f}mm', 'Bottom' if f.IsFlipped() else 'Top', round((f.GetOrientationDegrees() + rot) % 360)))
    smd.setdefault(part['LCSC'], (f.GetValue(), [], part['Package']))[1].append(ref)
def table(name, head, rows):
    with open(f'{OUT}/{name}', 'w', newline='') as fh: w = csv.writer(fh); w.writerow(head); w.writerows(rows)
table('logger_bom_jlcpcb.csv', ['Comment', 'Designator', 'Footprint', 'LCSC Part #'], [(v, ','.join(r), p, c) for c, (v, r, p) in smd.items()])
table('logger_cpl_jlcpcb.csv', ['Designator', 'Mid X', 'Mid Y', 'Layer', 'Rotation'], cpl)
ext = [c for c, (v, r, p) in smd.items() if lcsc[r[0]]['Library'] != 'basic']
print(f'{len(cpl)} SMD parts, {len(smd)} part numbers of which {len(ext)} extended; {len(hand)} soldered by hand')
