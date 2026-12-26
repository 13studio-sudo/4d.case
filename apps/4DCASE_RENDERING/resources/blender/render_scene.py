# 4D CASE RENDERING -> Blender Cycles bridge.
# blender -b --factory-startup -P render_scene.py -- scene.json
# Builds the studio exported by 4D CASE RENDERING (model, materials, softboxes, boards, floor, world, camera)
# and renders it with Cycles. Prints "CASE3D: <status>" lines for the app.
import bpy, json, sys, os, math
from mathutils import Vector

def say(msg):
    print("CASE3D: " + msg, flush=True)

args = sys.argv[sys.argv.index("--") + 1:]
cfg_path = args[0]
cfg = json.load(open(cfg_path, encoding="utf-8"))
base_dir = os.path.dirname(cfg_path)
R = cfg["render"]

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"

# ---- device
device = "CPU"
if R.get("gpu", True):
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for kind in ("OPTIX", "CUDA", "HIP", "ONEAPI", "METAL"):
        try:
            prefs.compute_device_type = kind
            prefs.get_devices()
            devs = [d for d in prefs.devices if d.type == kind]
            if devs:
                for d in prefs.devices:
                    d.use = d.type == kind
                device = kind
                break
        except Exception:
            pass
scene.cycles.device = "GPU" if device != "CPU" else "CPU"
say("Cycles on " + device)

scene.cycles.samples = int(R["samples"])
scene.cycles.use_adaptive_sampling = True
scene.cycles.use_denoising = bool(R["denoise"])
try:
    scene.cycles.denoiser = "OPTIX" if device == "OPTIX" else "OPENIMAGEDENOISE"
except Exception:
    pass
scene.cycles.max_bounces = int(R["bounces"])
scene.cycles.glossy_bounces = int(R["bounces"])
scene.cycles.transmission_bounces = int(R["bounces"])
scene.cycles.sample_clamp_indirect = 20.0
scene.render.resolution_x = int(R["width"])
scene.render.resolution_y = int(R["height"])
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = "PNG"
scene.render.image_settings.color_mode = "RGBA"
scene.render.filepath = R["output"]
try:
    scene.view_settings.view_transform = R.get("view", "AgX")
except Exception:
    scene.view_settings.view_transform = "Standard"
scene.view_settings.exposure = float(R.get("exposure", 0.0))

# ---- materials

def pattern_nodes(nt, p, kind, base, pat, scale):
    """Wood grain / concrete / grid in Cycles, close to the real-time patterns."""
    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (scale, scale, scale)
    nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].color = (base[0], base[1], base[2], 1)
    ramp.color_ramp.elements[1].color = (pat[0], pat[1], pat[2], 1)
    if kind == 11:      # wood: stretched rings
        wv = nt.nodes.new("ShaderNodeTexWave")
        wv.wave_type = "RINGS"
        wv.inputs["Scale"].default_value = 2.0
        wv.inputs["Distortion"].default_value = 6.0
        wv.inputs["Detail"].default_value = 3.0
        sep = nt.nodes.new("ShaderNodeMapping")
        sep.inputs["Scale"].default_value = (0.08, 1.0, 1.0)
        nt.links.new(mp.outputs["Vector"], sep.inputs["Vector"])
        nt.links.new(sep.outputs["Vector"], wv.inputs["Vector"])
        nt.links.new(wv.outputs["Fac"], ramp.inputs["Fac"])
    elif kind == 12:    # concrete
        nz = nt.nodes.new("ShaderNodeTexNoise")
        nz.inputs["Scale"].default_value = 2.0
        nz.inputs["Detail"].default_value = 6.0
        nt.links.new(mp.outputs["Vector"], nz.inputs["Vector"])
        nt.links.new(nz.outputs["Fac"], ramp.inputs["Fac"])
    else:               # grid / turntable lines
        br = nt.nodes.new("ShaderNodeTexBrick")
        br.inputs["Scale"].default_value = 1.0
        br.inputs["Mortar Size"].default_value = 0.01
        br.offset = 0.0
        br.inputs["Brick Width"].default_value = 1.0
        br.inputs["Row Height"].default_value = 1.0
        br.inputs["Color1"].default_value = (base[0], base[1], base[2], 1)
        br.inputs["Color2"].default_value = (base[0], base[1], base[2], 1)
        br.inputs["Mortar"].default_value = (pat[0], pat[1], pat[2], 1)
        nt.links.new(mp.outputs["Vector"], br.inputs["Vector"])
        nt.links.new(br.outputs["Color"], p.inputs["Base Color"])
        return
    nt.links.new(ramp.outputs["Color"], p.inputs["Base Color"])

def mnode(nt, op, a, b=None, c=None):
    """Math node; a / b / c are numbers or sockets. Returns the output socket."""
    n = nt.nodes.new("ShaderNodeMath")
    n.operation = op
    for i, v in enumerate((a, b, c)):
        if v is None:
            continue
        if isinstance(v, (int, float)):
            n.inputs[i].default_value = v
        else:
            nt.links.new(v, n.inputs[i])
    return n.outputs[0]

def sstep(nt, lo, hi, x):
    n = nt.nodes.new("ShaderNodeMapRange")
    n.interpolation_type = "SMOOTHSTEP"
    n.inputs["From Min"].default_value = lo
    n.inputs["From Max"].default_value = hi
    nt.links.new(x, n.inputs["Value"])
    return n.outputs["Result"]

def noise(nt, vec, scale, detail=3.0):
    n = nt.nodes.new("ShaderNodeTexNoise")
    n.inputs["Scale"].default_value = scale
    n.inputs["Detail"].default_value = detail
    nt.links.new(vec, n.inputs["Vector"])
    return n.outputs["Fac"] if "Fac" in n.outputs else n.outputs[0]

def mixcol(nt, fac, a, b):
    n = nt.nodes.new("ShaderNodeMix")
    n.data_type = "RGBA"
    for sock, v in ((n.inputs[0], fac), (n.inputs[6], a), (n.inputs[7], b)):
        if isinstance(v, (int, float)):
            sock.default_value = v
        elif isinstance(v, (tuple, list)):
            sock.default_value = (v[0], v[1], v[2], 1)
        else:
            nt.links.new(v, sock)
    return n.outputs[2]

