"""Renders the open-basket typewriter (after the reference clip) into out/open/.
Run from the repo root:  blender -b -P tools/typewriter/render_open.py -- open <percent> <samples> [layer ...]"""
import json, math, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
sys.dont_write_bytecode = True
import bpy
from mathutils import Vector
import scene as r

r.OUT = r.WORK / "out" / "open"
r.OUT.mkdir(parents=True, exist_ok=True)
SIZE = (2200, 1500)
LEGEND_FONT = "C:/Windows/Fonts/arial.ttf"
ROWS = ["ZXCVBNM,./", "ASDFGHJKL;'", "QWERTYUIOP", "1234567890-"]   # front to back
ROW_Y, ROW_Z = (-5.22, -4.6, -3.98, -3.36), (0.24, 0.34, 0.44, 0.54)
XZ = (0, math.pi / 2, 0)

PLATEN, RADIUS = Vector((0, 1.75, 1.55)), 0.46
PRINT = PLATEN + Vector((0, -0.475, 0.1))          # where a letter lands
HUB = Vector((0, 0.75, 0.62))                      # centre of the segment the bars hang from
INNER, OUTER, SPREAD = 0.95, 2.6, (168, 12)        # bar pivots, resting type heads, degrees left to right
SPOOL = Vector((3.5, 0.3, 0.7))
STEPS = 8                                          # positions of a bar on its way to the paper

def arc(radius, deg, z=0.0):
    a = math.radians(deg)
    return HUB + Vector((radius * math.cos(a), -radius * math.sin(a), z))

def swing(pivot, rest, t):
    a, b = rest - pivot, PRINT - pivot
    return pivot + a.normalized().slerp(b.normalized(), t) * (a.length + (b.length - a.length) * t)

def materials():
    return dict(
        black=r.material("enamel", color=(0.005, 0.005, 0.006), rough=0.1, bump=0.015, Coat_Weight=1.0, Coat_Roughness=0.03),
        matte=r.material("matte", color=(0.012, 0.012, 0.012), rough=0.45, bump=0.1),
        rubber=r.material("rubber", color=(0.014, 0.014, 0.015), rough=0.55, bump=0.18),
        nickel=r.material("nickel", color=(0.68, 0.66, 0.62), metal=1, rough=0.17, bump=0.06),
        steel=r.material("steel", metal=1, scan="Metal009", scale=0.5, tint=(0.55, 0.54, 0.52)),
        face=r.material("face", color=(0.76, 0.73, 0.63), rough=0.3, Coat_Weight=0.6),
        gold=r.material("gold", color=(0.72, 0.52, 0.22), metal=1, rough=0.3))

def carriage(m):
    r.cyl(RADIUS, 8.2, PLATEN, m["rubber"], XZ)
    for side in (-1, 1):
        r.cyl(0.55, 0.18, (side * 4.18, PLATEN.y, PLATEN.z), m["black"], XZ, 0.05)
        r.cyl(0.14, 0.6, (side * 4.5, PLATEN.y, PLATEN.z), m["nickel"], XZ)
        r.cyl(0.38, 0.36, (side * 4.86, PLATEN.y, PLATEN.z), m["matte"], XZ, 0.06)
        for k in range(44):   # knurling
            a = 2 * math.pi * k / 44
            r.box((0.3, 0.025, 0.025), (side * 4.86, PLATEN.y + 0.38 * math.cos(a), PLATEN.z + 0.38 * math.sin(a)), m["matte"], 0.006, (a, 0, 0))
        r.box((0.2, 0.55, 1.1), (side * 4.18, 1.85, 1.0), m["black"], 0.08)
    r.tube([(-4.3, 1.7, 1.9), (-4.6, 1.35, 2.15), (-4.85, 0.75, 2.15)], 0.075, m["nickel"])   # return lever
    r.box((0.2, 0.55, 0.14), (-4.9, 0.55, 2.15), m["nickel"], 0.06, (0, 0, math.radians(-12)))
    r.box((8.4, 0.3, 0.3), (0, 2.0, 0.8), m["black"], 0.06)
    r.tube([(-4.2, 2.12, 1.0), (4.2, 2.12, 1.0)], 0.05, m["nickel"])

