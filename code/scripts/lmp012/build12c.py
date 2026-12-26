"""build12c.py - LMP-012 round 3: round 2 body with the shaped tail underside + reference wing kit (two centre struts,
small end plates) carrying the LMP-BASE two-layer wing (inverted NACA 6412 at 8 deg + NACA 6410 at 32 deg, scaled 1.3)."""
import sys,os
from build12b import *
import geo12c as G
sys.path.insert(0,os.path.join(PROJ,'..','LMP-BASE','scripts'))
def naca4(x0,z0,c,m,p,t,aoa,n=30):                          # same section formula as LMP-BASE build10.py
    up,lo=[],[]
    for i in range(n+1):
        s=(1-math.cos(math.pi*i/n))/2; yt=5*t*(.2969*s**.5-.126*s-.3516*s*s+.2843*s**3-.1015*s**4)   # -.1015: 0.2 % thick trailing edge
        yc,dy=(m/p**2*(2*p*s-s*s),2*m/p**2*(p-s)) if s<p else (m/(1-p)**2*(1-2*p+2*p*s-s*s),2*m/(1-p)**2*(p-s))
        th=math.atan(dy); up.append((s-yt*math.sin(th),yc+yt*math.cos(th))); lo.append((s+yt*math.sin(th),yc-yt*math.cos(th)))
    ca,sa=math.cos(math.radians(aoa)),math.sin(math.radians(aoa))
    return [[round(x0+c*(u*ca-v*sa),3),round(z0+c*(u*sa+v*ca),3)] for u,v in up[::-1]+lo[1:]]
K=1.3; MC,FC=230*K,120*K; MX,MZ,HALF=3262.0,925.0,900.0; TP,TS=5.0,10.0   # 13STUDIO: end plates 5 mm, struts 10 mm
class B3(B2):
    def skins(s):
        C,F,ku,kv=G.mono_floor(); nm='P1 Body and canopy'; r1=np.array([0,0,1,1.])
        ids=[s.face(C,ku,kv,nm),s.face(F[:,::-1],ku,kv,nm+' floor'),s.face(np.stack([C[0],F[0]],1),kv,r1,nm+' nose cap',3,1),s.face(np.stack([F[-1],C[-1]],1),kv,r1,nm+' tail cap',3,1)]
        s.c('stitch',bodies=ids,tol=.05); s.body=ids[0]; s.name(s.body,nm,'Body'); b=s.vol(s.body); s.log(nm,round(b['volume_mm3']/1e6,1),'L faces',b['faces'])
        if b['surface'] or b['volume_mm3']<=0: raise RuntimeError('body is not a closed outward solid')
    def section(s,pts,name):
        s.c('sketch.begin',plane='XZ',look=False); s.c('sketch.spline',pts=pts,closed=False); a,b=pts[-1],pts[0]
        s.c('sketch.line',x1=a[0],y1=a[1],x2=b[0],y2=b[1]); s.c('sketch.finish')
        w=s.new(lambda:s.c('extrude',dist=2*(HALF-TP)+1,op='new'),name,'Wing'); s.c('move',bodies=[w],dx=0,dy=HALF-TP+.5,dz=0)
    def wing(s):
        s.section(naca4(MX,MZ,MC,-.06,.4,.12,8),'W1 Wing layer 1 (NACA 6412, 8 deg)')
        r=math.radians(8); fx=MX+MC*math.cos(r)-.05*MC; fz=MZ+MC*math.sin(r)+.015*MC+.05*FC
        s.section(naca4(fx,fz,FC,-.06,.4,.10,32),'W2 Wing layer 2 (NACA 6410, 32 deg)')
        e=s.prism('XZ',[(3222,876),(3690,900),(3705,1085),(3480,1080),(3225,985)],[42,34,26,190,70],HALF-TP,HALF,'W3 End plate R','Wing'); s.mir(e,'W3 End plate L','Wing')
        t=s.prism('XZ',[(2935,440),(3165,690),(3300,914),(3420,928),(3290,665),(3075,440)],[0,230,0,0,230,0],110-TS/2,110+TS/2,'W4 Strut R','Wing'); s.mir(t,'W4 Strut L','Wing')
if __name__=='__main__':
    b=B3(); print('bodies at start',len(b.ls())); b.c('doc.new'); time.sleep(2); b=B3(); b.c('view.origin',on=False)
    for st in (sys.argv[1:] or ['skins','arches','wheels','wing','mirrors']): b.log('==',st); getattr(b,st)()
    b.c('doc.save',path=os.path.join(PROJ,'model','LMP-012.case')); print(len(b.ls()),'bodies')