def photo_nodes(nt, p, kind, m, base):
    """Cast metal, tyre rubber, hot exhaust metal and nylon: the same recipe as photoMaterial() in pathtrace.comp."""
    k, pat, sc = float(m.get("pattern", 1.0)), m.get("patternColor", [0.1, 0.1, 0.1]), max(float(m.get("texScale", 1.0)), 0.01)
    metal, rough0 = float(m.get("metallic", 0.0)), float(m.get("roughness", 0.4))
    geo = nt.nodes.new("ShaderNodeNewGeometry")
    pos = geo.outputs["Position"]
    def mapped(vec, s):
        mp = nt.nodes.new("ShaderNodeMapping")
        mp.inputs["Scale"].default_value = s
        nt.links.new(vec, mp.inputs["Vector"])
        return mp.outputs["Vector"]
    def full(x):                             # noise stretched to 0..1 like nz()
        n = nt.nodes.new("ShaderNodeMapRange"); n.clamp = True
        n.inputs["From Min"].default_value = 0.30; n.inputs["From Max"].default_value = 0.70
        nt.links.new(x, n.inputs["Value"])
        return n.outputs["Result"]
    mul = lambda a, b: mnode(nt, "MULTIPLY", a, b)
    add = lambda a, b: mnode(nt, "ADD", a, b)
    sub = lambda a, b: mnode(nt, "SUBTRACT", a, b)
    def value(col, fac):                     # colour times a number
        h = nt.nodes.new("ShaderNodeHueSaturation")
        if isinstance(col, (list, tuple)):
            h.inputs["Color"].default_value = (col[0], col[1], col[2], 1)
        else:
            nt.links.new(col, h.inputs["Color"])
        nt.links.new(fac, h.inputs["Value"])
        return h.outputs[0]
    def vmath(op, a, b=None):
        n = nt.nodes.new("ShaderNodeVectorMath"); n.operation = op
        for i, x in enumerate((a, b)):
            if x is None:
                continue
            if isinstance(x, tuple):
                n.inputs[i].default_value = x
            else:
                nt.links.new(x, n.inputs[i])
        return n.outputs["Value"] if op in ("DOT_PRODUCT", "LENGTH") else n.outputs["Vector"]
    def times(v, f):
        n = nt.nodes.new("ShaderNodeVectorMath"); n.operation = "SCALE"
        nt.links.new(v, n.inputs[0])
        if isinstance(f, float):
            n.inputs["Scale"].default_value = f
        else:
            nt.links.new(f, n.inputs["Scale"])
        return n.outputs["Vector"]
    def attr(name, out="Vector"):            # what shape_of() found out about each part
        n = nt.nodes.new("ShaderNodeAttribute"); n.attribute_type = "OBJECT"; n.attribute_name = name
        return n.outputs[out]
    def combine(x, y, z):
        n = nt.nodes.new("ShaderNodeCombineXYZ")
        for i, v in enumerate((x, y, z)):
            if isinstance(v, (int, float)):
                n.inputs[i].default_value = v
            else:
                nt.links.new(v, n.inputs[i])
        return n.outputs[0]
    def vpick(f, a, b):
        return vmath("ADD", times(a, f), times(b, sub(1.0, f)))
    gt = lambda a, b: mnode(nt, "GREATER_THAN", a, b)
    pick = lambda f, a, b: add(mul(f, a), mul(sub(1.0, f), b))
    absn = lambda a: mnode(nt, "ABSOLUTE", a)
    nrm = geo.outputs["Normal"]
    def split(v):
        n = nt.nodes.new("ShaderNodeSeparateXYZ"); nt.links.new(v, n.inputs[0]); return n.outputs
    def stretch(direction, amount):          # the highlight is drawn out along this direction
        if "Anisotropic" in p.inputs:
            p.inputs["Anisotropic"].default_value = amount
        if "Tangent" in p.inputs:
            nt.links.new(direction, p.inputs["Tangent"])
    if kind in (18, 22):
        axis = attr("cr_axis"); R = attr("cr_radius", "Fac"); isround = gt(R, 0.0)
        d = vmath("SUBTRACT", pos, attr("cr_centre")); w = vmath("DOT_PRODUCT", d, axis)
        radial = vmath("SUBTRACT", d, times(axis, w)); rad = vmath("LENGTH", radial)
        side = mul(sstep(nt, 0.35, 0.75, absn(vmath("DOT_PRODUCT", nrm, axis))), isround)
    q = mapped(pos, (sc, sc, sc))
    if kind == 25:                           # metallic paint: tilted flakes, two sizes of flecks, waves in the clear coat only
        big, mid = full(noise(nt, q, 1000.0, 4.0)), full(noise(nt, q, 2000.0, 4.0))
        ramp = lambda x, a, b: mnode(nt, "MINIMUM", mnode(nt, "MAXIMUM", mul(sub(x, a), 1.0 / (b - a)), 0.0), 1.0)
        fc, spread = m.get("flakeColor", [0.8, 0.8, 0.8]), 2.0 * float(m.get("flakeSpread", 0.1))
        col = mixcol(nt, ramp(big, 0.0, 0.46), tuple(pat), tuple(base))
        col = value(col, sub(1.0, mul(ramp(big, 0.46, 1.06), 0.55)))
        col = mixcol(nt, 0.10, col, mixcol(nt, ramp(mid, 0.0, 0.45), tuple(fc), tuple(base)))
        nt.links.new(mixcol(nt, min(1.0, k), tuple(base), col), p.inputs["Base Color"])
        p.inputs["Metallic"].default_value = 1.0
        wn = nt.nodes.new("ShaderNodeTexWhiteNoise"); wn.noise_dimensions = "3D"
        fs = float(m.get("flakeScale", 20000.0))
        nt.links.new(vmath("FLOOR", vmath("MULTIPLY", pos, (fs, fs, fs))), wn.inputs["Vector"])
        tilt = times(vmath("SUBTRACT", wn.outputs["Color"], (0.5, 0.5, 0.5)), spread)
        nt.links.new(vmath("NORMALIZE", vmath("ADD", nrm, tilt)), p.inputs["Normal"])
        bp = nt.nodes.new("ShaderNodeBump"); bp.inputs["Strength"].default_value = 1.0; bp.inputs["Distance"].default_value = 1.0
        nt.links.new(mul(noise(nt, q, 1000.0, 0.0), 0.014 * min(1.0, k) / 1000.0 / sc / max(1.0, sc)), bp.inputs["Height"])
        nt.links.new(bp.outputs["Normal"], p.inputs["Coat Normal"])
        return
    cast_, tyre, hot = kind == 17, kind == 18, kind == 19
    st = mapped(q, (0.45, 1.0, 1.0))
    big = full(noise(nt, st if hot else q, 7.0 if cast_ else 5.5 if hot else 9.0, 4.0))
    mid = full(noise(nt, q, {17: 31.0, 18: 36.0, 19: 27.0}.get(kind, 22.0), 4.0))
    grain = sc if kind in (17, 20) else max(sc * 0.2, 1.0) if kind == 24 else 1.0      # the fine grain follows the texture scale too (foam: from 5 on)
    fine = noise(nt, pos, {17: 850.0 * grain, 18: 1000.0, 19: 700.0}.get(kind, 1500.0 * grain), 0.0)
    height = mul(noise(nt, pos, {17: 900.0 * grain, 18: 1100.0, 19: 650.0}.get(kind, 1500.0 * grain), 0.0), {17: 0.13 / 900 / grain, 18: 0.13 / 1100, 19: 0.05 / 650}.get(kind, 0.17 / 1500 / grain))
    f2, a2 = {17: (170.0 * sc, 0.022), 18: (75.0 * sc, 0.015), 19: (16.0 * sc, 0.006)}.get(kind, (520.0 * grain, 0.05))
    height = add(height, mul(noise(nt, pos, f2, 0.0), a2 / f2))
    if cast_:
        stain = sstep(nt, 0.42, 0.88, add(mul(big, 0.55), mul(mid, 0.45)))
        col = value(mixcol(nt, mul(stain, 0.60 * k), tuple(base), tuple(pat)), add(1.0 - 0.08 * k, mul(fine, 0.16 * k)))
        rough = add(add(rough0 - 0.12 * k, mul(mid, 0.16 * k)), add(mul(fine, 0.10 * k), mul(stain, 0.05 * k)))
    elif tyre:
        rr = mnode(nt, "DIVIDE", rad, mnode(nt, "MAXIMUM", R, 0.001))
        ruv = times(radial, mnode(nt, "DIVIDE", 1.6, mnode(nt, "MAXIMUM", rad, 0.001)))
        lines = pick(isround, full(noise(nt, vmath("ADD", ruv, combine(mul(rr, 17.0), mul(rr, 9.0), mul(rr, 13.0))), 1.0, 2.0)), 0.5)
        near = lambda at, wide: sub(1.0, sstep(nt, 0.0, wide, absn(sub(rr, at))))
        ring = mul(isround, add(near(0.905, 0.045), mul(near(0.77, 0.03), 0.7)))
        side = pick(isround, side, 1.0)
        level = add(add(mul(big, 0.22), mul(mid, 0.20)), add(mul(lines, 0.38), mul(mul(ring, 0.38), add(0.4, mid))))
        bloom = mul(sstep(nt, 0.30, 0.95, level), add(0.35, mul(side, 0.65)))
        col = value(mixcol(nt, mul(bloom, 0.55 * k), tuple(base), tuple(pat)), add(1.0 - 0.125 * k, mul(fine, 0.25 * k)))
        broad = full(noise(nt, q, 5.0, 4.0))
        rough = add(add(rough0 - 0.18 * k, mul(bloom, 0.20 * k)), add(mul(broad, 0.18 * k), mul(sub(1.0, side), 0.14 * k)))
    elif hot:
        heat = full(noise(nt, st, 3.2, 4.0))
        t = mixcol(nt, sstep(nt, 0.25, 0.50, heat), (1.0, 1.0, 1.0), (1.05, 0.86, 0.68))
        t = mixcol(nt, sstep(nt, 0.50, 0.68, heat), t, (0.80, 0.70, 0.78))
        t = mixcol(nt, sstep(nt, 0.68, 0.88, heat), t, (0.66, 0.78, 0.98))
        mu = nt.nodes.new("ShaderNodeMix"); mu.data_type = "RGBA"; mu.blend_type = "MULTIPLY"; mu.inputs[0].default_value = min(1.0, 0.38 * k)
        mu.inputs[6].default_value = (base[0], base[1], base[2], 1); nt.links.new(t, mu.inputs[7])
        dark = mul(sstep(nt, 0.34, 0.92, add(mul(big, 0.70), mul(mid, 0.30))), k)
        rub = noise(nt, mapped(q, (7.0, 210.0, 210.0)), 1.0, 0.0)
        col = value(mixcol(nt, mul(dark, 0.82), mu.outputs[2], tuple(pat)), add(1.0 - 0.16 * k, add(mul(fine, 0.14 * k), mul(rub, 0.18 * k))))
        rough = add(add(rough0 - 0.13 * k, mul(dark, 0.30)), add(mul(rub, 0.14 * k), mul(mid, 0.12 * k)))
        nt.links.new(mul(sub(1.0, mul(dark, 0.55)), metal), p.inputs["Metallic"])
    elif kind == 22:                         # milled or turned metal: fine cutter lines
        X, Y, Z = split(pos)[0:3]
        n3 = [absn(o) for o in list(split(nrm))[:3]]
        top = mul(gt(n3[2], n3[0]), gt(n3[2], n3[1]))
        cut = pick(isround, pick(side, rad, w), pick(top, Y, Z))
        across = vmath("NORMALIZE", radial)
        spokes, (angle0, rim) = float(m.get("flakeScale", 20000.0)), list(m.get("flakeColor", [0.8, 0.8, 0.8]))[:2]
        if 1.5 < spokes < 100.0:             # a wheel: every spoke is brushed along its own length, as in the viewport
            ax_ = split(axis); ax_x, ax_z = gt(ax_[0], 0.5), gt(ax_[2], 0.5)
            const = lambda *v: vmath("ADD", v, (0.0, 0.0, 0.0))
            u = vpick(ax_x, const(0.0, -1.0, 0.0), const(1.0, 0.0, 0.0)); v = vpick(ax_z, const(0.0, -1.0, 0.0), const(0.0, 0.0, 1.0))
            step = 2 * math.pi / spokes
            num = mnode(nt, "ROUND", mul(sub(mnode(nt, "ARCTAN2", vmath("DOT_PRODUCT", d, v), vmath("DOT_PRODUCT", d, u)), angle0), 1.0 / step))
            th = add(mul(num, step), angle0)
            along = vmath("SUBTRACT", times(v, mnode(nt, "COSINE", th)), times(u, mnode(nt, "SINE", th)))
            on = mul(mul(isround, gt(side, 0.5)), sub(1.0, gt(rad, rim)))
            cut = pick(on, add(vmath("DOT_PRODUCT", radial, along), mul(num, 0.037)), cut); across = vpick(on, along, across)
        cut = mul(cut, sc)                   # texture scale: 2 = lines half as wide
        l1 = full(noise(nt, combine(mul(cut, 5200.0), vmath("DOT_PRODUCT", q, (9.0, 9.0, 9.0)), 3.0), 1.0, 0.0))
        l2 = full(noise(nt, combine(mul(cut, 900.0), 7.0, 1.0), 1.0, 0.0))
        path = sub(add(mul(l1, 0.6), mul(l2, 0.4)), 0.5)
        col = value(mixcol(nt, mul(sstep(nt, 0.35, 0.8, add(mul(l2, 0.6), mul(mid, 0.4))), min(1.0, 0.45 * k)), tuple(base), tuple(pat)),
                    add(1.0 - 0.05 * k, add(mul(path, 0.35 * k), mul(fine, 0.10 * k))))
        rough = add(rough0 - 0.03 * k, add(mul(path, 0.10 * k), mul(mid, 0.06 * k)))
        height = add(mul(l1, 0.02 / 5200), mul(l2, 0.025 / 900))
        flat = vpick(top, vmath("ADD", (0.0, 1.0, 0.0), (0.0, 0.0, 0.0)), vmath("ADD", (0.0, 0.0, 1.0), (0.0, 0.0, 0.0)))
        stretch(vpick(isround, vpick(side, across, axis), flat), min(0.8, 0.6 * k))
    elif kind == 23:                         # carbon plate: 2x2 twill on the faces, layers on the cut edges
        plate = attr("cr_plate"); isplate = gt(vmath("LENGTH", plate), 0.5)
        n3 = [absn(o) for o in list(split(nrm))[:3]]; pl = split(plate)
        n3[2] = mul(n3[2], 1.7)               # tilted wings count as lying, as in the viewport
        isx = pick(isplate, gt(pl[0], 0.5), mul(gt(n3[0], n3[1]), gt(n3[0], n3[2])))
        isz = pick(isplate, gt(pl[2], 0.5), mul(sub(1.0, isx), gt(n3[2], n3[1])))
        qx, qy, qz = split(q)[0:3]; ny = mul(qy, -1.0)
        pu, pv = mul(pick(isx, ny, qx), 1 / 0.0021), mul(pick(isz, ny, qz), 1 / 0.0021)
        cu, cv = mnode(nt, "FLOOR", pu), mnode(nt, "FLOOR", pv)
        fu, fv = sub(sub(pu, cu), 0.5), sub(sub(pv, cv), 0.5)
        s4 = mnode(nt, "FLOORED_MODULO", add(cu, cv), 4.0)
        warp = sub(1.0, gt(s4, 1.5))
        t, al = pick(warp, fv, fu), pick(warp, fu, fv)
        bow = add(mnode(nt, "FLOORED_MODULO", s4, 2.0), sub(al, 0.5))
        gap = sstep(nt, 0.38, 0.5, absn(t))
        fib = full(noise(nt, combine(mul(pick(warp, pv, pu), 26.0), pick(warp, pu, pv), mul(warp, 8.0)), 1.0, 0.0))
        lay = mnode(nt, "DIVIDE", vmath("DOT_PRODUCT", q, plate), 0.00022); lid = mnode(nt, "FLOOR", lay)
        wn = nt.nodes.new("ShaderNodeTexWhiteNoise"); wn.noise_dimensions = "1D"; nt.links.new(lid, wn.inputs["W"])
        ply = add(0.175, add(mul(mul(wn.outputs["Value"], 0.9), add(fine, 0.5)), mul(mid, 0.35)))
        edge = mul(isplate, sub(1.0, gt(absn(vmath("DOT_PRODUCT", nrm, plate)), 0.6)))
        amount = pick(edge, mul(ply, 0.6 * k), mul(mul(add(0.25, mul(fib, 0.55)), pick(warp, 1.0, 0.45)), k))
        dark = pick(edge, mul(sstep(nt, 0.75, 1.0, sub(lay, lid)), 0.5 * k), mul(gap, 0.8 * k))
        col = value(mixcol(nt, mnode(nt, "MINIMUM", amount, 1.0), tuple(base), tuple(pat)), sub(1.0, dark))
        rough = add(rough0, pick(edge, 0.12 * k, add(mul(sub(fib, 0.5), 0.12 * k), mul(gap, 0.10 * k))))
        relief = add(mul(mul(t, t), -0.14 * 0.0021), mul(mul(bow, bow), -0.055 * 0.0021))
        height = mul(sub(1.0, edge), relief)
        ex, ey, ez = [vmath("ADD", v_, (0.0, 0.0, 0.0)) for v_ in ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))]
        U, V = vpick(isx, ey, ex), vpick(isz, ey, ez)
        stretch(vpick(warp, V, U), 0.75)
    elif kind == 24:                         # closed cell foam
        col = value(tuple(base), add(1.0 - 0.9 * k, add(mul(full(noise(nt, pos, 620.0 * grain, 1.0)), 1.5 * k), mul(mid, 0.3 * k))))
        rough = add(1.0, 0.0)
        height = add(mul(noise(nt, pos, 900.0 * grain, 0.0), 1.6 / 900 / grain), mul(noise(nt, pos, 420.0 * grain, 0.0), 1.2 / 420 / grain))
    else:
        val = add(1.0 - 0.275 * k, add(mul(fine, 0.30 * k), mul(mid, 0.25 * k)))
        rough = add(rough0 - 0.09 * k, add(mul(fine, 0.10 * k), mul(mid, 0.08 * k)))
        if kind == 21:                       # honeycomb ribs on the plane the surface looks at most
            sp, ns = nt.nodes.new("ShaderNodeSeparateXYZ"), nt.nodes.new("ShaderNodeSeparateXYZ")
            nt.links.new(mapped(q, (1 / 0.042,) * 3), sp.inputs[0]); nt.links.new(geo.outputs["Normal"], ns.inputs[0])
            x, y, z = sp.outputs[0], sp.outputs[1], sp.outputs[2]
            an = [mnode(nt, "ABSOLUTE", ns.outputs[i]) for i in range(3)]
            gt = lambda a, b: mnode(nt, "GREATER_THAN", a, b)
            isx = mul(gt(an[0], an[1]), gt(an[0], an[2]))
            pick = lambda f, a, b: add(mul(f, a), mul(sub(1.0, f), b))
            isz = mul(sub(1.0, isx), gt(an[2], an[1]))
            u, v = pick(isx, y, x), pick(isx, z, pick(isz, y, z))
            u2, v2 = u, v
            r3 = math.sqrt(3.0)
            fm = lambda a, b: mnode(nt, "FLOORED_MODULO", a, b)
            a_, b_ = [sub(fm(u2, 1.0), 0.5), sub(fm(v2, r3), r3 / 2)], [sub(fm(sub(u2, 0.5), 1.0), 0.5), sub(fm(sub(v2, r3 / 2), r3), r3 / 2)]
            near = gt(add(mul(b_[0], b_[0]), mul(b_[1], b_[1])), add(mul(a_[0], a_[0]), mul(a_[1], a_[1])))
            gx, gy = mnode(nt, "ABSOLUTE", pick(near, a_[0], b_[0])), mnode(nt, "ABSOLUTE", pick(near, a_[1], b_[1]))
            e = sub(0.5, mnode(nt, "MAXIMUM", gx, add(mul(gx, 0.5), mul(gy, r3 / 2))))
            rib = sub(1.0, sstep(nt, 0.018, 0.068, e))
            height = add(height, mul(rib, 0.0013 / sc))
            foot = mul(sstep(nt, 0.05, 0.08, e), sub(1.0, sstep(nt, 0.08, 0.11, e)))
            val = mul(val, sub(1.0, mul(foot, 0.28)))
            rough = sub(rough, mul(rib, 0.07 * k))
        col = value(tuple(base), val)
    nt.links.new(col, p.inputs["Base Color"])
    nt.links.new(mnode(nt, "MAXIMUM", mnode(nt, "MINIMUM", rough, 1.0), 0.05), p.inputs["Roughness"])
    b = nt.nodes.new("ShaderNodeBump")
    b.inputs["Distance"].default_value = 1.0
    b.inputs["Strength"].default_value = min(1.0, k)
    nt.links.new(height, b.inputs["Height"]); nt.links.new(b.outputs[0], p.inputs["Normal"])

