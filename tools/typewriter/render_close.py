"""Renders the close-up writing view into out/close/: a low camera on the platen, the ribbon and the bars.
Run from the repo root:  blender -b -P tools/typewriter/render_close.py -- close <percent> <samples> [layer ...]"""
import json, math, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
sys.dont_write_bytecode = True
import bpy
from mathutils import Vector
import scene as r
import render_open as o

r.OUT = r.WORK / "out" / "close"
(r.OUT / "bar").mkdir(parents=True, exist_ok=True)
SIZE = (2000, 1300)
ELEV, WIDE, PRINT_AT = 36, 5.8, 0.42      # camera tilt, scene units across the picture, print point from the top
SWING = (0, 0.4, 0.75, 1)                 # positions of a bar that get their own picture
ROWS = "".join(o.ROWS)                    # one bar per letter key
PIVOT, HEAD_R, HEAD_Z = 0.98, 2.8, -0.3

def extrude(outline, y, depth, mat, bevel=0.012):
    """A flat part facing the typist, cut from an (x, z) outline."""
    n = len(outline)
    verts = [(x, y + d, z) for d in (-depth / 2, depth / 2) for x, z in outline]
    faces = [tuple(range(n)), tuple(range(2 * n - 1, n - 1, -1))]
    faces += [(i, i + n, (i + 1) % n + n, (i + 1) % n) for i in range(n)]
    mesh = bpy.data.meshes.new("plate")
    mesh.from_pydata(verts, [], faces)
    return r.finish(r.link("plate", mesh), mat, bevel, smooth=False)

def roller(m):
    r.cyl(o.RADIUS, 11, o.PLATEN, m["rubber"], o.XZ)
    r.tube([(-5.5, 2.1, 1.0), (5.5, 2.1, 1.0)], 0.06, m["nickel"])
    r.box((11, 0.3, 1.3), (0, 2.3, 0.5), m["black"], 0.1)   # behind the paper

def clips(m):
    """One curved strap on each margin."""
    def point(x, deg):
        a = math.radians(deg)
        return (x, o.PLATEN.y - (o.RADIUS + 0.03) * math.cos(a), o.PLATEN.z + (o.RADIUS + 0.03) * math.sin(a))
    for side in (-1, 1):
        x = side * 2.08
        rows = [[point(x + dx, d) for d in range(-30, 36, 5)] for dx in (-0.11, 0.11)]
        n = len(rows[0])
        mesh = bpy.data.meshes.new("strap")
        mesh.from_pydata(rows[0] + rows[1], [], [(i, i + 1, i + n + 1, i + n) for i in range(n - 1)])
        strap = r.finish(r.link("strap", mesh), m["nickel"])
        strap.modifiers.new("thick", "SOLIDIFY").thickness = 0.025
        r.tube([point(x, -30), point(x, -52)], 0.04, m["nickel"])

def carrier(m):
    """The ribbon, the forked guide it runs through, and the pointed blade."""
    y, z = o.PRINT.y - 0.09, o.PRINT.z
    fork = [(-.27, -.62), (.27, -.62), (.27, -.12), (.21, -.08), (.09, -.08), (.05, -.2), (.05, -.3),
            (0, -.36), (-.05, -.3), (-.05, -.2), (-.09, -.08), (-.21, -.08), (-.27, -.12)]
    extrude([(x, z + dz) for x, dz in fork], y, 0.07, m["nickel"], 0.018)
    extrude([(x, z + dz) for x, dz in ((-.16, -.56), (.16, -.56), (.16, -.46), (0, -.4), (-.16, -.46))], y - 0.045, 0.02, m["matte"], 0.006)
    for side in (-1, 1):
        r.cyl(0.035, 0.05, (side * 0.19, y - 0.05, z - 0.5), m["steel"], (math.pi / 2, 0, 0), 0.008)
        r.tube([(side * 0.27, y, z - 0.1), (side * 0.33, y - 0.02, z - 0.28)], 0.022, m["nickel"])
    extrude([(.3, z - .5), (.46, z - .5), (.42, z - .02), (.34, z + .24), (.29, z - .02)], y + 0.02, 0.04, m["black"], 0.008)
    silk = r.material("ribbon", color=(0.022, 0.016, 0.015), rough=0.55, bump=0.7, Sheen_Weight=0.5)
    for side in (-1, 1):   # sagging from the spool, turning flat as it enters the guide
        start, end = Vector((side * 4.2, -0.35, 0.95)), Vector((side * 0.28, y - 0.07, z - 0.34))
        verts = []
        for i in range(25):
            t = i / 24
            p = start.lerp(end, t) - Vector((0, 0, 0.2 * math.sin(math.pi * t)))
            half = 0.2 - 0.08 * t
            verts += [p + Vector((0, half * 0.35, half)), p - Vector((0, half * 0.35, half))]
        mesh = bpy.data.meshes.new("ribbon")
        mesh.from_pydata(verts, [], [(2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1) for i in range(24)])
        band = r.finish(r.link("ribbon", mesh), silk)
        band.modifiers.new("thick", "SOLIDIFY").thickness = 0.018

