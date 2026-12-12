"""B74.2 assembly in millimetres, CAD +Y forward, +X right."""
import json
import numpy as np
from pathlib import Path
from functools import lru_cache

source = dict(np.load(Path(__file__).with_name("B74_cad.npz")))
parts = json.loads(str(source["assembly"]))
screws = {14,15,16,17,188,*range(172,183)}
def corner(x,y):
    return ('F' if y>170 else 'B')+('L' if x<0 else 'R')

def group(n, k, p):
    x,y,z=p
    if n==287:return "ShellCustom"
    if n>=288:return "WingCustom"
    if n==162:return "ShellStock"
    if n==142:return "WingStock"
    if n in (137,138):g='Spring'
    elif n in (43,44,45,46,107,166,167,188) or n==180 and abs(x)>50 or n in (185,186) and abs(x)>60:g='Arm'
    elif n in (110,114):g='Shaft'
    elif n in (117,120,121,127,133,176):g='Shock'
    elif n in (118,119,122,123,135,136):g='Rod'
    elif n in (149,150) or n==148 and k in (5,6) or n==152 and k>2:g='Tie'
    elif n in (151,152) or n==148 and k<=10:g='Link'
    elif (86<=n<=100 or n in (108,109,111,112,113) or
         n in (115,116,144,145,146,147,16,174,178,182,183,184) and abs(x)>70):g='Hub'
    else:return 'Chassis'
    return g+'_'+corner(x,y)

def finish(n):
    if n in (287,162):return 'Lexan'
    if n in (7,8,24,25,26,91,96,97,109,112,120,121,154,155,157,164,290):return 'Blue'
    if n in (11,18,23,62,80,85):return 'Carbon'
    if n in (122,123):return 'Gold'
    if n in (21,27,32,86,87,99,100,106,107,144,145,146,147,151,152,158,159):return 'Steel'
    if n in (0,9,117,135,136,137,138,143,292) or n in screws or 183<=n<=186 or 101<=n<=116 or n in (51,64,127,133,163,164,165):return 'BlackMetal'
    return 'Graphite'

def to_blender(xyz):
    x,y,z=np.asarray(xyz).T
    return np.stack((y-172.565,-x,z+8.50),axis=1)

@lru_cache(maxsize=None)
def fastener(n,lod):
    # A shallow hex socket, chamfered black-oxide head and simplified shank.
    v=source['v'+str(n)]
    z0,z1=v[:,2].min(),v[:,2].max()
    radii=np.linalg.norm(v[:,:2],axis=1)
    R=radii.max()
    sign=1 if v[radii.argmax(),2]>(z0+z1)/2 else -1
    hi,lo=(z1,z0) if sign>0 else (-z0,-z1)
    count=12 if not lod else 6
    t=np.arange(count)*np.pi*2/count
    if n==188:
        rings=[(R,lo),(R,hi)]
    else:
        rings=[(.5*R,lo),(.5*R,hi-R*.55),(R,hi-R*.47),(R,hi-R*.24),(.8*R,hi),(.41*R,hi),(.40*R,hi-R*.27)]
    v=[];f=[]
    for i,(r,h) in enumerate(rings):
        a=r*np.ones(count)
        if count==12 and i>=5:a[1::2]*=.866025
        v.extend(zip(a*np.cos(t),a*np.sin(t),np.full(count,h*sign)))
        if i:
            for j in range(count):
                x=(i-1)*count+j
                y=(i-1)*count+(j+1)%count
                f.append([x,y,y+count,x+count])
    f.extend([list(range(count))[::-1],list(range(len(v)-count,len(v)))])
    return np.asarray(v),f if sign==1 else [a[::-1] for a in f]

def create_cad(add,lod):
    for n,title,k,matrix in parts:
        m=np.asarray(matrix)
        if n in screws:
            if lod>=2:continue
            v,f=fastener(n,lod)
        else:
            if lod>=2 and n in (10,11,12,13,21,27,28,29,30,32,84,89,90,98,99,100,115,116,144,145,153,154,155,156,157,158,159,160,161,165,166,167,183,184,185,186):continue
            if lod==3 and n in (1,2,3,4,7,8,9,18,22,23,31,51,78,79,81,82,83,85,101,102,103,104,105,163,164):continue
            v=source['v'+str(n)]
            f=source['f'+str(n)]
        if n==142:
            # Lower carpet trim on the rear lip, preserving the mount plane.
            v=v.copy()
            v[:,2]-=.52*np.maximum(v[:,2]-8,0)*np.clip((v[:,1]-12)/10,0,1)
        verts=v@m[:3,:3].T+m[:3,3]
        g=group(n,k,(verts.max(0)+verts.min(0))/2)
        add(g,title,verts,f,finish(n),True)
