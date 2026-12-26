"""NAUTILUS - two-spool turbofan, 200 bodies, built from the cross section in e2_def.py. python part_e2.py [--nofilm] [--test a,b]"""
import sys, math
from build_kit33 import *
import e2_def as D
OPEN=250; RNG=math.radians
CH=["Fan: disc with 18 dovetail slots","Fan blades, spinner, fan shaft","Booster and splitter","Intermediate frame and front bearings","9-stage HP compressor","Combustor, 18 swirl cups and injectors",
    "HP turbine and rear shaft","4-stage LP turbine and LP shaft","Rear frame, No.5 bearing, exhaust cone","28 outlet guide vanes and fan case","Cases and nacelle, opened 110 degrees","Flange bolts"]
b=None
def ring(n,keep=True,**kw):
    d=dict(D.R[n],**kw); s=-1 if d["open"] else 1; p=[[x,round(s*r,3)] for x,r in d["p"]]; N=len(p)
    b.do(n,"sketch.begin",plane="XY",look=False)
    i=0; runs=sorted(d["sp"]); line=[]
    if runs:
        for k,(a,e) in enumerate(runs):
            b.do("curve","sketch.spline",pts=[p[j%N] for j in range(a,e+1)],closed=False)
            nx=runs[(k+1)%len(runs)][0]+(N if k==len(runs)-1 else 0); g=[p[j%N] for j in range(e,nx+1)]
            if len(g)>1 and g[0]!=g[-1]: b.do("lines","sketch.poly",pts=g,closed=False)
    else: b.do("half section","sketch.poly",pts=p,closed=True)
    b.do("finish","sketch.finish"); b.do(n,"revolve",name=n,color=d["col"],axis="X",angle=OPEN if d["open"] else 360,op="new")
def prof(n,p,open=False,angle=None,color=D.GREY):
    s=-1 if open else 1; b.do(n,"sketch.begin",plane="XY",look=False); b.do("half section","sketch.poly",pts=[[round(x,3),round(s*r,3)] for x,r in p],closed=True); b.do("finish","sketch.finish")
    b.do(n,"revolve",name=n,color=color,axis="X",angle=angle or (OPEN if open else 360),op="new")
def section(r,pts):
    pl=b.do(f"plane r {r:.0f}","plane.offset",plane="XY",d=round(r,3),visible=False); b.do("section","sketch.begin",plane=pl["id"]*100,look=False)
    b.do("aerofoil","sketch.spline",pts=pts,closed=False); b.do("trailing edge","sketch.poly",pts=[pts[-1],pts[0]],closed=False); b.do("finish section","sketch.finish")
def blade(n,rows,col,k=9):
    for r,c,st,m,t,xs,ys in rows: section(r,place(naca(abs(m),.45,t,n=k,te=.012),c,-st,xs,ys,px=.5,flip=m<0))
    b.do(f"loft {n}","loft",name=n,color=col,last=len(rows),op="new")
def pat(n,k,op="join",angle=360): return b.do(f"{n} x {k}","pattern",bodies=[f"name:{n}"],kind="circular",axis="X",count=k,angle=angle,op=op)
def comb(t,tools,op):
    r=b.do(f"{op} {t}","combine",target=f"name:{t}",tools=[f"name:{x}" for x in tools],op=op); e=b.m.cmd("feature.list")[-1].get("error")
    if e: print("FAILED",op,t,tools,e,flush=True)
    return r
def trim(n,x,r,s,w=60):
    """cut the tip to the flow line, so the running gap is the same from leading to trailing edge"""
    prof("trim",[(x-w,r-s*w),(x+w,r+s*w),(x+w,r+s*w+40),(x-w,r-s*w+40)]); comb(n,["trim"],"cut")