def bed(m):
    """Segment, the plates under the platen and the basket floor."""
    def ring(inner, outer, z, mat, thick=0.05):
        angles = [math.radians(d) for d in range(-4, 185, 4)]
        n = len(angles)
        verts = [o.HUB + Vector((rad * math.cos(a), -rad * math.sin(a), z)) for rad in (inner, outer) for a in angles]
        mesh = bpy.data.meshes.new("ring")
        mesh.from_pydata(verts, [], [(i, i + n, i + n + 1, i + 1) for i in range(n - 1)])
        part = r.finish(r.link("ring", mesh), mat, smooth=False)
        part.modifiers.new("thick", "SOLIDIFY").thickness = thick

    ring(0.56, 0.96, -0.02, m["nickel"])
    ring(0.001, 0.56, -0.1, m["black"])
    for d in range(2, 180, 4):   # slots the bars sit in
        p = o.arc(0.86, d, 0.012)
        r.box((0.2, 0.024, 0.03), tuple(p), m["matte"], 0.004, (0, 0, -math.radians(d)))
    for d in range(8, 176, 7):
        a, b = o.arc(0.2, d, -0.07), o.arc(0.5, d + 3, -0.07)
        r.tube([tuple(a), tuple((a + b) / 2 + Vector((0.035, 0, 0))), tuple(b)], 0.016, m["matte"])
    p = o.arc(0.71, 90, 0.04)
    r.cyl(0.085, 0.05, tuple(p), m["nickel"], bevel=0.015)
    r.box((0.13, 0.02, 0.02), (p.x, p.y, p.z + 0.03), m["matte"], 0.004, (0, 0, 0.6))
    for side in (-1, 1):
        r.cyl(0.05, 0.04, tuple(o.arc(0.74, 90 + side * 48, 0.03)), m["steel"], bevel=0.012)
    # solid black metalwork, so nothing shows through under the platen
    r.box((11, 4.6, 0.2), (0, 0.1, -0.85), m["matte"], 0.05)
    r.box((7.4, 0.22, 0.24), (0, 1.55, 0.66), m["black"], 0.07)
    for side in (-1, 1):
        r.box((1.9, 0.7, 0.14), (side * 2.3, 1.0, 0.42), m["black"], 0.05, (0, 0, side * 0.3))
        r.cyl(0.07, 0.05, (side * 1.75, 0.82, 0.5), m["nickel"], bevel=0.015)
        r.tube([tuple(o.arc(1.04, d, -0.06)) for d in range(*((96, 185) if side < 0 else (-4, 85)), 4)], 0.075, m["black"])
    r.tube([tuple(o.arc(HEAD_R + 0.35, d, HEAD_Z - 0.25)) for d in range(0, 181, 3)], 0.16, m["black"])

def bar(m, pivot, head):
    """One type arm, cranked like the real ones, with its two characters at the end."""
    along = head - pivot
    side = along.cross(Vector((0, 0, 1))).normalized()
    up = side.cross(along).normalized()
    if up.z < 0:
        up = -up
    points = [pivot, pivot + along * 0.2 + up * 0.05, pivot + along * 0.55 + up * 0.14, pivot + along * 0.7 + up * 0.08, head]
    parts = [r.tube([tuple(p) for p in points], 0.026, m["arm"])]
    turn = along.to_track_quat("Y", "Z").to_euler()
    parts.append(r.box((0.085, 0.24, 0.11), tuple(head), m["arm"], 0.015, turn))
    for k in (-0.055, 0.055):
        parts.append(r.box((0.05, 0.06, 0.02), tuple(head + along.normalized() * k + up * 0.062), m["matte"], 0.004, turn))
    return parts

def positions():
    """(pivot, head) of every bar at rest, left to right."""
    for i in range(len(ROWS)):
        d = o.SPREAD[0] + (o.SPREAD[1] - o.SPREAD[0]) * i / (len(ROWS) - 1)
        yield o.arc(PIVOT, d, 0.02), o.arc(HEAD_R, d, HEAD_Z)

