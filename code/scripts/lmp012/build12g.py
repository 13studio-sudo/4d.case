"""build12g.py - LMP-012 round 7: 5 mm radius (13STUDIO, orange edges) on the floor edge all round (before the arches are cut, so the
arch edges stay sharp) and on the rim of both mirror backs."""
from build12f import *
R=5.0
class B7(B5):
    def fil(s,i,edge,nm,grp):
        """edge numbers found by trial: each edge alone, then looked at"""
        a=set(s.ls()); b0=s.vol(i); s.c('fillet',r=R,body=i,edges=[edge]); now=s.ls(); j=i if i in now else sorted(set(now)-a)[0]; s.name(j,nm,grp); b=s.vol(j)
        s.log(nm,'radius',R,'edge',edge,'faces',b0['faces'],'->',b['faces'],'volume L',round(b0['volume_mm3']/1e6,3),'->',round(b['volume_mm3']/1e6,3))
        if b['surface'] or b['volume_mm3']<=0 or b['faces']<=b0['faces']: raise RuntimeError(nm+': radius failed')
        return j
    def skins(s):
        from cap import cap                                                    # tail face without the small fold of the ruled one
        C,F,ku,kv=G.mono4(); nm='P1 Body and canopy'; r2=np.array([0,0,0,1,1,1.])
        s.body=s.sew([s.face(C,ku,kv,nm),s.face(F[:,::-1],ku,kv,nm+' floor'),s.face(cap(F[-1],C[-1],kv,.35,1.0),kv,r2,nm+' tail cap',3,2)],nm,'Body')
        s.body=s.fil(s.body,1,'P1 Body and canopy','Body')
    def wing(s):
        """both layers and both end plates become one solid, so no wing end is left inside the plates"""
        super().wing(); L={x['name'][:14]:i for i,x in s.ls().items()}; f=lambda p:[i for i,x in s.ls().items() if x['name'].startswith(p)]
        w=f('W1')[0]
        for p in ('W3 End plate R','W3 End plate L','W2'): w=s.comb(w,f(p)[:1],'join')
        s.name(w,'W1 Wing, two layers with end plates','Wing')
    def mir(s,i,name=None,group=None):
        if name=='M1 Mirror L': i=s.fil(i,EM,'M1 Mirror R','Mirrors')
        return super().mir(i,name,group)
EM=int(os.environ.get('EM','2'))
if __name__=='__main__':
    b=B7(); b.c('doc.new'); time.sleep(2); b=B7(); b.c('view.origin',on=False)
    for st in (sys.argv[1:] or ['skins','arches','wheels','wing','mirrors']): b.log('==',st); getattr(b,st)()
    b.c('doc.save',path=os.path.join(PROJ,'model','LMP-012.case')); print(len(b.ls()),'bodies')
