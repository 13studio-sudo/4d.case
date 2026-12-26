"""geo12b.py - LMP-012 round 2: body + canopy as ONE smooth skin (monocoque, no panel lines, no holes). Frame as geo12."""
from geo12 import *
import numpy as np
# foot of the fenders' inner wall: always outside the canopy base, so a valley runs the whole way round
YB=tab([(-938,150),(-900,235),(-800,318),(-700,385),(-600,412),(-500,432),(-300,466),(0,490),(300,512),(500,545),(700,585),(900,620),(1100,640),(1400,642),(1700,608),(2000,550),(2250,512),(2400,505),(2550,516),(2700,525),(3000,530),(3378,530)],4.0,X0)
# hood / valley / deck line: close under the door shoulder between the wheels, so no groove there
ZC=tab([(-938,96),(-929,116),(-906,176),(-882,213),(-859,238),(-813,283),(-766,328),(-704,380),(-627,425),(-550,452),(-395,480),(-200,496),(0,512),(250,534),(500,560),(750,585),(1000,610),(1250,634),(1500,648),(1800,640),(2100,604),(2400,562),(2700,534),(3000,515),(3200,500),(3378,484)],3.0,X0)
# canopy height over the hood / deck: rises out of the hood, fades into the tail (roof line = the drawing's between x 0 and 2250)
_c=[(x,float(CT(x))-float(ZC(x))) for x in list(range(60,2260,80))]
HC=tab([(-938,0),(-800,0),(-600,0),(-450,0),(-330,0),(-240,3),(-170,10),(-110,22),(-50,46),(0,76)]+_c+[(2350,221),(2500,183),(2700,130),(2900,80),(3080,42),(3240,17),(3378,4)],2.5)
WC=tab([(-938,150),(-800,290),(-600,335),(-400,345),(-200,345),(0,346),(100,356),(200,378),(300,411),(400,452),(500,488),(600,517),(800,556),(1000,578),(1200,588),(1450,588),(1700,556),(2000,494),(2340,425),(2600,380),(2900,340),(3378,300)],3.0,X0)
DOME=np.array([(1.0,.05),(.93,.22),(.825,.43),(.705,.645),(.565,.81),(.39,.94),(.20,1.003),(0,1.018)])
FLAT=np.array([(1.0,.07),(.95,.27),(.875,.50),(.78,.71),(.63,.88),(.43,.975),(.22,1.008),(0,1.008)])
SMIN=min
def mono_ring(x,d=0.0):
    w,zf,zc,yi,z0=float(W(x))+9*min(1.0,(x-X0)/200),float(ZF(x)),float(ZC(x)),float(YB(x)),float(zb(x)); dz=max(zf-zc,0.0)
    h=zf-z0; q=float(np.clip((-100-x)/400,0,1)); s=SMIN(95.0,20+dz*.55); s+=(95-s)*q*q*(3-2*q); cr=min(180.0,.5*h); e=min(1.0,h/300); tum=12*np.clip(h/600,0,1); f=w-yi-s; cr=(cr**-6+(.55*f)**-6)**(-1/6)
    H=max(float(HC(x)),0.0); wc=min(float(WC(x)),.93*yi); k=float(np.clip((x-1250)/1250,0,1)); k=.5*k*k*(3-2*k); S=DOME*(1-k)+FLAT*k
    P=[(0,z0),(.36*w,z0),(.72*w,z0),(w-70*e,z0),(w-12*e,z0),(w,z0+.07*h+6*e),(w,z0+.22*h),(w-.3*tum,z0+.40*h),(w-.8*tum,z0+.58*h),
       (w-tum,zf-cr*.72),(w-tum-18*e,zf-cr*.16),(w-tum-cr*.75,zf+2*e),(yi+s+.52*f,zf+5*e),(yi+s+.22*f,zf-.01*dz),
       (yi+s,zf-.06*dz),(yi+.45*s,zc+.50*dz),(yi-.05*s,zc+.03*dz)]
    P.append((.5*(yi+wc),zc+.005*H)); P+=[(a*wc,zc+b*H) for a,b in S]
    return np.array(P,float)
def mono(): 
    xs,us=rows(X0,X1,42,260); return tube(mono_ring,xs,us,shear)
def pod():
    """mirror housing, round all the way (narrow seam strip underneath)"""
    H=tab([(430,9),(445,32),(475,58),(520,74),(570,83),(615,84),(640,80)],1.0,430); Z=tab([(430,6),(445,21),(475,38),(520,48),(570,54),(615,55),(640,52)],1.0,430)
    def ring(x):
        a,b=float(H(x)),float(Z(x)); return [(.03*a,-1.04*b),(.5*a,-1.04*b),(.95*a,-.95*b),(1.06*a,-.35*b),(1.06*a,.35*b),(.95*a,.95*b),(.5*a,1.04*b),(0,1.04*b)]
    xs,us=rows(430,640,9,60); return tube(ring,xs,us,skip=0)
