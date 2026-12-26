"""geo12g.py - LMP-012 round 6: the canopy is an egg sunk into the body: elliptic sections, round front, one soft blend (C2) where it
meets the hood and deck. Sections are sampled evenly along their length, so no control row sits on a 'corner' of the dome."""
from geo12e import *
import geo12d as G4, geo12b as G2
SINK,BL,NI=190.0,190.0,28                       # egg base below the deck, blend size, control points across half the canopy
def smax(a,b,k=BL):                             # C2 smooth union with compact reach
    h=np.maximum(k-np.abs(a-b),0); return np.maximum(a,b)+h**3/(6*k*k)
_zc=lambda x: float(G2.ZC(x))
_T0=lambda x: float(CT(x)) if x<900 else _zc(x)+float(G2.HC(x))
XB,SL=1350.0,.335                                # 13STUDIO's red line: past the roof the spine falls in one even line and runs under the deck
_s0=(_T0(XB+60)-_T0(XB-60))/120
def _top(x):
    if x<=XB: return _T0(x)
    L=420.0; t=min((x-XB)/L,1); d=-SL-_s0         # slope goes from the roof's to -SL over L (C2), then stays
    return _T0(XB)+_s0*(x-XB)+d*L*(t**3-t**4/2)+d*max(x-XB-L,0)
def _cross(x): return float(CW(x)) if x<1000 else float(G2.WC(x))
TIP=-300.0
_X=list(range(330,3378,90))+[3378]
_hf=lambda x: max(_top(x)-_zc(x)+SINK,12.0)
EH=tab([(TIP,0),(-260,30),(-215,67),(-160,115),(-95,174),(-20,243),(60,309),(150,374),(240,429)]+[(x,_hf(x)) for x in _X],3.0,TIP)
QF=lambda x: 1-.5*float(ss((x-50)/950))+.2*float(ss((x-1500)/1100))      # section shape: 1 = parabola (front, soft flanks) ... 0.5 = ellipse (doors)
_uc=lambda x: np.sqrt(max(1-(SINK/max(float(EH(x)),SINK*1.02))**(1/QF(x)),.2))
EA=tab([(TIP,0),(-260,170),(-215,260),(-160,330),(-95,378)]+[(x,_cross(x)/_uc(x)) for x in [-20,60,150,240]+_X if x<1700]+[(1800,610),(2000,578),(2200,543),(2400,508),(2600,475),(2800,445),(3000,418),(3200,396),(3378,380)],5.0,TIP)
def egg(x,y):
    """height of the egg at (x,y); far below the deck outside it"""
    z0=_zc(x)-SINK
    if x<=TIP: return np.full_like(np.asarray(y,float),z0-400)
    q=QF(x); a=float(EA(x)); u=np.abs(y)/a; H=float(EH(x)); m=2*H*q*(1-.97**2)**(q-1)*.97      # one smooth curve; past u = 0.97 it runs on straight, deep under the deck
    f=lambda t: H*np.maximum(1-t*t,0)**q
    return z0+np.where(u<.97,f(np.minimum(u,.97)),f(.97)-m*(u-.97))
G2.SMIN=lambda a,b: .5*(a+b-np.sqrt((a-b)**2+18.0**2))          # no kink in the fender foot where the valley gets shallow
_r=G4.mono_ring
def egg_ring(x,d=0.0):
    P=_r(x)[:17]; zc=_zc(x); P[15:,1]=smax(P[15:,1],egg(x,P[15:,0])); y=np.linspace(P[16,0],0,900)
    deck=zc+(_r(x)[16,1]-zc)*(y/y[0])**8; z=smax(deck,egg(x,y))
    s=np.r_[0,np.cumsum(np.hypot(np.diff(y),np.diff(z)))]; t=np.linspace(0,s[-1],NI+1)
    Q=np.c_[np.interp(t,s,y),np.interp(t,s,z)]; M=np.r_[Q,[[-Q[-2,0],Q[-2,1]]]]; D=np.zeros_like(Q)
    D[1:]=(2*M[1:-1]-M[:-2]-M[2:])/6; Q=Q+D; Q[-1,0]=0                 # the curve, not its net, runs through the points
    return np.r_[P[:16],Q]
G4.mono_ring=egg_ring
# ---- round 11: side and shoulder between the wheels are single S-curves (cosines): no flat run followed by a bend near x 1500-1900
import geo12e as G5
def _wave(f,pts,s,lo,hi):                          # keep table f outside lo..hi, put the cosine pieces (x0,v0,x1,v1) inside
    c=lambda x: next((a+b)/2+(a-b)/2*np.cos(np.pi*(x-p)/(q-p)) for p,a,q,b in pts if p<=x<=q)
    xs=sorted(set([x for x in np.r_[X0,X0+4,X0+11,-913,-898,-884,-870,-841,-812,-783,-755,-704,-661,np.arange(-620,3378,70),3378] if x<lo or x>hi]+list(np.arange(lo,hi+1,70))))
    return tab([(x,float(c(x)) if lo<=x<=hi else float(f(x))) for x in xs],s,X0)
G2.W=_wave(G2.W,[(60,993.5,1290,906),(1290,906,2560,995.5)],2.0,200,2500)
G2.ZF=_wave(G2.ZF,[(760,603,2555,820)],1.0,900,2450)
G2.YB=_wave(G2.YB,[(1250,642,2400,505)],4.0,1300,2330)
G5.KDOOR=lambda x: float(ss((x-330)/800)*ss((2560-x)/1250))
_rows=G4.rows
G4.rows=lambda a,b,n,q: _rows(a,b,130,q)
# ---- round 9: the nose is one round shape (superelliptic sections) that turns into the fenders; no tight corner running up from the lip
NE=3.2
_r4=G4.ring4
def nose_ring(x):
    r=_r4(x); b=1-float(ss((x+920)/760))
    if b<=0: return r
    P=r[4:]; w,z0=P[0]; h=max(P[-1,1]-z0,0.0); t=np.linspace(0,np.pi/2,3000)
    Q=np.c_[w*np.cos(t)**(2/NE),z0+h*np.sin(t)**(2/NE)]; Q[-1,0]=0
    a=lambda p: np.r_[0,np.cumsum(np.hypot(*np.diff(p,axis=0).T))]
    s=a(P); s=s/s[-1]; k=np.linspace(0,1,len(P)); s=s+(k-s)*.75                 # even spread round the corner
    q=a(Q); q/=q[-1]; E=np.c_[np.interp(s,q,Q[:,0]),np.interp(s,q,Q[:,1])]
    r=r.copy(); r[4:]=P*(1-b)+E*b; r[4]=P[0]; return r
G4.ring4=nose_ring