def row(n):
    d=D.B[n]; s=D.SL(n); x,rh,rt,c=d["x"],d["rh"],d["rt"],d["c"]; rotor=d["ro"] is None
    w,h=d["ri"]; bot=rh+h+s[0]*w+.35; W=c/2; top=rt+(abs(s[1])*W+1.5 if rotor else d["ro"][1]*.5); m=(rh+rt)/2; q=lambda r:(r-rh)/(rt-rh)
    sec=[(r,c*(1-.06*q(r)),d["sh"]+(d["st"]-d["sh"])*q(r),d["m"]*(1-.3*q(r)),d["t"]*(1-.3*q(r)),x,0) for r in (bot,m,top+(abs(s[1])*W if not rotor and abs(s[1])>.1 else 0))]
    blade(n,sec,d["col"],6)
    if rotor: trim(n,x,rt,s[1])
    elif abs(s[1])>.1: trim(n,x,rt+d["ro"][1]*.5,s[1])
    # every blade gets its own piece of platform with a small gap to the next one, as in a real engine; the pieces never touch, so no boolean has to join a whole row
    N=d["n"]; a=360/N-GAP; P=D.rowpoly(n)
    def plat(m,poly): prof(m,poly,angle=a,color=d["col"]); b.do("turn the platform","move",dx=0,dy=0,dz=0,rx=90-a/2,bodies=[f"name:{m}"])
    plat("inner platform",P[1]); comb(n,["inner platform"],"join")
    if rotor: pat(n,N)
    else:
        A=int(OPEN*N/360); pit=360/N          # vanes inside the cut-open part keep the foil and inner platform only, so the rotor stays in view
        b.do("vane without outer platform","move",dx=0,dy=0,dz=0,rx=90+pit/2+A*pit,copy=True,bodies=[f"name:{n}"]); ren("open vanes",d["col"]); b.do("open vanes x %d"%(N-A),"pattern",bodies=["name:open vanes"],kind="circular",axis="X",count=N-A,angle=pit*(N-A-1),op="join")
        plat("outer platform",P[2]); comb(n,["outer platform"],"join"); b.do("to the first place","move",dx=0,dy=0,dz=0,rx=90+pit/2,bodies=[f"name:{n}"])
        b.do(f"{n} x {A}","pattern",bodies=[f"name:{n}"],kind="circular",axis="X",count=A,angle=pit*(A-1),op="join"); comb(n,["open vanes"],"join")
    # body.list volume_mm3 is not exact for twisted blades; e2_sym.py checks the exported mesh instead
GAP=.12
def ren(n,col):
    i=max(q["id"] for q in b.m.cmd("body.list",fast=True)); b.m.cmd("body.rename",id=i,name=n); b.m.cmd("body.props",id=i,color=col)
def fan():
    ring("Fan disc"); b.turn(-5,2)
    def dove(n,e,top):
        b.do(n,"sketch.begin",plane="YZ",look=False); b.do("dovetail","sketch.poly",pts=[[-9-e,top],[-9-e,138],[-15-e,126],[-15-e,118-e],[15+e,118-e],[15+e,126],[9+e,138],[9+e,top]],closed=True)
        b.do("finish","sketch.finish"); b.do(n,"extrude",name=n,color=D.TI,dist=188 if not e else 230,op="new"); b.do("place","move",dx=-88 if not e else -110,dy=0,dz=0,bodies=[f"name:{n}"])
    dove("slot",.3,160); pat("slot",D.FAN); comb("Fan disc",["slot"],"cut"); b.turn(-5,2)
    b.chapter(CH[1])
    blade("Fan blade",[(151,178,12,.10,.085,4,0),(230,196,26,.08,.065,2,3),(330,214,39,.055,.050,0,5),(430,232,49,.035,.040,-4,2),(520,244,56,.020,.032,-4,-6),(606,236,61,.012,.027,2,-16)],D.TI)
    trim("Fan blade",0,D.FTIP,0,140); dove("root",0,152); a=360/D.FAN-.2; prof("platform",[(-92,150),(-92,154),(100,154),(100,150)],angle=a,color=D.TI)
    b.do("turn the platform","move",dx=0,dy=0,dz=0,rx=90-a/2,bodies=["name:platform"]); comb("Fan blade",["root","platform"],"join"); pat("Fan blade",D.FAN,"new"); b.turn(-5,3)
    for n in("Fan blade retainer","Spinner rear","Spinner front","Fan shaft"): ring(n)
    b.turn(-5,3)
def bearing(k):
    n=next(c for c in D.C if c.startswith(f"No.{k} bearing")); d=D.C[n]; ring(f"No.{k} bearing inner ring")
    if d["kind"]=="ball": b.do(n,"sphere",name=n,color=d["col"],dia=d["d"],x=d["x"],y=0,z=d["r"])
    else: b.do(n,"cylinder",name=n,color=d["col"],dia=d["d"],h=d["w"],x=0,y=d["r"],plane="YZ"); b.do("place","move",dx=d["x"]-d["w"]/2,dy=0,dz=0,bodies=[f"name:{n}"])
    pat(n,d["n"]); w=d["w"]*.6; prof("cage",[(d["x"]-w,d["r"]-1.2),(d["x"]-w,d["r"]+1.2),(d["x"]+w,d["r"]+1.2),(d["x"]+w,d["r"]-1.2)],color=d["col"]); comb(n,["cage"],"join"); ring(f"No.{k} bearing outer ring"); ring(f"No.{k} bearing housing")
