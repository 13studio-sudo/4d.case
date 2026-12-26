"""e2_clash.py - solid check of the built engine: every pair of bodies whose surfaces meet is sampled, and a point of one body deeper than TOL mm
inside the other is a clash. Faces that only touch (flanges, rings on shafts) pass. blender -b -P e2_clash.py -- [TOL]"""
import bpy, sys, os, time, json, itertools, numpy as np
from mathutils.bvhtree import BVHTree
from mathutils import Vector
A = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []; TOL = float(A[0]) if A else .15
P = r"C:\4D_CASE\sys\archive\4D_CASE_HYBRID_X\website\work\parts\E2\render.obj"
bpy.ops.wm.read_factory_settings(use_empty=True); bpy.ops.wm.obj_import(filepath=P, up_axis='Z', forward_axis='Y'); t0 = time.time()
B = {}
for o in bpy.context.scene.objects:
    me = o.data; me.calc_loop_triangles(); c = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get("co", c); t = np.empty(len(me.loop_triangles) * 3, np.int32); me.loop_triangles.foreach_get("vertices", t)
    c = c.reshape(-1, 3); t = t.reshape(-1, 3); 
    if np.ptp(c[:, 0]) < 3 and np.abs(c).max() < 3: c = c * 1000
    B[o.name.replace("_", " ")] = (c, t, c.min(0), c.max(0), BVHTree.FromPolygons(c.tolist(), t.tolist(), all_triangles=True))
print(len(B), "bodies", round(time.time() - t0), "s", flush=True)
RAYS = [Vector(q).normalized() for q in ((.0123, .7071, .7070), (.731, .211, -.649), (-.557, .713, .427), (.313, -.871, .379), (-.829, -.337, .447), (.149, .533, -.833), (-.223, -.617, -.755))]
def inside(bvh, p):
    """seven rays vote: one ray alone is fooled where it grazes an edge or a flush face"""
    yes = 0
    for d in RAYS:
        n = 0; q = p.copy()
        for _ in range(400):
            h = bvh.ray_cast(q, d)
            if h[0] is None: break
            n += 1; q = h[0] + d * 1e-3
        yes += n % 2
    return yes >= 4
bad = []; W = [(a / 4, b / 4) for a in range(5) for b in range(5 - a)]
for a, b in itertools.combinations(sorted(B), 2):
    x, y = B[a], B[b]
    if (x[2] > y[3]).any() or (y[2] > x[3]).any(): continue
    ov = x[4].overlap(y[4])
    if not ov: continue
    ov = np.array(ov); best = (0, None)
    for (c, t), tr, bvh in ((x[:2], ov[:, 0], y[4]), (y[:2], ov[:, 1], x[4])):
        tr = np.unique(tr); tr = tr[:: max(1, len(tr) // 1500)]
        for T in c[t[tr]]:
            for u, v in W:
                p = Vector((T[0] * (1 - u - v) + T[1] * u + T[2] * v).tolist()); h = bvh.find_nearest(p)
                if h[3] > max(TOL, best[0]) and inside(bvh, p): best = (h[3], [round(q, 1) for q in p])
    if best[0] > TOL: bad.append((a, b, round(best[0], 2), best[1])); print("CLASH", a, "/", b, round(best[0], 2), "mm at", best[1], flush=True)
json.dump(dict(bodies=len(B), tolerance_mm=TOL, clashes=bad), open(r"C:\4D_CASE\sys\archive\4D_CASE_HYBRID_X\website\work\parts\E2\clash.json", "w"), indent=1); print("CLASH DONE", len(bad), round(time.time() - t0), "s")
