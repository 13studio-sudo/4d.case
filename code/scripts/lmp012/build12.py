"""build12.py - LMP-012 in a private 4D CASE copy through its MCP server (port 47912).
    python build12.py [stage ...]   stages: skin cuts panels wheels wing mirrors save (default: all)"""
import os,sys,time,math,json
HERE=os.path.dirname(os.path.abspath(__file__)); PROJ=os.path.abspath(os.path.join(HERE,'..'))
os.environ.setdefault('CASE4D_PORT','47912'); os.environ['LMP_PROJ']=PROJ
os.environ.setdefault('CASE4D_ROOT',r'C:\4DCASE')      # the folder of the app
sys.path.insert(0,HERE)
import numpy as np, geo12 as G
from mcpc import M
GREY=[0.80,0.81,0.83]
class B:
    def __init__(s): s.m=M(log=os.path.join(PROJ,'logs','mcp_calls.jsonl')); s.t0=time.time()
    def c(s,method,**k):
        r=s.m.cmd(method,**k)
        if isinstance(r,dict) and r.get('error'): raise RuntimeError(f'{method} {k.get("name","")}: {r["error"]}')
        return r
    def ls(s): return {b['id']:b for b in s.c('body.list',fast=True)}
    def new(s,fn,name=None,group=None):
        a=set(s.ls()); fn(); t=time.time()
        while True:                                  # the list can lag the command
            n=sorted(set(s.ls())-a)
            if n or time.time()-t>5: break
            time.sleep(.1)
        assert len(n)==1,(name,'new bodies',n)
        if name: s.c('body.rename',id=n[0],name=name); s.c('body.props',id=n[0],color=GREY)
        if group: s.c('body.group',bodies=[n[0]],group=group)
        return n[0]
    def vol(s,i): return next(b for b in s.c('body.list') if b['id']==i)
    def log(s,*a): print(f'{time.time()-s.t0:6.1f}s',*a,flush=True)
    # ------------------------------------------------ surfaces
    def face(s,C,ku,kv,name,pu=3,pv=3):
        f=lambda k:[list(map(float,x)) if i==0 else [int(y) for y in x] for i,x in enumerate(np.unique(np.round(k,10),return_counts=True))]
        (uk,um),(vk,vm)=f(ku),f(kv)
        return s.new(lambda:s.c('surface.bspline',udeg=pu,vdeg=pv,nu=C.shape[0],nv=C.shape[1],poles=[round(float(x),4) for x in C.reshape(-1)],
                     uknots=uk,umults=um,vknots=vk,vmults=vm,name=name))
    def solid(s,T,name,group=None):
        """one skin + ruled floor + flat nose and tail caps, sewn to a closed solid"""
        C,ku,kv=T; r1=np.array([0,0,1,1.]); g=np.array([kv[i+1:i+4].mean() for i in range(C.shape[1])])[:,None]
        ids=[s.face(C,ku,kv,name),s.face(np.stack([C[:,-1],C[:,0]],1),ku,r1,name+' floor',3,1)]
        for row,nm,flip in ((C[0],'nose',1),(C[-1],'tail',0)):
            a,b=row[0]*(1-g)+row[-1]*g,row
            if flip: a,b=b,a
            ids.append(s.face(np.stack([a,b],1),kv,r1,f'{name} {nm} cap',3,1))
        s.c('stitch',bodies=ids,tol=.05); i=ids[0]; s.name(i,name,group)
        b=s.vol(i); s.log(name,'id',i,'vol L',round(b['volume_mm3']/1e6,2),'faces',b['faces'])
        if b['surface'] or b['volume_mm3']<=0: raise RuntimeError(name+' is not a closed outward solid')
        return i
    # ------------------------------------------------ sketches: straight lines with exact corner arcs
    def outline(s,plane,pts,r):
        """closed profile pts (2D), corner radius r (number or list), from a to b along the plane normal (XZ: y, XY: z, YZ: x)"""
        P=np.array(pts,float); n=len(P); R=[r]*n if np.isscalar(r) else list(r)
        if sum(P[i][0]*P[(i+1)%n][1]-P[(i+1)%n][0]*P[i][1] for i in range(n))<0: P=P[::-1]; R=R[::-1]
        s.c('sketch.begin',plane=plane,look=False); ends=[]
        for i in range(n):
            p,u,v=P[i],P[i-1]-P[i],P[(i+1)%n]-P[i]; lu,lv=np.hypot(*u),np.hypot(*v); u/=lu; v/=lv
            if not R[i]: ends.append((p,p)); continue
            h=math.acos(np.clip(u@v,-1,1))/2; d=min(R[i]/math.tan(h),.48*lu,.48*lv); rr=d*math.tan(h)
            c=p+(u+v)/np.hypot(*(u+v))*(rr/math.sin(h)); q0,q1=p+u*d,p+v*d; ends.append((q0,q1))
            ccw=(u[1]*v[0]-u[0]*v[1])>0; e0,e1=(q0,q1) if ccw else (q1,q0)
            s.c('sketch.arc',cx=c[0],cy=c[1],x1=e0[0],y1=e0[1],x2=e1[0],y2=e1[1])
        for i in range(n):
            q,w=ends[i][1],ends[(i+1)%n][0]
            if np.hypot(*(w-q))>1e-6: s.c('sketch.line',x1=q[0],y1=q[1],x2=w[0],y2=w[1])
        s.c('sketch.finish')
    def prism(s,plane,pts,r,a,b,name=None,group=None):
        s.outline(plane,pts,r); i=s.new(lambda:s.c('extrude',dist=float(b-a),op='new'),name,group)
        mv={'XZ':dict(dx=0,dy=float(b),dz=0),'XY':dict(dx=0,dy=0,dz=float(a)),'YZ':dict(dx=float(a),dy=0,dz=0)}[plane]
        s.c('move',bodies=[i],**mv); return i
    def mir(s,i,name=None,group=None): return s.new(lambda:s.c('mirror',bodies=[i],plane='XZ',op='new'),name,group)
    def comb(s,target,tools,op):
        v0=s.vol(target)['volume_mm3']; a=set(s.ls()); s.c('combine',target=target,tools=tools,op=op); now=s.ls()
        i=target if target in now else sorted(set(now)-a)[0]
        b=s.vol(i); s.log(' ',op,round(v0/1e6,2),'->',round(b['volume_mm3']/1e6,2),'L faces',b['faces'])
        if b['volume_mm3']<=0: raise RuntimeError('bad boolean')
        return i
    def name(s,i,n,g=None):
        s.c('body.rename',id=i,name=n); s.c('body.props',id=i,color=GREY)
        if g: s.c('body.group',bodies=[i],group=g)
    # ------------------------------------------------ stages
    def skins(s):
        s.body=s.solid(G.body(),'P1 Body','Body'); s.can=s.solid(G.canopy(),'P2 Canopy and engine cover','Body')
    def cut_pair(s,target,tool):
        t2=s.mir(tool); return s.comb(target,[tool,t2],'cut')
    def cuts(s):
        for T,n in ((G.TF,'front'),(G.TR,'rear')):                         # wheel arches: round top, straight sides (side view)
            x,z,r=T['x'],T['z'],T['arch']
            s.c('sketch.begin',plane='XZ',look=False)
            s.c('sketch.arc',cx=x,cy=z,x1=x+r,y1=z,x2=x-r,y2=z)
            for a,b in (((x-r,z),(x-r,-20)),((x-r,-20),(x+r,-20)),((x+r,-20),(x+r,z))): s.c('sketch.line',x1=a[0],y1=a[1],x2=b[0],y2=b[1])
            s.c('sketch.finish'); t=s.new(lambda:s.c('extrude',dist=1100-(T['y0']-20),op='new')); s.c('move',bodies=[t],dx=0,dy=1100,dz=0)
            s.log('arch',n); s.body=s.cut_pair(s.body,t)
        s.log('nose intake')                                              # front view trapezoid, closed duct with a sloping roof
        t=s.prism('YZ',[(-488,72),(488,72),(440,176),(-440,176)],[4,4,62,62],-1000,-770); s.body=s.comb(s.body,[t],'cut')
        s.log('nose slot')
        zs=lambda x:float(G.ZC(x))
        t=s.prism('XZ',[(-900,zs(-900)+2),(-772,zs(-772)-16),(-772,420),(-900,420)],0,-290,290); s.body=s.comb(s.body,[t],'cut')
        s.log('side vents')                                               # side view outline, depth 0 in front to 70 at the rear edge
        t=s.prism('XZ',[(1400,168),(1742,168),(1868,521),(1500,521)],[0,40,30,100],700,1000)
        w=s.prism('XY',[(1350,903),(1410,901),(1890,836),(1890,1050),(1350,1050)],0,50,700)
        t=s.comb(t,[w],'intersect'); s.body=s.cut_pair(s.body,t)
        s.log('sill panel between the fenders')                           # plan lines x 1110 and 1480: a 5 mm step
        t=s.prism('XY',[(1112,560),(1112,866),(1478,866),(1478,560)],[0,16,34,0],560,900)
        d=s.solid(G.body(-4.0),'tool body -4'); t=s.comb(t,[d],'cut'); s.body=s.cut_pair(s.body,t)
        s.log('engine cover vents')
        t=s.prism('XY',[(2012,242),(2395,242),(2395,262),(2130,342),(2012,355)],[18,9,9,120,18],600,1000)
        d=s.solid(G.canopy(-32.0),'tool canopy -32'); t=s.comb(t,[d],'cut'); s.can=s.cut_pair(s.can,t)
        s.name(s.body,'P1 Body','Body'); s.name(s.can,'P2 Canopy and engine cover','Body')
    def panels(s):
        s.log('lamps'); d=s.solid(G.body(4.0),'tool body +4')
        t=s.prism('YZ',[(590,240),(888,232),(896,545),(612,568)],[48,44,66,62],-1000,-372)
        t=s.comb(t,[d],'intersect'); s.name(t,'P3 Headlamp R','Details'); s.mir(t,'P3 Headlamp L','Details')
        s.log('glass'); d=s.solid(G.canopy(4.0),'tool canopy +4')          # side view window line, roof arc at x 1150
        low=[(-60,628),(300,654),(700,684),(1070,704),(1178,790),(1216,935),(1184,1110),(-60,1110)]
        t=s.prism('XZ',low,[0,400,900,130,170,330,0,0],-700,700); t=s.comb(t,[d],'intersect'); s.name(t,'P4 Cockpit glass','Details')
        s.log('roll hoop band'); d=s.solid(G.canopy(8.0),'tool canopy +8')
        a=[(1160,640),(1190,790),(1224,935),(1192,1110)]; o=[(1266,1110),(1302,935),(1266,780),(1236,640)]
        t=s.prism('XZ',a+o,[0,500,330,0,0,330,500,0],-700,700); t=s.comb(t,[d],'intersect'); s.name(t,'P5 Roof band','Details')
        s.log('rear quarter panels'); d=s.solid(G.canopy(4.0),'tool canopy +4b')
        t=s.prism('XY',[(1215,258),(1562,258),(1556,520),(1480,640),(1215,640)],[0,30,130,0,0],640,1100)
        t=s.comb(t,[d],'intersect'); s.name(t,'P6 Quarter panel R','Details'); s.mir(t,'P6 Quarter panel L','Details')
    def rev(s,pts,name,grp):
        s.c('sketch.begin',plane='XY',look=False); s.c('sketch.poly',pts=pts,closed=True); s.c('sketch.finish')
        return s.new(lambda:s.c('revolve',axis='Y',angle=360,op='new'),name,grp)
    def wheels(s):
        for T,tag,ri in ((G.TF,'F',200.0),(G.TR,'R',208.0)):
            R,h=T['r'],(T['y1']-T['y0'])/2; g='Wheels'
            s.outline('XY',[(ri,-h),(R,-h),(R,h),(ri,h)],[20,44,44,20]); t=s.new(lambda:s.c('revolve',axis='Y',angle=360,op='new'),f'Tyre {tag}R',g)
            d=s.rev([[0,-h+30],[ri+6,-h+30],[ri+6,h-26],[ri-6,h-12],[0,h-12]],f'Wheel disc {tag}R (closed)',g)
            s.c('move',bodies=[t,d],dx=T['x'],dy=(T['y0']+T['y1'])/2,dz=T['z'])
            s.mir(t,f'Tyre {tag}L',g); s.mir(d,f'Wheel disc {tag}L (closed)',g)
    def wing(s):
        def naca(x0,z0,c,m,p,t,aoa,n=40):                                 # inverted section, trailing edge up
            up,lo=[],[]
            for i in range(n+1):
                q=(1-math.cos(math.pi*i/n))/2; yt=5*t*(.2969*q**.5-.126*q-.3516*q*q+.2843*q**3-.1015*q**4)+.004*q
                yc=-(m/p**2*(2*p*q-q*q) if q<p else m/(1-p)**2*(1-2*p+2*p*q-q*q)); up.append((q,yc+yt)); lo.append((q,yc-yt))
            ca,sa=math.cos(math.radians(aoa)),math.sin(math.radians(aoa))
            return [[round(x0+c*(u*ca-v*sa),3),round(z0+c*(u*sa+v*ca),3)] for u,v in up[::-1]+lo[1:]]
        pts=naca(3268,952,366,.055,.42,.135,13)
        s.c('sketch.begin',plane='XZ',look=False); s.c('sketch.spline',pts=pts,closed=False); e=[pts[-1],pts[0]]
        s.c('sketch.line',x1=e[0][0],y1=e[0][1],x2=e[1][0],y2=e[1][1]); s.c('sketch.finish')
        w=s.new(lambda:s.c('extrude',dist=1770,op='new'),'W1 Rear wing','Wing'); s.c('move',bodies=[w],dx=0,dy=885,dz=0)
        ep=[(2880,625),(2957,761),(3112,1043),(3692,1075),(3676,836),(3254,833),(3153,674),(3085,570)]
        i=s.prism('XZ',ep,[0,900,70,26,26,30,0,0],862,907); n0=s.vol(i)['volume_mm3']
        s.name(i,'W2 End plate R','Wing')
        web=[(3110,600),(3240,845),(3486,845),(3352,470),(3200,480)]
        k=s.prism('XZ',web,0,873,896,'W3 End plate web R','Wing')
        s.mir(i,'W2 End plate L','Wing'); s.mir(k,'W3 End plate web L','Wing')
    def mirrors(s):
        a=s.solid(G.pod(),'M1 Mirror R','Mirrors'); s.c('move',bodies=[a],dx=-14,dy=655,dz=792)
        b=s.new(lambda:s.c('pipe',pts=[[452,572,590],[484,652,790]],dia=36,op='new'),'M2 Mirror stalk R','Mirrors')
        s.mir(a,'M1 Mirror L','Mirrors'); s.mir(b,'M2 Mirror stalk L','Mirrors')
if __name__=='__main__':
    b=B(); b.c('doc.new'); time.sleep(2); b=B(); print('bodies at start',len(b.ls())); b.c('view.origin',on=False)
    for st in (sys.argv[1:] or ['skins','cuts','panels','wheels','wing','mirrors']): b.log('==',st); getattr(b,st)()
    b.c('doc.save',path=os.path.join(PROJ,'model','LMP-012.case'))
    for q in sorted(b.c('body.list'),key=lambda q:q['name']): print(q['id'],q['name'],round(q['volume_mm3']/1e6,2),[round(v) for v in q['bbox']],q['surface'])
