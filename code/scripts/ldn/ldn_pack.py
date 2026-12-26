"""ldn_pack.py - Le Diamant Noir for the live viewer: the OBJ with and without the wing kit in one common box, normals averaged by angle up to a 32 degree crease"""
import os, re, struct, gzip, base64, json, sys, numpy as np
H = r"C:\4D_CASE\website\work"; D = r"C:\4D_CASE\projects\LDN\cad"; CR = np.cos(np.radians(32))
MAT = dict(fender=9, tyre=2, fork=3, peg=5, rider=2, wing=1, fairing=9, rear=3, rtyre=2)
def load(p):
    V = []; G = {}; c = None
    for l in open(p):
        s = l.split()
        if not s: continue
        if s[0] == "v": V.append([float(x) for x in s[1:4]])
        elif s[0] in "og": c = s[1]
        elif s[0] == "f": G.setdefault(c, []).append([int(x.split("/")[0]) - 1 for x in s[1:4]])
    V = np.array(V); G = {k: np.array(f) for k, f in G.items()}; return V, wheel(V, G)
def wheel(V, G):
    """the rear wheel is part of the group 'fairing' in the file: give tyre and rim their own material by radius about the axle"""
    F = G["fairing"]; C = V[F].mean(1) ; r = np.hypot(C[:, 0] - AX[0], C[:, 2] - AX[1]); w = np.abs(C[:, 1]) < AX[3]
    ty = (r > AX[2]) & (r < 325) & w & (C[:, 0] > 1112); rr = (r <= AX[2]) & (np.abs(C[:, 1]) < AX[4]); G["fairing"] = F[~(ty | rr)]; G["rtyre"] = F[ty]; G["rear"] = F[rr]; return G
AX = (1440., 309., 222., 106., 92.)
def smooth(V, F):
    k = np.round(V * 500).astype(np.int64); _, w = np.unique(k, axis=0, return_inverse=True); w = w.ravel(); f = w[F]; X = V[F]; n = np.cross(X[:, 1] - X[:, 0], X[:, 2] - X[:, 0]); L = np.linalg.norm(n, axis=1); ok = L > 1e-9; F, f, X, n = F[ok], f[ok], X[ok], n[ok] / L[ok, None]
    e = [X[:, (i + 1) % 3] - X[:, i] for i in range(3)]; e = [x / np.linalg.norm(x, axis=1)[:, None] for x in e]; an = np.stack([np.arccos(np.clip(-(e[i] * e[i - 1]).sum(1), -1, 1)) for i in range(3)], 1)
    c = f.ravel(); o = np.argsort(c, kind="stable"); cs = c[o]; st = np.r_[0, np.flatnonzero(np.diff(cs)) + 1, len(cs)]; fn = np.repeat(n, 3, 0)[o]; wt = an.ravel()[o]; N = np.empty_like(fn)
    for a, b in zip(st[:-1], st[1:]):
        q = fn[a:b]; m = (q @ q.T > CR) * wt[a:b]; N[a:b] = m @ q
    out = np.empty_like(N); out[o] = N / np.maximum(np.linalg.norm(N, axis=1), 1e-12)[:, None]; return X.reshape(-1, 3), out
def pack(key, parts, lo, hi, dst):
    P_, N_, M_, I_, b = [], [], [], [], 0
    for k, (P, N) in parts.items():
        q = np.concatenate([np.round(P * 500), np.round(N * 400)], 1).astype(np.int32); u, fi, inv = np.unique(q, axis=0, return_index=True, return_inverse=True); t = inv.ravel().reshape(-1, 3); t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
        us, f2 = np.unique(t.ravel(), return_index=True); od = us[np.argsort(f2)]; bk = np.zeros(len(u), np.int64); bk[od] = np.arange(len(od)); P_.append(P[fi][od]); N_.append(N[fi][od]); M_.append(np.full(len(od), MAT[k], np.uint8)); I_.append(bk[t].ravel() + b); b += len(od)
    p = np.concatenate(P_) * .001; n = np.concatenate(N_); m = np.concatenate(M_); i = np.concatenate(I_).astype(np.uint32); q = np.round((p - lo) / (hi - lo) * 65535).clip(0, 65535).astype(np.uint16)
    n = n / np.maximum(np.abs(n).sum(1, keepdims=True), 1e-9); o2 = n[:, :2].copy(); g = n[:, 2] < 0; o2[g] = (1 - np.abs(o2[g][:, ::-1])) * np.where(o2[g] >= 0, 1, -1); oc = np.round(np.clip(o2, -1, 1) * 32767).astype(np.int16)
    raw = struct.pack("<6f2I", *lo, *hi, len(p), len(i)) + q.tobytes() + oc.tobytes() + m.tobytes(); raw += b"\0" * (-len(raw) % 4) + i.tobytes()
    open(os.path.join(dst, key + ".js"), "w").write(f'(window.C3DM=window.C3DM||{{}})["{key}"]="' + base64.b64encode(gzip.compress(raw, 9, mtime=0)).decode() + '";\n'); print(key, len(p), "verts", len(i) // 3, "tris", round(os.path.getsize(os.path.join(dst, key + ".js")) / 1e6, 2), "MB")
if __name__ == "__main__":
    V, G = load(D + r"\bike_awk.obj"); S = {k: smooth(V, f) for k, f in G.items()}; A = np.concatenate([p for p, _ in S.values()]); lo, hi = A.min(0) * .001, A.max(0) * .001; R = os.path.join(H, "proj", "rv", "code", "models")
    pack("ldn1", {k: v for k, v in S.items() if k != "wing"}, lo, hi, R); pack("ldn2", S, lo, hi, R); w = S["wing"][0]; pack("ldnw", {"wing": S["wing"]}, w.min(0) * .001, w.max(0) * .001, R); pack("ldn", S, lo, hi, os.path.join(H, "..", "site", "code", "models"))
    os.makedirs(H + r"\parts\LDN", exist_ok=True); o = open(H + r"\parts\LDN\render.obj", "w"); np.savetxt(o, V, fmt="v %.5f %.5f %.5f")
    for k, f in G.items(): o.write("o %s\n" % k); np.savetxt(o, f + 1, fmt="f %d %d %d")
    o.close()
    s = open(os.path.join(H, "proj", "rv", "index.html"), encoding="utf-8").read(); s = re.sub(r"data-models='.*?'", "data-models='" + json.dumps([dict(k=k, name="e", info="", mb=1, poster="", yaw=-38, pitch=10, zoom=.8) for k in ("ldn1", "ldn2", "ldnw")]) + "'", s); open(os.path.join(H, "proj", "rv", "ldn.html"), "w", encoding="utf-8").write(s)
