"""e2_def.py - the cross section of NAUTILUS in one place: every part as a half section (x, r) in mm, air along +X.
Two spools. LP: fan, booster, LP shaft, 4-stage LP turbine. HP: 9-stage compressor, rear shaft, 1-stage turbine.
Five bearings: No.1 ball and No.2 roller on the fan shaft, No.3 ball in front of the HPC, No.4 roller under the combustor, No.5 roller behind the LPT.
`python e2_def.py` checks that no two parts run into each other and draws e2_section.png. A demonstration shape, no thermodynamic design."""
import math
GREY=[.80,.81,.83]; DARK=[.30,.31,.33]; TI=[.62,.64,.67]; HOT=[.62,.50,.40]; OR=[1,.48,.09]; STEEL=[.55,.57,.60]; BRASS=[.72,.58,.34]; WHITE=[.88,.89,.90]
R={}       # name -> dict(p=[(x,r)...], col, open, spline=(first, last index) of the part of p that is a smooth curve)
B={}       # blade rows
C={}       # counted parts (bearing elements, injectors, bolts...) with their meridional envelope
def ring(n,p,col,open=False,sp=None):
    """sp: smooth runs of the outline, as (first, last) index pairs; a single pair (0,k) means outer 0..k and inner k+1..2k+1"""
    if sp and not isinstance(sp,list): sp=[sp,(sp[1]+1,2*sp[1]+1)]
    R[n]=dict(p=[(round(x,3),round(r,3)) for x,r in p],col=col,open=open,sp=sp or [])
def smooth(p,n):
    """n points on a natural cubic spline through p (chord length), so two parts can share one smooth line"""
    import numpy as np
    p=np.array(p,float); t=np.r_[0,np.cumsum(np.hypot(*np.diff(p,axis=0).T))]; m=len(t); h=np.diff(t); A=np.eye(m); b=np.zeros((m,2))
    for i in range(1,m-1): A[i,i-1:i+2]=h[i-1],2*(h[i-1]+h[i]),h[i]; b[i]=6*((p[i+1]-p[i])/h[i]-(p[i]-p[i-1])/h[i-1])
    M=np.linalg.solve(A,b); q=np.linspace(0,t[-1],n) if isinstance(n,int) else np.array(n)*t[-1]; k=np.clip(np.searchsorted(t,q)-1,0,m-2); a=(t[k+1]-q)[:,None]; c=(q-t[k])[:,None]; H=h[k][:,None]
    return [tuple(v) for v in (M[k]*a**3+M[k+1]*c**3)/(6*H)+(p[k]/H-M[k]*H/6)*a+(p[k+1]/H-M[k+1]*H/6)*c]
def offset(p,d):
    """p shifted by d to its right-hand side (inwards for a line drawn with air at growing x)"""
    o=[]
    for i,(x,r) in enumerate(p):
        a,b=p[max(0,i-1)],p[min(len(p)-1,i+1)]; L=math.hypot(b[0]-a[0],b[1]-a[1]); o.append((x+(b[1]-a[1])/L*d,r-(b[0]-a[0])/L*d))
    return o
