"""geo12e.py - LMP-012 round 4: shoulder without a highlight line: the crown is one superellipse from the wall to its crest
(softer and wider between the wheels, tighter over the wheel arches)"""
from geo12d import *
import geo12d as G4, geo12b as G2
KDOOR=lambda x: float(ss((x-330)/480)*ss((2300-x)/600))
_old=G4.mono_ring
def soft_ring(x,d=0.0):
    P=_old(x); w,zf,yi,z0=float(G2.W(x))+9*min(1.0,(x-X0)/200),float(G2.ZF(x)),float(G2.YB(x)),float(zb(x)); h=zf-z0; tum=12*np.clip(h/600,0,1)
    k=KDOOR(x); s=P[14][0]-yi; f=w-yi-s; b=float(ss((x+880)/400))         # k = 1 along the doors; b: not on the nose tip
    yc=yi+s+(.61-.28*k)*f; a=w-tum-yc; H=h*(.25+.14*k); e=2/(2.4-.3*k); t=np.radians([2,24,47,69,90])
    Q=np.c_[yc+a*np.cos(t)**e,zf-H+H*np.sin(t)**e+4*np.sin(t)]
    P[9:14]=P[9:14]*(1-b)+Q*b; y8=P[8][1]; P[8][1]=y8*(1-b)+b*(.5*(P[7][1]+P[9][1]))
    P[14][1]-=b*k*.0*h; return P
G4.mono_ring=soft_ring
