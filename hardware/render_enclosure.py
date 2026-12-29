#!/usr/bin/env python3
"""Pictures of the board in the Hammond 1455T1601. Needs pyvista, trimesh, shapely, mapbox_earcut.
usage: render_enclosure.py <folder with board.glb, front.glb, back.glb> (see export_previews.sh)
Scene: x as on the PCB, y = towards the front, z = up from the PCB top. The enclosure is simplified from the Hammond drawing."""
import os, sys
import numpy as np, trimesh, pyvista as pv
from shapely.geometry import box, Polygon
from shapely.ops import unary_union
import modules3d as M

SRC, HERE = sys.argv[1], os.path.dirname(os.path.abspath(__file__))
W, H, PW, PH, ZT = 159.2, 159, 164.8, 50.9, 50.9 / 2 + 13.3
CX, CZ = W / 2, 13.3                          # centre line of the box
GAP = 2.3                                      # board edge to inside of the panel
pv.OFF_SCREEN = True


def glb(name, f):
    """meshes per colour, points mapped by f(x, depth, height)"""
    s = trimesh.load(f'{SRC}/{name}.glb'); by = {}
    for g in s.dump():
        c = tuple(int(v) for v in g.visual.material.baseColorFactor)[:3]
        by.setdefault(c, []).append(trimesh.Trimesh(g.vertices * 1000, g.faces, process=False))
    out = []
    for c, l in by.items():
        t = trimesh.util.concatenate(l); p = t.vertices; t = trimesh.Trimesh(np.column_stack(f(p[:, 0], p[:, 2], p[:, 1])), t.faces, process=False); out.append((c, pv.wrap(t)))
    return out


def solid(pts, faces):
    return pv.PolyData(np.array(pts, float), np.hstack([[len(f)] + f for f in faces]))


def modules():
    import re
    out = []; src = open(HERE + '/logger/logger.kicad_pcb').read()
    for fp in re.split(r'\n\t\(footprint ', src)[1:]:
        m = re.search(r'/models/([^"]+)\.wrl', fp)
        if not m or m[1] not in M.MODELS: continue
        a = re.search(r'\n\t\t\(at (\S+) (\S+?)(?: (\S+?))?\)', fp); x0, y0, r = float(a[1]), float(a[2]), np.radians(float(a[3] or 0)); c, s = np.cos(r), np.sin(r)
        for b in M.MODELS[m[1]]:
            p, f = M.faces(b); out.append((tuple(int(255 * v) for v in b[1]), solid([(x0 + x * c - y * s, -y0 + x * s + y * c, z) for x, y, z in p], f)))
    return out


def extrude(poly, y1, y2):
    t = trimesh.creation.extrude_polygon(poly, y2 - y1); p = t.vertices
    t = trimesh.Trimesh(np.column_stack([CX + p[:, 0], y1 + p[:, 2], CZ + p[:, 1]]), t.faces, process=False)
    return pv.wrap(t).compute_normals(split_vertices=True, feature_angle=30)


rr = lambda w, h, r: box(-w / 2 + r, -h / 2 + r, w / 2 - r, h / 2 - r).buffer(r)
inner = rr(160.48, 46.98, 1)
ribs = [box(s * 80.24 - 2.5 * (s > 0), z, s * 80.24 + 2.5 * (s < 0), z + 1.5) for s in (-1, 1) for z in [-18.4 + 2 + 3.5 * i for i in range(10)]]
profile = unary_union([rr(165, 51.5, 4.1).difference(inner)] + ribs)
bez_a, bez_b, bez_c = (rr(169.5, 55.6, 6).difference(q) for q in (rr(165.1, 51.6, 4.1), rr(161, 46.6, 3), rr(165.1, 51.3, 4.1)))


def cyl(c, d, r, h): return pv.Cylinder(center=c, direction=d, radius=r, height=h, resolution=48)


