"""Renderer experiment: rebuild one dumped frame (tools/framedump.py) as a Blender scene
and path-trace it, to see what a modern renderer could do with nothing but the game's
Direct3D draw stream. Run inside `nix develop .#gfx`:

  blender -b --python-exit-code 1 -P tools/render_frame.py -- work/run/<run>/game/mm2fix.frame work/report/spike

Writes modern.png (sun, sky light, glossy car paint), clay.png (same light on plain grey:
shadows and ambient occlusion alone), flat.png (textures only, no light) and overview.png
(from above: what the stream contains). Output is derived from game data: keep it in work/."""
import os
import sys
from collections import defaultdict

import bpy
from mathutils import Matrix
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import framedump  # noqa: E402

src, out = sys.argv[sys.argv.index("--") + 1:][:2]
os.makedirs(out, exist_ok=True)
fr = framedump.load(src)


def conv(p):
    """Game world -> Blender. The game's world is right-handed with y up (its view matrix
    carries the mirror that Direct3D's left-handed clip space needs), so this is a plain
    rotation to Blender's z up: (x, y, z) -> (x, -z, y)."""
    p = np.asarray(p)
    return np.stack([p[..., 0], -p[..., 2], p[..., 1]], -1)


bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene

# ---- textures ----
images = {}
for tid, t in fr["textures"].items():
    img = bpy.data.images.new(f"tex{tid:08x}", t["w"], t["h"], alpha=True)
    img.pixels.foreach_set(t["rgba"].ravel())   # row 0 lands at v = 0, matching Direct3D's uv
    img.pack()
    images[tid] = img

# ---- geometry: one mesh per (texture, kind) ----
groups = defaultdict(lambda: {"pos": [], "nor": [], "uv": [], "tri": [], "n": 0})
skipped = defaultdict(int)


def world_pos(d):
    return (np.c_[d["verts"]["pos"], np.ones(d["nverts"])] @ d["world"])[:, :3]


# The game draws most of the scene twice: once opaque, then again alpha-blended with one
# faint 128x128 texture (mean alpha 0.14; taken to be its cloud shadows). A renderer with
# real light does not want that second layer, and coplanar copies break ray tracing.
opaque = {np.round(world_pos(d), 2).tobytes() for d in fr["draws"] if d["nverts"] and not d["rs"]["blend"]}
for d in fr["draws"]:
    rs = d["rs"]
    if d["nverts"] and rs["blend"] and np.round(world_pos(d), 2).tobytes() in opaque:
        skipped["overlay pass over opaque geometry"] += 1; continue
    if not d["nverts"]: skipped["empty"] += 1; continue
    if not rs["zenable"]: skipped["no depth test (sky, 2D)"] += 1; continue
    if rs["blend"] and (rs["srcblend"], rs["destblend"]) == (2, 2): skipped["additive (glows)"] += 1; continue
    v = d["verts"]
    tri = framedump.triangles(d["prim"], d["nverts"], d["idx"])
    if not len(tri): continue
    lit = bool(rs["lighting"])
    mat = d["material"]
    alpha_tex = bool(d["tex"]) and fr["textures"][d["tex"]]["alpha"] and bool(rs["blend"] or rs["atest"])
    glass = lit and bool(rs["blend"]) and mat["diffuse"][3] < 0.9
    glossy = lit and float(mat["specular"][:3].max()) > 0.5
    colour = tuple(np.round(mat["diffuse"][:3], 2)) if lit else (1.0, 1.0, 1.0)
    key = (d["tex"], lit, alpha_tex, glass, glossy, colour)
    g = groups[key]
    g["pos"].append((np.c_[v["pos"], np.ones(len(v))] @ d["world"])[:, :3])
    g["nor"].append(v["normal"] @ d["world"][:3, :3] if "normal" in v.dtype.names else np.zeros((len(v), 3)))
    g["uv"].append(v["uv0"] if "uv0" in v.dtype.names else np.zeros((len(v), 2)))
    g["tri"].append(tri + g["n"])
    g["n"] += len(v)


def material(key):
    tex, lit, alpha_tex, glass, glossy, colour = key
    m = bpy.data.materials.new("m")
    m.use_nodes = True
    nt = m.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (*colour, 1)
    bsdf.inputs["Roughness"].default_value = 0.25 if glossy else 0.8
    if glossy and "Coat Weight" in bsdf.inputs: bsdf.inputs["Coat Weight"].default_value = 1.0
    if tex:
        node = nt.nodes.new("ShaderNodeTexImage")
        node.image = images[tex]
        node.interpolation = "Linear"
        if colour != (1.0, 1.0, 1.0):
            mix = nt.nodes.new("ShaderNodeMixRGB"); mix.blend_type = "MULTIPLY"; mix.inputs[0].default_value = 1
            mix.inputs[2].default_value = (*colour, 1)
            nt.links.new(node.outputs["Color"], mix.inputs[1]); nt.links.new(mix.outputs[0], bsdf.inputs["Base Color"])
        else:
            nt.links.new(node.outputs["Color"], bsdf.inputs["Base Color"])
        if alpha_tex: nt.links.new(node.outputs["Alpha"], bsdf.inputs["Alpha"])
    if glass:
        bsdf.inputs["Alpha"].default_value = 0.25
        bsdf.inputs["Roughness"].default_value = 0.05
    return m


