"""build12b.py - LMP-012 round 2 (simple car): one smooth body + canopy skin, 4 wheels, 2 mirrors, two-layer rear wing.
    python build12b.py [stage ...]"""
import build12 as A
from build12 import *
import geo12b as G
class B2(A.B):
    def skins(s): s.body=s.solid(G.mono(),'P1 Body and canopy','Body')
    def arches(s):
        for T,n in ((G.TF,'front'),(G.TR,'rear')):
            x,z,r=T['x'],T['z'],T['arch']; s.c('sketch.begin',plane='XZ',look=False)
            s.c('sketch.arc',cx=x,cy=z,x1=x+r,y1=z,x2=x-r,y2=z)
            for a,b in (((x-r,z),(x-r,-20)),((x-r,-20),(x+r,-20)),((x+r,-20),(x+r,z))): s.c('sketch.line',x1=a[0],y1=a[1],x2=b[0],y2=b[1])
            s.c('sketch.finish'); t=s.new(lambda:s.c('extrude',dist=1100-(T['y0']-20),op='new')); s.c('move',bodies=[t],dx=0,dy=1100,dz=0)
            s.log('arch',n); s.body=s.cut_pair(s.body,t)
        s.name(s.body,'P1 Body and canopy','Body')
    def foil(s,x0,z0,c,aoa,name,half=885,m=.055,p=.42,t=.13,n=40):
        up,lo=[],[]
        for i in range(n+1):
            q=(1-math.cos(math.pi*i/n))/2; yt=5*t*(.2969*q**.5-.126*q-.3516*q*q+.2843*q**3-.1015*q**4)+.004*q
            yc=-(m/p**2*(2*p*q-q*q) if q<p else m/(1-p)**2*(1-2*p+2*p*q-q*q)); up.append((q,yc+yt)); lo.append((q,yc-yt))
        ca,sa=math.cos(math.radians(aoa)),math.sin(math.radians(aoa))
        pts=[[round(x0+c*(u*ca-v*sa),3),round(z0+c*(u*sa+v*ca),3)] for u,v in up[::-1]+lo[1:]]
        s.c('sketch.begin',plane='XZ',look=False); s.c('sketch.spline',pts=pts,closed=False); e=[pts[-1],pts[0]]
        s.c('sketch.line',x1=e[0][0],y1=e[0][1],x2=e[1][0],y2=e[1][1]); s.c('sketch.finish')
        w=s.new(lambda:s.c('extrude',dist=2*half,op='new'),name,'Wing'); s.c('move',bodies=[w],dx=0,dy=half,dz=0); return w
    def wing(s):
        s.foil(3215,878,345,7,'W1 Rear wing lower layer'); s.foil(3385,985,235,14,'W2 Rear wing upper layer')
        ep=[(2945,600),(2957,761),(3112,1043),(3692,1075),(3676,836),(3486,840),(3360,490),(3150,490)]   # one plate, leg runs into the fender
        i=s.prism('XZ',ep,[0,60,75,34,34,60,0,0],869,899,'W3 End plate R','Wing'); s.mir(i,'W3 End plate L','Wing')
    def mirrors(s):
        a=s.solid(G.pod(),'M1 Mirror R','Mirrors'); s.c('move',bodies=[a],dx=-14,dy=648,dz=792)
        b=s.new(lambda:s.c('pipe',pts=[[452,572,580],[490,645,785]],dia=40,op='new'),'M2 Mirror stalk R','Mirrors')
        s.mir(a,'M1 Mirror L','Mirrors'); s.mir(b,'M2 Mirror stalk L','Mirrors')
if __name__=='__main__':
    b=B2(); b.c('doc.new'); time.sleep(2); b=B2(); print('bodies at start',len(b.ls())); b.c('view.origin',on=False)
    for st in (sys.argv[1:] or ['skins','arches','wheels','wing','mirrors']): b.log('==',st); getattr(b,st)()
    b.c('doc.save',path=os.path.join(PROJ,'model','LMP-012.case'))
    for q in sorted(b.c('body.list'),key=lambda q:q['name']): print(q['id'],q['name'],round(q['volume_mm3']/1e6,2),[round(v) for v in q['bbox']],q['surface'])
