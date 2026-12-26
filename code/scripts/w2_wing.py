"""wing.py - AQUILA wing study in free air, 50 m/s, k-omega SST RANS. Parts of the exact STL export are moved, one case each.
python wing.py [names]      (wing.py test: writes the geometry only)   detached: start_wing.ps1   env PROCS, ITERS, WAIT=1 waits for the LMP-012 study"""
import json, math, os, shutil, subprocess, sys, time, numpy as np
H = os.path.dirname(os.path.abspath(__file__)); L12 = r"projects\LMP-012\cfd"; S = os.path.join(L12, "cases", "_setup"); sys.path[:0] = [os.path.join(L12, "geometry"), r"projects\LMP-BASE\cfd\geometry"]
from stl_to_obj_exact import read, weld_exact
os.environ["CFD_EXE"] = r"run\cfd\4DCASE_CFD\bin\4DCASE_CFD.exe"; NW = 0x08000000
L = open(os.path.join(H, "wing.log"), "a", buffering=1)
def say(*a): print(time.strftime("%m-%d %H:%M:%S"), *a, file=L)
PV = (150., 20.)                         # the whole wing turns about this point (x, z), mm
V = {  # wing angle deg (+ = trailing edge up, more downforce), flap angle added, parts: F flap, E end plates, S struts, G gurney 8 mm, N swan-neck struts
 "A0": (0, 0, "FE"), "K0_kit": (0, 0, "FES"), "A-4": (-4, 0, "FE"), "A+4": (4, 0, "FE"), "N_noflap": (0, 0, "E"), "A-8": (-8, 0, "FE"), "A+8": (8, 0, "FE"), "P_noplates": (0, 0, "F"),
 "Z-10_slot": (0, 0, "FE", -10), "Z-6_slot": (0, 0, "FE", -6), "F+8": (0, 8, "FE"), "F-8": (0, -8, "FE"), "G_gurney": (0, 0, "FEG"), "A+12": (12, 0, "FE"),
 "K1_swan": (0, 0, "FEN"), "A0_coarse": (0, 0, "FE"), "A0_fine": (0, 0, "FE")}      # 4th: flap moved down, mm (slot 16 -> 6, 10 mm)
def rot(v, deg, px, pz): a = math.radians(deg); x, z = v[:, 0] - px, v[:, 2] - pz; r = v.copy(); r[:, 0] = px + x * math.cos(a) - z * math.sin(a); r[:, 2] = pz + x * math.sin(a) + z * math.cos(a); return r
def parts():
    from scipy.sparse import coo_matrix; from scipy.sparse.csgraph import connected_components
    v, f = weld_exact(read(r"website\work\parts\W2\AQUILA.stl")); k, l = connected_components(coo_matrix((np.ones(2 * len(f)), (np.r_[f[:, 0], f[:, 1]], np.r_[f[:, 1], f[:, 2]])), shape=(len(v),) * 2), directed=False); out = {}
    for c in range(k):
        t = f[l[f[:, 0]] == c]; p = v[t].reshape(-1, 3); lo, hi = p.min(0), p.max(0)
        n = "E" if hi[1] - lo[1] < 12 else "S" if hi[1] - lo[1] < 200 else "F" if lo[0] > 200 else "M"; out.setdefault(n, []).append(p)
    return {k: np.concatenate(v) for k, v in out.items()}
def gurney(h=8., t=2.):
    sys.path.insert(0, r"website\work\proj"); import w2_def as D; P = []      # the shape laws of the wing
    for y in np.linspace(-799, 799, 41):
        x, z = D.te(y); x -= 14; z += 20; b = math.radians(-D.flap(y)); e = np.array([math.cos(b), math.sin(b)]); n = np.array([-e[1], e[0]]); o = np.array([x, z]) + 118 * e - .5 * e
        P.append([[q[0], y, q[1]] for q in (o - n * 1.5, o - n * 1.5 - t * e, o + n * h - t * e, o + n * h)])
    P = np.array(P); T = []
    for i in range(40):
        for j in range(4): a, b, c, d = P[i, j], P[i + 1, j], P[i + 1, (j + 1) % 4], P[i, (j + 1) % 4]; T += [a, b, c, a, c, d]
    for i, s in ((0, 1), (40, -1)): q = P[i]; T += [q[0], q[1], q[2], q[0], q[2], q[3]] if s > 0 else [q[0], q[2], q[1], q[0], q[3], q[2]]
    T = np.array(T).reshape(-1, 3, 3); vol = np.einsum("ij,ij->i", T[:, 0], np.cross(T[:, 1], T[:, 2])).sum(); return (T if vol > 0 else T[:, ::-1]).reshape(-1, 3)