def row(n,x,rh,rt,c,sh,st,m,t,k,col,ri=None,ro=None,roopen=True): B[n]=dict(x=x,rh=rh,rt=rt,c=c,sh=sh,st=st,m=m,t=t,n=k,col=col,ri=ri,ro=ro)
def lin(x,x0,r0,x1,r1): return r0+(r1-r0)*(x-x0)/(x1-x0)
hb=lambda x: 160+(x-110)*.06          # booster hub and tip lines
tb=lambda x: 252+(x-130)*.03
hh=lambda x: 132+(x-490)*40/350       # HP compressor hub and tip lines
th=lambda x: 214-(x-490)*20/350
lh=lambda x: 166+(x-1140)*.04         # LP turbine hub and tip lines
lt=lambda x: 236+(x-1140)*.30
# ---------------------------------------------------------------- LP rotor, front
FAN=18; FTIP=596; OGV=28
nose=smooth([(-330,0),(-324,24),(-300,56),(-250,93),(-190,123),(-130,144),(-94,153)],25); NF,NR=nose[:15],nose[14:]
inn=offset(nose,6); inn[0]=(-324,0)
ring("Spinner front",NF+inn[:15][::-1],OR,sp=(0,14))
k=len(NR); fl=[(-94,120),(-101,120)]; ir=[q for q in inn[14:] if q[0]<-103]+[(-101,inn[-1][1]-1.5)]
ring("Spinner rear",NR+fl+ir[::-1],OR,sp=[(0,k-1),(k+2,k+1+len(ir))])
ring("Fan blade retainer",[(-94,112),(-94,149),(-88,149),(-88,112)],STEEL)
ring("Fan disc",[(-45,62),(-45,84),(-18,92),(-18,100),(-88,108),(-88,150),(100,150),(100,108),(30,100),(30,92),(55,84),(55,62)],DARK)
ring("Fan shaft",[(100,108),(100,122),(109,122),(109,113),(138,78),(138,66),(345,66),(345,46),(150,46),(150,52),(128,70)],STEEL)
ring("LP shaft",[(120,34),(120,46),(1485,46),(1485,34)],GREY)
ring("Fan shaft nut",[(134,46),(134,51.5),(150,51.5),(150,46)],BRASS)
def bearing(k,xc,w,ri,rc,ro,kind,n,hub=8):
    d=kind[1]; ring(f"No.{k} bearing inner ring",[(xc-w/2,ri),(xc-w/2,rc-d),(xc+w/2,rc-d),(xc+w/2,ri)],STEEL)
    ring(f"No.{k} bearing outer ring",[(xc-w/2,rc+d),(xc-w/2,ro),(xc+w/2,ro),(xc+w/2,rc+d)],STEEL)
    C[f"No.{k} bearing {'balls' if kind[0]=='ball' else 'rollers'} and cage"]=dict(kind=kind[0],x=xc,r=rc,d=2*d-.1,w=w*.62,n=n,col=BRASS,p=[(xc-w*.45,rc-d+.05),(xc-w*.45,rc+d-.05),(xc+w*.45,rc+d-.05),(xc+w*.45,rc-d+.05)])
bearing(1,164,28,66,82,98,("ball",8),24)
bearing(2,312,24,66,79,92,("roller",6),30)
bearing(3,454,28,64,80,96,("ball",8),24)
bearing(4,950,28,84,97,110,("roller",6),36)
bearing(5,1462,24,46,59,72,("roller",6),22)
# booster drum: hub surface ahead of the first vane, rims under the rotor rows, two seal teeth under each vane row
BR=[200,270,340]; BS=[165,235,305,375]
d=[(100,126),(100,148),(108,hb(108)-4),(148,hb(148)-2)]
for k,x in enumerate(BR):
    a,b=x-18,x+18
    if k==0: d+=[(148,hb(148)-11)]
    for q in ((BS[k]-3,BS[k]+4) if k<3 else ()):
        d+=[(q-1.5,hb(q)-11),(q,hb(q)-5.4),(q+1.5,hb(q)-11)]
    d+=[(a,hb(a)-11),(a,hb(a)-4),(b,hb(b)-4),(b,hb(b)-11)]
