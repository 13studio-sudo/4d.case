"""ldn_sec.py - measures the wing kit in the OBJ: chord, angle, thickness and camber of both elements at stations across the span"""
import numpy as np, sys, json, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import ldn_pack as L
from scipy.sparse import coo_matrix; from scipy.sparse.csgraph import connected_components
V, G = L.load(L.D + r"\bike_awk.obj"); T = V[G["wing"]]
def cut(y):
    S = []
    for t in T:
        d = t[:, 1] - y; p = [t[i] + d[i] / (d[i] - d[(i + 1) % 3]) * (t[(i + 1) % 3] - t[i]) for i in range(3) if d[i] * d[(i + 1) % 3] < 0]
        if len(p) == 2: S.append(p)
    S = np.array(S)[:, :, [0, 2]]; u, w = np.unique(np.round(S.reshape(-1, 2), 2), axis=0, return_inverse=True); e = w.ravel().reshape(-1, 2); n, l = connected_components(coo_matrix((np.ones(len(e)), (e[:, 0], e[:, 1])), shape=(len(u),) * 2), directed=False)
    return [u[l == k] for k in range(n) if (l == k).sum() > 8]
def foil(p):
    d = np.linalg.norm(p[:, None] - p[None], axis=2); i, j = np.unravel_index(d.argmax(), d.shape); a, b = (p[i], p[j]) if p[i, 0] < p[j, 0] else (p[j], p[i]); c = np.linalg.norm(b - a); e = (b - a) / c; q = p - a; x = q @ e / c; z = (q @ np.array([-e[1], e[0]])) / c
    s = np.linspace(.02, .98, 97); up, lo = [], []
    from scipy.spatial import ConvexHull
    o = np.argsort(x); m = z > np.interp(x, [0, 1], [0, 0]); g = np.linspace(0, 1, 51); hi = []; lw = []
    ang = np.arctan2(z - 0, x - .5); k = np.argsort(np.arctan2(z * 4, x - .5)); xx, zz = x[k], z[k]; U = zz > np.median(zz) if 0 else None
    for s_ in s:
        zc = []
        for r in range(len(xx)):
            x0, x1 = xx[r - 1], xx[r]
            if (x0 - s_) * (x1 - s_) <= 0 and x0 != x1: zc.append(zz[r - 1] + (s_ - x0) / (x1 - x0) * (zz[r] - zz[r - 1]))
        hi.append(max(zc)); lw.append(min(zc))
    hi, lw = np.array(hi), np.array(lw); t = hi - lw; cam = (hi + lw) / 2; kt, kc = t.argmax(), np.abs(cam).argmax()
    return dict(le=a.round(2).tolist(), te=b.round(2).tolist(), chord=round(float(c), 1), angle=round(float(np.degrees(np.arctan2(e[1], e[0]))), 1), t=round(float(t[kt] * 100), 1), tx=round(float(s[kt]), 2), camber=round(float(cam[kc] * 100), 1), cx=round(float(s[kc]), 2))
if __name__ == "__main__":
    R = {}
    for y in (100, 150, 200, 240, 260, 280):
        f = sorted((foil(p) for p in cut(-y)), key=lambda q: q["le"][0]); R[y] = f; print(y, *f, sep="\n   ")
    json.dump(R, open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "ldn_sec.json"), "w"), indent=1)