def tile_nodes(nt, p, base, pat, scale, platform=(0, 0), coat=0.0, coat_rough=0.2):
    """Ribbed garage checks (rib direction alternates) and the polished concrete around the platform."""
    geo = nt.nodes.new("ShaderNodeTexCoord")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(geo.outputs["Object"], sep.inputs[0])
    X, Y = sep.outputs[0], sep.outputs[1]
    qx, qy = mnode(nt, "MULTIPLY", X, scale), mnode(nt, "MULTIPLY", Y, scale)
    odd = mnode(nt, "FLOORED_MODULO", mnode(nt, "ADD", mnode(nt, "FLOOR", qx), mnode(nt, "FLOOR", qy)), 2.0)
    rx, ry = (mnode(nt, "SINE", mnode(nt, "MULTIPLY", q, 16.0 * math.pi)) for q in (qx, qy))
    rib = mnode(nt, "ADD", mnode(nt, "MULTIPLY", rx, odd), mnode(nt, "MULTIPLY", ry, mnode(nt, "SUBTRACT", 1.0, odd)))
    groove = sstep(nt, -1.0, -0.5, rib)
    lo = [base[i] + (pat[i] - base[i]) * 0.10 for i in range(3)]
    hi = [base[i] + (pat[i] - base[i]) * 0.75 for i in range(3)]
    col = mixcol(nt, groove, [v * 0.45 for v in base], mixcol(nt, odd, lo, hi))
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Distance"].default_value = 0.30 / (16.0 * math.pi * scale)      # same slope as the real-time ribs
    nt.links.new(rib, bump.inputs["Height"])
    if platform[0] > 0 and platform[1] > 0:
        ins = mnode(nt, "MULTIPLY", mnode(nt, "LESS_THAN", mnode(nt, "ABSOLUTE", X), platform[0]),
                    mnode(nt, "LESS_THAN", mnode(nt, "ABSOLUTE", Y), platform[1]))
        cloud = noise(nt, geo.outputs["Object"], 1.3, 4.0)
        screed = mixcol(nt, cloud, [v * 0.55 for v in base], [(base[i] + pat[i]) * 0.275 for i in range(3)])
        col = mixcol(nt, ins, screed, col)
        nt.links.new(ins, bump.inputs["Strength"])
        if "Coat Weight" in p.inputs:
            nt.links.new(mnode(nt, "ADD", 1.0, mnode(nt, "MULTIPLY", ins, coat - 1.0)), p.inputs["Coat Weight"])
            shine = mnode(nt, "ADD", 0.04, mnode(nt, "MULTIPLY", noise(nt, geo.outputs["Object"], 6.0), 0.12))
            nt.links.new(mnode(nt, "ADD", shine, mnode(nt, "MULTIPLY", ins, mnode(nt, "SUBTRACT", coat_rough, shine))),
                         p.inputs["Coat Roughness"])
    nt.links.new(col, p.inputs["Base Color"])
    nt.links.new(bump.outputs[0], p.inputs["Normal"])
    if "Coat Normal" in p.inputs:
        nt.links.new(bump.outputs[0], p.inputs["Coat Normal"])

def rough_concrete_nodes(nt, p, base, pat, scale):
    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (scale, scale, scale)
    nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
    v = mp.outputs["Vector"]
    f = mnode(nt, "ADD", mnode(nt, "MULTIPLY", noise(nt, v, 0.7, 4.0), 0.6), mnode(nt, "MULTIPLY", noise(nt, v, 4.0, 4.0), 0.4))
    col = mixcol(nt, sstep(nt, 0.35, 0.65, f), base, pat)
    grain = mnode(nt, "ADD", 0.80, mnode(nt, "MULTIPLY", noise(nt, v, 210.0, 0.0), 0.35))
    hsv = nt.nodes.new("ShaderNodeHueSaturation")
    nt.links.new(col, hsv.inputs["Color"])
    nt.links.new(grain, hsv.inputs["Value"])
    nt.links.new(hsv.outputs[0], p.inputs["Base Color"])
    h = mnode(nt, "ADD", mnode(nt, "MULTIPLY", noise(nt, v, 7.0, 0.0), 0.0030),
              mnode(nt, "ADD", mnode(nt, "MULTIPLY", noise(nt, v, 45.0, 0.0), 0.0016), mnode(nt, "MULTIPLY", noise(nt, v, 150.0, 0.0), 0.0009)))
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Distance"].default_value = 1.0
    nt.links.new(h, bump.inputs["Height"])
    nt.links.new(bump.outputs[0], p.inputs["Normal"])
    if "Coat Normal" in p.inputs:
        nt.links.new(bump.outputs[0], p.inputs["Coat Normal"])