def frame(n):
    d=D.C[n]; prof(n,d["hub"],color=d["col"]); prof("rim",d["rim"],color=d["col"]); b.do("strut","sketch.begin",plane="XY",look=False); b.do("strut side","sketch.poly",pts=[list(q) for q in d["strut"]],closed=True); b.do("finish","sketch.finish")
    b.do("strut","extrude",name="strut",color=d["col"],dist=d["w"],op="new"); b.do("centre","move",dx=0,dy=0,dz=-d["w"]/2,bodies=["name:strut"]); pat("strut",d["n"]); comb(n,["strut","rim"],"join")      # struts first: hub and rim do not touch each other
def combustor():
    for n in("Combustor inner case","No.4 bearing housing") [:1]: ring(n)
    for n in("Combustor inner liner","Combustor dome","Combustor outer liner"): ring(n)
    for x,d in((940,12),(978,16)):
        for t in("Combustor outer liner","Combustor inner liner"):
            z0,h=(225,25) if "outer" in t else (140,25)
            b.do("dilution hole","cylinder",name="hole",dia=d,h=h,x=x,y=0,plane="XY"); b.do("to the liner","move",dx=0,dy=0,dz=z0,rx=0,bodies=["name:hole"]); pat("hole",20); comb(t,["hole"],"cut")
    def cyl(n,dia,x,h,col=D.BRASS): b.do(n,"cylinder",name=n,color=col,dia=dia,h=h,x=0,y=193,plane="YZ"); b.do("place","move",dx=x,dy=0,dz=0,bodies=[f"name:{n}"])
    cyl("hole",21.6,880,18); pat("hole",D.NI); comb("Combustor dome",["hole"],"cut")
    cyl("Swirl cups",21.4,883,9.5); cyl("bore",9.2,880,18); comb("Swirl cups",["bore"],"cut"); pat("Swirl cups",D.NI)
    b.do("fuel injector","pipe",name="Fuel injector",color=D.OR,pts=[[890,0,193],[877,0,193],[877,0,290]],bend=7,dia=9,op="new"); pat("Fuel injector",D.NI,"new"); ring("Fuel manifold"); b.turn(-5,3)
    INJ=["Fuel injector"]+[f"Fuel injector ({k})" for k in range(1,D.NI)]
    b.do("between the case ends","move",dx=0,dy=0,dz=0,rx=10,bodies=[f"name:{m}" for m in ["Combustor dome","Swirl cups"]+INJ])     # no hole may sit on the cut edge of a case
    outer_case()
def outer_case():
    """holes are cut in the full ring first, then the ring is opened: the kernel fails on this row of holes in a 250 degree case"""
    ring("Combustor outer case",open=False); b.do("hole","cylinder",name="hole",dia=10,h=40,x=877,y=0,plane="XY"); b.do("to the case","move",dx=0,dy=0,dz=237,bodies=["name:hole"]); pat("hole",D.NI)
    b.do("turn the holes","move",dx=0,dy=0,dz=0,rx=10,bodies=["name:hole"]); comb("Combustor outer case",["hole"],"cut")
    prof("opening",[(838,150),(838,270),(1050,270),(1050,150)],open=True,angle=110); b.do("turn the opening","move",dx=0,dy=0,dz=0,rx=250,bodies=["name:opening"]); comb("Combustor outer case",["opening"],"cut")
FL={"Booster flange bolts":("Booster case","Intermediate frame"),"HPC front flange bolts":("Intermediate frame","HPC case"),"HPC rear flange bolts":("HPC case","Combustor outer case"),"Combustor rear flange bolts":("Combustor outer case","HPT case"),
    "HPT rear flange bolts":("HPT case","LPT case"),"LPT rear flange bolts":("LPT case","Turbine rear frame"),"Core nozzle bolts":("Turbine rear frame","Core nozzle"),"Fan case front bolts":("Intake inner barrel","Fan case"),"Fan case rear bolts":("Fan case","Bypass duct outer wall")}
