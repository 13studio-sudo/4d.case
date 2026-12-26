"""e2_check.py - flat check of e2_def: every pair of half sections is clipped against each other; overlap deeper than 0.05 mm is an error. Draws the section."""
import math, itertools, sys
from PIL import Image, ImageDraw, ImageFont
import e2_def as D
def seg(p): return list(zip(p,p[1:]+p[:1]))
def inside(q,p):
    c=False; x,y=q
    for (a,b),(c2,d) in seg(p):
        if (b>y)!=(d>y) and x<(c2-a)*(y-b)/(d-b)+a: c=not c
    return c
def dist(q,s):
    (a,b),(c,d)=s; L=(c-a)**2+(d-b)**2; t=0 if L==0 else max(0,min(1,((q[0]-a)*(c-a)+(q[1]-b)*(d-b))/L)); return math.hypot(q[0]-a-t*(c-a),q[1]-b-t*(d-b))
def dense(p,h=1.0):
    o=[]
    for (a,b),(c,d) in seg(p):
        n=max(1,int(math.hypot(c-a,d-b)/h)); o+=[(a+(c-a)*i/n,b+(d-b)*i/n) for i in range(n)]
    return o
def bb(p): return min(x for x,_ in p),min(y for _,y in p),max(x for x,_ in p),max(y for _,y in p)
def depth(p,q):
    best=(0,None)
    for A,Bp in ((p,q),(q,p)):
        b=bb(Bp)
        for v in dense(A):
            if b[0]<v[0]<b[2] and b[1]<v[1]<b[3] and inside(v,Bp):
                e=min(dist(v,s) for s in seg(Bp))
                if e>best[0]: best=(e,v)
    return best
def selfx(p):
    s=seg(p); n=len(s); cr=lambda o,a,b:(a[0]-o[0])*(b[1]-o[1])-(a[1]-o[1])*(b[0]-o[0])
    for i in range(n):
        for j in range(i+2,n):
            if i==0 and j==n-1: continue
            (a,b),(c,d)=s[i],s[j]
            if cr(a,b,c)*cr(a,b,d)<-1e-9 and cr(c,d,a)*cr(c,d,b)<-1e-9: return a,c
def run():
    o=D.outlines(); bad=0; N=list(o); one={}
    for n in N:
        for p in o[n]:
            s=selfx(p)
            if s and n in D.R: print("SELF-CROSSING",n,s); bad+=1
    for a,b in itertools.combinations(N,2):
        if D.okp(a,b): continue
        for p in o[a]:
            for q in o[b]:
                A,Bq=bb(p),bb(q)
                if A[2]<=Bq[0] or Bq[2]<=A[0] or A[3]<=Bq[1] or Bq[3]<=A[1]: continue
                e,v=depth(p,q)
                if e>.05: print(f"CLASH {a} / {b}: {e:.2f} mm at x {v[0]:.1f} r {v[1]:.1f}"); bad+=1
    print("parts",D.count(),"problems",bad); draw(o); return bad
def draw(o,S=4,x0=-420,x1=1800,r1=730,f="e2_section.png"):
    W,H=int((x1-x0)*S/2),int((r1+30)*S/2); k=S/2*2; im=Image.new("RGB",(W*2,H*2),(14,14,15)); d=ImageDraw.Draw(im); P=lambda p:[((x-x0)*S,(r1-r)*S) for x,r in p]
    def col(n):
        c=D.R.get(n) or D.B.get(n) or D.C.get(n) or dict(col=D.TI); return tuple(int(255*v**.8) for v in c["col"])
    # moving blades lighter outline, sections filled
    for n in o:
        for p in o[n]: d.polygon(P(p),fill=col(n),outline=(0,0,0),width=2)
    d.line([(0,r1*S),(W*2,r1*S)],fill=(255,122,24),width=3); im=im.resize((W,H),Image.LANCZOS); im.save(f)