def clips(m):
    """The two paper fingers lying on the platen."""
    def point(x, deg, lift):
        a = math.radians(deg)
        return (x, PLATEN.y - (RADIUS + lift) * math.cos(a), PLATEN.z + (RADIUS + lift) * math.sin(a))
    for side in (-1, 1):
        x = side * 3.67
        for k in range(9):
            r.tube([point(x + (k - 4) * 0.028, d, 0.035) for d in range(-25, 41, 5)], 0.017, m["nickel"])
        r.tube([point(x, -25, 0.035), point(x, -50, 0.09)], 0.05, m["nickel"])

def guide(m):
    """The ribbon carrier the type passes through, and the pointer above it."""
    y, z = PRINT.y - 0.07, PRINT.z
    r.box((0.64, 0.07, 0.22), (0, y, z - 0.42), m["nickel"], 0.02)
    for side in (-1, 1):
        r.box((0.17, 0.07, 0.34), (side * 0.23, y, z - 0.25), m["nickel"], 0.03)
        r.cyl(0.045, 0.06, (side * 0.23, y - 0.05, z - 0.4), m["steel"], (math.pi / 2, 0, 0), 0.01)
    r.tube([(0.42, y, z - 0.35), (0.42, y, z + 0.08)], 0.035, m["matte"])
    r.tube([(0.42, y, z + 0.08), (0.42, y, z + 0.24)], 0.012, m["matte"])

def body(m):
    # the deck under the carriage and the two side walls
    r.box((8.9, 0.9, 0.5), (0, 1.9, -0.12), m["black"], 0.18)
    for side in (-1, 1):
        r.box((0.85, 4.5, 0.62), (side * 3.98, -0.55, 0.0), m["black"], 0.25)
        x = side * SPOOL.x
        r.cyl(0.8, 0.42, (x, SPOOL.y, SPOOL.z - 0.1), m["black"], bevel=0.1)
        r.torus(0.7, 0.035, (x, SPOOL.y, SPOOL.z + 0.11), m["black"])
        r.cyl(0.62, 0.05, (x, SPOOL.y, SPOOL.z + 0.11), m["black"], bevel=0.015)
        r.cyl(0.24, 0.05, (x, SPOOL.y, SPOOL.z + 0.15), m["nickel"], bevel=0.012)
        r.cyl(0.06, 0.07, (x, SPOOL.y, SPOOL.z + 0.18), m["steel"], bevel=0.02)
        for k in range(5):
            a = 2 * math.pi * k / 5 + 0.3
            r.box((0.09, 0.055, 0.02), (x + 0.15 * math.cos(a), SPOOL.y + 0.15 * math.sin(a), SPOOL.z + 0.175), m["matte"], 0.008, (0, 0, a))
        r.cyl(0.085, 0.05, (side * 4.0, -2.55, 0.33), m["nickel"], bevel=0.015)
        r.box((0.12, 0.022, 0.02), (side * 4.0, -2.55, 0.36), m["matte"], 0.004, (0, 0, side * 0.7))
    # the basket: dark floor, segment, front rim
    r.box((6.6, 3.1, 0.08), (0, -0.55, -0.22), m["matte"], 0.02)
    for radius, thick, mat, z in ((INNER - 0.04, 0.09, m["steel"], -0.02), (INNER - 0.24, 0.05, m["nickel"], -0.08), (OUTER - 0.5, 0.025, m["steel"], -0.34)):
        r.tube([tuple(arc(radius, d, z)) for d in range(4, 177, 3)], thick, mat)
    for d in range(10, 171, 3):   # the slots of the segment
        p = arc(INNER + 0.02, d, 0.02)
        r.box((0.14, 0.018, 0.06), tuple(p), m["matte"], 0.003, (0, 0, -math.radians(d)))
    r.cyl(0.075, 0.05, tuple(arc(INNER - 0.42, 90, -0.03)), m["nickel"], bevel=0.015)
    rim = [tuple(arc(OUTER + 0.27, d, -0.22)) for d in range(0, 181, 3)]
    r.tube(rim, 0.14, m["black"])
    for side in (-1, 1):
        r.box((1.25, 1.7, 0.4), (side * 3.35, -1.45, -0.12), m["black"], 0.18)
    # the panel in front of the basket
    r.box((8.5, 0.62, 0.45), (0, -2.55, -0.05), m["black"], 0.14)
    r.label("PDF DESK", 0.36, (0, -2.55, 0.185), m["gold"])
    # open frame round the keys
    corner = [(4.3 - 0.6 + 0.6 * math.cos(math.radians(a)), -5.75 + 0.6 * math.sin(math.radians(a))) for a in range(-90, 1, 10)]
    loop = [(4.15, -2.4), *reversed(corner), *((-x, y) for x, y in corner), (-4.15, -2.4)]
    r.tube([(x, y, -0.2) for x, y in loop], 0.15, m["black"])

