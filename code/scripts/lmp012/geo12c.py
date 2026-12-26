"""geo12c.py - LMP-012 round 3: round 2 skin + shaped floor (two venturi tunnels, centre keel fading into one wide diffuser)"""
from geo12b import *
import geo12b as G2
ss=lambda t:(lambda q:q*q*q*(10-15*q+6*q*q))(np.clip(t,0,1))
XT0,ZEX=1930.0,375.0                                   # tunnel entry, roof height at the tail
def ztun(x):
    t=np.clip((x-XT0)/(X1-XT0),0,1); a=.35; g=np.where(t<a,t*t/(2*a),t-a/2)/(1-a/2); return ZB+(ZEX-ZB)*g
def floor_z(x,y):
    z0=float(zb(x)); y=np.abs(y)
    yo=605+50*float(np.clip((x-2900)/478,0,1))**2; wl=130.0         # outer foot: inside the wheel arch (y 630), opens behind the wheel
    yk=175-115*float(ss((x-2450)/850)); wk=170-30*float(ss((x-2450)/850)); K=1-float(ss((x-2600)/720))   # keel half width, flank, height
    return z0+max(float(ztun(x))-z0,0)*ss((yo-y)/wl)*(1-K*(1-ss((y-yk)/wk)))
def mono_floor():
    """-> skin net, floor net (same knots both ways, shared edges)"""
    xs,us=rows(X0,X1,42,260); C,ku,kv=tube(mono_ring,xs,us,shear); n=C.shape[1]; R=[]
    g=np.array([kv[i+1:i+4].mean() for i in range(n)])
    for x in xs:
        r=mono_ring(x)[4]; y=-r[0]*(1-2*g); z=np.array([r[1]+floor_z(x,b)-float(zb(x)) for b in y]); z[0]=z[-1]=r[1]; R.append(np.c_[x+np.array([shear(x,c) for c in z]),y,z])
    R=np.array(R); F=np.linalg.solve(dm(us,ku,3),R.reshape(len(xs),-1)).reshape(R.shape); assert abs(F[:,0]-C[:,0]).max()<1e-6 and abs(F[:,-1]-C[:,-1]).max()<1e-6
    return C,F,ku,kv