def principled(m, name):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    p = nt.nodes.get("Principled BSDF")
    out = nt.nodes.get("Material Output")
    def setin(key, val):
        if key in p.inputs:
            p.inputs[key].default_value = val
    bc = m.get("baseColor", [0.8, 0.8, 0.8])
    setin("Base Color", (bc[0], bc[1], bc[2], 1.0))
    metal = float(m.get("metallic", 0.0))
    flake = 0.0 if int(m.get("kind", 0)) == 25 else float(m.get("flakeAmount", 0.0))   # 25 brings its own flakes
    setin("Metallic", metal)
    if flake > 0:
        k = 1.0 - 0.525 * flake            # the paint between the flakes
        setin("Base Color", (bc[0] * k, bc[1] * k, bc[2] * k, 1.0))
    setin("Roughness", float(m.get("roughness", 0.4)))
    setin("IOR", float(m.get("ior", 1.5)))
    setin("Specular IOR Level", 0.5 * float(m.get("specular", 1.0)))
    tr = float(m.get("transmission", 0.0))
    setin("Transmission Weight", tr)
    thin = bool(m.get("thinWalled", False))
    kind = int(m.get("kind", 0))
    if kind == 15:
        tile_nodes(nt, p, bc, m.get("patternColor", [0.1, 0.1, 0.1]), float(m.get("texScale", 1.0)))
    elif kind == 16:
        rough_concrete_nodes(nt, p, bc, m.get("patternColor", [0.1, 0.1, 0.1]), float(m.get("texScale", 1.0)))
    elif 17 <= kind <= 25 and float(m.get("pattern", 0)) > 0:
        photo_nodes(nt, p, kind, m, bc)
    if kind in (11, 12, 13, 14) and float(m.get("pattern", 0)) >= 0.0:
        pattern_nodes(nt, p, kind, bc, m.get("patternColor", [0.1, 0.1, 0.1]), float(m.get("texScale", 1.0)))
    if tr > 0 and thin:
        # a thin shell: keep the surface reflection, let light through without bending, and frost it
        tc_ = m.get("transColor", [1, 1, 1])
        p.inputs["Transmission Weight"].default_value = 0.0
        if "Alpha" in p.inputs:
            pass
        transp = nt.nodes.new("ShaderNodeBsdfTransparent")
        transp.inputs["Color"].default_value = (tc_[0], tc_[1], tc_[2], 1)
        transl = nt.nodes.new("ShaderNodeBsdfTranslucent")
        transl.inputs["Color"].default_value = (bc[0], bc[1], bc[2], 1)
        frost = nt.nodes.new("ShaderNodeMixShader")
        frost.inputs["Fac"].default_value = min(0.8, float(m.get("roughness", 0.1)) * 2.5)
        nt.links.new(transp.outputs[0], frost.inputs[1])
        nt.links.new(transl.outputs[0], frost.inputs[2])
        fres = nt.nodes.new("ShaderNodeLayerWeight")
        fres.inputs["Blend"].default_value = 0.35
        mix = nt.nodes.new("ShaderNodeMixShader")
        # mostly see-through, the principled surface (reflections, a little white) at grazing angles
        mapr = nt.nodes.new("ShaderNodeMapRange")
        mapr.inputs["To Min"].default_value = 1.0 - tr + 0.08
        mapr.inputs["To Max"].default_value = 0.9
        nt.links.new(fres.outputs["Facing"], mapr.inputs["Value"])
        nt.links.new(mapr.outputs["Result"], mix.inputs["Fac"])
        nt.links.new(frost.outputs[0], mix.inputs[1])
        nt.links.new(p.outputs[0], mix.inputs[2])
        out_ = nt.nodes.get("Material Output")
        nt.links.new(mix.outputs[0], out_.inputs["Surface"])
        return mat
    if False:
        setin("IOR", 1.0001)          # thin shell: no bending
    if tr > 0:
        tc = m.get("transColor", [1, 1, 1])
        # tint transmission through the base colour
        setin("Base Color", (bc[0] * tc[0], bc[1] * tc[1], bc[2] * tc[2], 1.0))
    setin("Coat Weight", float(m.get("clearcoat", 0.0)))
    if flake > 0:
        # metallic flakes as in the viewport: a wide sheen (the sum of all tilted flakes) and a little sparkle on top,
        # small cells that are each a mirror tilted its own way; all flakes as cells would look gritty after denoising
        fc, sc_, spread = m.get("flakeColor", [0.9, 0.9, 0.9]), float(m.get("flakeScale", 3000.0)), float(m.get("flakeSpread", 0.35))
        geo = nt.nodes.new("ShaderNodeNewGeometry")
        def vm(op, a, b=None):
            n_ = nt.nodes.new("ShaderNodeVectorMath"); n_.operation = op
            for i_, v_ in enumerate((a, b)):
                if v_ is None:
                    continue
                if isinstance(v_, tuple):
                    n_.inputs[i_].default_value = v_
                else:
                    nt.links.new(v_, n_.inputs[i_])
            return n_.outputs[0]
        wn = nt.nodes.new("ShaderNodeTexWhiteNoise")
        wn.noise_dimensions = "3D"
        nt.links.new(vm("FLOOR", vm("MULTIPLY", geo.outputs["Position"], (sc_, sc_, sc_))), wn.inputs["Vector"])
        tilt = vm("MULTIPLY", vm("SUBTRACT", wn.outputs["Color"], (0.5, 0.5, 0.5)), (2 * spread, 2 * spread, 2 * spread))
        gl = nt.nodes.new("ShaderNodeBsdfAnisotropic")
        w_ = 0.75 * flake * (1.0 - 0.08 * float(m.get("clearcoat", 0.0)))
        fr_, sparkle = max(0.05, float(m.get("flakeRoughness", 0.25))), 0.12
        gl.inputs["Color"].default_value = (fc[0] * w_ * sparkle, fc[1] * w_ * sparkle, fc[2] * w_ * sparkle, 1)
        gl.inputs["Roughness"].default_value = fr_
        sheen = nt.nodes.new("ShaderNodeBsdfAnisotropic")
        w_ *= 1.0 - sparkle
        sheen.inputs["Color"].default_value = (fc[0] * w_, fc[1] * w_, fc[2] * w_, 1)
        sheen.inputs["Roughness"].default_value = min(1.0, (fr_ ** 4 + 0.667 * spread * spread) ** 0.25)
        nt.links.new(vm("NORMALIZE", vm("ADD", geo.outputs["Normal"], tilt)), gl.inputs["Normal"])
        ad = nt.nodes.new("ShaderNodeAddShader")
        a2 = nt.nodes.new("ShaderNodeAddShader")
        nt.links.new(sheen.outputs[0], a2.inputs[0]); nt.links.new(gl.outputs[0], a2.inputs[1])
        nt.links.new(p.outputs[0], ad.inputs[0]); nt.links.new(a2.outputs[0], ad.inputs[1])
        nt.links.new(ad.outputs[0], out.inputs["Surface"])
    setin("Coat Roughness", float(m.get("clearcoatRoughness", 0.03)))
    em = m.get("emission", [0, 0, 0])
    es = float(m.get("emissionStrength", 0.0))
    if es > 0:
        setin("Emission Color", (em[0], em[1], em[2], 1.0))
        setin("Emission Strength", es)
    op = float(m.get("opacity", 1.0))
    if op < 1.0:
        setin("Alpha", op)
    # downloaded PBR maps (box projection on object coordinates)
    def tex(path, socket, non_color=False):
        if not path or not os.path.exists(path):
            return
        t = nt.nodes.new("ShaderNodeTexImage")
        t.image = bpy.data.images.load(path)
        if non_color:
            t.image.colorspace_settings.name = "Non-Color"
        t.projection = "BOX"
        t.projection_blend = 0.2
        tc = nt.nodes.new("ShaderNodeTexCoord")
        mp = nt.nodes.new("ShaderNodeMapping")
        s = float(m.get("texScale", 1.0))
        mp.inputs["Scale"].default_value = (s, s, s)
        nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
        nt.links.new(mp.outputs["Vector"], t.inputs["Vector"])
        if socket == "Normal":
            nm = nt.nodes.new("ShaderNodeNormalMap")
            nt.links.new(t.outputs["Color"], nm.inputs["Color"])
            nt.links.new(nm.outputs["Normal"], p.inputs["Normal"])
        elif socket == "Roughness" or socket == "Metallic":
            sep = nt.nodes.new("ShaderNodeSeparateColor")
            nt.links.new(t.outputs["Color"], sep.inputs["Color"])
            nt.links.new(sep.outputs["Green" if socket == "Roughness" else "Blue"], p.inputs[socket])
        else:
            nt.links.new(t.outputs["Color"], p.inputs[socket])
    tex(m.get("texBase"), "Base Color")
    tex(m.get("texRough"), "Roughness", True)
    tex(m.get("texNormal"), "Normal", True)
    tex(m.get("texMetal"), "Metallic", True)
    return mat

mats = [principled(m, "mat%d" % i) for i, m in enumerate(cfg["materials"])]

# ---- model
say("Importing the model")
obj_path = os.path.join(base_dir, cfg["obj"])
bpy.ops.wm.obj_import(filepath=obj_path)   # OBJ is Y up: the importer turns it Z up

def shape_of(ob):
    """Round parts get an axle and a radius, plates their thin direction: turned lines, tyre rings and carbon layers follow them."""
    import numpy as np
    me = ob.data
    co = np.empty(len(me.vertices) * 3, dtype=np.float32); me.vertices.foreach_get("co", co)
    M = np.array(ob.matrix_world); P = co.reshape(-1, 3) @ M[:3, :3].T + M[:3, 3]
    lo, hi = P.min(0), P.max(0); d, c = hi - lo, (hi + lo) / 2
    ax = -1
    for i in range(3):
        a, b = d[(i + 1) % 3], d[(i + 2) % 3]
        if abs(a - b) < 0.04 * max(a, b) and d[i] < 1.3 * a and (ax < 0 or d[i] < d[ax]):
            ax = i
    if ax >= 0:
        o = [(ax + 1) % 3, (ax + 2) % 3]; r = 0.5 * max(d[o])
        if ((P[:, o] - c[o]) ** 2).sum(1).max() > (1.03 * r) ** 2:
            ax = -1                          # a square block, not a disc
    t = int(d.argmin()); others = [d[i] for i in range(3) if i != t]
    unit = lambda i: [1.0 if k == i else 0.0 for k in range(3)]
    ob["cr_axis"], ob["cr_radius"] = unit(ax), float(0.5 * max(d[(ax + 1) % 3], d[(ax + 2) % 3])) if ax >= 0 else 0.0
    ob["cr_centre"] = [float(x) for x in c]
    ob["cr_plate"] = unit(t if d[t] < 0.35 * min(others) else -1)

bpy.context.view_layer.update()
for ob in list(bpy.data.objects):
    if ob.type == "MESH" and len(ob.data.vertices):
        shape_of(ob)
part_mat = {p["object"]: p["material"] for p in cfg.get("parts", [])}
for ob in list(bpy.context.scene.objects):
    if ob.type != "MESH":
        continue
    key = ob.name.split(".")[0]
    mi = part_mat.get(key)
    if mi is None and ob.data.name.split(".")[0] in part_mat:
        mi = part_mat[ob.data.name.split(".")[0]]
    if mi is not None and 0 <= mi < len(mats):
        ob.data.materials.clear()
        ob.data.materials.append(mats[mi])
        for poly in ob.data.polygons:
            poly.material_index = 0
    for poly in ob.data.polygons:
        poly.use_smooth = True