b=BR[-1]+18; d[-1]=(b,hb(b)-17); d+=[(150,hb(150)-18),(120,hb(120)-12),(108,126)]
ring("Booster drum",d,DARK)
for k,x in enumerate(BR): row(f"Booster rotor {k+1}",x,hb(x),tb(x),44,38,50,.06,.08,38+2*k,TI,ri=(18,-4))
for k,x in enumerate(BS): row(f"Booster vanes {k+1}",x,hb(x),tb(x),30,-20,-16,-.07,.08,44+2*k,GREY,ri=(14.5,-4),ro=(14.5,5))
# ---------------------------------------------------------------- front static parts
ring("Splitter nose",[(128,266),(134,272),(148,279),(148,tb(148)+5),(136,260)],WHITE)
d=[(148,tb(148)+5),(148,272),(153,272),(153,tb(153)+11),(388,tb(388)+11),(388,284),(394,284),(394,tb(394)+5)]
for x in reversed(BR): d+=[(x+19,tb(x+19)+5),(x+19,tb(x+19)+1.5),(x-19,tb(x-19)+1.5),(x-19,tb(x-19)+5)]
ring("Booster case",d,GREY,True)
ring("Bypass duct inner wall",[(148,279),(200,292),(262,299),(430,299),(430,295),(262,295),(201,288),(153.5,275)],WHITE)
ring("No.1 bearing housing",[(148,98),(148,104),(176,104),(370,150),(370,164),(378,164),(378,146),(186,98)],STEEL)
ring("No.2 bearing housing",[(298,92),(298,98),(320,98),(370,124),(370,140),(378,140),(378,120),(326,92)],STEEL)
ring("No.3 bearing housing",[(438,96),(438,102),(466,102),(472,106),(472,120),(480,120),(480,100),(470,96)],STEEL)
C["Intermediate frame"]=dict(kind="frame",col=GREY,
    hub=[(378,118),(378,170),(392,170),(392,hb(392)),(410,174),(440,155),(470,137),(488,132),(488,112),(480,112),(480,124),(468,128),(436,146),(408,164),(386,164),(386,118)],
    rim=[(394,tb(394)+1),(394,284),(400,284),(400,270),(414,267),(446,246),(472,229),(484,224),(484,246),(490,246),(490,215),(470,220),(442,238),(412,258)],
    strut=[(408,171),(440,151),(468,134),(468,224),(442,241),(410,262)],w=9,n=10,open=False)
# ---------------------------------------------------------------- HP compressor
HX=[528+36*k for k in range(9)]; SX=[506]+[546+36*k for k in range(9)]
ring("HPC front stub shaft",[(434,54),(434,64),(480,64),(518,98),(525,98),(525,84),(520,84),(492,54)],STEEL)
for k,x in enumerate(HX):
    f=hh(x)-3; a=hh(x-11)-3; b=hh(x+11)-3
    ring(f"HPC disc {k+1}",[(x-9,60),(x-9,73),(x-3,79),(x-3,f-15),(x-11,f-12),(x-11,a),(x+11,b),(x+11,f-12),(x+3,f-15),(x+3,79),(x+9,73),(x+9,60)],DARK)
    row(f"HPC rotor {k+1}",x,hh(x),th(x),25-.9*k,36,50,.06,.07,34+4*k,TI,ri=(11,-3))
    if k<8:
        a,b=x+11,x+25; t=hh(x+18)
        ring(f"HPC drum spacer {k+1}",[(a,t-11.5),(a,t-7),(x+14.5,t-7),(x+15.5,t-5),(x+16.5,t-7),(x+19.5,t-7),(x+20.5,t-5),(x+21.5,t-7),(b,t-7),(b,t-11.5)],STEEL)
