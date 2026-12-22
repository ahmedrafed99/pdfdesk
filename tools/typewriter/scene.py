"""Blender helpers shared by the typewriter renders: materials, shapes, lights, camera. Imported, not run."""
import math, sys
from pathlib import Path
import bpy
from bpy_extras.object_utils import world_to_camera_view
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / "native/build/typewriter-work"          # downloads and renders, not committed
ASSETS, OUT = WORK / "assets", WORK / "out"
# after "--": a name, the size in percent, the samples, then the layers to redo (none: all)
_, PERCENT, SAMPLES, *STYLE = sys.argv[sys.argv.index("--") + 1:]
DESK = 2.6   # how much wider than the machine the desk picture is; as in pack.py and typewriter_scene.cpp

def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = "CYCLES"
    s.cycles.samples = int(SAMPLES)
    s.cycles.use_denoising = True
    s.render.film_transparent = True
    s.cycles.film_transparent_glass = True
    s.render.resolution_percentage = int(PERCENT)
    s.view_settings.view_transform = "AgX"
    s.view_settings.look = "AgX - Medium High Contrast"
    try:
        prefs = bpy.context.preferences.addons["cycles"].preferences
        prefs.compute_device_type = "HIP"
        prefs.get_devices()
        for d in prefs.devices:
            d.use = True
        s.cycles.device = "GPU"
    except Exception as e:
        print("CPU render:", e)
    return s

def room(strength, rotation):
    w = bpy.data.worlds.new("w")
    bpy.context.scene.world = w
    w.use_nodes = True
    n, l = w.node_tree.nodes, w.node_tree.links
    env, mp, co = n.new("ShaderNodeTexEnvironment"), n.new("ShaderNodeMapping"), n.new("ShaderNodeTexCoord")
    env.image = bpy.data.images.load(str(ASSETS / "room.hdr"))
    mp.inputs["Rotation"].default_value[2] = math.radians(rotation)
    l.new(co.outputs["Generated"], mp.inputs["Vector"])
    l.new(mp.outputs["Vector"], env.inputs["Vector"])
    l.new(env.outputs["Color"], n["Background"].inputs["Color"])
    n["Background"].inputs["Strength"].default_value = strength

def material(name, color=(0.8, 0.8, 0.8), metal=0.0, rough=0.4, scan=None, scale=0.3, tint=None, bump=0.0, emit=None, **extra):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    n, l = m.node_tree.nodes, m.node_tree.links
    p = n["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1)
    p.inputs["Metallic"].default_value = metal
    p.inputs["Roughness"].default_value = rough
    for key, value in extra.items():
        p.inputs[key.replace("_", " ")].default_value = value
    if emit:
        p.inputs["Emission Color"].default_value = (*emit[0], 1)
        p.inputs["Emission Strength"].default_value = emit[1]
    co, mp = n.new("ShaderNodeTexCoord"), n.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (scale,) * 3
    l.new(co.outputs["Object"], mp.inputs["Vector"])

    def image(kind):
        t = n.new("ShaderNodeTexImage")
        t.image = bpy.data.images.load(str(ASSETS / f"{scan}_2K-JPG_{kind}.jpg"), check_existing=True)
        if kind != "Color":
            t.image.colorspace_settings.name = "Non-Color"
        t.projection, t.projection_blend = "BOX", 0.25
        l.new(mp.outputs["Vector"], t.inputs["Vector"])
        return t.outputs["Color"]

    if scan:
        base = image("Color")
        if tint:
            mix = n.new("ShaderNodeMix")
            mix.data_type, mix.blend_type = "RGBA", "MULTIPLY"
            mix.inputs[0].default_value = 1
            l.new(base, mix.inputs[6])
            mix.inputs[7].default_value = (*tint, 1)
            base = mix.outputs[2]
        l.new(base, p.inputs["Base Color"])
        l.new(image("Roughness"), p.inputs["Roughness"])
    if bump:
        noise, b = n.new("ShaderNodeTexNoise"), n.new("ShaderNodeBump")
        noise.inputs["Scale"].default_value, noise.inputs["Detail"].default_value = 28, 6
        l.new(co.outputs["Object"], noise.inputs["Vector"])
        b.inputs["Strength"].default_value, b.inputs["Distance"].default_value = bump, 0.02
        l.new(noise.outputs["Fac"], b.inputs["Height"])
        l.new(b.outputs["Normal"], p.inputs["Normal"])
    return m

def finish(o, mat, bevel=0.0, smooth=True):
    o.data.materials.append(mat)
    if bevel:
        b = o.modifiers.new("bevel", "BEVEL")
        b.width, b.segments, b.limit_method = bevel, 4, "ANGLE"
    if smooth and hasattr(o.data, "polygons"):
        o.data.shade_auto_smooth() if hasattr(o.data, "shade_auto_smooth") else None
        for f in o.data.polygons:
            f.use_smooth = True
        o.data.set_sharp_from_angle(angle=math.radians(40))
    return o

def link(name, data):
    o = bpy.data.objects.new(name, data)
    bpy.context.scene.collection.objects.link(o)
    return o

def box(size, loc, mat, bevel=0.05, rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc, rotation=rot)
    o = bpy.context.object
    o.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return finish(o, mat, bevel)

def cyl(r, depth, loc, mat, rot=(0, 0, 0), bevel=0.02, verts=96):
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=depth, vertices=verts, location=loc, rotation=rot)
    return finish(bpy.context.object, mat, bevel)

