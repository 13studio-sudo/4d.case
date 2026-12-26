"""manta.py - MANTA: the LMP-012 skin before the wheel openings are cut, so no wheels, mirrors or wing. Same place over the ground.
ras: settings of case 03; les: DDES with the settings of case 04 (film v24)."""
import json, os, subprocess, sys, time
H = os.path.dirname(os.path.abspath(__file__)); S = os.path.join(H, "_setup"); sys.path.insert(0, S); NW = 0x08000000      # _setup: run_case.py, run_les20.py and the case file of LMP-012. First set CFD_EXE to the program file of 4D CASE CFD
A, B = os.path.join(H, "M3_MANTA_RANS_kOmegaSST_RL9-10"), os.path.join(H, "M4_MANTA_DDES_SA_RL9-10"); L = open(os.path.join(H, "manta.log"), "a", buffering=1)
def say(*a): print(time.strftime("%m-%d %H:%M:%S"), *a, file=L)
if sys.argv[1] == "ras":
    c = json.load(open(os.path.join(S, "03_LMP012_v20_RANS_kOmegaSST_RL9-10.cfdcase"))); c["name"] = "MANTA_RANS_RL9_10"; c["parts"][0].update(name="LMP012", source=os.path.join(H, "MANTA.obj")); c["ref"].update(Aref=1.894, auto=False)
    cf = A + ".cfdcase"; json.dump(c, open(cf, "w"), indent=1); say("start RANS")
    with open(A + ".log", "w") as q: subprocess.run([sys.executable, "run_case.py", "ras", cf, A], cwd=S, stdout=q, stderr=subprocess.STDOUT, creationflags=NW)
    say(open(A + ".log").read().strip().splitlines()[-1])
else:
    import run_les20 as R; R.A, R.B = A, B; R.say = say; say("start DDES"); R.prep(); R.patch()
    if R.run("pisoFoam", "11_piso.log"): say("pisoFoam FAILED"); sys.exit(1)
    R.run("reconstructParMesh", "12_reconstructMesh.log", "-constant", par=False); R.run("reconstructPar", "13_reconstruct.log", "-latestTime", par=False); say("DDES END")