# ---- stickers: an empty object spans the sticker box; its object coordinates drive a clipped image
def add_sticker(D, idx):
    from mathutils import Matrix
    emp = bpy.data.objects.new("Sticker%d" % idx, None)
    scene.collection.objects.link(emp)
    u, v, n, c = Vector(D["u"]), Vector(D["v"]), Vector(D["n"]), Vector(D["centre"])
    emp.matrix_world = Matrix(((u.x, v.x, n.x, c.x), (u.y, v.y, n.y, c.y), (u.z, v.z, n.z, c.z), (0, 0, 0, 1)))
    targets = [o for o in scene.objects if o.type == "MESH" and not o.name.startswith("scenery") and (not D["object"] or o.name.split(".")[0] == D["object"])]
    try:
        img = bpy.data.images.load(D["image"], check_existing=True)
    except Exception as e:
        print("sticker image:", e)
        return
    for ob in targets:
        if not ob.data.materials:
            continue
        m0 = ob.data.materials[0]
        m = m0.copy() if D["object"] else m0      # a part-only sticker gets its own copy of the material
        if D["object"]:
            ob.data.materials[0] = m
        nt = m.node_tree
        p = next((nd for nd in nt.nodes if nd.type == "BSDF_PRINCIPLED"), None)
        if p is None:
            continue
        tc = nt.nodes.new("ShaderNodeTexCoord"); tc.object = emp
        sep = nt.nodes.new("ShaderNodeSeparateXYZ")
        nt.links.new(tc.outputs["Object"], sep.inputs[0])
        # uv = local.xy * 0.5 + 0.5 (mirrors as requested)
        def ch(i, flip):
            mth = nt.nodes.new("ShaderNodeMath"); mth.operation = "MULTIPLY_ADD"
            nt.links.new(sep.outputs[i], mth.inputs[0])
            mth.inputs[1].default_value = -0.5 if flip else 0.5
            mth.inputs[2].default_value = 0.5
            return mth
        ux, vy = ch(0, D.get("flipX")), ch(1, D.get("flipY"))
        comb = nt.nodes.new("ShaderNodeCombineXYZ")
        nt.links.new(ux.outputs[0], comb.inputs[0]); nt.links.new(vy.outputs[0], comb.inputs[1])
        it = nt.nodes.new("ShaderNodeTexImage"); it.image = img; it.extension = "CLIP"
        nt.links.new(comb.outputs[0], it.inputs["Vector"])
        # inside the projection depth only: |z| < 1
        az = nt.nodes.new("ShaderNodeMath"); az.operation = "ABSOLUTE"; nt.links.new(sep.outputs[2], az.inputs[0])
        lt = nt.nodes.new("ShaderNodeMath"); lt.operation = "LESS_THAN"; nt.links.new(az.outputs[0], lt.inputs[0]); lt.inputs[1].default_value = 1.0
        fa = nt.nodes.new("ShaderNodeMath"); fa.operation = "MULTIPLY"; nt.links.new(it.outputs["Alpha"], fa.inputs[0]); nt.links.new(lt.outputs[0], fa.inputs[1])
        fac = nt.nodes.new("ShaderNodeMath"); fac.operation = "MULTIPLY"; nt.links.new(fa.outputs[0], fac.inputs[0]); fac.inputs[1].default_value = float(D["opacity"])
        tint = nt.nodes.new("ShaderNodeMix"); tint.data_type = "RGBA"; tint.blend_type = "MULTIPLY"; tint.inputs[0].default_value = 1.0
        nt.links.new(it.outputs["Color"], tint.inputs[6]); t = D["tint"]; tint.inputs[7].default_value = (t[0], t[1], t[2], 1)
        def over(socket_name, value_or_link):
            sock = p.inputs[socket_name]
            mix = nt.nodes.new("ShaderNodeMix")
            if sock.type == "RGBA":
                mix.data_type = "RGBA"; a_in, b_in, out = mix.inputs[6], mix.inputs[7], mix.outputs[2]
            else:
                mix.data_type = "FLOAT"; a_in, b_in, out = mix.inputs[2], mix.inputs[3], mix.outputs[0]
            nt.links.new(fac.outputs[0], mix.inputs[0])
            if sock.is_linked:
                nt.links.new(sock.links[0].from_socket, a_in)
            else:
                a_in.default_value = sock.default_value
            if isinstance(value_or_link, (int, float)):
                b_in.default_value = value_or_link
            else:
                nt.links.new(value_or_link, b_in)
            nt.links.new(out, sock)
        over("Base Color", tint.outputs[2])
        over("Roughness", float(D["roughness"]))
        over("Metallic", float(D["metallic"]))


for i, D in enumerate(cfg.get("decals", [])):
    add_sticker(D, i)

# ---- material layers: dust, mud, scratches ... on top of everything (stickers included), in the same order as the app
def ramp01(nt, x, lo, hi):
    n = nt.nodes.new("ShaderNodeMapRange")
    n.clamp = True
    n.inputs["From Min"].default_value = lo
    n.inputs["From Max"].default_value = hi
    nt.links.new(x, n.inputs["Value"])
    return n.outputs["Result"]

def vec_scaled(nt, vec, scale, rot=(0, 0, 0), loc=(0, 0, 0)):
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = scale
    mp.inputs["Rotation"].default_value = rot
    mp.inputs["Location"].default_value = loc
    nt.links.new(vec, mp.inputs["Vector"])
    return mp.outputs["Vector"]

def spots(nt, vec, size, prob):
    """round marks: returns (mask 0/1, height 0..1 in the middle)"""
    vo = nt.nodes.new("ShaderNodeTexVoronoi")
    vo.inputs["Scale"].default_value = 1.0 / (size * 2.2)
    nt.links.new(vec, vo.inputs["Vector"])
    sep = nt.nodes.new("ShaderNodeSeparateColor")
    nt.links.new(vo.outputs["Color"], sep.inputs[0])
    r = mnode(nt, "ADD", 0.10, mnode(nt, "MULTIPLY", mnode(nt, "MULTIPLY", sep.outputs[1], sep.outputs[1]), 0.34))
    d = mnode(nt, "DIVIDE", vo.outputs["Distance"], r)
    on = mnode(nt, "LESS_THAN", sep.outputs[0], prob)
    dome = mnode(nt, "MULTIPLY", on, mnode(nt, "SUBTRACT", 1.0, mnode(nt, "MINIMUM", mnode(nt, "MULTIPLY", d, d), 1.0)))
    return mnode(nt, "GREATER_THAN", dome, 0.001), dome

def bump_node(nt, height, distance, strength=1.0, normal=None):
    b = nt.nodes.new("ShaderNodeBump")
    b.inputs["Distance"].default_value = distance
    b.inputs["Strength"].default_value = strength
    nt.links.new(height, b.inputs["Height"])
    if normal is not None:
        nt.links.new(normal, b.inputs["Normal"])
    return b.outputs[0]

