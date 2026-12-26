"""geo12d.py - LMP-012 round 4: the nose skin closes on the floor line itself (no flat nose cap); mirror pod closed at its tip"""
from geo12c import *
import geo12b as G2
def retab(old,start,s,q0):                                   # same table, but starting at the floor height (a full round nose)
    xs=np.r_[[X0,X0+4],[x for x in (-929,-906,-882,-859,-836,-813,-789,-766,-743,-704,-627,-550,-472,-395,-317,-240,-163,-85,-8,70,147,220,300,400,500,600,700,800,1000,1200,1400,1600,1800,2000,2200,2314,2392,2469,2546,2624,2701,2779,2856,2933,3010,3100,3200,3300,3378)]]
    v=[float(old(x)) for x in xs]; v[0]=start; v[1]=start+(v[2]-start)*2/3; return tab(list(zip(xs,v)),s,q0)
G2.ZF=retab(G2.ZF,ZB,1.0,X0); G2.ZC=retab(G2.ZC,ZB,1.0,X0)
_w=[(-898,603),(-884,643),(-870,676),(-841,725),(-812,765),(-783,796),(-755,820),(-661,876),(-572,911)]+[(x,float(W(x))) for x in range(-482,3379,95)]
G2.W=tab([(-938,325),(-934,385),(-927,447),(-913,535)]+_w,2.0,X0)      # rounder corner where the lip turns into the side
def ring4(x):
    """round 3 ring; where the nose gets thin the stacked wall points spread along the lip, so no row ever degenerates"""
    r=mono_ring(max(x,X0+.02)); h=float(G2.ZF(x))-float(zb(x)); q=1-float(ss(h/150)); n=len(r); w=r[4][0]
    if x<=X0+.02: r[:,1]=ZB
    if q>0:
        lim=w*(1-.0105*np.arange(n-4)); y=r[4:,0]; r[4:,0]=np.minimum(y,y+(lim-y)*q) if q<1 else np.minimum(y,lim)
    return r
def mono4():
    xs,us=rows(X0,X1,44,260); C,ku,kv=tube(ring4,xs,us,shear); n=C.shape[1]; R=[]; g=np.array([kv[i+1:i+4].mean() for i in range(n)])
    r0=ring4(X0)[4:]; y0=np.r_[-r0[:,0],r0[-2::-1,0]]         # lip points: floor and skin share them exactly
    for x in xs:
        r=ring4(x)[4]; k=1-float(ss((x-X0)/500)); y=-r[0]*(1-2*g)*(1-k)+k*y0*r[0]/r0[0,0]
        z=np.array([r[1]+floor_z(x,b)-float(zb(x)) for b in y]); z[0]=z[-1]=r[1]; R.append(np.c_[x+np.array([shear(x,c) for c in z]),y,z])
    F=np.linalg.solve(dm(us,ku,3),np.array(R).reshape(len(xs),-1)).reshape(len(xs),n,3)
    e=max(abs(F[:,0]-C[:,0]).max(),abs(F[:,-1]-C[:,-1]).max(),abs(F[0]-C[0]).max()); assert e<1e-6,e
    return C,F,ku,kv
def pod4():
    """mirror housing: round skin closed at the tip (pole) and along the bottom (seam); the back is trimmed later"""
    H=tab([(430,0),(436,19),(445,33),(475,58),(520,75),(570,84),(615,85),(680,82)],1.0,430); Z=tab([(430,0),(436,13),(445,22),(475,38),(520,49),(570,55),(615,56),(680,53)],1.0,430)
    def ring(x):
        a,b=(float(H(x)),float(Z(x))) if x>430 else (0,0); return [(0,-1.04*b),(.5*a,-1.04*b),(.95*a,-.95*b),(1.06*a,-.35*b),(1.06*a,.35*b),(.95*a,.95*b),(.5*a,1.04*b),(0,1.04*b)]
    xs,us=rows(430,680,10,60); return tube(ring,xs,us,skip=0)
