"""ldn1.py - sheet LDN-01: the wing kit of Le Diamant Noir, drawn by 4D CASE from the OBJ through MCP.   python ldn1.py [dark]"""
import os, sys, time, json
os.environ["CASE4D_PORT"] = "47941"; sys.path.insert(0, r"C:\4D_CASE\dev\4DCASE_src\python\mcp"); import case4d_mcp as M
T = r"C:\4D_CASE\_temp\draw"; D = r"C:\4D_CASE\projects\LDN\ref\motorBike.obj"; dark = "dark" in sys.argv; Y = -150.
M.call("app.settings", key="upAxis", value="Z")
if "keep" not in sys.argv: M.call("doc.new"); print(M.call("import", path=D, up="Z", units="m"))
p = lambda x, z, y=Y: [x, y, z]; S = .5; W = ["wing"]; OR = [dict(bodies=["*"], color=[.50, .51, .53]), dict(bodies=["tyre", "rider"], color=[.26, .26, .27]), dict(bodies=["wing"], color=[.95, .50, .12])]
A = dict(id="A", dir=[0, -1, 0], up=[0, 0, 1], at=[132, 318], ref=p(72, 745), scale=S, bodies=W, section=dict(p=[0, Y, 0], n=[0, -1, 0]), label="SECTION A-A", labelat=[132, 246], showscale=True,
  dims=[dict(type="aligned", a=p(-97.2, 714.35), b=p(41.08, 831.39), off=14, text="181"), dict(type="h", a=p(-97.2, 714.35), b=p(102.81, 658.85), sheet=264), dict(type="v", a=p(-97.2, 714.35), b=p(102.81, 658.85), sheet=160, text="55.5") if 0 else dict(type="v", a=p(102.81, 658.85), b=p(-97.2, 714.35), sheet=40, side=1),
        dict(type="angle", v=p(102.81, 658.85), a=p(241.15, 658.85), b=p(241.15, 775.73), r=62)], centerlines=[[p(95, 658.85), p(232, 658.85)]])
F = dict(id="F", dir=[-1, 0, 0], up=[0, 0, 1], at=[318, 318], ref=[0, 0, 745], scale=S / 2 * 1, bodies=W, label="FROM THE FRONT", labelat=[318, 272], dims=[dict(type="h", a=[0, -300.3, 712], b=[0, 299.5, 712], sheet=358, text="600"), dict(type="v", a=[0, 299.5, 657.7], b=[0, 299.5, 831.6], sheet=408, text="174")], marks=[dict(type="cut", letter="A", a=[0, Y, 845], b=[0, Y, 645], flip=False, ext=2)])
B = dict(id="S", dir=[0, -1, 0], up=[0, 0, 1], at=[130, 112], ref=[730, 0, 620], scale=.1, bodies="*", shaded=True, colors=OR, light=1.1, tangent=False, label="THE KIT ON THE MOTORCYCLE", labelat=[130, 30], showscale=True, dims=[dict(type="h", a=[0, 0, 0], b=[1440, 0, 0], sheet=12, text="1440")] if 0 else [])
I = dict(id="iso", dir=[-.75, -.55, .35], up=[0, 0, 1], at=[498, 322], ref=[70, 0, 745], scale=.24, bodies=W, shaded=True, colors=[dict(bodies=["*"], color=[.95, .50, .12])], tangent=False, label="WING KIT", labelat=[498, 262], showscale=False)
K = dict(id="iso2", dir=[-.80, -.60, .22], up=[0, 0, 1], at=[320, 114], ref=[730, 0, 620], scale=.1, bodies="*", shaded=True, colors=OR, light=1.1, tangent=False, showscale=False)
t = [dict(at=[404, 170], title="MEASURED IN THE FILE, Y = 150", head=["", "FRONT", "REAR"], rows=[["CHORD", "181.2", "181.1"], ["ANGLE", "40.2°", "40.2°"], ["THICKNESS", "13.1 %", "13.1 %"], ["CAMBER, DOWN", "3.6 %", "3.5 %"], ["GAP ACROSS CHORD", "", "171"], ["STAGGER ALONG CHORD", "", "117"]], widths=[70, 35, 35], align="lcc", text=3)]
s = dict(size="A2", scale=S, title="WING KIT, CASE 5", subtitle="LE DIAMANT NOIR", number="LDN-01", material="NOT SPECIFIED", date="2026-12-19", author="CLAUDE / 13STUDIO", views=[A, F, I, B, K], tables=t)
if dark: s["theme"] = "dark"
n = "LDN1" + ("_dark" if dark else ""); spec = dict(sheets=[s], dec=1, paths=[T + "\\" + n + ".pdf", T + "\\" + n + ".svg"]); json.dump(spec, open(T + "\\" + n + ".json", "w"), indent=1)
r = json.loads(M.run_tool("drawing", spec)[0]["text"]); print(r.get("seconds"), r.get("files")); [print(" !", w) for w in r.get("warnings", [])]