def add_layers(mat, layers, floor_z):
    layers = [l for l in layers if l.get("enabled", True) and float(l["amount"]) > 0]
    if not layers:
        return
    nt = mat.node_tree
    out = nt.nodes.get("Material Output")
    if not out.inputs["Surface"].is_linked:
        return
    surf = out.inputs["Surface"].links[0].from_socket
    p = next((nd for nd in nt.nodes if nd.type == "BSDF_PRINCIPLED"), None)
    geo = nt.nodes.new("ShaderNodeNewGeometry")
    pos, nrm = geo.outputs["Position"], geo.outputs["Normal"]
    sp, sn = nt.nodes.new("ShaderNodeSeparateXYZ"), nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(pos, sp.inputs[0]); nt.links.new(nrm, sn.inputs[0])
    z, up = sp.outputs[2], sn.outputs[2]

    def sock(name):
        s = p.inputs[name]
        return s.links[0].from_socket if s.is_linked else (tuple(s.default_value) if s.type in ("RGBA", "VECTOR") else float(s.default_value))
    def bend(height, distance, strength=1.0):
        for name in ("Normal", "Coat Normal"):
            if p is not None and name in p.inputs:
                prev = p.inputs[name].links[0].from_socket if p.inputs[name].is_linked else None
                nt.links.new(bump_node(nt, height, distance, strength, prev), p.inputs[name])
    def rougher(name, target, fac):      # towards a roughness, never smoother
        if p is None:
            return
        cur = sock(name)
        nt.links.new(mnode(nt, "ADD", cur, mnode(nt, "MULTIPLY", fac, mnode(nt, "MAXIMUM", mnode(nt, "SUBTRACT", target, cur), 0.0))), p.inputs[name])
    def cover(fac, col, rough, metal=0.0, normal=None):
        nonlocal surf
        d = nt.nodes.new("ShaderNodeBsdfPrincipled")
        if isinstance(col, (tuple, list)):
            d.inputs["Base Color"].default_value = (col[0], col[1], col[2], 1)
        else:
            nt.links.new(col, d.inputs["Base Color"])
        if isinstance(rough, (int, float)):
            d.inputs["Roughness"].default_value = rough
        else:
            nt.links.new(rough, d.inputs["Roughness"])
        d.inputs["Metallic"].default_value = metal
        d.inputs["Specular IOR Level"].default_value = 0.2
        if normal is not None:
            nt.links.new(normal, d.inputs["Normal"])
        mx = nt.nodes.new("ShaderNodeMixShader")
        nt.links.new(fac, mx.inputs["Fac"])
        nt.links.new(surf, mx.inputs[1]); nt.links.new(d.outputs[0], mx.inputs[2])
        surf = mx.outputs[0]
    def shade(col, fac):     # colour times a grey factor
        h = nt.nodes.new("ShaderNodeHueSaturation")
        h.inputs["Color"].default_value = (col[0], col[1], col[2], 1)
        nt.links.new(fac, h.inputs["Value"])
        return h.outputs[0]

    for l in layers:
        kind = str(l["kind"]).lower()
        am, cov, sc = float(l["amount"]), float(l["coverage"]), max(float(l["scale"]), 0.05)
        relief, col, rough, metal = float(l["height"]) * 2.0, l["color"], float(l["roughness"]), float(l["metallic"])
        seed = float(l["seed"]) * 3.17
        v = vec_scaled(nt, pos, (1, 1, 1), loc=(seed, seed * 0.7, seed * 1.3))
        broad = mnode(nt, "ADD", 1.0 - float(l["breakup"]), mnode(nt, "MULTIPLY", ramp01(nt, noise(nt, v, 5.0 / max(sc, 0.3), 4.0), 0.3, 0.7), 1.5 * float(l["breakup"])))
        # where: any of up / low / crevice / edge
        w = {k: float(l.get(k, 0)) for k in ("up", "low", "crevice", "edge")}
        top = max(w.values())
        place = 1.0
        if top > 0:
            un = 1.0
            def miss(m, k):
                return mnode(nt, "MULTIPLY", un, mnode(nt, "SUBTRACT", 1.0, mnode(nt, "MULTIPLY", m, w[k] / top)))
            if w["up"] > 0:
                un = miss(sstep(nt, 0.15, 0.95, up), "up")
            if w["low"] > 0:
                H = max(float(l["low_height"]), 0.01)
                hgt = mnode(nt, "ADD", mnode(nt, "SUBTRACT", z, floor_z), mnode(nt, "MULTIPLY", mnode(nt, "SUBTRACT", ramp01(nt, noise(nt, v, 7.0, 4.0), 0.3, 0.7), 0.5), 0.35 * H))
                un = miss(mnode(nt, "POWER", ramp01(nt, mnode(nt, "SUBTRACT", 1.0, mnode(nt, "DIVIDE", hgt, H)), 0.0, 1.0), 1.5), "low")
            # from the shape of the mesh: the ray traced nodes (ambient occlusion, bevel) make Cycles wait for minutes
            if w["crevice"] > 0:
                un = miss(sstep(nt, 0.0, 0.07, mnode(nt, "SUBTRACT", 0.495, geo.outputs["Pointiness"])), "crevice")
            if w["edge"] > 0:
                un = miss(sstep(nt, 0.05, 0.13, mnode(nt, "SUBTRACT", geo.outputs["Pointiness"], 0.5)), "edge")
            place = mnode(nt, "SUBTRACT", 1.0, mnode(nt, "MULTIPLY", un, top))
        ang = math.radians(float(l["direction"]))

        if kind == "dust":
            lw = nt.nodes.new("ShaderNodeLayerWeight")
            lw.inputs["Blend"].default_value = 0.5
            cosv = mnode(nt, "MAXIMUM", mnode(nt, "SUBTRACT", 1.0, lw.outputs["Facing"]), 0.12)
            m = mnode(nt, "MINIMUM", mnode(nt, "MULTIPLY", mnode(nt, "MULTIPLY", place, broad), am), 0.995)
            m = mnode(nt, "SUBTRACT", 1.0, mnode(nt, "POWER", mnode(nt, "SUBTRACT", 1.0, m), mnode(nt, "ADD", 0.35, mnode(nt, "DIVIDE", 0.65, cosv))))
            cover(m, col, rough)
        elif kind == "mud":
            f = mnode(nt, "MULTIPLY", mnode(nt, "MULTIPLY", place, cov), mnode(nt, "ADD", 0.3, mnode(nt, "MULTIPLY", broad, 0.7)))
            crust = sstep(nt, 0.0, 0.06, mnode(nt, "SUBTRACT", ramp01(nt, noise(nt, v, 11.0 / sc, 5.0), 0.3, 0.7), mnode(nt, "SUBTRACT", 1.02, mnode(nt, "MULTIPLY", mnode(nt, "POWER", f, 1.5), 0.95))))
            h = crust
            for k, size in enumerate((0.013, 0.0062, 0.0030, 0.0015)):
                _, dome = spots(nt, vec_scaled(nt, v, (1, 1, 1), rot=(k * 1.1, k * 0.7, k * 0.4)), size * sc, mnode(nt, "MULTIPLY", mnode(nt, "MULTIPLY", f, f), 1.1 + 0.8 * k))
                h = mnode(nt, "MAXIMUM", h, mnode(nt, "MULTIPLY", dome, size / 0.013))
            mask = mnode(nt, "MULTIPLY", mnode(nt, "GREATER_THAN", h, 0.004), am)
            film = mnode(nt, "MULTIPLY", f, 0.40 * am)
            tone = mnode(nt, "ADD", 0.45, mnode(nt, "MULTIPLY", noise(nt, v, 90.0 / sc, 3.0), 0.7))
            full = mnode(nt, "ADD", h, mnode(nt, "MULTIPLY", noise(nt, v, 260.0 / sc, 3.0), 0.12))
            cover(film, [c * 1.35 for c in col], 1.0)
            cover(mask, shade(col, tone), rough, normal=bump_node(nt, full, 0.004 * sc * relief))
        elif kind in ("scratches", "swirl marks"):
            fine = kind == "swirl marks"
            hts = None
            for k in range(6 if fine else 4):
                a = ang + k * (math.pi / 6 if fine else 1.27) + seed
                freq = (2200.0, 34.0) if fine else (240.0, 5.0)
                q = vec_scaled(nt, v, (freq[0] / sc, freq[1] / sc, freq[1] / sc), rot=(a, a * 0.6 + 0.4, a))
                n = noise(nt, q, 1.0, 0.0)
                line = sstep(nt, 0.72 if not fine else 0.60, 0.80 if not fine else 0.75, n)
                hts = line if hts is None else mnode(nt, "MAXIMUM", hts, line)
            hts = mnode(nt, "MULTIPLY", hts, mnode(nt, "MULTIPLY", place, sstep(nt, 1.0 - cov, 1.2 - cov, ramp01(nt, noise(nt, v, 9.0, 2.0), 0.25, 0.75))))
            bend(hts, 0.00002 if fine else -0.00006 * relief, am)
            rougher("Coat Roughness", 0.10 if fine else 0.2, mnode(nt, "MULTIPLY", hts, am))
            if not fine:
                cover(mnode(nt, "MULTIPLY", hts, am * 0.6), col, 0.45)
        elif kind == "orange peel":
            bend(noise(nt, v, 162.5 / sc, 1.0), 0.000136 * am * sc)
        elif kind == "stone chips":
            loose = mnode(nt, "MULTIPLY", sstep(nt, 0.50, 0.85, ramp01(nt, noise(nt, v, 4.2 / max(sc, 0.3), 4.0), 0.3, 0.7)), 1.6)
            group = mnode(nt, "ADD", 1.0 - float(l["breakup"]), mnode(nt, "MULTIPLY", loose, float(l["breakup"])))
            torn = mnode(nt, "ADD", 0.55, mnode(nt, "MULTIPLY", noise(nt, v, 1700.0 / sc, 0.0), 1.3))
            for k, size in enumerate((0.0026, 0.0016, 0.0009)):
                _, dome = spots(nt, vec_scaled(nt, v, (1, 1.6, 1), rot=(k, k * 0.9, 0)), size * sc, mnode(nt, "MULTIPLY", mnode(nt, "MULTIPLY", place, group), cov * (0.05 + 0.13 * k)))
                m = mnode(nt, "MULTIPLY", mnode(nt, "GREATER_THAN", dome, 0.001), mnode(nt, "LESS_THAN", mnode(nt, "MULTIPLY", mnode(nt, "SUBTRACT", 1.0, dome), torn), 0.95))
                cover(mnode(nt, "MULTIPLY", m, am * 0.85), col, rough, normal=bump_node(nt, dome, -0.0004 * sc * relief))
        elif kind in ("edge wear", "paint / rust", "texture"):
            n = ramp01(nt, noise(nt, v, (60.0 if kind == "edge wear" else 9.0) / sc, 5.0), 0.3, 0.7)
            c = mnode(nt, "MULTIPLY", place, cov)
            if kind == "edge wear":
                m = mnode(nt, "MULTIPLY", mnode(nt, "GREATER_THAN", n, 1.0 - cov), place)
            elif cov >= 0.999 and top == 0:
                m = mnode(nt, "ADD", 1.0, 0.0)
            else:
                m = sstep(nt, 0.0, 0.03, mnode(nt, "SUBTRACT", mnode(nt, "ADD", 0.01, mnode(nt, "MULTIPLY", n, 0.98)), mnode(nt, "SUBTRACT", 1.0, c)))
            cs, rs, ns = shade(col, mnode(nt, "ADD", 1.0 - 0.55 * float(l["breakup"]), mnode(nt, "MULTIPLY", noise(nt, v, 38.0 / sc, 4.0), float(l["breakup"])))), rough, None
            if kind == "texture":
                ts = float(l["tex_scale"])
                def image(path, data):
                    if not path or not os.path.exists(path):
                        return None
                    t = nt.nodes.new("ShaderNodeTexImage")
                    t.image = bpy.data.images.load(path, check_existing=True)
                    if data:
                        t.image.colorspace_settings.name = "Non-Color"
                    t.projection = "BOX"; t.projection_blend = 0.2
                    nt.links.new(vec_scaled(nt, v, (ts, ts, ts)), t.inputs["Vector"])
                    return t.outputs["Color"]
                a, b, nn = image(l.get("tex_color"), False), image(l.get("tex_roughness"), True), image(l.get("tex_normal"), True)
                cs = tuple(col)
                if a is not None:
                    mu = nt.nodes.new("ShaderNodeMix"); mu.data_type = "RGBA"; mu.blend_type = "MULTIPLY"; mu.inputs[0].default_value = 1.0
                    nt.links.new(a, mu.inputs[6]); mu.inputs[7].default_value = (col[0], col[1], col[2], 1)
                    cs = mu.outputs[2]
                if b is not None:
                    sc2 = nt.nodes.new("ShaderNodeSeparateColor")
                    nt.links.new(b, sc2.inputs[0]); rs = mnode(nt, "MULTIPLY", sc2.outputs[1], rough)
                if nn is not None:
                    nm = nt.nodes.new("ShaderNodeNormalMap")
                    nt.links.new(nn, nm.inputs["Color"]); nm.inputs["Strength"].default_value = relief
                    ns = nm.outputs[0]
            else:
                ns = bump_node(nt, noise(nt, v, 420.0 / sc, 2.0), 0.0006 * relief * (1.0 - metal))
            cover(mnode(nt, "MULTIPLY", m, am), cs, rs, metal, ns)
        elif kind == "smudges":
            n = ramp01(nt, noise(nt, vec_scaled(nt, v, (9.0 / sc, 46.0 / sc, 20.0 / sc), rot=(ang + 0.7, 0.5, ang + 0.7)), 1.0, 4.0), 0.3, 0.7)
            m = mnode(nt, "MULTIPLY", mnode(nt, "MULTIPLY", sstep(nt, 1.0 - cov, 1.35 - cov, n), place), am)
            rougher("Coat Roughness", 0.32, mnode(nt, "MULTIPLY", m, 0.75))
            rougher("Roughness", 0.42, mnode(nt, "MULTIPLY", m, 0.6))
        elif kind == "streaks":
            flow = abs(math.sin(ang)) > 0.7        # along the body, else down
            s1, s2 = ((1.5, 1.5, 42.0 / sc), (3.5, 3.5, 170.0 / sc)) if flow else ((42.0 / sc, 42.0 / sc, 1.5), (170.0 / sc, 170.0 / sc, 3.5))
            n = mnode(nt, "ADD", mnode(nt, "MULTIPLY", ramp01(nt, noise(nt, vec_scaled(nt, v, s1), 1.0, 4.0), 0.3, 0.7), 0.6),
                      mnode(nt, "MULTIPLY", ramp01(nt, noise(nt, vec_scaled(nt, v, s2), 1.0, 4.0), 0.3, 0.7), 0.4))
            m = mnode(nt, "MULTIPLY", sstep(nt, 1.0 - cov, 1.45 - cov, n), am * 1.2)
            cover(mnode(nt, "MINIMUM", mnode(nt, "MULTIPLY", m, place), 0.97), col, rough)
        elif kind == "water drops":
            h = None
            for k, size in enumerate((0.0052, 0.0030, 0.0017, 0.0009)):
                _, dome = spots(nt, vec_scaled(nt, v, (1, 1, 1), rot=(k * 1.4, k, 0)), size * sc, mnode(nt, "MULTIPLY", place, cov * (0.30 + 0.15 * k)))
                d2 = mnode(nt, "MULTIPLY", dome, size / 0.0052)
                h = d2 if h is None else mnode(nt, "MAXIMUM", h, d2)
            bend(h, 0.0028 * sc * relief)
            if p is not None:
                on = mnode(nt, "GREATER_THAN", h, 0.004)
                nt.links.new(mnode(nt, "MAXIMUM", sock("Coat Weight"), on), p.inputs["Coat Weight"])
        elif kind == "wet film":
            n = mnode(nt, "ADD", mnode(nt, "MULTIPLY", ramp01(nt, noise(nt, v, 1.1 / sc, 4.0), 0.3, 0.7), 0.86), mnode(nt, "MULTIPLY", ramp01(nt, noise(nt, v, 9.0 / sc, 4.0), 0.3, 0.7), 0.14))
            t = mnode(nt, "SUBTRACT", n, mnode(nt, "SUBTRACT", 1.0, mnode(nt, "MULTIPLY", place, cov)))
            m, damp = sstep(nt, 0.0, 0.05, t), sstep(nt, -0.16, 0.0, t)
            if p is not None:
                bc = sock("Base Color")
                h = nt.nodes.new("ShaderNodeHueSaturation")
                if isinstance(bc, tuple):
                    h.inputs["Color"].default_value = bc
                else:
                    nt.links.new(bc, h.inputs["Color"])
                nt.links.new(mnode(nt, "SUBTRACT", 1.0, mnode(nt, "MULTIPLY", damp, 0.5 * am)), h.inputs["Value"])
                nt.links.new(h.outputs[0], p.inputs["Base Color"])
                wet = mnode(nt, "MULTIPLY", m, am)
                nt.links.new(mnode(nt, "MAXIMUM", sock("Coat Weight"), wet), p.inputs["Coat Weight"])
                cr = sock("Coat Roughness")
                nt.links.new(mnode(nt, "ADD", mnode(nt, "MULTIPLY", cr, mnode(nt, "SUBTRACT", 1.0, wet)), mnode(nt, "MULTIPLY", wet, 0.02)), p.inputs["Coat Roughness"])
                if "Coat Normal" in p.inputs and p.inputs["Coat Normal"].is_linked:      # the water lies flat over the bumps
                    vm = nt.nodes.new("ShaderNodeMix"); vm.data_type = "VECTOR"
                    nt.links.new(wet, vm.inputs[0]); nt.links.new(p.inputs["Coat Normal"].links[0].from_socket, vm.inputs[4]); nt.links.new(nrm, vm.inputs[5])
                    nt.links.new(vm.outputs[1], p.inputs["Coat Normal"])
    nt.links.new(surf, out.inputs["Surface"])