def keys(m):
    spots = {}

    def key(ch, x, y, z, legend=None, size=0.27, radius=0.25, width=0.0):
        objs = []
        if width:   # space bar
            objs.append(r.box((width, 0.32, 0.13), (x, y, z), m["matte"], 0.06))
        else:
            objs.append(r.torus(radius, 0.028, (x, y, z), m["nickel"]))
            objs.append(r.cyl(radius, 0.09, (x, y, z - 0.047), m["nickel"], bevel=0.012))
            objs.append(r.cyl(radius - 0.022, 0.02, (x, y, z + 0.004), m["face"], bevel=0.004))
            objs.append(r.label(legend or ch, size, (x, y, z + 0.018), m["matte"], font=LEGEND_FONT))
        for dx in (-1.2, 1.2) if width else (0,):
            objs.append(r.cyl(0.035, z + 0.2, (x + dx, y, (z - 0.2) / 2 - 0.04), m["steel"]))
            r.box((0.05, -2.4 - y, 0.09), (x + dx, (y - 2.4) / 2, -0.24), m["steel"], 0.01)   # its lever
        spots[ch] = (objs, Vector((x, y, z)), width, width / 2 if width else radius)

    for row, y, z in zip(ROWS, ROW_Y, ROW_Z):
        for i, ch in enumerate(row):
            key(ch, (i - (len(row) - 1) / 2) * 0.655, y, z)
    for name, legend, x, row in (("SHIFT", "SHIFT\nKEY", -3.72, 0), ("SHIFTR", "SHIFT\nKEY", 3.72, 0), ("CAPSLOCK", "SHIFT\nLOCK", -3.85, 1)):
        key(name, x, ROW_Y[row], ROW_Z[row], legend, 0.12)
    key(" ", 0, -5.8, 0.17, width=3.9)
    return spots

def bars(spots):
    """One typebar for each letter key, in the keys' left-to-right order."""
    names = sorted((c for c in spots if len(c) == 1 and c != " "), key=lambda c: spots[c][1].x)
    out = []
    for i, _ in enumerate(names):
        d = SPREAD[0] + (SPREAD[1] - SPREAD[0]) * i / (len(names) - 1)
        out.append((arc(INNER, d), arc(OUTER, d, -0.14)))
    return names, out

