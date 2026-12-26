"""ddes.py - transient SA-DDES pairs for the project pages, like LMP-012 and MANTA (film v24): steady run on a mesh with a finer wake, then the transient run from it.
  python ddes.py ldn_awk ldn_clean w2_std w2_flap8      one after the other; finished steps are skipped, a stopped transient run goes on from its last written time
Log: ddes.log. Start it with dev/video_kit/detach.ps1, never as a child of the Claude app.
Cases: LDN/cfd/D_awk_RANS, D_awk_DDES ...; AQUILA/cfd/D_std_RANS, D_std_DDES ..."""
import json, os, re, shutil, subprocess, sys, time
P = os.path.dirname(os.path.abspath(__file__)); S = os.path.join(P, "LMP-012", "cfd", "cases", "_setup"); NW = 0x08000000
os.environ["CFD_EXE"] = r"C:\4D_CASE\run\cfd\4DCASE_CFD_0.6.4\bin\4DCASE_CFD.exe"
sys.path[:0] = [S, os.path.join(P, "LDN", "cfd"), os.path.join(P, "AQUILA", "cfd")]
import run_les20 as R
L = open(os.path.join(P, "ddes.log"), "a", buffering=1)
def say(*a): print(time.strftime("%m-%d %H:%M:%S"), *a, file=L)
R.say = say
def box(n, l, lo, hi): return {"name": n, "visible": True, "level": l, "lo": lo, "hi": hi}
LB = [box("wakeBox", 5, [-.6, -.6, 0], [5.5, .6, 1.6]), box("nearBox", 6, [-.45, -.45, 0], [3.0, .45, 1.4]), box("wingBox", 7, [-.35, -.36, .55], [.35, .36, 1.05])]
WB = [box("wakeBox", 5, [-.4, -.9, -.4], [2.6, .9, .75]), box("tipL", 6, [-.06, -.95, -.05], [1.8, -.68, .4]), box("tipR", 6, [-.06, .68, -.05], [1.8, .95, .4]), box("wingBox", 6, [-.1, -.84, -.1], [.8, .84, .3])]
# transient: dt so that U dt / (smallest cell) is about 0.5, as in case 04 of LMP-012; 3000 steps, 600 samples; three vortex levels
C = {"ldn_awk": dict(d=os.path.join(P, "LDN", "cfd"), g="awk", dt=2e-5, end=.06, q=(100000, 40000, 250000)), "ldn_clean": dict(d=os.path.join(P, "LDN", "cfd"), g="clean", dt=2e-5, end=.06, q=(100000, 40000, 250000)),
     "w2_std": dict(d=os.path.join(P, "AQUILA", "cfd"), g="K0_kit", dt=2e-5, end=.06, q=(50000, 20000, 120000)), "w2_flap8": dict(d=os.path.join(P, "AQUILA", "cfd"), g="KF+8", dt=2e-5, end=.06, q=(50000, 20000, 120000))}
def make(n):
    c = C[n]; k = n.split("_")[1]
    if n.startswith("ldn"):
        import ldn; ldn.V["D_" + k] = (c["g"], 7, 100); f = ldn.case("D_" + k, ldn.geo(c["g"])); j = json.load(open(f)); j["boxes"] = LB; j["post"].update(cutX=.5, cutY=0., cutZ=.7)
    else:
        import wing; wing.V["KF+8"] = (0, 8, "FES"); o = wing.geo(c["g"]); f = wing.case("D_" + k, o); j = json.load(open(f)); j["parts"][0]["source"] = o; j["boxes"] = WB; j["post"].update(cutX=.5, cutY=.4, cutZ=.1); j["solver"].update(iters=400, writeEvery=400)
    j["name"] = "D_" + n; json.dump(j, open(f, "w"), indent=1); return f
def rans(n):
    c = C[n]; k = n.split("_")[1]; A = os.path.join(c["d"], f"D_{k}_RANS")
    if os.path.exists(os.path.join(A, "DONE")): return A
    if os.path.isdir(A): shutil.move(A, A + time.strftime("_stopped%d%H%M"))
    f = make(n); lg = A + ".log"; say("start RANS", n)
    with open(lg, "w") as q: subprocess.run([sys.executable, "run_case.py", "ras", f, A], cwd=S, stdout=q, stderr=subprocess.STDOUT, creationflags=NW)
    t = open(lg).read().strip().splitlines()[-1]; say(t)
    if "finished" not in t: raise RuntimeError("RANS " + n)
    open(os.path.join(A, "DONE"), "w").write("ok"); return A
def prep(c, B):
    f = R.R.cmd; o = {"lesdt": f'{c["dt"]:g}', "lesend": f'{c["end"]:g}', "qiso": f'{c["q"][0]:g}', "avgstart": f'{c["end"] / 2:g}'}
    def cmd(line):                         # run_les20.prep sends LMP-012's settings: put ours in their place
        w = line.split(); return f(w[0] + " " + o[w[0]]) if w[0] in o else f(line)
    R.R.cmd = cmd
    try: R.prep()
    finally: R.R.cmd = f
def patch(c, B):
    R.patch(); f = os.path.join(B, "system", "functionsLES"); s = open(f).read(); s = s.replace("isoQ200 ", "isoQlow ").replace("isoQ1000 ", "isoQhigh ").replace("isoValue 200;", f'isoValue {c["q"][1]};').replace("isoValue 1000;", f'isoValue {c["q"][2]};')
    s = re.sub(r"bounds\s+\([^)]*\)\s*\([^)]*\)", lambda m: m[0], s); open(f, "w", newline="\n").write(s)
    f = os.path.join(B, "system", "controlDict"); s = open(f).read(); s = re.sub(r"writeInterval\s+\d+;", "writeInterval   100;", s); s = re.sub(r"purgeWrite\s+\d+;", "purgeWrite      2;", s); open(f, "w", newline="\n").write(s)      # every 100 steps (the PC crashed 2026-12-24); disk: two restart times are enough
def ddes(n, A):
    c = C[n]; k = n.split("_")[1]; B = os.path.join(c["d"], f"D_{k}_DDES"); R.A, R.B = A, B; lg = os.path.join(B, "logs", "11_piso.log")
    if os.path.exists(os.path.join(B, "DONE")): return
    if os.path.exists(os.path.join(B, "READY")):
        i = 1
        while os.path.exists(lg + f".part{i}"): i += 1
        os.rename(lg, lg + f".part{i}"); say("resume DDES", n, "part", i + 1)
    else:
        if os.path.isdir(B): shutil.move(B, B + time.strftime("_stopped%d%H%M"))
        say("start DDES", n); prep(c, B); patch(c, B); open(os.path.join(B, "READY"), "w").write("ok")
    if R.run("pisoFoam", "11_piso.log"): raise RuntimeError("pisoFoam " + n)
    R.run("reconstructParMesh", "12_reconstructMesh.log", "-constant", par=False); R.run("reconstructPar", "13_reconstruct.log", "-latestTime", par=False)
    open(os.path.join(B, "DONE"), "w").write("ok"); say("DDES END", n)
if __name__ == "__main__":
    if sys.argv[1] == "make": [print(make(n)) for n in sys.argv[2:]]; sys.exit()
    try:
        for n in sys.argv[1:]: ddes(n, rans(n))
        say("QUEUE END")
    except Exception: import traceback; say("STOPPED", traceback.format_exc()); raise
