import numpy as np,sys
d=np.fromfile(sys.argv[1],dtype=np.dtype([('n','<f4',3),('v','<f4',(3,3)),('a','<u2')]),offset=84)
v=np.round(d['v'].reshape(-1,3)*1e3).astype(np.int64); _,i=np.unique(v,axis=0,return_inverse=True); t=i.reshape(-1,3)
t=t[(t[:,0]!=t[:,1])&(t[:,1]!=t[:,2])&(t[:,0]!=t[:,2])]
e=np.sort(np.r_[t[:,:2],t[:,1:],t[:,[2,0]]],axis=1); _,c=np.unique(e[:,0]*(1<<32)+e[:,1],return_counts=True)
print('triangles',len(t),'open edges',(c==1).sum(),'edges used >2',(c>2).sum())