def panel_parts(dy=0):
    y = GAP + 1.6 + dy; s, k = (190, 192, 196), (25, 25, 28); X = 146
    return [(s, cyl((42, y + 1, 23), (0, 1, 0), 5, 2)), (s, cyl((42, y + 4, 23), (0, 1, 0), 3, 8)), (s, cyl((42, y + 12, 25), (0, 1, .25), 1.4, 11)), ((30, 90, 180), pv.Box((36, 48, y - 13, y - 2, 18, 28))),
            ((212, 175, 60), cyl((X, y + 3, 23), (0, 1, 0), 3.1, 7)), ((212, 175, 60), cyl((X, y - 4, 23), (0, 1, 0), 3.1, 5)), (k, cyl((X, y + 10, 23), (0, 1, 0), 4.8, 9)), (k, cyl((X, y + 13, 68), (0, 0, 1), 4.3, 92))]


def screws(dy_f=0, dy_b=0):
    return [((205, 207, 210), cyl((CX + i * 77.76, y, CZ + j * 21.755), (0, 1, 0), 3, 1.4)) for i in (-1, 1) for j in (-1, 1) for y in (GAP + 2.2 + dy_f, -H - GAP - 2.2 - dy_b)]


front = lambda dy=0: glb('front', lambda a, d, h: (CX + PW / 2 - a, GAP + h + dy, ZT - d))
back = lambda dy=0: glb('back', lambda a, d, h: (CX - PW / 2 + a, -H - GAP - h - dy, ZT - d))
BOARD = glb('board', lambda a, d, h: (a, -d, h - 1.6)) + modules()
ALU, DARK = (176, 180, 186), (38, 38, 42)


def shot(name, cam, parts, focus=(CX, -H / 2, 8), angle=24):
    p = pv.Plotter(off_screen=True, window_size=(2000, 1350), lighting='none'); p.set_background('#8f949c', top='#eef0f3')
    for c, m, *o in parts:
        n = m if 'Normals' in m.point_data else m.compute_normals(split_vertices=True, feature_angle=30)
        p.add_mesh(n, color=tuple(v / 255 for v in c), opacity=o[0] if o else 1, smooth_shading=True, specular=.25, specular_power=15, ambient=.28, diffuse=.75)
    for pos, i in (((400, 500, 700), .75), ((-500, 300, 400), .45), ((100, -700, 500), .6)): p.add_light(pv.Light(position=pos, focal_point=focus, intensity=i))
    p.camera_position = [cam, focus, (0, 0, 1)]; p.camera.view_angle = angle; p.enable_anti_aliasing('ssaa'); p.enable_depth_peeling(12)
    p.screenshot(f'{HERE}/previews/{name}.png'); p.close(); print(name)


def shell(dy_f=0, dy_b=0, cut=False, op=1):
    prof = profile.intersection(box(-100, -100, 100, 4)) if cut else profile
    q = [(ALU, extrude(prof, -H - .5, .5), op)]
    for (a, b, c), s, d in (((bez_a, bez_b, bez_c), 1, dy_f), ((bez_a, bez_b, bez_c), -1, dy_b)):
        for poly, y1, y2 in ((a, -7.5, .5), (b, .5, 2.3), (c, 2.3, 4)):
            y1, y2 = (y1 + d, y2 + d) if s > 0 else (-H - y2 - d, -H - y1 - d); q.append((DARK, extrude(poly, y1, y2)))
    return q


shot('enclosure_front', (CX + 230, 430, 230), shell() + screws() + front() + back() + panel_parts() + BOARD, focus=(CX, -40, 28), angle=19)
shot('enclosure_back', (CX + 230, -H - 430, 230), shell() + screws() + front() + back() + panel_parts() + BOARD, focus=(CX, -H + 40, 24), angle=19)
shot('enclosure_open', (CX + 200, 300, 460), shell(cut=True) + screws() + front() + back() + panel_parts() + BOARD, focus=(CX, -75, 8), angle=24)
shot('enclosure_exploded', (CX - 520, 460, 420), [(ALU, extrude(profile, -H - .5, .5), .3)] + [(c, m.translate((0, 110, 0))) for c, m, *_ in BOARD] + [q for q in shell(165, 45)[1:]] + front(200) + back(80) + panel_parts(200) + screws(225, 105), focus=(CX, 10, 8), angle=25)
