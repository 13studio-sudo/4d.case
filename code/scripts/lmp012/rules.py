"""rules.py <car.stl> - measure the exported car against FIA Group C1 1987 (Art. 257.3.1, 3.5, 3.7)"""
import numpy as np,sys
WB=2700.
v=np.fromfile(sys.argv[1],dtype=np.dtype([('n','<f4',3),('v','<f4',(3,3)),('a','<u2')]),offset=84)['v'].reshape(-1,3)
x0,x1=v[:,0].min(),v[:,0].max(); W=2*np.abs(v[:,1]).max(); z1=v[:,2].max(); f=55.0; fo,ro=-x0,x1-WB
roof=v[(np.abs(v[:,1])<200)&(v[:,0]>700)&(v[:,0]<1600),2].max()
p=lambda n,a,r,ok: print(f'{n:34s}{a:10.1f}   {r:22s}{"OK" if ok else "FAIL"}')
p('length',x1-x0,'<= 4800',x1-x0<=4800); p('width',W,'<= 2000',W<=2000); p('highest point above flat floor',z1-f,'<= 1030',z1-f<=1030); p('roof above flat floor',roof-f,'>= 920 (windscreen top)',roof-f>=920)
p('front + rear overhang % of WB',100*(fo+ro)/WB,'<= 80',fo+ro<=.8*WB); p('overhang difference % of WB',100*abs(fo-ro)/WB,'<= 15',abs(fo-ro)<=.15*WB); print('overhangs',round(fo),round(ro),'total height',round(z1))
b=v[(v[:,0]>400)&(v[:,0]<2300)]; print('lowest body point between the wheels',b[:,2].min())