def bolts(n):
    a,e,r,k,s=D.BOLT[n]; st=360/k; cnt=int((OPEN-st*.6)/st); tot=st*(cnt-1)
    def put(m,x): b.do("place","move",dx=x,dy=0,dz=0,rx=st*.8,bodies=[f"name:{m}"])
    def rep(m): b.do(f"{m} x {cnt}","pattern",bodies=[f"name:{m}"],kind="circular",axis="X",count=cnt,angle=tot*PATK(cnt),op="join")
    for t in FL[n]: b.do("bolt hole","cylinder",name="hole",dia=s+.6,h=e-a+8,x=-r,y=0,plane="YZ"); put("hole",a-4); rep("hole"); comb(t,["hole"],"cut")
    b.do(n,"cylinder",name=n,color=D.STEEL,dia=s,h=e-a,x=-r,y=0,plane="YZ"); put(n,a)
    for x,h in((a-s*.6,s*.6),(e,s*.8)):
        b.do("hex","sketch.begin",plane="YZ",look=False); b.do("hex","sketch.polygon",x=-r,y=0,d=s*1.7,n=6); b.do("finish","sketch.finish"); b.do("hex","extrude",name="hex",color=D.STEEL,dist=h,op="new"); put("hex",x); comb(n,["hex"],"join")
    rep(n)
PATK=lambda c: 1.0
def ogv():
    n="Outlet guide vane"; d=D.B[n]; blade(n,[(300.6,120,-14,.06,.07,330,0),(450,120,-11,.06,.07,330,0),(605.5,118,-8,.05,.07,330,0)],D.GREY)
    a=360/D.OGV-.12; P=D.rowpoly(n)
    for k in(1,2): prof(f"platform {k}",P[k],angle=a); b.do("turn the platform","move",dx=0,dy=0,dz=0,rx=90-a/2,bodies=[f"name:platform {k}"])
    comb(n,["platform 1","platform 2"],"join"); pat(n,D.OGV,"new")
    import re
    for q in b.m.cmd("body.list",fast=True):
        z=re.match(r"Body\d+ \((\d+)\)$",q["name"])
        if z: b.m.cmd("body.rename",id=q["id"],name=f"{n} ({z[1]})"); b.m.cmd("body.props",id=q["id"],color=D.GREY)
def build():
    c=b.chapter; R=lambda *q:[ring(n) for n in q]; B=lambda *q:[row(n) for n in q]
    c(CH[0]); fan()
    c(CH[2]); ring("Booster drum"); B(*[f"Booster rotor {k}" for k in(1,2,3)]); B(*[f"Booster vanes {k}" for k in(1,2,3,4)]); b.turn(-5,2); R("Booster case","Splitter nose","Bypass duct inner wall"); b.turn(-5,2)
    c(CH[3]); R("LP shaft","Fan shaft nut"); bearing(1); bearing(2); frame("Intermediate frame"); bearing(3); b.turn(-5,3)
    c(CH[4]); ring("HPC front stub shaft"); row("HPC inlet guide vanes")
    for k in range(1,10):
        ring(f"HPC disc {k}"); row(f"HPC rotor {k}"); row(f"HPC vanes {k}")
        if k<9: ring(f"HPC drum spacer {k}")
    b.turn(-5,3); ring("HPC case"); c(CH[5]); combustor(); b.turn(-5,2)
    c(CH[6]); ring("HP rear shaft"); bearing(4); R("HPT nozzle support","HPT disc"); B("HPT nozzle","HPT rotor"); R("HPT tip shroud","HPT case"); b.turn(-5,3)
    c(CH[7])
    for k in range(1,5):
        row(f"LPT nozzle {k}"); ring(f"LPT disc {k}"); row(f"LPT rotor {k}"); ring(f"LPT tip shroud {k}")
        if k<4: ring(f"LPT drum spacer {k}")
    R("LPT shaft cone","LPT shaft nut front","LPT case"); b.turn(-5,3)
    c(CH[8]); bearing(5); R("LPT shaft nut rear"); frame("Turbine rear frame"); R("Exhaust cone front","Exhaust cone rear","Core nozzle"); b.turn(-5,3)
    c(CH[9]); ogv(); R("Fan tip liner","Fan case","Containment wrap"); b.turn(-5,3)
    c(CH[10]); R("Intake inner barrel","Intake lip","Fan cowl","Bypass duct outer wall","Thrust reverser cowl","Core cowl"); b.turn(-5,3)
    c(CH[11]); [bolts(n) for n in D.BOLT]; b.turn(-5,24)
if __name__=="__main__":
    film="--nofilm" not in sys.argv
    b=Build("E2",CH,film=film,box=[-420,-720,-720,1780,720,720],turn0=(0,0)); b.film=film
    build(); b.done()
