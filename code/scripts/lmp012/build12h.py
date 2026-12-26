"""build12h.py - LMP-012 round 12 (13STUDIO 2026-12-18, v21 ref pic 3): the two wing layers are extruded less, they end 0.1 mm inside the
inner face of the end plates (round 11: 0.5 mm). The plates are 5 mm thick; after the join the outer shape is the same.  OV = overlap in mm"""
from build12g import *
from build12c import HALF,TP
OV=float(os.environ.get('OV','0.1'))
class B8(B7):
    def section(s,pts,name):
        s.c('sketch.begin',plane='XZ',look=False); s.c('sketch.spline',pts=pts,closed=False); a,b=pts[-1],pts[0]
        s.c('sketch.line',x1=a[0],y1=a[1],x2=b[0],y2=b[1]); s.c('sketch.finish'); h=HALF-TP+OV
        w=s.new(lambda:s.c('extrude',dist=2*h,op='new'),name,'Wing'); s.c('move',bodies=[w],dx=0,dy=h,dz=0)
if __name__=='__main__':
    b=B8(); b.c('doc.new'); time.sleep(2); b=B8(); b.c('view.origin',on=False)
    for st in (sys.argv[1:] or ['skins','arches','wheels','wing','mirrors']):
        b.log('==',st); getattr(b,st)()
        if st=='wing': print('wing',[(x['name'],x['bbox'],x['faces'],round(x['volume_mm3']/1e6,4)) for x in b.c('body.list') if x['name'].startswith('W')])
    M=os.path.join(PROJ,'model','LMP-012_round12.case'); b.c('doc.save',path=M); b.c('doc.save',path=os.path.join(PROJ,'model','LMP-012.case')); print(len(b.ls()),'bodies')
    b.c('export',path=os.path.join(PROJ,'model','LMP-012_round12.stp'))
    part=lambda x:'wheels' if x['name'].startswith(('Tyre','Wheel')) else 'wing' if x['name'].startswith('W') else 'body'; bl=b.c('body.list')
    X=os.path.join(PROJ,'cfd','export_r12'); os.makedirs(X,exist_ok=True)
    for w in ('body','wing','wheels'):
        for x in bl: b.c('body.visible',id=x['id'],on=part(x)==w)
        p=os.path.join(X,'LMP012_%s.stl'%w); b.c('export',path=p); print(w,os.path.getsize(p)//1024,'KB',flush=True)
    for x in bl: b.c('body.visible',id=x['id'],on=True)
