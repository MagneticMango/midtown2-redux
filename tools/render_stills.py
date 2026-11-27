"""Comparison stills for the realism plan: one dumped frame (tools/framedump.py) rebuilt
in Blender and path-traced (sun, physical sky, light that bounces, haze), either with the
game's own textures ("light") or with upgraded content ("content": textures upscaled 4x
on this machine, freely licensed (CC0) materials for grass, road, pavement and metal,
window glass from the glass masks of tools/detailmaps.py). Run inside `nix develop .#gfx`:

  blender -b --python-exit-code 1 -P tools/render_stills.py -- <frame> <names.json> <outdir> light|content

<names.json> from tools/frametexnames.py. Inputs for "content", all under work/ (derived
from the game, or downloaded: never published):
  work/stills/tex4/<texture id>.png  the frame's textures upscaled (realesrgan-ncnn-vulkan)
  work/cc0/<Material>/               ambientCG materials, 2K JPG
  work/maps/<name>.pam               detail maps (alpha = glass, blue = height)
STILL_SAMPLES (default 256), STILL_SCALE (percent of the frame's size, default 100).
Output is derived from game data: keep it in work/."""
import json
import os
import re
import sys
from collections import defaultdict

import bpy
import numpy as np
from mathutils import Matrix

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import framedump  # noqa: E402

src, names_path, out, variant = sys.argv[sys.argv.index("--") + 1:][:4]
assert variant in ("light", "content")
os.makedirs(out, exist_ok=True)
fr = framedump.load(src)
names = {int(k): v for k, v in json.load(open(names_path)).items()}
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W = lambda *p: os.path.join(ROOT, "work", *p)  # noqa: E731


def conv(p):
    """Game world (right-handed, y up) -> Blender (z up)."""
    p = np.asarray(p)
    return np.stack([p[..., 0], -p[..., 2], p[..., 1]], -1)


def tex_class(tid):
    """What a texture shows, from its name (or, for the two big unnamed ground pictures
    of this frame, from its colour)."""
    n = names.get(tid) or ""
    t = fr["textures"].get(tid)
    if not n and t and t["w"] == 256:
        m = t["rgba"][..., :3].mean((0, 1))
        if m[1] > m[0] * 1.3 and m[1] > m[2] * 1.5: return "grass"
    if "grass" in n: return "grass"
    if re.match(r"^(r\d|rinter|rxwalk|r_)", n): return "road"
    if n.startswith(("swalk", "sw_inter", "s_steps", "sf_concrete")) or "swalk" in n: return "pavement"
    if "metalpole" in n or "pole" in n: return "metal"
    if n.startswith(("vp", "va")): return "vehicle"
    if os.path.exists(W("maps", n + ".pam")) or os.path.exists(W("maps", "auto", n + ".pam")): return "facade"
    return "plain"


bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene

images = {}


def image(tid):
    if tid in images: return images[tid]
    t = fr["textures"][tid]
    up = W("stills", "tex4", f"{tid}.png")
    if variant == "content" and os.path.exists(up):
        img = bpy.data.images.load(up)
        w, h = img.size; px = np.empty(w * h * 4, np.float32); img.pixels.foreach_get(px)
        img.pixels.foreach_set(px.reshape(h, w, 4)[::-1].ravel()); img.pack()
    else:
        img = bpy.data.images.new(f"tex{tid}", t["w"], t["h"], alpha=True)
        img.pixels.foreach_set(t["rgba"].ravel())
        img.pack()
    images[tid] = img
    return img


def read_pam(path):
    data = open(path, "rb").read()
    head, body = data.split(b"ENDHDR\n", 1)
    f = dict(l.split(b" ", 1) for l in head.split(b"\n")[1:] if b" " in l)
    w, h, d = int(f[b"WIDTH"]), int(f[b"HEIGHT"]), int(f[b"DEPTH"])
    return np.frombuffer(body, np.uint8, w * h * d).reshape(h, w, d)


maps = {}


def detail_map(tid):
    """The texture's detail map as a Blender image (r, g: facing; b: height; a: glass), or None."""
    if tid in maps: return maps[tid]
    n = names.get(tid) or ""
    for p in (W("maps", n + ".pam"), W("maps", "auto", n + ".pam")):
        if n and os.path.exists(p):
            a = read_pam(p).astype(np.float32) / 255
            if a.shape[2] < 4: break
            img = bpy.data.images.new(f"map{tid}", a.shape[1], a.shape[0], alpha=True, float_buffer=True)
            img.colorspace_settings.name = "Non-Color"
            img.pixels.foreach_set(a[::-1].ravel())   # pam rows top-down; images bottom-up like the dump's textures
            img.pack()
            maps[tid] = img
            return img
    maps[tid] = None
    return None