def torus(r, minor, loc, mat, rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_torus_add(major_radius=r, minor_radius=minor, major_segments=72, minor_segments=20, location=loc, rotation=rot)
    return finish(bpy.context.object, mat)

def tube(points, radius, mat):
    c = bpy.data.curves.new("tube", "CURVE")
    c.dimensions, c.bevel_depth, c.bevel_resolution, c.use_fill_caps = "3D", radius, 6, True
    s = c.splines.new("POLY")
    s.points.add(len(points) - 1)
    for p, v in zip(s.points, points):
        p.co = (*v, 1)
    o = link("tube", c)
    c.materials.append(mat)
    return o

def revolve(profile, mat, steps=128):
    """A surface of revolution around z from (radius, z) pairs."""
    verts, faces, n = [], [], len(profile)
    for i in range(steps):
        a = 2 * math.pi * i / steps
        verts += [(r * math.cos(a), r * math.sin(a), z) for r, z in profile]
    for i in range(steps):
        j = (i + 1) % steps
        faces += [(i * n + k, j * n + k, j * n + k + 1, i * n + k + 1) for k in range(n - 1)]
    mesh = bpy.data.meshes.new("rev")
    mesh.from_pydata(verts, [], faces)
    return finish(link("rev", mesh), mat)

def label(text, size, loc, mat, rot=(0, 0, 0), font=ROOT / "native/res/fonts/Literata-SemiBold.ttf"):
    c = bpy.data.curves.new("t", "FONT")
    c.body, c.size, c.align_x, c.align_y, c.extrude = text, size, "CENTER", "CENTER", 0.004
    c.space_line = 0.9
    c.font = bpy.data.fonts.load(str(font), check_existing=True)
    o = link("t", c)
    o.location, o.rotation_euler = loc, rot
    c.materials.append(mat)
    return o

def camera(loc, target, lens, res):
    s = bpy.context.scene
    c = bpy.data.cameras.new("cam")
    c.lens = lens
    o = link("cam", c)
    o.location = loc
    o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    s.camera = o
    s.render.resolution_x, s.render.resolution_y = res
    bpy.context.view_layer.update()
    return o

def area(loc, energy, size, color, target=(0, 0, 0)):
    d = bpy.data.lights.new("a", "AREA")
    d.energy, d.size, d.color = energy, size, color
    o = link("a", d)
    o.location = loc
    o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()

def shoot(name):
    s = bpy.context.scene
    s.render.filepath = str(OUT / f"{name}.png")
    s.render.image_settings.color_mode = "RGBA"
    bpy.ops.render.render(write_still=True)

def screen(cam, p):
    v = world_to_camera_view(bpy.context.scene, cam, Vector(p))
    return [round(v.x, 4), round(1 - v.y, 4)]