floor_z = float(cfg["floor"]["centre"][2])
layered = set()
for ob in scene.objects:
    mi = part_mat.get(ob.name.split(".")[0])
    if ob.type == "MESH" and mi is not None and 0 <= mi < len(cfg["materials"]) and ob.data.materials and ob.data.materials[0].name not in layered:
        layered.add(ob.data.materials[0].name)
        add_layers(ob.data.materials[0], cfg["materials"][mi].get("layers", []), floor_z)

# ---- studio lights and boards (emissive / diffuse cards, like the app)
def card(name, L, material):
    w, h = L["width"], L["height"]
    c = Vector(L["centre"]); x = Vector(L["x"]); y = Vector(L["y"])
    verts = [c - x * w / 2 - y * h / 2, c + x * w / 2 - y * h / 2, c + x * w / 2 + y * h / 2, c - x * w / 2 + y * h / 2]
    n = Vector(L["normal"])
    face = [0, 1, 2, 3] if x.cross(y).dot(n) > 0 else [3, 2, 1, 0]
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(v) for v in verts], [], [face])
    uvl = me.uv_layers.new(name="Card")          # -1 .. 1 across the card, for the soft edges
    corner = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
    for li, vi in enumerate(face):
        uvl.data[li].uv = corner[vi]
    ob = bpy.data.objects.new(name, me)
    scene.collection.objects.link(ob)
    ob.data.materials.append(material)
    return ob

for i, L in enumerate(cfg["lights"]):
    m = bpy.data.materials.new("light%d" % i)
    m.use_nodes = True
    nt = m.node_tree
    for nd in list(nt.nodes):
        nt.nodes.remove(nd)
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    if L["emitter"]:
        em = nt.nodes.new("ShaderNodeEmission")
        r = L["radiance"]
        strength = max(r)
        em.inputs["Color"].default_value = (r[0] / strength, r[1] / strength, r[2] / strength, 1) if strength > 0 else (0, 0, 0, 1)
        em.inputs["Strength"].default_value = strength
        gain = None
        soft = float(L.get("soft", 0.0))
        if soft > 0.001:                          # dimmer towards the edges, like the real-time softbox
            uvn = nt.nodes.new("ShaderNodeUVMap")
            uvn.uv_map = "Card"
            sp = nt.nodes.new("ShaderNodeSeparateXYZ")
            nt.links.new(uvn.outputs[0], sp.inputs[0])
            eu, ev = (sstep(nt, 0.0, soft, mnode(nt, "SUBTRACT", 1.0, mnode(nt, "ABSOLUTE", sp.outputs[k]))) for k in (0, 1))
            edge = float(L.get("edgeLevel", 0.35))
            gain = mnode(nt, "ADD", edge, mnode(nt, "MULTIPLY", mnode(nt, "MULTIPLY", eu, ev), 1.0 - edge))
        spread = float(L.get("spread", 180.0))
        if spread < 179.0:                        # beam angle (honeycomb grid / spotlight)
            half = math.radians(max(spread, 1.0) * 0.5)
            g2 = nt.nodes.new("ShaderNodeNewGeometry")
            dt = nt.nodes.new("ShaderNodeVectorMath")
            dt.operation = "DOT_PRODUCT"
            nt.links.new(g2.outputs["Incoming"], dt.inputs[0])
            nt.links.new(g2.outputs["True Normal"], dt.inputs[1])
            beam = sstep(nt, math.cos(half), math.cos(half * 0.6), mnode(nt, "ABSOLUTE", dt.outputs["Value"]))
            gain = beam if gain is None else mnode(nt, "MULTIPLY", gain, beam)
        if gain is not None:
            nt.links.new(mnode(nt, "MULTIPLY", gain, strength), em.inputs["Strength"])
        if L.get("twoSided"):
            nt.links.new(em.outputs[0], out.inputs["Surface"])
        else:
            mix = nt.nodes.new("ShaderNodeMixShader")
            geo = nt.nodes.new("ShaderNodeNewGeometry")
            if L.get("openBack"):                 # built-in panels: nothing to see from behind
                black = nt.nodes.new("ShaderNodeBsdfTransparent")
            else:
                black = nt.nodes.new("ShaderNodeBsdfDiffuse")
                black.inputs["Color"].default_value = (0.01, 0.01, 0.01, 1)
            nt.links.new(geo.outputs["Backfacing"], mix.inputs["Fac"])
            nt.links.new(em.outputs[0], mix.inputs[1])
            nt.links.new(black.outputs[0], mix.inputs[2])
            nt.links.new(mix.outputs[0], out.inputs["Surface"])
    else:
        d = nt.nodes.new("ShaderNodeBsdfDiffuse")
        col = L["color"]
        d.inputs["Color"].default_value = (col[0], col[1], col[2], 1)
        if L.get("oneSided"):                     # walls are seen from their front only: the camera may stand outside
            gw = nt.nodes.new("ShaderNodeNewGeometry")
            tw = nt.nodes.new("ShaderNodeBsdfTransparent")
            mw = nt.nodes.new("ShaderNodeMixShader")
            nt.links.new(gw.outputs["Backfacing"], mw.inputs["Fac"])
            nt.links.new(d.outputs[0], mw.inputs[1])
            nt.links.new(tw.outputs[0], mw.inputs[2])
            nt.links.new(mw.outputs[0], out.inputs["Surface"])
        else:
            nt.links.new(d.outputs[0], out.inputs["Surface"])
    ob = card(L["name"], L, m)
    if L["emitter"] and not L.get("visibleToCamera", True):
        ob.visible_camera = False

# ---- floor
F = cfg["floor"]
if F["enabled"]:
    size = max(F["fade"] * 4.0, 10.0)
    bpy.ops.mesh.primitive_plane_add(size=size, location=tuple(F["centre"]))
    fl = bpy.context.active_object
    fl.name = "Floor"
    if int(F.get("pattern", 0)) >= 5:
        fl.rotation_euler[2] = math.radians(float(F.get("rotation", 0.0)))   # these patterns turn with the studio
    fm = bpy.data.materials.new("Floor")
    fm.use_nodes = True
    p = fm.node_tree.nodes.get("Principled BSDF")
    c = F["color"]
    p.inputs["Base Color"].default_value = (c[0], c[1], c[2], 1)
    p.inputs["Roughness"].default_value = 0.35
    p.inputs["Coat Weight"].default_value = float(F["reflectivity"])
    p.inputs["Coat Roughness"].default_value = max(float(F["roughness"]), 0.02)
    pk = int(F.get("pattern", 0))
    if pk == 5:
        tile_nodes(fm.node_tree, p, c, F.get("patternColor", [0.1, 0.1, 0.1]), float(F.get("patternScale", 1.0)),
                   F.get("platform", (0, 0)), float(F["reflectivity"]), max(float(F["roughness"]), 0.02))
    elif pk == 6:
        rough_concrete_nodes(fm.node_tree, p, c, F.get("patternColor", [0.1, 0.1, 0.1]), float(F.get("patternScale", 1.0)))
    elif pk > 0:
        pattern_nodes(fm.node_tree, p, {1: 11, 2: 12, 3: 13, 4: 14}.get(pk, 12), c, F.get("patternColor", [0.1, 0.1, 0.1]),
                      float(F.get("patternScale", 1.0)))
    if F["fade"] < 500.0:                         # the floor melts into the background beyond the fade radius
        nt = fm.node_tree
        tcf = nt.nodes.new("ShaderNodeTexCoord")
        ln = nt.nodes.new("ShaderNodeVectorMath")
        ln.operation = "LENGTH"
        nt.links.new(tcf.outputs["Object"], ln.inputs[0])
        clear = nt.nodes.new("ShaderNodeBsdfTransparent")
        mixf = nt.nodes.new("ShaderNodeMixShader")
        nt.links.new(sstep(nt, F["fade"], F["fade"] * 1.9, ln.outputs["Value"]), mixf.inputs["Fac"])
        nt.links.new(p.outputs[0], mixf.inputs[1])
        nt.links.new(clear.outputs[0], mixf.inputs[2])
        nt.links.new(mixf.outputs[0], nt.nodes.get("Material Output").inputs["Surface"])
    add_layers(fm, F.get("layers", []), floor_z)
    fl.data.materials.append(fm)

# ---- studio sweep: the floor's own surface at the foot of the curve, the wall colour higher up; seen from its front only
for ob in [o for o in scene.objects if o.type == "MESH" and o.name.startswith("scenery")]:
    mi = part_mat.get(ob.name.split(".")[0])
    if mi is None or not 0 <= mi < len(cfg["materials"]) or int(cfg["materials"][mi].get("kind", 0)) != 26:
        continue
    sm = fm.copy() if F["enabled"] else bpy.data.materials.new("Sweep")
    sm.use_nodes = True
    nt = sm.node_tree
    for nd in nt.nodes:
        if nd.type == "TEX_COORD" and F["enabled"]:
            nd.object = fl                        # one pattern across floor and curve
    out = nt.nodes.get("Material Output")
    foot = out.inputs["Surface"].links[0].from_socket
    geo = nt.nodes.new("ShaderNodeNewGeometry")
    sp = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(geo.outputs["Normal"], sp.inputs[0])
    d = nt.nodes.new("ShaderNodeBsdfDiffuse")
    c = cfg["materials"][mi]["baseColor"]
    d.inputs["Color"].default_value = (c[0], c[1], c[2], 1)
    mx, back, tr_ = nt.nodes.new("ShaderNodeMixShader"), nt.nodes.new("ShaderNodeMixShader"), nt.nodes.new("ShaderNodeBsdfTransparent")
    nt.links.new(sstep(nt, 0.0, 0.22, mnode(nt, "SUBTRACT", 1.0, sp.outputs[2])), mx.inputs["Fac"])
    nt.links.new(foot, mx.inputs[1]); nt.links.new(d.outputs[0], mx.inputs[2])
    nt.links.new(geo.outputs["Backfacing"], back.inputs["Fac"])
    nt.links.new(mx.outputs[0], back.inputs[1]); nt.links.new(tr_.outputs[0], back.inputs[2])
    nt.links.new(back.outputs[0], out.inputs["Surface"])
    ob.data.materials.clear(); ob.data.materials.append(sm)