objects, ntri = [], 0
for key, g in groups.items():
    pos, tri = conv(np.concatenate(g["pos"])), np.concatenate(g["tri"])
    me = bpy.data.meshes.new("mesh")
    me.vertices.add(len(pos)); me.vertices.foreach_set("co", pos.astype(np.float32).ravel())
    me.loops.add(tri.size); me.loops.foreach_set("vertex_index", tri.astype(np.int32).ravel())
    me.polygons.add(len(tri)); me.polygons.foreach_set("loop_start", np.arange(0, tri.size, 3, dtype=np.int32))
    me.polygons.foreach_set("loop_total", np.full(len(tri), 3, np.int32))
    uv = me.uv_layers.new(name="uv")
    uv.data.foreach_set("uv", np.concatenate(g["uv"])[tri.ravel()].astype(np.float32).ravel())
    me.update(); me.validate()
    if key[1]:   # lit geometry carries normals: use them, smooth shaded
        nor = conv(np.concatenate(g["nor"]))
        nor /= np.maximum(np.linalg.norm(nor, axis=1, keepdims=True), 1e-9)
        if len(me.vertices) == len(nor):
            me.polygons.foreach_set("use_smooth", np.ones(len(me.polygons), bool))
            me.normals_split_custom_set_from_vertices(nor.tolist())
    me.materials.append(material(key))
    ob = bpy.data.objects.new("geo", me)
    scene.collection.objects.link(ob)
    objects.append(ob); ntri += len(tri)
print(f"SPIKE scene: {len(objects)} meshes, {ntri} triangles, skipped {dict(skipped)}")

# ---- camera from the game's view and projection ----
view, proj = fr["draws"][0]["view"], fr["draws"][0]["proj"]
rot = view[:3, :3]
pos = -view[3, :3] @ rot.T
right, up, fwd = conv(rot[:, 0]), conv(rot[:, 1]), conv(rot[:, 2])
cam = bpy.data.cameras.new("cam")
cam.sensor_fit = "HORIZONTAL"; cam.angle = 2 * np.arctan(1 / proj[0, 0]); cam.clip_start = 0.3; cam.clip_end = 6000
camo = bpy.data.objects.new("cam", cam)
M = np.eye(4); M[:3, 0], M[:3, 1], M[:3, 2], M[:3, 3] = right, up, -fwd, conv(pos)
assert np.linalg.det(M[:3, :3]) > 0.99, "camera basis is not a rotation"
camo.matrix_world = Matrix(M.tolist())
scene.collection.objects.link(camo); scene.camera = camo

# ---- light: the game's strongest directional light as the sun, plus sky light ----
lights = max((d["lights"] for d in fr["draws"]), key=len)
sun_dir = conv(max(lights, key=lambda l: float(l["diffuse"].sum()))["dir"]) if lights else np.array([-0.3, -0.4, -0.85])
sun_dir = sun_dir / np.linalg.norm(sun_dir)
sun = bpy.data.lights.new("sun", "SUN"); sun.energy = 3.4; sun.angle = np.radians(1.0)
suno = bpy.data.objects.new("sun", sun)
z = -sun_dir; x = np.cross([0, 0, 1], z); x /= np.linalg.norm(x); y = np.cross(z, x)
S = np.eye(4); S[:3, 0], S[:3, 1], S[:3, 2] = x, y, z
suno.matrix_world = Matrix(S.tolist())
scene.collection.objects.link(suno)
world = bpy.data.worlds.new("world"); world.use_nodes = True
world.node_tree.nodes["Background"].inputs[0].default_value = (0.33, 0.52, 1.0, 1)
world.node_tree.nodes["Background"].inputs[1].default_value = 0.55
scene.world = world

# ---- render ----
scene.render.engine = "CYCLES"
scene.cycles.device = "CPU"
scene.cycles.samples = int(os.environ.get("SPIKE_SAMPLES", "128"))
try: scene.cycles.use_denoising = True
except Exception: pass
scene.render.resolution_x, scene.render.resolution_y = fr["viewport"]
scene.render.image_settings.file_format = "PNG"
for vt in ("Standard",):
    try: scene.view_settings.view_transform = vt; break
    except TypeError: pass


def render(name):
    scene.render.filepath = os.path.join(out, name)
    bpy.ops.render.render(write_still=True)
    print("SPIKE wrote", scene.render.filepath)


render("modern.png")

clay = bpy.data.materials.new("clay"); clay.use_nodes = True
clay.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.8, 0.8, 0.8, 1)
bpy.context.view_layer.material_override = clay
render("clay.png")

# from above and behind: shows that the stream holds only what the game decided to draw
M2 = np.eye(4)
eye = conv(pos) - fwd * 180 + np.array([0, 0, 220.0])
zc = eye - (conv(pos) + fwd * 250); zc /= np.linalg.norm(zc)
xc = np.cross([0, 0, 1], zc); xc /= np.linalg.norm(xc); yc = np.cross(zc, xc)
M2[:3, 0], M2[:3, 1], M2[:3, 2], M2[:3, 3] = xc, yc, zc, eye
camo.matrix_world = Matrix(M2.tolist())
cam.angle = np.radians(60)
render("overview_clay.png")
bpy.context.view_layer.material_override = None
render("overview.png")