def main():
    r.reset()
    r.room(0.8, 200)
    m = materials()
    groups = []
    for build in (carriage, clips, guide, body):
        before = set(bpy.context.scene.collection.objects)
        build(m)
        groups.append(set(bpy.context.scene.collection.objects) - before)
    roller, fingers, carrier, frame = groups
    before = set(bpy.context.scene.collection.objects)
    spots = keys(m)
    keyed = {o for objs, *_ in spots.values() for o in objs}
    frame |= set(bpy.context.scene.collection.objects) - before - keyed   # the levers

    r.area((-6, -4, 8), 520, 3.5, (1.0, 0.93, 0.82))
    r.area((6, 0, 4), 240, 2, (0.8, 0.88, 1.0))
    r.area((0, 4, 5), 160, 3, (1.0, 0.95, 0.88))

    elev = math.radians(50)
    target = Vector((0, -1.95, 0.45))
    cam = r.camera(target + 29 * Vector((0, -math.cos(elev), math.sin(elev))), target, 87, SIZE)
    at = lambda p: r.screen(cam, p)
    names, rest = bars(spots)
    layout = {
        "size": SIZE, "print": at(PRINT), "sheetEnd": at(PRINT + Vector((0, 0, -0.42)))[1],
        "platenTop": at(PLATEN + Vector((0, 0, RADIUS))),
        "bars": names,
        "fan": [[at(p), *(at(swing(p, h, k / STEPS)) for k in range(STEPS + 1))] for p, h in rest],
        "ribbon": {"spool": [at(Vector((s * (SPOOL.x - 0.72), SPOOL.y + 0.15, SPOOL.z + 0.02))) for s in (-1, 1)],
                   "guide": [at(Vector((s * 0.3, PRINT.y - 0.12, PRINT.z - 0.3))) for s in (-1, 1)]},
        "keys": {ch: {"at": at(p), "rx": round(at(p + Vector((half, 0, 0)))[0] - at(p)[0], 4)}
                 for ch, (_, p, _, half) in spots.items()},
    }
    (r.OUT / "layout.js").write_text("const LAYOUT = " + json.dumps(layout) + ";\n")

    everything = roller | fingers | carrier | frame | keyed

    wanted = lambda name: not r.STYLE or name in r.STYLE   # no names given: every layer

    def shot(name, drawn, hold=()):
        if not wanted(name):
            return
        for o in everything:   # unseen objects still cast their shadows and reflections
            o.visible_camera = o in drawn or o in hold
            o.is_holdout = o in hold
        r.shoot(name)

    for o in fingers | carrier:
        o.hide_render = True
    shot("carriage", roller)
    shot("machine", frame)
    shot("keys", keyed, frame)
    for o in keyed:
        o.location.z -= 0.11
    shot("keys-down", keyed, frame)
    for o in keyed:
        o.location.z += 0.11
    for o in fingers | carrier:
        o.hide_render = False
    for o in roller:
        o.hide_render = True
    shot("clips", fingers)
    shot("guide", carrier)

    for o in roller:
        o.hide_render = False
    if not wanted("desk"):
        return
    for o in everything:
        o.visible_camera = False
    bpy.ops.mesh.primitive_plane_add(size=60, location=(0, 0, -0.44))
    r.finish(bpy.context.object, r.material("wood", scan="Wood049", scale=0.09, tint=(0.95, 0.78, 0.55)), smooth=False)
    s = bpy.context.scene
    cam.data.lens /= r.DESK
    s.render.resolution_x, s.render.resolution_y = (int(v * r.DESK) for v in SIZE)
    s.render.resolution_percentage = 32
    s.render.image_settings.file_format = "JPEG"
    s.render.image_settings.quality = 90
    s.render.filepath = str(r.OUT / "desk.jpg")
    bpy.ops.render.render(write_still=True)

def typebar():
    """One typebar seen from the front, which the app swings from each place in the fan."""
    if r.STYLE and "typebar" not in r.STYLE:
        return
    width, height, middle = 0.8, 4.0, 2.0
    r.reset()
    r.room(0.5, 200)
    r.area((-3, -4, middle + 3), 130, 2, (1.0, 0.86, 0.66), (0, 0, middle))
    r.area((3, -2, middle), 60, 1, (0.72, 0.82, 1.0), (0, 0, middle))
    r.camera((0, -20, middle), (0, 0, middle), 20 * 36 / height, (int(width * 200), int(height * 200)))
    steel = r.material("steel", metal=1, scan="Metal009", scale=0.8, tint=(0.75, 0.75, 0.76))
    chrome = r.material("chrome", color=(0.72, 0.72, 0.74), metal=1, rough=0.16, bump=0.08)
    r.box((0.34, 0.2, 0.6), (0, 0, 3.66), steel, 0.05)                    # the type slug
    for k in (-0.14, 0.14):
        r.box((0.22, 0.06, 0.18), (0, -0.12, 3.66 + k), chrome, 0.02)
    mesh = bpy.data.meshes.new("arm")   # a flat arm, narrow under the slug and wider at the pivot
    outline = [(-0.14, 0.05), (0.14, 0.05), (0.055, 3.4), (-0.055, 3.4)]
    mesh.from_pydata([(x, y, z) for y in (-0.05, 0.05) for x, z in outline], [],
                     [(0, 1, 2, 3), (7, 6, 5, 4), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)])
    r.finish(r.link("arm", mesh), chrome, 0.02)
    r.shoot("typebar")

if __name__ == "__main__":
    main()
    typebar()