for k,x in enumerate(SX): row(f"HPC vanes {k}" if k else "HPC inlet guide vanes",x,hh(x),th(x),(13-.5*k) if k else 12,-22,-18,-.07,.08,40+4*k,GREY,ri=(5,-4),ro=(5,4))
d=[(490,th(490)+4),(490,246),(496,246),(496,th(496)+9.5),(836,th(836)+9.5),(836,262),(842,262),(842,th(842)+4)]
for x in reversed(HX): d+=[(x+12,th(x+12)+4),(x+12,th(x+12)+1.2),(x-12,th(x-12)+1.2),(x-12,th(x-12)+4)]      # abradable lands over the rotors
ring("HPC case",d,GREY,True)
ring("HP rear shaft",[(819,84),(819,98),(827,98),(848,84),(1060,84),(1088,98),(1099,98),(1099,84),(1094,84),(1066,72),(846,72)],STEEL)
# ---------------------------------------------------------------- combustor
NI=18
ring("Combustor outer case",[(842,194.5),(842,262),(848,262),(848,216),(862,256),(1040,256),(1040,268),(1046,268),(1046,250),(866,250),(854,206),(868,202),(868,197.5)],GREY,True)
ring("Combustor inner case",[(842,171),(868,168),(868,163.5),(857,160),(878,143),(1046,143),(1046,128),(1040,128),(1040,138),(876,138),(848,158),(842,158)],GREY)
ring("No.4 bearing housing",[(936,110),(936,116),(958,116),(988,132),(988,138),(1000,138),(1000,130),(964,110)],STEEL)
ring("Combustor outer liner",[(886,208),(886,214),(918,240),(1004,240),(1045,227),(1045,222.5),(1003,235),(920,235),(892,211)],HOT)
ring("Combustor inner liner",[(886,178),(892,175),(920,156),(1003,156),(1045,168.5),(1045,164),(1004,151),(918,151),(886,172)],HOT)
ring("Combustor dome",[(886,178),(886,208),(892,208),(892,178)],HOT)
C["Swirl cups"]=dict(kind="swirl",x=888,r=193,n=NI,col=BRASS,p=[(883,182.3),(883,203.7),(892.5,203.7),(892.5,182.3)])
for k in range(NI): C[f"Fuel injector {k+1}"]=dict(kind="inj",k=k,n=NI,col=OR,p=[(872.5,188.5),(872.5,290),(881.5,290),(881.5,197.5),(890,197.5),(890,188.5)])
ring("Fuel manifold",[(877+5*math.cos(math.radians(a)),295+5*math.sin(math.radians(a))) for a in range(-90,270,30)],OR)
# ---------------------------------------------------------------- HP turbine
ring("HPT nozzle support",[(1046,130),(1046,143),(1052,143),(1052,162),(1080,162),(1080,157),(1058,157),(1058,130)],GREY)
row("HPT nozzle",1066,166,227,32,-32,-28,-.12,.12,36,HOT,ri=(17,-4),ro=(17,5))
row("HPT rotor",1106,162,227,36,22,40,.13,.12,62,HOT,ri=(17.5,-4))
ring("HPT disc",[(1084,56),(1084,74),(1099,84),(1099,140),(1089,146),(1089,158),(1123,158),(1123,146),(1113,140),(1113,84),(1128,74),(1128,56)],DARK)
ring("HPT tip shroud",[(1088,228.5),(1088,232),(1126,232),(1126,228.5)],BRASS,True)
ring("HPT case",[(1046,232),(1046,268),(1052,268),(1052,238),(1128,238),(1128,262),(1134,262),(1134,232)],GREY,True)
# ---------------------------------------------------------------- LP turbine
NX=[1156+74*k for k in range(4)]; RX=[x+37 for x in NX]
for k in range(4):
    row(f"LPT nozzle {k+1}",NX[k],lh(NX[k]),lt(NX[k]),34,-30,-26,-.12,.10,48+4*k,GREY,ri=(15.5,-4),ro=(15.5,5))
    x=RX[k]; row(f"LPT rotor {k+1}",x,lh(x),lt(x),34,22,40,.12,.10,64+2*k,HOT,ri=(16.5,-4)); f=lh(x)-4
    ring(f"LPT disc {k+1}",[(x-8,82),(x-8,93),(x-3,98),(x-3,f-16),(x-15,f-12),(x-15,lh(x-15)-4),(x+15,lh(x+15)-4),(x+15,f-12),(x+3,f-16),(x+3,98),(x+8,93),(x+8,82)],DARK)
    ring(f"LPT tip shroud {k+1}",[(x-18,lt(x-18)+1.5),(x-18,lt(x-18)+5),(x+18,lt(x+18)+5),(x+18,lt(x+18)+1.5)],BRASS,True)
    if k<3:
        a,b=x+15,x+59; t=lh(x+37); ring(f"LPT drum spacer {k+1}",[(a,t-12.5),(a,t-8),(x+31,t-8),(x+32.5,t-5.4),(x+34,t-8),(x+40,t-8),(x+41.5,t-5.4),(x+43,t-8),(b,t-8),(b,t-12.5)],STEEL)
