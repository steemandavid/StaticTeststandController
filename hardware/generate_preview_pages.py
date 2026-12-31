#!/usr/bin/env python3
"""A4 pages (scale 1:1, with rulers) and schematic sections for preview/. Called by export_previews.sh."""
import os, re, subprocess, sys, tempfile
import pcbnew
HERE = os.path.dirname(os.path.abspath(__file__)); OUT = f'{HERE}/preview'; T = tempfile.mkdtemp()
PCB = f'{HERE}/logger/logger.kicad_pcb'; W, H = 159.2, 159
REV = re.search(r"REV\. (\w)'", open(f'{HERE}/generate_pcb.py').read()).group(1)
RED, BLUE, GREY = '#b00000', '#1a4fd0', '#c0c0c0'
run = lambda *a: subprocess.run(a, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

def svg(src, dst):
    """convert with cairosvg (from the python in $PY, kicad's python may not have it); PNG at 400 dpi"""
    code = 'import cairosvg,sys; a,b=sys.argv[1:]; cairosvg.svg2pdf(url=a,write_to=b) if b.endswith("pdf") else cairosvg.svg2png(url=a,write_to=b,output_width=3307,output_height=4677)'
    subprocess.run([os.environ.get('PY', 'python3'), '-c', code, src, dst], check=True)

def plot(pcb, layers, bw=True, color=None):
    """layer plot as an SVG fragment in board millimetres"""
    f = f'{T}/p.svg'; run('kicad-cli', 'pcb', 'export', 'svg', '--mode-single', '--page-size-mode', '0', '--exclude-drawing-sheet', *(['--black-and-white'] if bw else []), '-l', layers, '-o', f, pcb)
    s = open(f).read(); s = s[s.index('>', s.index('<svg')) + 1:s.rindex('</svg>')]
    s = re.sub(r'<(title|desc)>.*?</\1>', '', s, flags=re.S)
    return re.sub('#000000', color, s) if color else s

def text(x, y, s, size=3, color='#000', anchor='middle', bold=False, rot=0):
    s = str(s).replace('&', '&amp;').replace('<', '&lt;')
    return f'<text x="{x:.2f}" y="{y:.2f}" font-family="DejaVu Sans" font-size="{size}" fill="{color}" text-anchor="{anchor}" {"font-weight=\"bold\"" if bold else ""} transform="rotate({rot} {x:.2f} {y:.2f})">{s}</text>'
def line(x1, y1, x2, y2, w=.15, c='#000', extra=''): return f'<line x1="{x1:.3f}" y1="{y1:.3f}" x2="{x2:.3f}" y2="{y2:.3f}" stroke="{c}" stroke-width="{w}" {extra}/>'
def ruler(x, y, n, up=False):
    o = [line(x, y, x, y - n) if up else line(x, y, x + n, y)]
    for i in range(n + 1):
        l = 5 if i % 10 == 0 else 3.5 if i % 5 == 0 else 2.2
        o.append(line(x, y - i, x + l, y - i, .12) if up else line(x + i, y, x + i, y - l, .12))
        if i % 10 == 0: o.append(text(x - 1.2, y - i + .9, i, 2.6, anchor='end') if up else text(x + i, y + 3.2, i, 2.6))
    return ''.join(o)
def dim(x1, y1, x2, y2, label, c=RED):
    v = abs(x1 - x2) < .01; o = [line(x1, y1, x2, y2, .2, c)]
    for (x, y), d in (((x1, y1), 1), ((x2, y2), -1)):
        o.append(f'<path d="M{x} {y} ' + (f'l-.6 {2 * d} h1.2 z' if v else f'l{2 * d} -.6 v1.2 z') + f'" fill="{c}"/>')
    mx, my = (x1 + x2) / 2, (y1 + y2) / 2; w = len(label) * 1.75 + 1
    o.append(f'<rect x="{mx - w / 2}" y="{my - 1.6}" width="{w}" height="3.2" fill="#fff"/>' + text(mx, my + 1, label, 2.8, c)); return ''.join(o)

PAGES = []
def page(name, title, sub, body, caption='', check=f'de print {W:.1f} x {H} mm'.replace('.', ','), pdf=True):
    o = [f'<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="210mm" height="297mm" viewBox="0 0 210 297"><rect width="210" height="297" fill="#fff"/>',
         text(12, 13, f'Static Test Stand Logger rev {REV}: {title}', 5.2, anchor='start', bold=True), text(12, 19, sub, 3, '#444', 'start'), body, text(X0 + W / 2, 224, caption, 3.8, bold=True),
         ruler(15, 245, 180), ruler(195, 205, 150, True),
         text(105, 260, 'Schaal 1:1. Print op A4 staand, "ware grootte" of 100 % (niet "passend maken").', 3.2, bold=True),
         text(105, 266, f'Controle met een meetlat: de liggende schaallat moet 180 mm zijn, de staande 150 mm, en {check}.', 3), '</svg>']
    f = f'{T}/{name}.svg'; open(f, 'w').write(''.join(o)); svg(f, f'{OUT}/{name}.png')
    if pdf: svg(f, f'{T}/{name}.pdf'); PAGES.append(f'{T}/{name}.pdf')
X0, Y0 = 16, 46
at = lambda s, x=X0, y=Y0: f'<g transform="translate({x} {y})">{s}</g>'
mirror = lambda s: at(f'<g transform="translate({W} 0) scale(-1 1)">{s}</g>')

os.makedirs(OUT, exist_ok=True)
b = pcbnew.LoadBoard(PCB); mm = pcbnew.ToMM
front = plot(PCB, 'F.Mask,F.Silkscreen,Edge.Cuts')
page('01-print-voorkant', 'print, voorkant', 'Bovenaan: frontpaneel (accu, schakelaar, USB, SD). Onderaan: achterpaneel (sensoren, RLC). Pads zwart, opdruk zoals op de print.', at(front), 'VOORKANT (onderdelenzijde)')
page('02-print-achterkant', 'print, achterkant', 'Gezien van onderaf. Er staan geen onderdelen op deze kant.', mirror(plot(PCB, 'B.Mask,B.Silkscreen,Edge.Cuts')), 'ACHTERKANT (soldeerzijde)')

# dimensions
box = {}
for f in b.GetFootprints():
    if f.GetReference().startswith('TP'): continue
    r = [mm(v) for v in (lambda q: (q.GetLeft(), q.GetTop(), q.GetRight(), q.GetBottom()))(f.GetCourtyard(pcbnew.F_CrtYd).BBox() if f.GetCourtyard(pcbnew.F_CrtYd).OutlineCount() else f.GetBoundingBox(False))]
    box[f.GetReference()] = r
o = [f'<g opacity=".35">{front}</g>', dim(0, -13, W, -13, '159,2'), dim(W + 7, 0, W + 7, H, '159'), line(0, -14.5, 0, 0, .1, RED), line(W, -14.5, W, 0, .1, RED), line(W, 0, W + 8.5, 0, .1, RED), line(W, H, W + 8.5, H, .1, RED)]
for x in (3.2, W - 3.2): o.append(line(x, 0, x, H, .25, '#d07000', 'stroke-dasharray="2 1.5"'))
fp = {f.GetReference(): f for f in b.GetFootprints()}
def padmid(ref): xs = [mm(p.GetPosition().x) for p in fp[ref].Pads() if p.GetNumber()]; return (min(xs) + max(xs)) / 2
for ref in ('J1', 'SW1', 'D16', 'U6', 'D15', 'U8'):
    x = padmid(ref); o += [line(x, -1, x, -5, .2, RED), text(x, -6, f'{x:.1f}'.replace('.', ','), 2.6, RED)]
for ref in ('J2', 'J3', 'J7', 'J8', 'J9', 'J10', 'J14', 'J13', 'J5'):
    x = padmid(ref); o += [line(x, H + 1, x, H + 4, .2, RED), text(x, H + 6.8, f'{x:.1f}'.replace('.', ','), 2.6, RED)]
o += [text(-2, -6, 'midden:', 2.4, RED, 'end'), text(-2, H + 6.8, 'midden:', 2.4, RED, 'end')]
for ref in ('U1', 'U2', 'U6', 'U7', 'U8'):
    g = [i.GetBoundingBox() for i in fp[ref].GraphicalItems() if i.GetLayer() == pcbnew.F_Fab and i.GetClass() == 'PCB_SHAPE']
    l, t, r, d = min(mm(i.GetLeft()) for i in g) + .05, min(mm(i.GetTop()) for i in g) + .05, max(mm(i.GetRight()) for i in g) - .05, max(mm(i.GetBottom()) for i in g) - .05
    n = {'U1': 'LM2596HVS', 'U2': 'BuckBoost02', 'U6': 'ESP32-S3', 'U7': 'ADS1256', 'U8': 'microSD'}[ref]; box[ref] = [l, t, r, d]
    o += [f'<rect x="{l}" y="{t}" width="{r - l}" height="{d - t}" fill="none" stroke="{BLUE}" stroke-width=".35"/>', f'<rect x="{(l + r) / 2 - 11}" y="{(t + d) / 2 - (4 if ref in ("U1", "U2") else 7)}" width="22" height="{8 if ref in ("U1", "U2") else 11}" fill="#fff"/>' if ref != 'U8' else f'<rect x=\"{l + 1}\" y=\"{t + 4}\" width=\"{r - l - 2}\" height=\"9\" fill=\"#fff\"/>', text((l + r) / 2, (t + d) / 2 - .4, n, 2.6, BLUE, bold=True), text((l + r) / 2, (t + d) / 2 + 3, f'{r - l:.1f} x {d - t:.1f}'.replace('.', ','), 2.4, BLUE)]
page('06-maattekening', 'maattekening', 'Rood: maten en midden van de aansluitingen. Oranje: 3,2 mm rand voor de gleuf van de kast. Blauw: modules. In mm.', at(''.join(o)))

# parts
o = [plot(PCB, 'F.Mask', color=GREY), plot(PCB, 'Edge.Cuts')]
for ref, (l, t, r, d) in box.items():
    w, h = r - l, d - t; rot = -90 if h > w * 1.6 and w < 6 else 0; size = min(3.2, max(1.3, (max(w, h) if rot else w) / (len(ref) * .9)))
    o.append(f'<rect x="{l:.2f}" y="{t:.2f}" width="{w:.2f}" height="{h:.2f}" fill="none" stroke="#999" stroke-width=".1"/>')
    x, y = (l + r) / 2, (t + d) / 2; o.append(text(x + (size * .36 if rot else 0), y + (0 if rot else size * .36), ref, round(size, 2), '#0030a0', bold=True, rot=rot))
page('07-onderdelen', 'onderdelen met nummers', 'SMD-onderdelen: logger/logger_parts_lcsc.csv. Zelf te solderen: fab/farnell_bom.csv. Alle onderdelen zitten op de voorkant.', at(''.join(o)), 'VOORKANT (onderdelenzijde)')
page('08-koper-voorkant', 'koper, voorkant', 'De lege zones rond de RLC-bus en de ontstekeraansluiting zijn de isolatie van 4 mm.', at(plot(PCB, 'F.Cu,Edge.Cuts', False)), 'VOORKANT', pdf=False)
page('09-koper-achterkant', 'koper, achterkant', 'Gezien van onderaf.', mirror(plot(PCB, 'B.Cu,Edge.Cuts', False)), 'ACHTERKANT', pdf=False)
pn = []
for i, (n, cap) in enumerate((('front', 'FRONTPLAAT'), ('back', 'ACHTERPLAAT'))):
    y = 30 + 63 * i; bb = pcbnew.LoadBoard(f'{HERE}/panels/{n}_panel.kicad_pcb').GetBoardEdgesBoundingBox()
    pn += [at(plot(f'{HERE}/panels/{n}_panel.kicad_pcb', 'F.Silkscreen,F.Mask,Edge.Cuts'), 16 - mm(bb.GetLeft()), y - mm(bb.GetTop())), text(16 + mm(bb.GetWidth()) / 2, y + 56.5, cap, 3.4, bold=True)]
page('16-panelen-op-schaal', 'front- en achterplaat', 'Gezien van buitenaf. De hoogte van de openingen is geschat: meet de gebouwde print voor je de platen bestelt.', ''.join(pn), check='elke plaat 164,8 x 50,9 mm')
run('pdfunite', *PAGES, f'{OUT}/print-op-schaal-A4.pdf')

# schematic: whole sheet and sections. Section corners are the frame() values in circuit.py: 1 unit = 2.54 mm, shifted by 1 unit
run('pdftoppm', '-r', '400', '-png', '-singlefile', f'{HERE}/logger/logger_schematic.pdf', f'{T}/s'); run('convert', f'{T}/s.png', '-resize', '50%', f'{OUT}/17-schema-volledig.png')
for name, x1, y1, x2, y2 in (('18-schema-voeding', 4, 4, 80, 41), ('19-schema-krachtsensor', 4, 43, 80, 70), ('20-schema-druksensor', 4, 72, 80, 90), ('21-schema-esp32', 82, 4, 123, 34), ('22-schema-adc', 82, 36, 123, 60),
                             ('23-schema-sd-klok', 82, 62, 123, 91.5), ('24-schema-rlc', 125, 4, 159, 60), ('25-schema-breekdraden', 125, 62, 159, 97), ('26-schema-buzzer-led', 4, 92, 48, 110.5), ('27-schema-ontsteker', 49.5, 92, 91.5, 110.5), ('28-schema-temperatuur', 93, 92, 116, 110.5), ('29-schema-testpunten', 161, 4, 204, 62)):
    k = 40; m = 16; run('convert', f'{T}/s.png', '-crop', f'{int((x2 - x1) * k + 2 * m)}x{int((y2 - y1) * k + 2 * m)}+{int((x1 + 1) * k - m)}+{int((y1 + 1) * k - m)}', '+repage', f'{OUT}/{name}.png')
run('rm', '-r', T)
