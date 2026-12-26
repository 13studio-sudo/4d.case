"""build12f.py - LMP-012 round 6, 1:1 to FIA Group C1 (1987 Appendix J, Art. 257): wheelbase 2700, width <= 2000.
x is stretched about the front axle by 2700/2674 (exact affine map of the skins, so smoothness is unchanged); wheels stay round."""
from build12d import *
import geo12g as G, build12b as BB, build12 as B0
WB=2700.0; SX=WB/2674.0
SY=1.0020          # measured: the finished body (after the arch cuts) is then 1995 mm wide (round 11 side curves)
_m=G.mono4
def mono():
    C,F,ku,kv=_m(); C=C.copy(); F=F.copy()
    for a in (C,F): a[...,0]*=SX; a[...,1]*=SY
    return C,F,ku,kv
import geo12e, geo12d; G.mono4=geo12e.mono4=geo12d.mono4=mono
for T,y in ((B0.G.TF,(620.0,950.0)),(B0.G.TR,(642.0,952.0))): T['y0'],T['y1']=y      # tyres inside the body sides
B0.G.TR['x']=WB
class B5(B4):
    def wing(s):
        a=set(s.ls()); super().wing(); s.c('move',bodies=sorted(set(s.ls())-a),dx=round(3400*(SX-1),1),dy=0,dz=0)
    def mirrors(s):
        a=set(s.ls()); super().mirrors(); s.c('move',bodies=sorted(set(s.ls())-a),dx=round(500*(SX-1),1),dy=0,dz=0)
if __name__=='__main__':
    print('SX',SX,'SY',SY,[t['y0'] for t in (BB.G.TF,BB.G.TR)],BB.G.TR['x'])
    b=B5(); print('bodies at start',len(b.ls())); b.c('doc.new'); time.sleep(2); b=B5(); b.c('view.origin',on=False)
    for st in ('skins','arches','wheels','wing','mirrors'): b.log('==',st); getattr(b,st)()
    b.c('doc.save',path=os.path.join(PROJ,'model','LMP-012.case')); print(len(b.ls()),'bodies')
