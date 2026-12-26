"""ldn.py - Le Diamant Noir: the motorcycle of case 5 (Chien and Wang, J. Mechanics 40, 2024) with and without the wing kit.
Domain, base mesh, levels, k, omega, reference area, model as in the paper's own case files (dev/4DCASE_CFD_src/samples/LES_RL9-10_v100ms);
run here by 4D CASE CFD 0.6.4 with OpenFOAM v2606.   python ldn.py [names]"""
import json, os, shutil, subprocess, sys, time, numpy as np
H = os.path.dirname(os.path.abspath(__file__)); S = r"C:\4D_CASE\projects\LMP-012\cfd\cases\_setup"; CAD = os.path.join(os.path.dirname(H), "cad")
os.environ["CFD_EXE"] = r"C:\4D_CASE\run\cfd\4DCASE_CFD_0.6.4\bin\4DCASE_CFD.exe"; NW = 0x08000000
L = open(os.path.join(H, "ldn.log"), "a", buffering=1)
def say(*a): print(time.strftime("%m-%d %H:%M:%S"), *a, file=L)
V = {"%s_RL%d-%d_v%d" % (g, l, l + 1, u): (g, l, u) for l, u in ((7, 100), (8, 100), (7, 20), (7, 60), (9, 100)) for g in ("awk", "clean")}
def geo(g):
    o = os.path.join(H, "obj", g + ".obj"); os.makedirs(os.path.dirname(o), exist_ok=True)
    if os.path.exists(o): return o
    vs, fs, cur = [], {"bike": [], "wing": []}, "bike"
    for l in open(os.path.join(CAD, "bike_%s.obj" % g)):
        s = l.split()
        if not s: continue
        if s[0] == "v": vs.append([float(x) / 1000 for x in s[1:4]])
        elif s[0] == "o": cur = "wing" if s[1] == "wing" else "bike"
        elif s[0] == "f": fs[cur].append([int(x.split("/")[0]) for x in s[1:4]])
    v = np.array(vs)
    with open(o, "w") as f:
        np.savetxt(f, v, fmt="v %.7f %.7f %.7f")
        for k, t in fs.items():
            if t: f.write("g %s\n" % k); np.savetxt(f, np.array(t), fmt="f %d %d %d")
    say(g, "box m", v.min(0).round(4), v.max(0).round(4), {k: len(t) for k, t in fs.items()}); return o
def case(n, o):
    g, l, u = V[n]; c = json.load(open(os.path.join(S, "02_LMP012_v20_RANS_grid_RL8-9.cfdcase"))); c["name"] = "LDN_" + n.replace("-", "_"); box = l - 4
    c["domain"].update(lo=[-12, -5, 0], hi=[23, 5, 15], n=[35, 10, 15], ground=1, top=2, sides=2); c["boxes"] = [{"name": "refinementBox", "visible": True, "level": box, "lo": [-1, -.7, 0], "hi": [8, .7, 2.5]}]
    c["flow"].update(U=float(u), nu=1.5e-5, I=(.24 / 1.5) ** .5 / u, L=.502487); c["ref"].update(Aref=.75, lRef=1.42, CofR=[.72, 0., 0.], auto=False)
    c["mesh"].update(nBetween=3, layers=False, groundLayers=False, featureLevel=l, nearLevel=box, location=[3.0001, 3.0001, .43]); p = c["parts"][0]; p.update(name="LDN", levelMin=l, levelMax=l + 1, source=o)
    c["post"].update(cutX=.5, cutY=0., cutZ=.4, reconstruct=False); c["solver"].update(ras=1, nProcs=14, iters=500, writeEvery=500, decompMethod=0); f = os.path.join(H, n + ".cfdcase"); json.dump(c, open(f, "w"), indent=1); return f
def main():
    for n in sys.argv[1:] or list(V):
        c = os.path.join(H, n)
        if os.path.exists(os.path.join(c, "DONE")): continue
        say("start", n); cf = case(n, geo(V[n][0])); lg = os.path.join(H, n + ".log")
        with open(lg, "w") as q: subprocess.run([sys.executable, "run_case.py", "ras", cf, c], cwd=S, stdout=q, stderr=subprocess.STDOUT, creationflags=NW)
        t = open(lg).read().strip().splitlines()[-1]; say(t)
        if "finished" not in t: continue
        open(os.path.join(c, "DONE"), "w").write("ok")
        for e in os.listdir(c):
            if e.startswith("processor") and V[n][1] < 8 or (e.isdigit() and int(e) and int(e) < 500): shutil.rmtree(os.path.join(c, e), ignore_errors=True)
    say("END", *sys.argv[1:])
if __name__ == "__main__":
    if sys.argv[1:] == ["geo"]: geo("awk"); geo("clean"); sys.exit()
    try: main()
    except Exception: import traceback; say("STOPPED", traceback.format_exc()); raise