x=RX[2]+3
ring("LPT shaft cone",[(x,104),(x,118),(x+6,118),(1392,60),(1440,60),(1440,46),(1384,46),(x+8,100),(x+6,104)],STEEL)
ring("LPT case",[(1134,lt(1134)+5),(1134,262),(1140,262),(1140,lt(1140)+11),(1431,lt(1431)+11),(1431,346),(1437,346),(1437,lt(1437)+5)],GREY,True)
ring("LPT shaft nut front",[(1440,46),(1440,53),(1450,53),(1450,46)],BRASS)
ring("LPT shaft nut rear",[(1474,46),(1474,54),(1484,54),(1484,46)],BRASS)
# ---------------------------------------------------------------- rear frame, cone, nozzles
C["Turbine rear frame"]=dict(kind="frame",col=HOT,hub=[(1438,172),(1438,178),(1498,178),(1498,160),(1493,160),(1493,172)],
    rim=[(1437,330.5),(1437,346),(1443,346),(1443,337),(1494,337),(1494,346),(1500,346),(1500,330.5)],strut=[(1446,175),(1490,175),(1490,333),(1446,333)],w=9,n=10,open=False)
ring("No.5 bearing housing",[(1450,72),(1450,78),(1468,78),(1480,150),(1480,172),(1488,172),(1488,148),(1476,72)],STEEL)
cone=smooth([(1498,178),(1545,172),(1600,151),(1655,119),(1705,78),(1742,38),(1758,12),(1761,0)],31); inn=offset(cone,5); inn[-1]=(1756,0)
cf,cr=cone[:13],cone[12:]; ci=[q for q in inn[:13] if q[0]>1507]
ring("Exhaust cone front",cf+ci[::-1]+[(1504,ci[0][1]),(1504,160),(1498,160)],HOT,sp=[(0,12),(13,12+len(ci))])
ring("Exhaust cone rear",cr+inn[12:][::-1],HOT,sp=(0,len(cr)-1))
ring("Core nozzle",[(1500,330.5),(1500,346),(1506,346),(1506,337),(1560,331),(1640,307),(1690,289),(1690,285.5),(1638,303),(1558,326.5)],HOT,True,sp=[(3,6),(7,10)])
cow=[(432,303),(560,328),(760,354),(960,368),(1200,374),(1400,368),(1512,354)]
ring("Core cowl",cow+[(1512,350.5)]+[(x,r-4) for x,r in cow[::-1][1:]],WHITE,True,sp=(0,6))
# ---------------------------------------------------------------- fan case and nacelle
row("Outlet guide vane",330,299+4,608-4,120,-14,-8,.06,.07,OGV,GREY,ri=(60,-4),ro=(70,4))
ring("Fan case",[(-110,608),(-110,640),(-102,640),(-102,620),(472,620),(472,640),(480,640),(480,608)],STEEL,True)
ring("Fan tip liner",[(-84,598.5),(-84,608),(70,608),(70,598.5)],BRASS,True)
ring("Containment wrap",[(-92,620),(-92,632),(90,632),(90,620)],[.16,.17,.18],True)
ring("Intake inner barrel",[(-320,612),(-290,608),(-200,603),(-110,604),(-110,640),(-118,640),(-118,608),(-200,607),(-290,612),(-320,616)],WHITE,True,sp=[(0,3)])
lip=[(-320,612),(-350,620),(-376,636),(-384,652),(-376,667),(-350,680),(-320,687)]
ring("Intake lip",lip+[(-320,683),(-349,676),(-372,664),(-379,652),(-371,639),(-348,624),(-320,616)],GREY,True,sp=(0,6))
ext=[(-320,687),(-200,699),(0,705),(250,699),(480,673)]
ring("Fan cowl",ext+[(480,669)]+[(x,r-4) for x,r in ext[::-1][1:]],WHITE,True,sp=(0,4))
duct=[(480,608),(560,604),(700,582),(900,545)]
ring("Bypass duct outer wall",[(480,608),(480,640),(488,640),(488,613),(560,609),(700,587),(900,549.5),(900,545),(700,582),(560,604)],GREY,True,sp=[(3,6),(7,10)])
rev=[(480,673),(640,641),(780,599),(900,553.5)]
ring("Thrust reverser cowl",rev+[(900,549.5)]+[(x,r-4.2) for x,r in rev[::-1][1:]],WHITE,True,sp=(0,3))
# ---------------------------------------------------------------- bolt circles: x from, x to (the two outer faces), radius of the circle, count over 360, shank
BOLT={"Booster flange bolts":(388,400,278,48,6),"HPC front flange bolts":(484,496,238,44,6),"HPC rear flange bolts":(836,848,254,48,6),"Combustor rear flange bolts":(1040,1052,262,48,5),
      "HPT rear flange bolts":(1128,1140,256,48,5),"LPT rear flange bolts":(1431,1443,341.5,60,5),"Core nozzle bolts":(1494,1506,341.5,60,5),"Fan case front bolts":(-118,-102,630,60,8),"Fan case rear bolts":(472,488,630,60,8)}