def swan(t=30., r=8., y0=150.):
    """two swan-neck struts: the foot, the place and the thickness of the truss struts, but the web goes round the nose and holds the wing from above. mm"""
    def bez(*C): u = np.linspace(0, 1, 61)[:, None]; return [(1 - u) ** 3 * np.array(a) + 3 * u * (1 - u) ** 2 * np.array(b) + 3 * u * u * (1 - u) * np.array(c) + u ** 3 * np.array(d) for a, b, c, d in C]
    a, b = bez(((-372, -348), (-318, -265), (-262, -180), (-214, -60)), ((-214, -60), (-166, 60), (-110, 118), (0, 118))); c = bez(((0, 118), (110, 118), (185, 70), (205, -5)))[0]; F = np.concatenate([a, b[1:], c[1:]])
    a, b = bez(((-222, -348), (-182, -270), (-150, -180), (-122, -70)), ((-122, -70), (-98, 20), (-62, 52), (-10, 52))); c = bez(((-10, 52), (22, 52), (45, 34), (52, -5)))[0]; R = np.concatenate([a, b[1:], c[1:]])
    O = np.concatenate([F, R[::-1]]); n = len(F); d = np.roll(O, -1, 0) - np.roll(O, 1, 0); d /= np.linalg.norm(d, axis=1)[:, None]; N = np.stack([-d[:, 1], d[:, 0]], 1); cen = np.sum((F - R) * N[:n]) ; N = -N if cen > 0 else N      # N points into the web
    L = [(-t / 2 + r - r * math.cos(q), r - r * math.sin(q)) for q in np.linspace(0, math.pi / 2, 7)]; L += [(-y, w) for y, w in L[::-1]]; T = []
    G = [np.column_stack([O[:, 0] + N[:, 0] * w, np.full(len(O), y), O[:, 1] + N[:, 1] * w]) for y, w in L]; m = len(O)
    for A, B in zip(G, G[1:]):
        for i in range(m): j = (i + 1) % m; T += [A[i], A[j], B[j], A[i], B[j], B[i]]
    for g, s in ((G[0], 1), (G[-1], -1)):
        for i in range(n - 1): q = (g[i], g[i + 1], g[m - 2 - i], g[m - 1 - i]); T += [q[0], q[2], q[1], q[0], q[3], q[2]] if s > 0 else [q[0], q[1], q[2], q[0], q[2], q[3]]
    x0, x1, b, k = -392., -14., 46., 12.; P = [(X + k * math.cos(q + w), Y + k * math.sin(q + w)) for X, Y, q in ((x1 - k, b - k, 0), (x0 + k, b - k, math.pi / 2), (x0 + k, k - b, math.pi), (x1 - k, k - b, 1.5 * math.pi)) for w in np.linspace(0, math.pi / 2, 9)]
    Z = (-358., -341.); U = []; q = len(P)
    for i in range(q):
        (x, y), (u, v) = P[i], P[(i + 1) % q]; U += [(x, y, Z[0]), (u, v, Z[0]), (u, v, Z[1]), (x, y, Z[0]), (u, v, Z[1]), (x, y, Z[1]), ((x0 + x1) / 2, 0, Z[1]), (x, y, Z[1]), (u, v, Z[1]), ((x0 + x1) / 2, 0, Z[0]), (u, v, Z[0]), (x, y, Z[0])]
    o = []
    for t3 in (T, U):
        q = np.array(t3, float).reshape(-1, 3, 3); q = q if np.einsum("ij,ij->i", q[:, 0], np.cross(q[:, 1], q[:, 2])).sum() > 0 else q[:, ::-1]; o.append(q.reshape(-1, 3))
    o = np.concatenate(o); return np.concatenate([o + [0, y0, 0], o - [0, y0, 0]])
