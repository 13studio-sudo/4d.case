"""geo12.py - LMP-012 surfaces (mm; x rearward, front axle 0; y right; z up, ground 0).
Every body = a tube of B-spline sections: two exact mirrored halves (C2 across y = 0) + two flat caps. The section's
control polygon is designed directly (no point fitting across), the rows along the car interpolate fair tables."""
import numpy as np
from scipy.interpolate import UnivariateSpline, BSpline

WB=2674.0
TF=dict(x=0.0,z=333.0,r=333.0,y0=625.0,y1=960.0,arch=350.0)
TR=dict(x=WB,z=348.0,r=348.0,y0=650.0,y1=962.0,arch=365.0)
X0,X1,ZB=-938.0,3378.0,55.0

def tab(pts,s=2.0,q0=None):
    """fair C2 table through hand points; q0: fitted over sqrt(x-q0) (blunt noses)"""
    P=np.array(pts,float); f=(lambda x:np.sqrt(np.maximum(np.asarray(x,float)-q0,0))) if q0 is not None else (lambda x:np.asarray(x,float))
    t=f(P[:,0]); sp=UnivariateSpline(t,P[:,1],k=3,s=len(P)*s*s)
    return lambda x: sp(np.clip(f(x),t[0],t[-1]))

# traced plan half width
W=tab([(-938,380),(-927,428),(-913,535),(-898,603),(-884,643),(-870,674),(-841,725),(-812,764),(-783,796),(-755,820),(-661,876),(-572,911),(-482,938),(-392,959),(-302,972),(-213,982),(-123,989),(-33,993),(57,994),(146,993),(236,988),(326,981),(416,970),(505,957),(595,944),(685,930),(775,920),(864,913),(954,910),(1100,908),(1300,908),(1500,908),(1672,908),(1762,908),(1852,913),(1941,924),(2031,938),(2121,954),(2211,970),(2300,983),(2390,992),(2480,995),(2570,996),(2659,995),(2749,991),(2839,986),(2929,982),(3018,975),(3108,968),(3198,960),(3288,950),(3378,940)],2.0,X0)
# fender crown / door shoulder line (side view outline, then the line between the wheels)
ZF=tab([(-938,96),(-929,116),(-906,176),(-882,213),(-859,238),(-836,259),(-813,284),(-789,308),(-766,330),(-743,351),(-704,388),(-627,455),(-550,519),(-472,578),(-395,626),(-317,666),(-240,696),(-163,716),(-85,729),(-8,734),(70,732),(147,723),(220,706),(300,683),(400,652),(500,625),(600,608),(700,603),(800,606),(1000,622),(1200,645),(1400,670),(1600,699),(1800,729),(2000,760),(2200,790),(2314,804),(2392,812),(2469,818),(2546,820),(2624,819),(2701,813),(2779,802),(2856,785),(2933,761),(3010,732),(3100,690),(3200,638),(3300,580),(3378,534)],2.0,X0)
# hood / deck centre line
ZC=tab([(-938,96),(-929,116),(-906,176),(-882,213),(-859,238),(-813,283),(-766,328),(-704,380),(-627,425),(-550,452),(-395,480),(-200,496),(0,508),(250,525),(500,545),(750,565),(1000,592),(1250,615),(1500,620),(1800,600),(2100,570),(2400,545),(2700,530),(3000,515),(3200,500),(3378,484)],3.0,X0)
# foot of the fender's inner wall (plan)
YI=tab([(-938,180),(-900,290),(-800,350),(-700,385),(-600,412),(-500,432),(-300,466),(0,490),(300,508),(500,535),(700,575),(900,612),(1100,630),(1400,600),(1700,545),(2000,490),(2250,462),(2400,485),(2550,516),(2700,525),(3000,530),(3378,530)],4.0,X0)

def zb(x):
    """floor: level, easing up into the diffuser"""
    t=np.clip((np.asarray(x,float)-2930)/(3378-2930),0,1); return ZB+130*t*t*(1.5-0.5*t)

def body_ring(x,d=0.0):
    """half section control points, bottom centre -> sill -> outer wall -> crown -> valley -> top centre. d = offset (mm)"""
    w,zf,zc,yi,z0=float(W(x))+9*min(1.0,(x-X0)/200),float(ZF(x)),float(ZC(x)),float(YI(x)),float(zb(x)); dz=max(zf-zc,0.0)
    h=zf-z0; s=min(95.0,20+dz*.55); cr=min(180.0,.5*h); e=min(1.0,h/300); tum=12*np.clip(h/600,0,1)
    f=w-yi-s
    P=[(0,z0),(.36*w,z0),(.72*w,z0),(w-70*e,z0),(w-12*e,z0),(w,z0+.07*h+6*e),(w,z0+.22*h),(w-.3*tum,z0+.40*h),(w-.8*tum,z0+.58*h),
       (w-tum,zf-cr*.72),(w-tum-18*e,zf-cr*.16),(w-tum-cr*.75,zf+2*e),(yi+s+.52*f,zf+5*e),(yi+s+.22*f,zf-.01*dz),
       (yi+s,zf-.06*dz),(yi+.45*s,zc+.50*dz),(yi-.05*s,zc+.03*dz),(.72*yi,zc),(.36*yi,zc),(0,zc)]
    P=np.array(P,float)
    if d:                                            # offset of the control polygon along its normals
        T=np.gradient(P,axis=0); N=np.c_[T[:,1],-T[:,0]]; N/=np.linalg.norm(N,axis=1)[:,None]+1e-9
        N[0]=(0,-1); N[-1]=(0,1); P=P+d*N
    return P