def main():
    r.reset()
    r.room(0.9, 200)
    m = o.materials()
    m["arm"] = r.material("arm", color=(0.6, 0.59, 0.56), metal=1, rough=0.2, bump=0.05)
    bpy.context.scene.render.use_persistent_data = True
    groups = {}
    for name, build in (("carriage", roller), ("clips", clips), ("guide", carrier), ("machine", bed)):
        before = set(bpy.context.scene.collection.objects)
        build(m)
        groups[name] = set(bpy.context.scene.collection.objects) - before
    fixed = set().union(*groups.values())
    rest = list(positions())
    names = sorted(ROWS, key=lambda c: next(row.index(c) - (len(row) - 1) / 2 for row in o.ROWS if c in row))   # as the keys lie
    bars = [bar(m, p, h) for p, h in rest]

    r.area((-5, -3, 7), 420, 3, (1.0, 0.93, 0.82))
    r.area((5, -1, 4), 220, 2, (0.82, 0.9, 1.0))
    r.area((0, -4, 3), 90, 4, (1.0, 0.95, 0.9))

    elev = math.radians(ELEV)
    up = Vector((0, math.sin(elev), math.cos(elev)))
    aim = o.PRINT - up * ((0.5 - PRINT_AT) * WIDE * SIZE[1] / SIZE[0])
    far = 14
    cam = r.camera(aim + far * Vector((0, -math.cos(elev), math.sin(elev))), aim, far * 36 / WIDE, SIZE)
    at = lambda p: r.screen(cam, p)
    scene = bpy.context.scene
    wanted = lambda name: not r.STYLE or name in r.STYLE

    everything = fixed | {p for parts in bars for p in parts}

    def shot(name, drawn):
        for part in everything:   # unseen parts still cast their shadows and reflections
            part.visible_camera = part in drawn
        r.shoot(name)

    for name, drawn in groups.items():
        if wanted(name):
            shot(name, drawn)

    def box_of(points, pad=0.02):
        """Pixel-aligned picture fraction around some points: x0, y0, x1, y1 from the top left."""
        xs, ys = zip(*map(at, points))
        lo = [max(0, math.floor((min(v) - pad) * s)) / s for v, s in zip((xs, ys), SIZE)]
        hi = [min(s, math.ceil((max(v) + pad) * s)) / s for v, s in zip((xs, ys), SIZE)]
        return [*lo, *hi]

    sprites = []
    scene.render.use_border = scene.render.use_crop_to_border = True
    for i, ((pivot, head), parts) in enumerate(zip(rest, bars)):
        frames = []
        for k, t in enumerate(SWING):
            tip = o.swing(pivot, head, t)
            moved = parts if k == 0 else bar(m, pivot, tip)
            everything.update(moved)
            rect = box_of([pivot, tip, pivot.lerp(tip, 0.55) + Vector((0, 0, 0.2))])
            frames.append([round(v, 5) for v in (rect[0], rect[1], rect[2] - rect[0], rect[3] - rect[1])])
            if wanted("bars") and rect[0] < rect[2] and rect[1] < rect[3]:
                scene.render.border_min_x, scene.render.border_max_x = rect[0], rect[2]
                scene.render.border_min_y, scene.render.border_max_y = 1 - rect[3], 1 - rect[1]
                for part in parts:
                    part.hide_render = k > 0
                shot(f"bar/{i}-{k}", set(moved))
            if k:
                for part in moved:
                    everything.discard(part)
                    bpy.data.objects.remove(part)
        for part in parts:
            part.hide_render = False
        sprites.append(frames)
    scene.render.use_border = scene.render.use_crop_to_border = False

    layout = {"size": SIZE, "print": at(o.PRINT), "sheetEnd": at(o.PRINT + Vector((0, 0, -0.5)))[1],
              "roller": at(o.PLATEN + Vector((0, 0, o.RADIUS)))[1], "bars": names, "sprites": sprites}
    (r.OUT / "layout.js").write_text("const CLOSE_LAYOUT = " + json.dumps(layout) + ";\n")

    if wanted("back"):   # the desk and wall behind it all
        for part in everything:
            part.visible_camera = False
        bpy.ops.mesh.primitive_plane_add(size=60, location=(0, 0, -1.0))
        r.finish(bpy.context.object, r.material("wood", scan="Wood049", scale=0.09, tint=(0.95, 0.78, 0.55)), smooth=False)
        scene.render.film_transparent = False
        scene.render.resolution_percentage = int(r.PERCENT) // 2
        scene.render.image_settings.file_format = "JPEG"
        scene.render.image_settings.quality = 90
        scene.render.filepath = str(r.OUT / "back.jpg")
        bpy.ops.render.render(write_still=True)

main()