for n,(a,b,r,k,s) in BOLT.items(): C[n]=dict(kind="bolt",a=a,b=b,r=r,n=k,s=s,col=STEEL,p=[(a-s*.6,r-s*.9),(a-s*.6,r+s*.9),(b+s*.8,r+s*.9),(b+s*.8,r-s*.9)])
def rowpoly(n):
    """meridional outline of a blade row with its platforms: list of polygons"""
    d=B[n]; x,c=d["x"],d["c"]; e=lambda a:c/2*math.cos(math.radians(a))+abs(d["m"])*c*math.sin(math.radians(abs(a)))*.5+.4
    s=SL(n); w=e(d["st"])*.94
    out=[[(x-e(d["sh"]),d["rh"]),(x-w,d["rt"]-s[1]*w),(x+w,d["rt"]+s[1]*w),(x+e(d["sh"]),d["rh"])]]      # tips are trimmed to the flow line, platforms follow it
    if d["ri"]: w,h=d["ri"]; out.append([(x-w,d["rh"]+h-s[0]*w),(x-w,d["rh"]-s[0]*w),(x+w,d["rh"]+s[0]*w),(x+w,d["rh"]+h+s[0]*w)])
    if d["ro"]: w,h=d["ro"]; out.append([(x-w,d["rt"]-s[1]*w),(x-w,d["rt"]+h-s[1]*w),(x+w,d["rt"]+h+s[1]*w),(x+w,d["rt"]+s[1]*w)])
    return out
def SL(n):
    return (.06,.03) if n.startswith("Booster") else (40/350,-20/350) if n.startswith("HPC") else (.04,.30) if n.startswith("LPT") else (0,0)
fan=dict(env=[(-88,118),(-88,150),(-92,150),(-92,154),(-87,160),(-60,596),(62,596),(88,160),(100,154),(100,118)])
def outlines():
    o={n:[d["p"]] for n,d in R.items()}
    o.update({n:rowpoly(n) for n in B}); o["Fan blade"]=[fan["env"]]
    for n,d in C.items(): o[n]=[d["hub"],d["rim"],d["strut"]] if d["kind"]=="frame" else [d["p"]]
    return o
def count(): return len(R)+len(B)-1+OGV+FAN+len(C)
# pairs that are meant to pass through each other in this flat view, because holes or slots are cut for them
OKP=[("Fan blade","Fan disc"),("Swirl cups","Combustor dome"),("Fuel injector","Combustor dome"),("Swirl cups","Fuel injector"),("Fuel injector","Combustor outer case"),("Fuel injector","Fuel manifold")]
def okp(a,b):
    if "bolts" in a or "bolts" in b: return True if any(k in a+b for k in ("case","Case","frame","nozzle","barrel","wall")) and not any(k in (b if "bolts" in a else a) for k in ("cowl","liner","vane","rotor","shroud")) else False
    return any((a.startswith(p) and b.startswith(q)) or (b.startswith(p) and a.startswith(q)) for p,q in OKP) or (a.startswith("Fuel injector") and b.startswith("Fuel injector"))
if __name__=="__main__":
    from e2_check import run; run()
