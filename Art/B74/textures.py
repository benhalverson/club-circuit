"""Procedural PBR bakes. Uses NumPy and Pillow for offline PNG encoding."""
import numpy as np
from PIL import Image
from pathlib import Path
from finish import FINISH
output=Path(__file__).with_name("Textures")
output.mkdir(exist_ok=True)
rng=np.random.default_rng(742)
def save(group,name,values):
    Image.fromarray(np.clip(values,0,255).astype('uint8')).save(output/f"T_B74_{group}_{name}.png",compress_level=5)
def normals(height):
    dy,dx=np.gradient(height)
    v=np.stack((-dx,dy,np.ones_like(dx)),2)
    return 127.5+127.5*v/np.linalg.norm(v,axis=2,keepdims=True)
def components():
    size=512
    base,orm,nrm=[np.zeros((2048,2048,3),'uint8') for _ in range(3)]
    y,x=np.mgrid[:size,:size].astype('f')
    for idx,(mat,(rgb,r,m)) in enumerate(FINISH.items()):
        yy=(3-idx//4)*size;xx=(idx%4)*size
        rect=np.s_[yy:yy+size,xx:xx+size]
        noise=rng.standard_normal(x.shape,dtype='f')
        t=1+.012*noise
        rough=r+.018*noise
        height=.025*noise
        ao=1
        if mat in ('Rubber','RubberDark','Graphite'):
            height=.092*noise
            t=1+.04*noise
            rough=r+.037*noise
        if mat=='Carbon':
            u=(x+y)/9; v=(x-y)/9
            alternate=((np.floor(u)-np.floor(v))%4)<2
            axis=np.where(alternate,u,v)
            sweep=np.sin(np.pi*(axis%1))**.6
            thread=np.cos(2*np.pi*axis*3)
            t=(.67+.46*sweep+.11*thread+.16*alternate)*(1+noise*.018)
            height=.35*sweep+.06*thread
            ao=.85+.15*sweep
            rough=r+.038*alternate-.02*thread
        if m>.7:
            grain=.5*noise+.7*rng.standard_normal((size,1),dtype='f')
            height=.043*grain
            rough=r+.026*grain
            t=1+.028*grain
        base[rect]=np.clip(np.array(rgb)*t[:,:,None],0,255)
        orm[rect]=np.clip(np.stack(np.broadcast_arrays(ao,rough,m),2)*255,0,255)
        nrm[rect]=normals(height)
    for key,a in zip(('Base','ORM','N'),(base,orm,nrm)):
        save('Parts',key,a)

def glazing(custom,y,t):
    # Signed distances to the edges of curved masking vinyl, in shell projection mm.
    def pane(points, r=.95):
        ds=[]
        for (a,b),(c,d) in zip(points,points[1:]+points[:1]):
            ds.append(((c-a)*(t-b)-(d-b)*(y-a))/np.hypot(c-a,d-b))
        dist=ds[0]
        for v in ds[1:]:
            q=np.maximum(r-np.abs(dist-v),0)/r
            dist=np.minimum(dist,v)-q*q*r*.25
        return dist
    if custom:
        screen=pane([(229.2,-2),(254.7,-2),(253.6,39.4),(249,38.4),(231.3,24.4),(229,21.5)],4)
        side=pane([(207,27.5),(226,24.8),(232,28.7),(249,46.1),(208,46.7)],2.4)
        rear=pane([(177,36.7),(201.7,29),(203.1,46.5),(179,45)],2.2)
    else:
        screen=pane([(222,-2),(246,-2),(244.8,41.8),(241,41),(222.8,27.6)],3)
        side=pane([(191,28.8),(218,28),(238,47.8),(192,48.6)],2.1)
        rear=pane([(153,33.9),(186,29.1),(186,48.3),(158,46)],2.9)
    return np.maximum(np.maximum(screen,side),rear)

def shells():
    dim=4096
    maps=[np.empty((dim,dim,3),'uint8') for _ in range(3)]
    for s in range(0,dim,128):
        j,i=np.mgrid[s:s+128,:dim].astype('f')
        y=48+256*(i+.5)/dim
        t=np.abs(((j+.5)%(dim//2)/(dim//2)-.5)*292)
        d=glazing(s<2048,y,t)
        a=np.clip(d*8+.5,0,1)
        fringe=np.clip(1-np.abs(d-.95)*6,0,1)
        r=np.clip(d-1,0,1)
        rubber=a-r
        # Painted Lexan, smoke-tinted windows with a fine double mask line.
        rgb=np.array([231,233,236])+(np.array([13,16,23])-np.array([231,233,236]))*a[:,:,None]
        rgb+=r[:,:,None]*np.array([15,23,28])+fringe[:,:,None]*30
        roughness=.215-r*.085+rubber*.18
        micro=rng.standard_normal(i.shape,dtype='f')
        maps[0][s:s+128]=np.clip(rgb+.23*micro[:,:,None],0,255)
        maps[1][s:s+128]=np.stack((255-19*rubber,255*(roughness+micro*.002),r*65),2)
        maps[2][s:s+128]=normals(.18*rubber+.002*micro)
    for key,a in zip(('Base','ORM','N'),maps):
        save('Shell',key,a)

if __name__=='__main__':
    components()
    shells()