def geo(n):
    wa, fa, w = V[n][:3]; dz = V[n][3] if len(V[n]) > 3 else 0; P = parts(); q = [P["M"]]
    if "F" in w: q.append(rot(P["F"], fa, 300., 46.) + [0, 0, dz])
    if "G" in w: q.append(gurney())
    if "E" in w: q.append(P["E"])
    q = [rot(p, wa, *PV) for p in q]
    if "S" in w: q.append(P["S"])
    if "N" in w: q.append(swan())
    v, f = weld_exact(np.concatenate(q)); v = v / 1000; o = os.path.join(H, "obj", n + ".obj"); os.makedirs(os.path.dirname(o), exist_ok=True)
    e = np.sort(np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]), 1); _, c = np.unique(e, axis=0, return_counts=True); say(n, "triangles", len(f), "edges not shared by two", int((c != 2).sum()), v.min(0).round(3), v.max(0).round(3))
    with open(o, "w") as h: h.write("g wing\n"); np.savetxt(h, v, fmt="v %.7f %.7f %.7f"); np.savetxt(h, f + 1, fmt="f %d %d %d")
    return o
def case(n, o):
    c = json.load(open(os.path.join(S, "02_LMP012_v20_RANS_grid_RL8-9.cfdcase"))); c["name"] = "W2_" + n.replace("+", "p").replace("-", "m"); c["domain"].update(lo=[-4, -4, -4], hi=[8, 4, 4], n=[24, 16, 16], ground=2)
    for k, g in (("_coarse", [18, 12, 12]), ("_fine", [30, 20, 20])):                       # grid study: all cells 1.33 times larger, 1.25 times smaller
        if n.endswith(k): c["domain"]["n"] = g
    c["boxes"] = [{"name": "wakeBox", "visible": True, "level": 4, "lo": [-.4, -1.0, -.5], "hi": [3.0, 1.0, 1.0]}, {"name": "wingBox", "visible": True, "level": 5, "lo": [-.2, -.88, -.2], "hi": [.75, .88, .4]}]
    c["flow"].update(U=50., I=.005, L=.002); c["ref"].update(Aref=.64, lRef=.4, CofR=[0., 0., 0.], auto=False); c["mesh"].update(featureLevel=8, nearLevel=6, groundLayers=False, layers=True, nLayers=3, location=[-1.5001, 1.5001, 2.0001])
    p = c["parts"][0]; p.update(name="wing", levelMin=7, levelMax=8, source=o); c["post"].update(cutX=.5, cutY=.4, cutZ=.1, reconstruct=False); c["solver"].update(nProcs=int(os.environ.get("PROCS", "14")), iters=int(os.environ.get("ITERS", "320")), writeEvery=int(os.environ.get("ITERS", "320")), decompMethod=0); f = os.path.join(H, n + ".cfdcase"); json.dump(c, open(f, "w"), indent=1); return f
def main():
    if os.environ.get("WAIT"):
        while open(os.path.join(L12, "opt", "opt.log")).read().count("ALL END") < 2: time.sleep(20)
    for n in sys.argv[1:] or list(V):
        c = os.path.join(H, n)
        if os.path.exists(os.path.join(c, "DONE")): continue
        say("start", n, V[n]); o = geo(n); cf = case(n, o); lg = os.path.join(H, n + ".log")
        with open(lg, "w") as q: subprocess.run([sys.executable, "run_case.py", "ras", cf, c], cwd=S, stdout=q, stderr=subprocess.STDOUT, creationflags=NW)
        t = open(lg).read().strip().splitlines()[-1]; say(t)
        if "finished" not in t: continue
        open(os.path.join(c, "DONE"), "w").write("ok")
        for e in os.listdir(c):
            if e.startswith("processor") or (e.isdigit() and int(e)): shutil.rmtree(os.path.join(c, e), ignore_errors=True)
        sf = os.path.join(c, "postProcessing", "surfaces"); ts = sorted((x for x in os.listdir(sf)), key=float) if os.path.isdir(sf) else []
        for x in ts[:-1]: shutil.rmtree(os.path.join(sf, x), ignore_errors=True)
        os.remove(o)
    say("ALL END")
if __name__ == "__main__":
    if sys.argv[1:] == ["test"]: [geo(n) for n in ("K0_kit", "G_gurney", "F+8")]; sys.exit()
    try: main()
    except Exception: import traceback; say("STOPPED", traceback.format_exc()); raise
