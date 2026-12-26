"""build12d.py - LMP-012 round 4: full round nose (no flat cut), mirrors trimmed at 13STUDIO's red line, NACA 0012 mirror struts into the body"""
from build12c import *
import geo12e as G
class B4(B3):
    def sew(s,ids,nm,grp):
        s.c('stitch',bodies=ids,tol=.05); i=ids[0]; s.name(i,nm,grp); b=s.vol(i); s.log(nm,round(b['volume_mm3']/1e6,2),'L faces',b['faces'],'open' if b['surface'] else 'closed')
        if b['surface'] or b['volume_mm3']<=0: raise RuntimeError(nm+' is not a closed outward solid')
        return i
    def skins(s):
        C,F,ku,kv=G.mono4(); nm='P1 Body and canopy'; r1=np.array([0,0,1,1.])
        s.body=s.sew([s.face(C,ku,kv,nm),s.face(F[:,::-1],ku,kv,nm+' floor'),s.face(np.stack([F[-1],C[-1]],1),kv,r1,nm+' tail cap',3,1)],nm,'Body')
    def mirrors(s):
        C,ku,kv=G.pod4(); r1=np.array([0,0,1,1.]); c=np.tile([C[-1,0,0],0,0],(C.shape[1],1))
        i=s.sew([s.face(C,ku,kv,'M1 Mirror R'),s.face(np.stack([c,C[-1]],1),kv,r1,'cap',3,1)],'M1 Mirror R','Mirrors'); s.c('move',bodies=[i],dx=-14,dy=648,dz=792)
        f=lambda y:584+(y-557)*math.tan(math.radians(10.5))                       # red line in the top view: outer edge 617, inner edge 584
        t=s.prism('XY',[(f(500),500),(f(800),800),(760,800),(760,500)],0,690,900); i=s.comb(i,[t],'cut'); s.name(i,'M1 Mirror R','Mirrors')
        ch,L,lean=84.0,330.0,math.radians(22); pts=naca4(0,0,ch,-1e-9,.4,.12,0)      # NACA 0012, chord along the flow
        s.c('sketch.begin',plane='XY',look=False); s.c('sketch.spline',pts=pts,closed=False); a,b=pts[-1],pts[0]
        s.c('sketch.line',x1=a[0],y1=a[1],x2=b[0],y2=b[1]); s.c('sketch.finish')
        k=s.new(lambda:s.c('extrude',dist=L,op='new'),'M2 Mirror strut R (NACA 0012)','Mirrors')
        s.c('move',bodies=[k],dx=0,dy=0,dz=0,rx=-math.degrees(lean)); q=s.vol(k)['bbox']; s.log('strut after rotation',[round(v) for v in q])
        top=(650.0,788.0); cy,cz=(q[1]+q[4])/2,q[5]                                 # place by the box: top end inside the pod
        s.c('move',bodies=[k],dx=452,dy=top[0]-(q[4]-5),dz=top[1]-cz); s.log('strut',[round(v) for v in s.vol(k)['bbox']])
        s.mir(i,'M1 Mirror L','Mirrors'); s.mir(k,'M2 Mirror strut L (NACA 0012)','Mirrors')
if __name__=='__main__':
    b=B4(); print('bodies at start',len(b.ls())); b.c('doc.new'); time.sleep(2); b=B4(); b.c('view.origin',on=False)
    for st in (sys.argv[1:] or ['skins','arches','wheels','wing','mirrors']): b.log('==',st); getattr(b,st)()
    b.c('doc.save',path=os.path.join(PROJ,'model','LMP-012.case')); print(len(b.ls()),'bodies')