# ---- world
E = cfg["env"]
world = bpy.data.worlds.new("Studio")
scene.world = world
world.use_nodes = True
wn = world.node_tree
bg = wn.nodes.get("Background")
if E.get("hdri") and os.path.exists(E["hdri"]):
    env = wn.nodes.new("ShaderNodeTexEnvironment")
    env.image = bpy.data.images.load(E["hdri"])
    mp = wn.nodes.new("ShaderNodeMapping")
    tc = wn.nodes.new("ShaderNodeTexCoord")
    mp.inputs["Rotation"].default_value[2] = math.radians(float(E.get("hdriRotation", 0)))
    wn.links.new(tc.outputs["Generated"], mp.inputs["Vector"])
    wn.links.new(mp.outputs["Vector"], env.inputs["Vector"])
    wn.links.new(env.outputs["Color"], bg.inputs["Color"])
    bg.inputs["Strength"].default_value = float(E.get("hdriIntensity", 1.0))
else:
    # the same gradient as the viewport: bottom - horizon - top over the height of the view direction
    tcw = wn.nodes.new("ShaderNodeTexCoord")
    spw = wn.nodes.new("ShaderNodeSeparateXYZ")
    wn.links.new(tcw.outputs["Generated"], spw.inputs[0])
    upf = mnode(wn, "POWER", mnode(wn, "MAXIMUM", spw.outputs[2], 0.0), 0.6)
    dnf = mnode(wn, "POWER", mnode(wn, "MAXIMUM", mnode(wn, "MULTIPLY", spw.outputs[2], -1.0), 0.0), 0.6)
    wn.links.new(mixcol(wn, dnf, mixcol(wn, upf, E["horizon"], E["top"]), E["bottom"]), bg.inputs["Color"])
    bg.inputs["Strength"].default_value = 1.0

# ---- camera
C = cfg["camera"]
cam_data = bpy.data.cameras.new("Camera")
cam_data.lens = float(C["focal"])
cam_data.sensor_width = 36.0
cam_data.sensor_fit = "HORIZONTAL" if R["width"] >= R["height"] * 1.5 else "VERTICAL"
if cam_data.sensor_fit == "VERTICAL":
    cam_data.sensor_height = 24.0
cam = bpy.data.objects.new("Camera", cam_data)
scene.collection.objects.link(cam)
cam.location = Vector(C["position"])
direction = Vector(C["target"]) - cam.location
cam.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
if C.get("dof"):
    cam_data.dof.use_dof = True
    cam_data.dof.focus_distance = float(C["focus"])
    cam_data.dof.aperture_fstop = float(C["fstop"])
scene.camera = cam

# ---- the air: haze in a large box, floating dust as one mesh of tiny grains in front of the camera
A = cfg.get("air", {})
if float(A.get("haze", 0)) > 0:
    ctr = cfg["floor"]["centre"]
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(ctr[0], ctr[1], floor_z + 15.0))
    hz = bpy.context.active_object
    hz.name = "Haze"
    hz.scale = (60, 60, 29.99)
    hm = bpy.data.materials.new("Haze")
    hm.use_nodes = True
    hn = hm.node_tree
    for nd in list(hn.nodes):
        if nd.type != "OUTPUT_MATERIAL":
            hn.nodes.remove(nd)
    vs = hn.nodes.new("ShaderNodeVolumeScatter")
    vs.inputs["Anisotropy"].default_value = 0.35
    dens, var = float(A["haze"]) * 0.01, float(A.get("hazeVariation", 0))
    if var > 0:
        gp = hn.nodes.new("ShaderNodeNewGeometry")
        nv = ramp01(hn, noise(hn, gp.outputs["Position"], 0.9, 4.0), 0.3, 0.7)
        hn.links.new(mnode(hn, "MULTIPLY", mnode(hn, "ADD", 1.0 - 0.85 * var, mnode(hn, "MULTIPLY", mnode(hn, "MULTIPLY", nv, nv), 2.2 * var)), dens), vs.inputs["Density"])
    else:
        vs.inputs["Density"].default_value = dens
    hn.links.new(vs.outputs[0], hn.nodes.get("Material Output").inputs["Volume"])
    hz.data.materials.append(hm)
    scene.cycles.volume_bounces = 1
    scene.cycles.volume_step_rate = 4.0
if float(A.get("motes", 0)) > 0:
    import numpy as np
    rng = np.random.default_rng(7)
    depth, tanw = 7.0, 18.0 / cam_data.lens
    tanh_ = tanw * R["height"] / R["width"]
    n = int(109.0 * float(A["motes"]) * depth ** 3 * tanw * tanh_ * 4 / 3 * 1.2)
    n = min(n, 60000)
    t = depth * rng.random(n) ** (1 / 3)
    loc = np.stack([(rng.random(n) * 2 - 1) * tanw * 1.05 * t, (rng.random(n) * 2 - 1) * tanh_ * 1.05 * t, -t], 1)
    keep = t > 0.35
    loc, t = loc[keep], t[keep]
    rad = 0.0005 * float(A.get("moteSize", 0.5)) * (0.4 + 1.6 * rng.random(len(t)) ** 3)
    M = np.array(cam.rotation_euler.to_matrix())
    centre = loc @ M.T + np.array(cam.location)
    ok = centre[:, 2] > floor_z + 0.01
    centre, rad = centre[ok], rad[ok]
    O = np.array([[1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]], float)
    F = np.array([[0, 2, 4], [2, 1, 4], [1, 3, 4], [3, 0, 4], [2, 0, 5], [1, 2, 5], [3, 1, 5], [0, 3, 5]])
    V = (centre[:, None, :] + O[None] * rad[:, None, None]).reshape(-1, 3)
    T = (F[None] + (np.arange(len(rad)) * 6)[:, None, None]).reshape(-1, 3)
    dm = bpy.data.meshes.new("Dust")
    dm.from_pydata(V.tolist(), [], T.tolist())
    db = bpy.data.objects.new("Dust", dm)
    scene.collection.objects.link(db)
    db.visible_shadow = False; db.visible_glossy = False; db.visible_diffuse = False
    dmat = bpy.data.materials.new("Dust")
    dmat.use_nodes = True
    dmat.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.9, 0.88, 0.84, 1)
    dmat.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 0.8
    dm.materials.append(dmat)


if R.get("saveBlend"):
    try:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.splitext(R["output"])[0] + ".blend")
    except Exception as e:
        print("could not save .blend:", e)

say("Rendering %dx%d, %d samples" % (R["width"], R["height"], R["samples"]))
os.makedirs(os.path.dirname(R["output"]) or ".", exist_ok=True)
bpy.ops.render.render(write_still=True)

# ---- the photograph: colour fringes, glow, dark corners, white balance and grain, like the app
PH = cfg.get("photo", {})
if any(abs(float(PH.get(k, 0))) > 0 for k in ("glow", "vignette", "grain", "fringe", "whiteBalance")):
    import numpy as np
    say("Developing the photograph")
    im = bpy.data.images.load(R["output"], check_existing=False)
    W, H = im.size
    px = np.empty(W * H * 4, np.float32)
    im.pixels.foreach_get(px)
    px = px.reshape(H, W, 4)
    c = px[..., :3]
    lin = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    diag = 0.5 * math.hypot(W, H)
    dx, dy = (xx + 0.5 - W / 2) / diag, (yy + 0.5 - H / 2) / diag
    r2 = dx * dx + dy * dy
    k = float(PH.get("fringe", 0)) * 0.0011 * W
    if k > 0:
        def shifted(ch, s):
            fx, fy = np.clip(xx + dx * r2 * s, 0, W - 1.001), np.clip(yy + dy * r2 * s, 0, H - 1.001)
            ix, iy = fx.astype(int), fy.astype(int)
            fx -= ix; fy -= iy
            a = lin[..., ch]
            return (a[iy, ix] * (1 - fx) + a[iy, ix + 1] * fx) * (1 - fy) + (a[iy + 1, ix] * (1 - fx) + a[iy + 1, ix + 1] * fx) * fy
        rr, bb = shifted(0, k), shifted(2, -k)
        lin = np.stack([rr, lin[..., 1], bb], -1)
    g = float(PH.get("glow", 0))
    if g > 0:                                   # highlights are stretched again before they are spread
        hdr = lin / np.maximum(1.0 - 0.80 * lin.max(-1, keepdims=True), 0.2)
        def half(a):
            a = np.pad(a, ((0, a.shape[0] % 2), (0, a.shape[1] % 2), (0, 0)), "edge")
            return 0.25 * (a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2])
        def grow(a, h, w):
            y, x = np.clip((np.arange(h) + 0.5) * a.shape[0] / h - 0.5, 0, a.shape[0] - 1), np.clip((np.arange(w) + 0.5) * a.shape[1] / w - 0.5, 0, a.shape[1] - 1)
            y0, x0 = y.astype(int), x.astype(int)
            y1, x1 = np.minimum(y0 + 1, a.shape[0] - 1), np.minimum(x0 + 1, a.shape[1] - 1)
            fy, fx = (y - y0)[:, None, None].astype(np.float32), (x - x0)[None, :, None].astype(np.float32)
            return (a[y0][:, x0] * (1 - fx) + a[y0][:, x1] * fx) * (1 - fy) + (a[y1][:, x0] * (1 - fx) + a[y1][:, x1] * fx) * fy
        chain = [half(hdr)]
        while min(chain[-1].shape[:2]) >= 8 and len(chain) < 9:
            chain.append(half(chain[-1]))
        acc = chain[-1]
        for a in reversed(chain[:-1]):
            acc = a * 0.38 + grow(acc, a.shape[0], a.shape[1]) * 0.62
        lin = lin * (1 - g * 0.16) + grow(acc, H, W) * g * 0.16
    v = float(PH.get("vignette", 0))
    lin = lin * (1.0 / (1.0 + r2 * v * 0.75) ** 2)[..., None]
    wb = float(PH.get("whiteBalance", 0))
    lin = np.clip(lin * np.array([1 + 0.22 * wb, 1.0, 1 - 0.28 * wb], np.float32), 0, 1)
    o = np.where(lin <= 0.0031308, lin * 12.92, 1.055 * lin ** (1 / 2.4) - 0.055)
    gr = float(PH.get("grain", 0))
    if gr > 0:
        rng = np.random.default_rng(3)
        s = max(H / 1500.0, 0.8)
        gh, gw = int(H / s) + 3, int(W / s) + 3
        def field():
            a = rng.normal(0, 0.24, (gh, gw)).astype(np.float32)
            iy, ix = np.minimum((np.arange(H) / s).astype(int), gh - 2), np.minimum((np.arange(W) / s).astype(int), gw - 2)
            fy, fx = ((np.arange(H) / s) % 1)[:, None], ((np.arange(W) / s) % 1)[None, :]
            return (a[iy][:, ix] * (1 - fx) + a[iy][:, ix + 1] * fx) * (1 - fy) + (a[iy + 1][:, ix] * (1 - fx) + a[iy + 1][:, ix + 1] * fx) * fy
        lg = o @ np.array([0.3, 0.59, 0.11], np.float32)
        amp = gr * 0.085 * (0.25 + 0.75 * np.sqrt(np.clip(4 * lg * (1 - lg), 0, 1)))
        o = o + amp[..., None] * (field()[..., None] * 1.0 + 0.4 * np.stack([field(), field(), field()], -1))
    px[..., :3] = np.clip(o, 0, 1)
    im.pixels.foreach_set(px.ravel())
    im.filepath_raw = R["output"]
    im.file_format = "PNG"
    im.save()
say("Done")