def shear(x,z):                                      # raked tail face: top 3378, bottom 3290
    t=np.clip((x-2950)/(3378-2950),0,1); return -(534-z)*.27*t*t*(3-2*t)

# ---------------------------------------------------------------- canopy + engine cover
CX0,CX1=-95.0,2662.0
CW=tab([(-95,70),(-60,130),(-20,190),(40,245),(120,305),(200,355),(300,408),(400,452),(500,488),(600,516),(800,556),(1000,578),(1200,588),(1450,590),(1700,556),(2000,492),(2340,415),(2450,384),(2530,350),(2600,312),(2640,285),(2662,262)],3.0,CX0)
CT=tab([(-95,480),(-60,512),(-20,560),(40,614),(100,662),(160,706),(224,754),(302,803),(379,851),(457,895),(534,934),(611,968),(689,997),(766,1021),(844,1037),(921,1047),(998,1052),(1076,1051),(1153,1047),(1231,1039),(1308,1028),(1385,1014),(1463,997),(1540,978),(1618,958),(1695,936),(1772,914),(1850,893),(1927,875),(2005,857),(2082,840),(2159,822),(2237,804),(2350,778),(2450,750),(2530,724),(2600,690),(2640,660),(2662,628)],2.0,None)
def canopy_ring(x,d=0.0):
    w,zt=float(CW(x)),float(CT(x)); z0=min(float(ZC(x))-45,zt-40); h=zt-z0
    k=float(np.clip((x-1250)/1250,0,1)); k=k*k*(3-2*k)          # dome -> flatter engine cover
    dome=np.array([(1.0,.0),(1.0,.08),(.935,.20),(.825,.41),(.705,.63),(.565,.83),(.39,.97),(.20,1.012),(0,1.012)])
    flat=np.array([(1.0,.0),(1.0,.20),(.99,.42),(.95,.64),(.87,.84),(.72,.95),(.50,.995),(.25,1.005),(0,1.005)])
    S=dome*(1-k)+flat*k
    P=[(0,z0),(.35*w,z0),(.7*w,z0),(.93*w,z0)]+[(a*w,z0+b*h) for a,b in S]
    P=np.array(P,float)
    if d:
        T=np.gradient(P,axis=0); N=np.c_[T[:,1],-T[:,0]]; N/=np.linalg.norm(N,axis=1)[:,None]+1e-9
        N[0]=(0,-1); N[-1]=(0,1); P=P+d*N
    return P

# ---------------------------------------------------------------- B-spline tube
def clamped(n,p=3): return np.r_[[0]*(p+1),np.linspace(0,1,n-p+1)[1:-1],[1]*(p+1)]
def dm(t,k,p): return BSpline.design_matrix(np.clip(t,0,1-1e-12),k,p).toarray()
def tube(ring,xs,us,sh=None,skip=4):
    """-> net C (nu,nv,3) of ONE skin from the left sill over the top to the right sill (no centre line), rows
    interpolated (cubic, C2). The first `skip` ring points are the flat floor, closed by a ruled face."""
    R=[]
    for x in xs:
        h=[(x+(sh(x,z) if sh else 0),y,z) for y,z in ring(x)][skip:]
        R.append([(a,-y,z) for a,y,z in h]+h[-2::-1])
    R=np.array(R); us=np.asarray(us,float); n=len(xs); k=np.zeros(n+4); k[-4:]=1
    for j in range(1,n-3): k[j+3]=us[j:j+3].mean()
    B=dm(us,k,3); C=np.linalg.solve(B,R.reshape(n,-1)).reshape(R.shape)
    return C,k,clamped(R.shape[1])
def rows(x0,x1,n,nose,tail=0.0):
    """row stations: x ~ u^2 over the first `nose` mm (and the last `tail` mm), even in between"""
    u=np.linspace(0,1,n); t=np.linspace(0,1,4001)
    a,b=nose/(x1-x0),tail/(x1-x0)
    sp=np.ones_like(t)
    if a: sp*=np.minimum(1,np.sin(np.clip(t/(2*a**.5*.62),0,1)*np.pi/2))
    if b: sp*=np.minimum(1,np.sin(np.clip((1-t)/(2*b**.5*.62),0,1)*np.pi/2))
    g=np.r_[0,np.cumsum((sp[1:]+sp[:-1])/2)]; g/=g[-1]
    return x0+(x1-x0)*np.interp(u,t,g),u
def body(d=0.0):
    xs,us=rows(X0,X1,34,260); return tube(lambda x:body_ring(x,d),xs,us,shear)
def canopy(d=0.0):
    xs,us=rows(CX0,CX1,26,160,90); return tube(lambda x:canopy_ring(x,d),xs,us,skip=3)
def ev(T,nu=200,nv=160):
    C,ku,kv=T; return np.einsum('ai,ijk,bj->abk',dm(np.linspace(0,1,nu),ku,3),C,dm(np.linspace(0,1,nv),kv,3))
def pod():
    """door mirror housing about its own centre plane y = 0 (blunt front, flat glass at the back)"""
    H=tab([(430,9),(445,32),(475,58),(520,74),(570,83),(615,84),(640,80)],1.0,430); Z=tab([(430,6),(445,21),(475,38),(520,48),(570,54),(615,55),(640,52)],1.0,430)
    def ring(x):
        a,b=float(H(x)),float(Z(x)); return [(.55*a,-b),(.95*a,-.95*b),(1.06*a,-.35*b),(1.06*a,.35*b),(.95*a,.95*b),(.5*a,1.04*b),(0,1.04*b)]
    xs,us=rows(430,640,9,60); return tube(ring,xs,us,skip=0)
