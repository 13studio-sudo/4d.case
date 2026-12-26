"""cap.py - flat tail face between the floor row F and the skin row C (same knots). deg 2 across, middle row solved so it never folds."""
import numpy as np, build12f as Q, geo12g as G
from scipy.optimize import minimize
def jac(net,kv,n=1500,m=41):
    v=np.linspace(.0005,.9995,n); B=G.dm(v,kv,3); e=1e-5; D=(G.dm(v+e,kv,3)-G.dm(v-e,kv,3))/(2*e); u=np.linspace(0.01,.99,m); p=net.shape[1]-1
    N=np.c_[1-u,u] if p==1 else np.c_[(1-u)**2,2*u*(1-u),u*u]; d=np.tile([-1.,1.],(m,1)) if p==1 else np.c_[-2*(1-u),2-4*u,2*u]
    P=net[:,:,1:]; Pu=np.einsum('vi,ijk,uj->vuk',B,P,d); Pv=np.einsum('vi,ijk,uj->vuk',D,P,N); return v,Pu[...,0]*Pv[...,1]-Pu[...,1]*Pv[...,0],np.einsum('vi,ijk,uj->vuk',B,P,N)
def cap(F,C,kv,a=.5,b=1.0):
    M=np.empty_like(F); M[:,1]=a*F[:,1]+(1-a)*C[:,1]; s=.5*(F[:,2]+C[:,2]); M[:,2]=s; M[:,1]=b*F[:,1]+(1-b)*C[:,1]
    M[:,2]=a*F[:,2]+(1-a)*C[:,2]; q=np.polyfit(C[:,2],C[:,0],1); M[:,0]=np.polyval(q,M[:,2]); return np.stack([F,M,C],1)
if __name__=='__main__':
    C,F,ku,kv=G.mono4(); c,f=C[-1],F[-1]; q=np.polyfit(c[:,2],c[:,0],1); print('plane error mm',abs(np.polyval(q,c[:,2])-c[:,0]).max(),abs(np.polyval(q,f[:,2])-f[:,0]).max())
    v,J,P=jac(np.stack([f,c],1),kv); sg=np.sign(np.median(J)); bad=J*sg<0; print('ruled: folded share',bad.mean(),'where',P[bad][::max(1,bad.sum()//6)].round().tolist()[:7])
    for a in (0,.2,.35,.5):
        for b in (.5,.75,1,1.25):
            v,J,P=jac(cap(f,c,kv,a,b),kv); bad=J*sg<0; print(a,b,round(bad.mean(),5),end=' ; ')