cc0_cache = {}


def cc0(name, kind):
    key = (name, kind)
    if key not in cc0_cache:
        p = W("cc0", name, f"{name}_2K-JPG_{kind}.jpg")
        img = bpy.data.images.load(p) if os.path.exists(p) else None
        if img and kind != "Color": img.colorspace_settings.name = "Non-Color"
        cc0_cache[key] = img
    return cc0_cache[key]


CC0 = {"grass": ("Grass004", 2.5), "road": ("Asphalt033", 3.0), "pavement": ("Concrete047A", 2.0), "metal": ("Metal032", 1.0)}

# ---- geometry: one mesh per (texture, kind) ----
groups = defaultdict(lambda: {"pos": [], "nor": [], "uv": [], "tri": [], "n": 0})
skipped = defaultdict(int)


def world_pos(d):
    return (np.c_[d["verts"]["pos"], np.ones(d["nverts"])] @ d["world"])[:, :3]


opaque = {np.round(world_pos(d), 2).tobytes() for d in fr["draws"] if d["nverts"] and not d["rs"]["blend"]}
for d in fr["draws"]:
    rs = d["rs"]
    if not d["nverts"]: skipped["empty"] += 1; continue
    if d["fvf"] & 0xE == 4: skipped["already transformed (2D)"] += 1; continue
    if rs["blend"] and np.round(world_pos(d), 2).tobytes() in opaque:
        skipped["overlay pass over opaque geometry"] += 1; continue
    if not rs["zenable"]: skipped["no depth test (sky, 2D)"] += 1; continue
    if rs["blend"] and (rs["srcblend"], rs["destblend"]) == (2, 2): skipped["additive (glows)"] += 1; continue
    if d["tex"] and names.get(d["tex"]) in ("vpa_shadow",) or (names.get(d["tex"]) or "").endswith("_shadow"):
        skipped["the game's painted shadows"] += 1; continue
    v = d["verts"]
    tri = framedump.triangles(d["prim"], d["nverts"], d["idx"])
    if not len(tri): continue
    if rs["cull"] != 1:
        # a flat piece drawn from both sides (a banner) has its two faces in one plane: a
        # ray through the hidden one would skip the other at the same distance, so only
        # the face toward the camera is kept
        wp = world_pos(d)
        if np.linalg.svd(wp - wp.mean(0), compute_uv=False)[-1] < 1e-3 * max(1.0, float(np.ptp(wp, 0).max())):
            a, b, c = wp[tri[:, 0]], wp[tri[:, 1]], wp[tri[:, 2]]
            v0 = fr["draws"][0]["view"]; cam_pos = -v0[3, :3] @ v0[:3, :3].T
            front = np.einsum("ij,ij->i", np.cross(b - a, c - a), cam_pos - a) > 0
            if front.any() and not front.all():
                skipped["back faces of flat two-sided pieces (triangles)"] += int((~front).sum()); tri = tri[front]
    lit = bool(rs["lighting"])
    mat = d["material"]
    alpha_tex = bool(d["tex"]) and fr["textures"][d["tex"]]["alpha"] and bool(rs["blend"] or rs["atest"])
    glass = lit and bool(rs["blend"]) and mat["diffuse"][3] < 0.9
    glossy = lit and float(mat["specular"][:3].max()) > 0.5
    colour = tuple(np.round(mat["diffuse"][:3], 2)) if lit else (1.0, 1.0, 1.0)
    culled = rs["cull"] != 1   # D3DCULL_NONE = 1: the game draws only the front of the rest
    key = (d["tex"], lit, alpha_tex, glass, glossy, colour, culled)
    g = groups[key]
    g["pos"].append(world_pos(d))
    g["nor"].append(v["normal"] @ d["world"][:3, :3] if "normal" in v.dtype.names else np.zeros((len(v), 3)))
    g["uv"].append(v["uv0"] if "uv0" in v.dtype.names else np.zeros((len(v), 2)))
    g["tri"].append(tri + g["n"])
    g["n"] += len(v)


