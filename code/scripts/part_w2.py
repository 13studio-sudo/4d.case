"""AQUILA - race car tail wing: two elements, small solid end plates, two one-piece truss struts on a T foot. x rearward, y span, z up, mm.
Shape laws in w2_def.py, strut geometry in w2_strut.py. Every corner is a true arc, every law across the span one parabola."""
import sys, math, os
from build_kit import *
HERE=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,os.path.join(HERE,"proj"))
import w2_def as D, w2_strut as T
GREY=[.80,.81,.83]; DARK=[.30,.31,.33]
CH=["Main plane: one loft through 7 sections","Flap behind a slot","End plates, 10 mm, solid","Truss struts, level cross members","T foot: base plate, joint and edge radii"]
b=Build("W2",CH,film="--nofilm" not in sys.argv,box=[-500,-880,-400,520,880,250])
def outline(seg,cap="outline"):
    for s in seg:
        if s[0]=="line": b.do(cap,"sketch.line",x1=s[1],y1=s[2],x2=s[3],y2=s[4])
        else: b.do(cap+" radius","sketch.arc",cx=s[1],cy=s[2],x1=s[3],y1=s[4],x2=s[5],y2=s[6])
def lofted(name,f):
    for y in D.S:
        pl=b.do(f"plane y {y:.0f}","plane.offset",plane="XZ",d=y,visible=False); i=pl["id"]
        b.do("section","sketch.begin",plane=i*100 if i<1000 or i%100 else i,look=False); P=f(y); b.do("wing section","sketch.spline",pts=P,closed=False)
        b.do("trailing edge","sketch.poly",pts=[P[-1],P[0]],closed=False); b.do("finish section","sketch.finish")
    b.do(f"loft {name}","loft",name=name,color=GREY,last=len(D.S),op="new")
b.chapter(CH[0]); lofted("Main plane",D.main_at); b.turn(-6,4)
b.chapter(CH[1]); lofted("Flap",D.flap_at); b.turn(-6,4)
b.chapter(CH[2])
EP=[[-55,-52],[-55,48],[360,170],[425,170],[425,-82],[270,-82]]
b.do("end plate outline","sketch.begin",plane="XZ",look=False); outline(T.arcs(EP,32),"end plate"); b.do("finish","sketch.finish")
b.do("extrude 10 mm","extrude",name="End plate R",color=GREY,dist=10,extent="sym",op="new")
b.do("round its edges","fillet",r=[2.5,2,1],body="name:End plate R")
b.do("to y 805","move",dx=0,dy=805,dz=0,bodies=["name:End plate R"])
b.do("mirror the end plate","mirror",name="End plate L",color=GREY,bodies=["name:End plate R"],plane="XZ"); b.turn(-6,4)
b.chapter(CH[3]); YS=150; N,M,W,OUT=T.new(T.wing_low()[0])
b.do("strut outline","sketch.begin",plane="XZ",look=False); outline(T.arcs(OUT,14,{0:0,1:0,3:2}),"strut"); b.do("finish","sketch.finish")
b.do("extrude 30 mm","extrude",name="Strut R",color=DARK,dist=30,extent="sym",op="new")
b.do("windows","sketch.begin",plane="XZ",look=False)
for k,w in enumerate(W): outline(T.arcs(w,9),f"window {k+1}")
b.do("finish","sketch.finish")
b.do("cut the windows","extrude",dist=60,extent="sym",op="cut",targets=[b.ids()["Strut R"]])
b.do("round every edge","fillet",r=[3,2.5,2,1.5,1],body="name:Strut R")
b.chapter(CH[4]); zt=T.ZB-T.WEB; X0,X1,Y0=-392,-14,46
b.do("base plate","sketch.begin",plane="XY",look=False); outline(T.arcs([[X0,-Y0],[X1,-Y0],[X1,Y0],[X0,Y0]],16),"base"); b.do("finish","sketch.finish")
b.do("extrude 16 mm","extrude",name="Base R",color=DARK,dist=T.PLATE,op="new")
b.do("under the strut","move",dx=0,dy=0,dz=zt-T.PLATE,bodies=["name:Base R"])
b.do("round the base","fillet",r=[5,4,3],body="name:Base R")
i=b.ids(); b.do("one piece: an upside-down T","combine",target=i["Strut R"],tools=[i["Base R"]],op="join")
vol=lambda:[x for x in b.m.cmd("body.list") if x["name"]=="Strut R"][0]["volume_mm3"]
v0=vol(); b.do("round the joint of web and base","fillet",r=[12,10,8,6],body="name:Strut R",edges=[2]); assert vol()-v0>5000, "the joint edge moved"      # edge 2 of the joined body runs round the foot of the web
b.do("to y 150","move",dx=0,dy=YS,dz=0,bodies=["name:Strut R"])
b.do("mirror the strut","mirror",name="Strut L",color=DARK,bodies=["name:Strut R"],plane="XZ")
i=b.ids()
for n in ("Strut R","Strut L"): b.m.cmd("body.props",id=i[n],color=DARK)
print("strut mm3",vol(),"joint +",vol()-v0)
for n,v in i.items(): r=b.m.cmd("analyze.continuity",body=v); print(n,r["edges"],r["inside"])
b.shot(); b.turn(-6,20); b.done(stl=True)
b.m.cmd("export",path=os.path.join(b.dir,"render.obj"))