def material(key):
    tex, lit, alpha_tex, glass, glossy, colour, culled = key
    cls = tex_class(tex) if tex else "plain"
    m = bpy.data.materials.new(f"m_{cls}")
    m.use_nodes = True
    nt = m.node_tree; N, L = nt.nodes, nt.links
    bsdf = N["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (*colour, 1)
    bsdf.inputs["Roughness"].default_value = 0.8
    if glossy or cls == "vehicle" and glossy:
        bsdf.inputs["Roughness"].default_value = 0.3
        bsdf.inputs["Coat Weight"].default_value = 1.0
    colour_out = None
    if tex:
        node = N.new("ShaderNodeTexImage"); node.image = image(tex); node.interpolation = "Linear"
        colour_out = node.outputs["Color"]
        if colour != (1.0, 1.0, 1.0):
            mix = N.new("ShaderNodeMix"); mix.data_type = "RGBA"; mix.blend_type = "MULTIPLY"; mix.inputs["Factor"].default_value = 1
            L.new(colour_out, mix.inputs["A"]); mix.inputs["B"].default_value = (*colour, 1)
            colour_out = mix.outputs["Result"]
        if alpha_tex: L.new(node.outputs["Alpha"], bsdf.inputs["Alpha"])
    if variant == "content" and cls in CC0 and cc0(CC0[cls][0], "Color"):
        name, metres = CC0[cls]
        # world-space projection: the game's pictures repeat at their own size, the
        # materials at a size of their own
        geo = N.new("ShaderNodeNewGeometry")
        mp = N.new("ShaderNodeMapping"); mp.inputs["Scale"].default_value = (1 / metres,) * 3
        L.new(geo.outputs["Position"], mp.inputs["Vector"])

        def cimg(kind):
            n = N.new("ShaderNodeTexImage"); n.image = cc0(name, kind); n.projection = "BOX"; n.projection_blend = 0.3
            L.new(mp.outputs["Vector"], n.inputs["Vector"]); return n
        col = cimg("Color").outputs["Color"]
        if cls == "road" and colour_out is not None:
            # keep the game's markings: where its picture is much brighter than asphalt
            sep = N.new("ShaderNodeRGBToBW"); L.new(colour_out, sep.inputs["Color"])
            mr = N.new("ShaderNodeMapRange"); mr.inputs["From Min"].default_value = 0.35; mr.inputs["From Max"].default_value = 0.5
            L.new(sep.outputs["Val"], mr.inputs["Value"])
            mix = N.new("ShaderNodeMix"); mix.data_type = "RGBA"
            L.new(mr.outputs["Result"], mix.inputs["Factor"]); L.new(col, mix.inputs["A"]); L.new(colour_out, mix.inputs["B"])
            col = mix.outputs["Result"]
        elif cls == "pavement" and colour_out is not None:
            # the game's slabs and joints, the material's grain over them
            mix = N.new("ShaderNodeMix"); mix.data_type = "RGBA"; mix.blend_type = "OVERLAY"; mix.inputs["Factor"].default_value = 0.6
            L.new(colour_out, mix.inputs["A"]); L.new(col, mix.inputs["B"]); col = mix.outputs["Result"]
        L.new(col, bsdf.inputs["Base Color"])
        if cc0(name, "Roughness"): L.new(cimg("Roughness").outputs["Color"], bsdf.inputs["Roughness"])
        if cc0(name, "Metalness"): L.new(cimg("Metalness").outputs["Color"], bsdf.inputs["Metallic"])
        if cc0(name, "NormalGL"):
            nm = N.new("ShaderNodeNormalMap"); nm.space = "TANGENT"
            # box projection has no tangents of its own: a bump from the height reads the same
            bump = N.new("ShaderNodeBump"); bump.inputs["Distance"].default_value = 0.02 * metres
            if cc0(name, "Displacement"): L.new(cimg("Displacement").outputs["Color"], bump.inputs["Height"])
            L.new(bump.outputs["Normal"], bsdf.inputs["Normal"])
    elif colour_out is not None:
        L.new(colour_out, bsdf.inputs["Base Color"])
        if variant == "content":
            dm = detail_map(tex) if cls == "facade" else None
            if dm is not None:
                mnode = N.new("ShaderNodeTexImage"); mnode.image = dm; mnode.interpolation = "Closest"
                sepc = N.new("ShaderNodeSeparateColor"); L.new(mnode.outputs["Color"], sepc.inputs["Color"])
                bump = N.new("ShaderNodeBump"); bump.inputs["Distance"].default_value = 0.15
                L.new(sepc.outputs["Blue"], bump.inputs["Height"]); L.new(bump.outputs["Normal"], bsdf.inputs["Normal"])
                # glass: smooth and reflective, its own picture darkened
                mr = N.new("ShaderNodeMapRange"); mr.inputs["To Min"].default_value = 0.75; mr.inputs["To Max"].default_value = 0.04
                L.new(mnode.outputs["Alpha"], mr.inputs["Value"]); L.new(mr.outputs["Result"], bsdf.inputs["Roughness"])
                sp = N.new("ShaderNodeMapRange"); sp.inputs["To Min"].default_value = 0.5; sp.inputs["To Max"].default_value = 1.0
                L.new(mnode.outputs["Alpha"], sp.inputs["Value"]); L.new(sp.outputs["Result"], bsdf.inputs["Specular IOR Level"])
            else:
                bw = N.new("ShaderNodeRGBToBW"); L.new(colour_out, bw.inputs["Color"])
                bump = N.new("ShaderNodeBump"); bump.inputs["Distance"].default_value = 0.01; bump.inputs["Strength"].default_value = 0.4
                L.new(bw.outputs["Val"], bump.inputs["Height"]); L.new(bump.outputs["Normal"], bsdf.inputs["Normal"])
    if cls == "vehicle" and glossy:
        bsdf.inputs["Roughness"].default_value = 0.25
    if glass:
        bsdf.inputs["Alpha"].default_value = 0.3
        bsdf.inputs["Roughness"].default_value = 0.03
    if culled:
        # the back of a surface the game culls is not there: transparent to every ray
        geo = N.new("ShaderNodeNewGeometry"); tr = N.new("ShaderNodeBsdfTransparent"); mx = N.new("ShaderNodeMixShader")
        out = N["Material Output"]
        L.new(geo.outputs["Backfacing"], mx.inputs["Fac"])
        a, b = (mx.inputs[1], mx.inputs[2]) if os.environ.get("STILL_CULL_FLIP") != "1" else (mx.inputs[2], mx.inputs[1])
        L.new(bsdf.outputs["BSDF"], a); L.new(tr.outputs["BSDF"], b)
        L.new(mx.outputs["Shader"], out.inputs["Surface"])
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
    if key[1]:
        nor = conv(np.concatenate(g["nor"]))
        nor /= np.maximum(np.linalg.norm(nor, axis=1, keepdims=True), 1e-9)
        if len(me.vertices) == len(nor):
            me.polygons.foreach_set("use_smooth", np.ones(len(me.polygons), bool))
            me.normals_split_custom_set_from_vertices(nor.tolist())
    me.materials.append(material(key))
    ob = bpy.data.objects.new("geo", me)
    scene.collection.objects.link(ob)
    objects.append(ob); ntri += len(tri)
print(f"STILLS scene: {len(objects)} meshes, {ntri} triangles, skipped {dict(skipped)}")

# ---- camera ----
view, proj = fr["draws"][0]["view"], fr["draws"][0]["proj"]
rot = view[:3, :3]
pos = -view[3, :3] @ rot.T
right, up, fwd = conv(rot[:, 0]), conv(rot[:, 1]), conv(rot[:, 2])
cam = bpy.data.cameras.new("cam")
cam.sensor_fit = "HORIZONTAL"; cam.angle = 2 * np.arctan(1 / proj[0, 0]); cam.clip_start = 0.3; cam.clip_end = 8000
camo = bpy.data.objects.new("cam", cam)
M = np.eye(4); M[:3, 0], M[:3, 1], M[:3, 2], M[:3, 3] = right, up, -fwd, conv(pos)
camo.matrix_world = Matrix(M.tolist())
scene.collection.objects.link(camo); scene.camera = camo

# ---- light: the game's sun, a physical sky, haze ----
lights = max((d["lights"] for d in fr["draws"]), key=len)
sun_dir = conv(max(lights, key=lambda l: float(l["diffuse"].sum()))["dir"])
sun_dir = sun_dir / np.linalg.norm(sun_dir)
to_sun = -sun_dir
sun = bpy.data.lights.new("sun", "SUN"); sun.energy = float(os.environ.get("STILL_SUN", "4.0")); sun.angle = np.radians(0.55)
sun.color = (1.0, 0.96, 0.9)
suno = bpy.data.objects.new("sun", sun)
z = to_sun; x = np.cross([0, 0, 1], z); x /= np.linalg.norm(x); y = np.cross(z, x)
S = np.eye(4); S[:3, 0], S[:3, 1], S[:3, 2] = x, y, z
suno.matrix_world = Matrix(S.tolist())
scene.collection.objects.link(suno)
world = bpy.data.worlds.new("world"); world.use_nodes = True
wn, wl = world.node_tree.nodes, world.node_tree.links
sky = wn.new("ShaderNodeTexSky")
for t in ("MULTIPLE_SCATTERING", "SINGLE_SCATTERING", "NISHITA"):
    try: sky.sky_type = t; break
    except TypeError: pass
try: sky.sun_disc = False
except AttributeError: pass
sky.sun_elevation = float(np.arcsin(to_sun[2])); sky.sun_rotation = float(np.arctan2(to_sun[0], to_sun[1]))
wn["Background"].inputs["Strength"].default_value = float(os.environ.get("STILL_SKY", "0.25"))
wl.new(sky.outputs["Color"], wn["Background"].inputs["Color"])
scene.world = world

# ---- render ----
scene.render.engine = "CYCLES"
scene.cycles.device = "CPU"
scene.cycles.samples = int(os.environ.get("STILL_SAMPLES", "256"))
scene.cycles.max_bounces = 6
scene.cycles.use_denoising = True
scene.render.resolution_x, scene.render.resolution_y = fr["viewport"]
scene.render.resolution_percentage = int(os.environ.get("STILL_SCALE", "100"))
scene.render.image_settings.file_format = "PNG"
for vt in ("AgX", "Filmic", "Standard"):
    try: scene.view_settings.view_transform = vt; break
    except TypeError: pass
scene.view_settings.exposure = float(os.environ.get("STILL_EXPOSURE", "0.0"))
if os.environ.get("STILL_BORDER"):   # "x0 y0 x1 y1", fractions of the picture from its top left
    x0, y0, x1, y1 = map(float, os.environ["STILL_BORDER"].split())
    scene.render.use_border = True; scene.render.use_crop_to_border = True
    scene.render.border_min_x, scene.render.border_max_x = x0, x1
    scene.render.border_min_y, scene.render.border_max_y = 1 - y1, 1 - y0
look = os.environ.get("STILL_LOOK", "")
if look:
    try: scene.view_settings.look = look
    except TypeError: print("STILLS no look", look)
scene.render.filepath = os.path.join(out, f"{variant}.png")
bpy.ops.render.render(write_still=True)
print("STILLS wrote", scene.render.filepath)

# Distance from the camera, for the haze tools/stills_post.py lays over the picture (a
# volume in the world would also dim the sun over an endless path).
dist = bpy.data.materials.new("distance"); dist.use_nodes = True
N, L = dist.node_tree.nodes, dist.node_tree.links
for n in list(N):
    if n.type != "OUTPUT_MATERIAL": N.remove(n)
cd = N.new("ShaderNodeCameraData"); dv = N.new("ShaderNodeMath"); dv.operation = "DIVIDE"; dv.inputs[1].default_value = 4000.0
em = N.new("ShaderNodeEmission")
L.new(cd.outputs["View Distance"], dv.inputs[0]); L.new(dv.outputs[0], em.inputs["Color"])
L.new(em.outputs["Emission"], N["Material Output"].inputs["Surface"])
bpy.context.view_layer.material_override = dist
wn["Background"].inputs["Strength"].default_value = 0.0
for ob in list(scene.objects):
    if ob.type == "LIGHT": ob.hide_render = True
scene.cycles.samples = 1; scene.cycles.use_denoising = False; scene.cycles.max_bounces = 0
scene.render.filter_size = 0.01
scene.view_settings.view_transform = "Standard"; scene.view_settings.exposure = 0; scene.view_settings.look = "None"
scene.display_settings.display_device = "sRGB"
try: scene.view_settings.view_transform = "Raw"
except TypeError: pass
scene.render.image_settings.color_mode = "BW"; scene.render.image_settings.color_depth = "16"
scene.render.filepath = os.path.join(out, f"{variant}-distance.png")
bpy.ops.render.render(write_still=True)
print("STILLS wrote", scene.render.filepath)
