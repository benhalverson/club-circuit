"""Nor-Cal electronics, in the native chassis frame (mm).

The assembled CAD supplies the battery case, tray, mounts, steering horn,
centershafts and outdrives. Fill in the visible equipment between them.
Parts with no confirmed vendor drawing are visual approximations only.
"""
import math
import numpy as np

TAU = math.tau
X, Y, Z = np.eye(3)
# A small condensed racing alphabet. The strokes are mesh decals so labels
# work in-engine using the same atlas as their substrate, without a font.
_STROKES = {
    '1':'112024 1434', '2':'01104051420454',
    '3':'00405142534404 1242', '4':'000252 4044', '5':'50000242535404',
    '6':'5040010444534202', '7':'005014', '8':'10405142120110 120314445342',
    '9':'044053514010011252', 'A':'040110405154 0252', 'B':'0400405142534404 0242',
    'C':'50401001031454','D':'04003051533404','E':'50000454 0242','F':'500004 0242',
    'G':'5010010314545222','H':'0004 5054 0252','I':'0004','L':'000454',
    'M':'0400225054','N':'04005450','O':'104051534414030110',
    'P':'040040514202','R':'040040514202 2254','S':'5010011242534404',
    'T':'0050 2024','U':'000314445350','V':'002450','W':'0004225450',
    'X':'0054 0450','Y':'002250 2224','+':'0252 2024','-':'0252','.':'3334',
}
_STROKES['0'] = _STROKES['O']

def _unit(v):
    return v / np.linalg.norm(v)

def _direction(angle):
    return math.cos(angle), math.sin(angle)

def _sides(n, count, closed=True):
    return [(i*n+j, i*n+(j+1)%n, (i+1)*n+(j+1)%n, (i+1)*n+j)
            for i in range(count-1) for j in range(n if closed else n-1)]


def _ink(rects, curved):
    """Union stamp strokes as trapezoids, avoiding coplanar overlap."""
    # A vertical sweep changes order only at endpoints or edge crossings.
    breaks = set()
    edges = []
    for points in rects:
        for (x, y), (u, v) in zip(points, np.roll(points, -1, axis=0)):
            breaks.add(x)
            if abs(x-u)<1e-8:
                continue
            m = (v-y)/(u-x)
            edges.append((min(x,u), max(x,u), m, y-m*x, 1 if u>x else -1))
    for k, (a,b,m,c,_) in enumerate(edges):
        for e,f,n,d,_ in edges[:k]:
            if abs(m-n)>1e-8:
                x = (d-c)/(m-n)
                if max(a,e)<x<min(b,f):
                    breaks.add(x)
    if curved:
        breaks.update(np.arange(min(breaks),max(breaks),1.3))
    knots = sorted({round(x,6) for x in breaks})
    for l,r in zip(knots,knots[1:]):
        if r-l<1e-5:
            continue
        x = (r+l)/2
        depth = 0
        for _,m,b,d in sorted((m*x+b,m,b,d) for a,z,m,b,d in edges if a<x<z):
            if depth==0:
                start = [(l,m*l+b),(r,m*r+b)]
            depth+=d
            if depth==0:
                yield start+[(r,m*r+b),(l,m*l+b)]

class _Kit:
    def __init__(self, add, lod):
        self.add, self.hero = add, lod == 0

    def mesh(self, name, verts, faces, mat, smooth=False):
        group='PackLeads' if name in ('Positive','Negative') else self.group
        self.add(group,name,np.asarray(verts).tolist(),faces,mat,smooth)

    def solid(self, name, rings, mat, smooth=False):
        layers, n, _ = np.shape(rings)
        faces = _sides(n,layers)
        for j in range(1,n-1):
            m = (layers-1)*n
            faces.extend([(0,j+1,j), (m,m+j,m+j+1)])
        self.mesh(name,np.reshape(rings,(-1,3)),faces,mat,smooth)

    def cylinder(self, name, start, axis, profile, mat, n=24, smooth=True):
        u,v = (Y,Z) if axis is X else (Z,X) if axis is Y else (X,Y)
        n = n if self.hero else max(6,n//2)
        unit_ring = np.array([c*u+s*v for c,s in (_direction(TAU*i/n) for i in range(n))])
        self.solid(name, [start+axis*h+r*unit_ring for h,r in profile], mat,smooth)

    def stud(self,name,x,y,z,r,h,mat,n=14):
        self.cylinder(name,(x,y,z),Z,[(0,r),(.8*h,r),(h,.85*r)],mat,n)

    def screw(self,x,y,z,r):
        self.stud('Cap head',x,y,z,r,.38*r,'Steel',12)
        if self.hero:
            self.cylinder('Hex socket',(x,y,z),Z,[(.36*r,.48*r),(.42*r,.48*r)],'RubberDark',6,False)

    def case(self, name, center, dims, mat, corner=0, bevel=0, angle=0):
        dx,dy,dz = np.array(dims)/2
        c,s = _direction(angle)
        u,v = X*c+Y*s,Y*c-X*s
        p = [(-dz,0),(dz,0)]
        if self.hero and bevel:
            p = [(-dz,bevel),(-dz+bevel,0),(dz-bevel,0),(dz,bevel)]
        def outline(h,b):
            a, d = dx-b,dy-b
            r = min(corner,a*.85,d*.85)
            corners = [(-a,-d),(a,-d),(a,d),(-a,d)] if not r else [
                (-a+r,-d),(a-r,-d),(a,-d+r),(a,d-r),(a-r,d),(-a+r,d),(-a,d-r),(-a,-d+r)]
            return [center+u*x+v*y+Z*h for x,y in corners]
        self.solid(name,[outline(h,b) for h,b in p],mat)

    def label(self, title, at, unit, mat, mapping=None, angle=0):
        if not self.hero: return
        c,s = _direction(angle)
        verts,faces=[],[]
        width = {char: (2 if char in '.I' else 4 if char in '1 ' else 5) for char in title}
        offset = -sum(width[ch]+2 for ch in title)*.5+1
        for ch in title:
            rects=[]
            for stroke in _STROKES.get(ch,'').split():
                points = np.array([[int(a)+offset-.24*(int(b)-2), 2-int(b)]
                                  for a,b in zip(stroke[::2],stroke[1::2])])
                for a,b in zip(points,points[1:]):
                    if np.array_equal(a,b): continue
                    d = _unit(b-a)*.425
                    l = np.array([-d[1],d[0]])
                    rects.append([a-d-l,b+d-l,b+d+l,a-d+l])
            if rects:
                for quad in _ink(rects, mapping is not None):
                    i = len(verts)
                    for u,v in quad:
                        x,y = u*unit,v*unit
                        m,n = c*x-s*y,s*x+c*y
                        verts.append(mapping(m,n) if mapping else at+X*m+Y*n)
                    for tri in ((i,i+1,i+2),(i,i+2,i+3)):
                        a,b,d=(verts[k] for k in tri)
                        if np.linalg.norm(np.cross(b-a,d-a))>2e-6:
                            faces.append(tri)
            offset+=width[ch]+2
        self.mesh('Marking '+title,verts,faces,mat)

    def cable(self, name, points, radius, mat='Rubber', detail=3):
        """Catmull-Rom sweep with a rotation-minimizing frame."""
        p = np.array([points[0],*points,points[-1]],float)
        path = []
        steps=detail if self.hero else 1
        for a,b,c,d in zip(p,p[1:],p[2:],p[3:]):
            for i in range(steps):
                t=i/steps
                path.append(b+.5*t*(c-a+t*(2*a-5*b+4*c-d+t*(d-a+3*(b-c)))))
        path.append(p[-1])
        normal = np.cross(path[1]-path[0],X)
        if np.linalg.norm(normal)<1e-3: normal = Z
        rings=[]
        n=(9 if radius>1 else 6) if self.hero else 5
        for i,pt in enumerate(path):
            tangent = _unit(path[min(i+1,len(path)-1)]-path[max(0,i-1)])
            normal = _unit(normal-np.dot(normal,tangent)*tangent)
            side = np.cross(tangent,normal)
            rings.append([pt+radius*(c*normal+s*side)
                          for c,s in (_direction(j*TAU/n) for j in range(n))])
        self.solid(name,rings,mat,True)

    def gear(self, name, origin, teeth, phase, mat):
        # 48 diametral pitch. Relief at the tip and flank gives visible space
        # between the teeth at the meshing point.
        mod=25.4/48
        r=mod*teeth/2
        outline = []
        for i in range(teeth):
            for offset,delta in ((-.36,-1.22),(-.135,.95),(.135,.95),(.36,-1.22)):
                a=phase+TAU*(i+offset)/teeth
                outline.append(origin+(r+delta*mod)*(X*math.cos(a)-Z*math.sin(a)))
        # A center fan preserves the tooth profile on the non-convex ends.
        n=len(outline)
        other=np.array(outline)+Y*3.85
        faces=_sides(n,2)
        for j in range(n):
            k=(j+1)%n
            faces.extend([(2*n,k,j),(2*n+1,n+j,n+k)])
        self.mesh(name,[*outline,*other,origin,origin+Y*3.85],faces,mat)

    def drive(self):
        spur = np.array([-.01,177.05,24.6])
        center_distance=(72+25)*25.4/96
        elevation=18.45
        phase=math.asin((spur[2]-elevation)/center_distance)
        pinion=spur-center_distance*(X*math.cos(phase)+Z*math.sin(phase))
        self.gear('72T decoupled spur',spur,72,math.pi-phase+math.pi/72,'Graphite')
        self.gear('25T pinion',pinion,25,-phase,'Steel')
        for name,station,profile,mat in (
                ('Rear pad',-.98,[(0,11.8),(.24,14.1),(.98,14.1)],'BlackMetal'),
                ('Friction pad',3.85,[(0,13.6),(.9,13.6)],'Copper'),
                ('Slipper plate',4.75,[(0,13.85),(.8,13.85),(1.35,13.15)],'Steel'),
                ('Overrun hub',6.1,[(0,11),(1,11),(1.65,8.3),(8.9,8.3),(9.6,7.5)],'Blue'),
                ('Spring seat',15.7,[(0,7.9),(.9,7.9),(1.15,7.2)],'BlackMetal'),
                ('Pressure washer',16.85,[(0,6.7),(1.15,6.7)],'Steel'),
                ('Collar',18,[(0,6.2),(2.76,6.2)],'Graphite')):
            self.cylinder(name,spur+station*Y,Y,profile,mat,32)
        if self.hero:
            for i in range(6):
                a=i*TAU/6
                self.cylinder('Pressure bolt',spur+7.1*Y+9.4*(X*math.cos(a)+Z*math.sin(a)),
                              Y,[(0,1.3),(.6,1.2)],'BlackMetal',6,False)
            for i in range(3):
                self.cylinder('Decoupler lands',spur+(9.2+i*1.95)*Y,Y,
                              [(0,8.4),(.35,8.7),(.96,8.7),(1.1,8.4)],'BlackMetal',24)
        self.cylinder('Motor shaft',pinion,Y,[(-10,1.585),(10,1.585),(10.3,1.4)],'Steel',16)
        self.cylinder('Pinion collar',pinion,Y,[(3.85,4.65),(8.6,4.65),(9,4.2)],'BlackMetal')
        self.screw(pinion[0],pinion[1]+6.1,elevation+4.3,1.42)
        return pinion-Y*8.98

    def motor(self, front):
        # The 540 envelope is relieved under the two shell shoulder channels.
        def barrel(name,station,profile,mat,n=36):
            self.cylinder(name,front+Y*station,Y,profile,mat,n)
        barrel('Brushless stator',-50,[(0,12),(.55,14),(46,14),(47,13.5)],'BlackMetal')
        barrel('Machined face',-7,[(0,15.4),(.65,16.15),(6.1,16.15),(7,15.25)],'BlackMetal')
        barrel('Stator jacket',-35.5,[(0,15.5),(.45,16.0),(16.5,16.0),(16.94,15.5)],'BlackMetal')
        barrel('Timing ring',-49.7,[(0,14.6),(1,15.4),(6.4,15.4),(6.7,15.0)],'BlackMetal')
        barrel('Sensor hub',-51.5,[(0,5.65),(.4,6),(1.8,6)],'Gold',20)
        barrel('Rear bearing',-52.1,[(0,4),(.6,4)],'Steel',18)
        for station in (-47.95,-43.7,-35.9,-19.2,-7.5,-3.9):
            barrel('Turned edge',station,[(0,15.45),(.35,16.09),(.8,16.09)],'Steel',32)
        if self.hero:
            for station in (-45.8,-34,-21,-2):
                barrel('Timing band',station,[(0,15.45),(.18,16.1),(.62,16.1)],'Gold')
        # Vented endbells and the exposed copper between the black webs.
        for k in range(10):
            a = TAU*k/10
            c,s = _direction(a)
            for lo,hi in [(-43.1,-35.7),(-18.5,-7.1)]:
                def sector(ang):
                    radial=X*math.cos(ang)+Z*math.sin(ang)
                    return [front+Y*y+r*radial for r,y in ((13.8,lo),(15.91,lo),(15.91,hi),(13.8,hi))]
                self.solid('Cooling web',[sector(a-.13),sector(a),sector(a+.13)],'BlackMetal')
                if self.hero:
                    for i in range(4):
                        ring=[]
                        for t in (a+.12,a+.31,a+.51):
                            radial=X*math.cos(t)+Z*math.sin(t)
                            y=lo+1.15+i*(hi-lo-2.3)/3
                            ring.append([front+(y+dy)*Y+r*radial
                                         for r,dy in ((13.5,-.58),(14.7,-.42),(14.86,.38),(13.5,.55))])
                        self.solid('Armature winding',ring,'Copper',True)
            if self.hero:
                barrel_offset = front+(c*X+s*Z)*10.6
                self.cylinder('Rear cap vent',barrel_offset-50.1*Y,Y,[(0,1.9),(.15,1.9)],'RubberDark',10)
        def wrap(x,y):
            theta=x/16.14
            return front+16.17*(math.cos(theta)*Z+math.sin(theta)*X)+Y*(y-27)
        self.label('TEAM POWERS',None,.38,'White',lambda x,y:wrap(x,y+2.95))
        self.label('17.5T',None,.96,'White',lambda x,y:wrap(x,y-1.85))
        if self.hero:
            for k in range(13):
                a=(k-6)*.085
                c,s=_direction(a)
                p=front+Z*(15.46*c)+X*(15.46*s)
                self.mesh('Timing graduation',
                          [p+X*dx+Y*dy for dx,dy in [(-.16,-49.26),(.16,-49.26),(.16,-48.08),(-.16,-48.08)]],
                          [(0,1,2,3)],'Red' if k==6 else 'White')

    def battery(self):
        # Keep all print left and right of the actual longitudinal clamp.
        self.case('Case wrap',(29.98,118.78,21.842),(45.6,94.6,.084),'RubberDark',1.1)
        self.case('Pack label',(43.77,108.8,21.91),(13.45,69,.06),'BlackMetal',1.2)
        self.case('Color band',(48.85,108.8,21.965),(2.4,68,.06),'Red',.25)
        self.case('Color band',(46.97,108.8,21.97),(.66,68,.06),'White')
        for y in (79,82,85):
            self.case('Chevron',(40.44,y,21.96),(11.8,1.3,.06),'Red',angle=.28)
        self.label('CAYOTE',(41.62,112.61,22.01),1.13,'White',angle=math.pi/2)
        self.label('2S LCG',(37.12,111.9,22.01),.46,'Gold',angle=math.pi/2)
        self.label('LIPO',(12.13,116,21.96),.65,'White',angle=math.pi/2)
        if self.hero:
            for i in range(21):
                self.case('Serial',(12.3,83+i*.6,21.934),(5,.34 if i%3 else .16,.07),'Rim')
        for x,mat,sign in ((15.15,'BlackMetal','-'),(44.2,'Red','+')):
            self.stud('Recess',x,154.6,21.9,4.55,.8,'Graphite',24)
            self.stud('Polarity collar',x,154.6,22.58,3.86,.81,mat,24)
            self.stud('Bullet connector',x,154.6,23.31,3.1,3.68,'Gold',20)
            self.stud('Heat shrink',x,154.6,26.9,2.92,2.48,'Rubber',20)
            self.label(sign,(x,162.31,21.98),.77,'Red' if sign=='+' else 'White')
        self.stud('Balance socket',12.6,144.8,21.94,2.52,.6,'Gold')
        self.stud('Contact recess',12.6,144.8,22.44,1.73,.11,'RubberDark')

    def esc(self):
        x,y=-36.1,227
        self.case('ESC tape',(x,y,7.35),(32,33,1.1),'Rubber',1)
        self.case('Hobbywing ESC',(x,y,13.99),(34,35,12.2),'BlackMetal',1.65,.5)
        self.case('Anodized trim',(x,y,13.36),(34.26,35.26,1.21),'Red',1.78,.15)
        self.case('Insulator',(x,y,19.94),(34.3,35.24,1),'Graphite',1.92,.26)
        self.case('Sink base',(x,229.7,20.85),(33.8,29,1.12),'BlackMetal',1.6,.3)
        for i in range(15):
            self.case('Cooling fin',(x+(i-7)*2.22,229.7,22.88),(.83,26.1,3.22),'BlackMetal',.18,.11)
        for i in range(5):
            terminal=x+(i-2)*6.1
            self.case('Bus bar',(terminal,211.95,21.28),(4.7,4.3,1.88),'Gold',.58,.23)
            self.stud('Solder',terminal,211.95,22.12,2.01,1.16,'Steel',10)
        center=np.array([x,229.76,0.])
        # Square fan frame with round aperture and recessed rotor.
        n=40 if self.hero else 20
        rings=[[],[],[],[]]
        for i in range(n):
            c,s=_direction(TAU*i/n)
            radial=X*c+Y*s
            edge=min(14.08/max(abs(c),abs(s)),18.49)
            for k,(h,r) in enumerate([(24.5,12.7),(24.5,edge),(30.32,edge),(30.32,12.7)]):
                rings[k].append(center+Z*h+radial*r)
        self.mesh('Fan shroud',[v for ring in rings for v in ring]+rings[0],_sides(n,5),'Graphite')
        self.stud('Fan rotor',x,229.76,24.52,5.9,5.66,'BlackMetal',24)
        self.stud('Fan label',x,229.76,30.15,5.31,.18,'Red',24)
        self.label('HW',(x,229.76,30.39),.55,'White')
        for i in range(9):
            rings=[]
            for t in [0,.33,.66,1]:
                blade=[]
                for da,h in ((-.26,28.84),(-.26,29.41),(.24,26.25),(.24,25.68)):
                    a=TAU*i/9+da-.31*t*t
                    radial=X*math.cos(a)+Y*math.sin(a)
                    blade.append(center+radial*(5.64+6.69*t)+Z*(h+.35*t))
                rings.append(blade)
            self.solid('Swept fan blade',[r[::-1] for r in rings],'BlackMetal')
        for dx in [-11.88,11.88]:
            for dy in [-11.88,11.88]:
                self.screw(x+dx,229.76+dy,30.32,1.31)
        if self.hero:
            self.case('ESC nameplate',(x,243.42,30.42),(17.7,2,.29),'BlackMetal',.27)
            self.label('HOBBYWING',(x,243.42,30.62),.22,'White')
        for xx in (-48.5,-40.1):
            self.stud('Capacitor',xx,249.29,8.92,3.82,12.77,'BlackMetal',18)
            self.stud('Aluminum lid',xx,249.29,21.55,3.21,.27,'Steel',18)
            self.stud('Cap wrap',xx,249.29,10.22,3.87,2.88,'Blue',18)
            for a in (-.79,.79):
                self.case('Cap vent',(xx,249.29,21.86),(5.5,.26,.11),'Graphite',angle=a)
            self.cable('Cap lead',[(xx,245.72,15.11),(xx,244.36,16.88),(xx,243.75,17.46)],.69)

    def radio(self):
        # Low-profile steering servo. The output boss aligns to the CAD horn.
        self.case('Servo',(30.88,227.25,13.64),(40,27.88,19.86),'BlackMetal',1.46,.52)
        self.case('Gearbox flange',(30.88,237.27,13.64),(40.24,1.77,20.15),'Blue',.35,.12)
        self.case('Servo gasket',(30.88,218.1,13.64),(40.18,.65,20.08),'Graphite',.12)
        self.cylinder('Splined output',(38.07,241.19,9.4),Y,
                      [(0,5.6),(1.52,5.6),(1.83,4.3),(2.6,4.3)],'Blue',20)
        self.case('Front servo tabs',(30.95,237.81,13.64),(42.59,2.56,18.01),'Graphite',.4,.15)
        if self.hero:
            for y in [216.84,234.6]:
                for x in [13.39,48.11]:
                    self.screw(x,y,23.57,1.21)
            for i in range(8):
                self.case('Heat sink',(48.61,220+i*1.54,23.74),(3.62,.66,.5),'Blue',.08)
            self.case('Servo plate',(36.8,219.86,23.75),(17.1,7.94,.36),'Blue',.45)
            self.label('HV',(36.8,219.92,24.01),.94,'White')
        self.case('Receiver base',(42.6,198.58,2.81),(10.42,18.9,.15),'Graphite',.85)
        self.case('Receiver tape',(38.4,198.58,3.55),(22.34,19.21,1.36),'Rubber',1.52)
        self.case('Receiver',(38.4,198.58,11.76),(23.16,20.26,15.1),'Graphite',1.98,.64)
        self.case('Receiver plate',(38.24,192.96,19.4),(19.5,6.79,.26),'BlackMetal',1.31)
        self.case('Receiver trim',(38.24,190.81,19.62),(17.2,1,.2),'Orange',.31)
        self.label('RX',(35,193.49,19.65),0.81,'White')
        self.stud('Bind lamp',45.06,193.11,19.57,.92,.66,'Green')
        self.case('Connector bay',(38.4,201.18,19.53),(19.71,9.48,.66),'RubberDark',.55)
        for i in range(6):
            x=30.89+i*3.0
            if i<2:
                self.case('Receiver plug',(x,201.18,23.07),(2.77,8.57,6.68),'BlackMetal',.31,.17)
            elif self.hero:
                for j in range(3):
                    self.case('PWM pin',(x,198.67+2.52*j,21.61),(.65,.65,3.73),'Gold',.04,.055)
        self.cable('Antenna',[(49.58,192,14.4),(53.96,187,17.11),(54.9,165,17.55),
                               (55.13,141,16.11),(54.58,110,16.56),(54.39,95,17.68)],.55)
        for j,mat in enumerate(('Rubber','Red','White')):
            self.cable('Servo PWM',[(33.89,198.67+2.52*j,26.3),(34.3,199+j*2.5,29.47+j*.86),
                        (40.5-j*1.95,206.13+j*1.52,28.11+j*.68),(40.95-j*1.84,211.33,23.08),
                        (41.0-j*1.79,213.64,14.44)],.54,mat)
            self.cable('ESC PWM',[(30.89,198.67+j*2.52,26.03),(29.48,198.67+j*2.52,29.13+j*.84),
                        (23.8,206.63+j*1.82,28.13+j*1.19),(13.95,211+j*1.4,31.26+j*.84),
                        (-3.98,213.6+j*1.35,31.87),(-10.52,216.2+j*1.35,25.55),(-17,217+j*1.35,16.55),
                        (-19.2,218+j*1.35,16.52)],.54,mat)

    def wiring(self):
        # Three phase leads leave the motor along the left guard. Run the
        # battery leads over the forward brace, clear of the exposed spur.
        for i,collar in enumerate(('Orange','Yellow','Blue')):
            x=-48.3+i*4.34
            z=12.01+i*6.81
            self.case('Motor terminal',(-37.1,115,z),(7.6,4.52,3.54),'Gold',.58,.27)
            self.cylinder('Phase sleeve',(-43.45,115,z),X,[(0,1.95),(4,1.95)],collar,12)
            tx=-48.3+i*6.1
            self.cable('Phase '+str(i+1),[(-42.4,115,z),(-44.91+i*.76,115,z),
                        (-49.33+i*3.33,120,13.43+6.6*i),(-50.82+i*4.17,137,14.7+6.48*i),
                        (-51.15+i*4.19,158,18.8+5.51*i),(-51.13+i*3.58,175,21.88+4.58*i),
                        (x,190.2,23.1+4.17*i),(tx,204.9,27.46+2.13*i),
                        (tx,210.44,26.79+i),(tx,211.95,22.97)],1.62)
            self.stud('Phase marker',tx,211.95,22.48,1.94,2.37,collar,12)
        self.case('Sensor plug',(-26.47,114.45,10.11),(11.47,3.95,4.83),'Graphite',.66,.2)
        self.cable('Sensor loom',[(-26.47,113.84,10.11),(-28.66,109.94,10.7),
                   (-42.98,109.38,8.3),(-48.66,115.12,7.83),(-48.64,149.71,9.74),
                   (-47.02,164.71,18.53),(-44.51,176.97,19.81),(-37.42,191.67,15.12),
                   (-35.46,210.16,11.11)],.94,'Graphite')
        self.cable('Negative',[(15.15,154.6,28.66),(15.15,158.31,32.36),(17.6,168.07,38.72),
                  (18.5,183,39.32),(14.01,195.23,39.66),(2.01,200.3,40.11),
                  (-17,201.4,39.16),(-25.74,203.4,36.85),(-29.93,208.16,32.32),
                  (-30,211.95,23.11)],1.77)
        self.cable('Positive',[(44.2,154.6,28.62),(42.2,158,31.06),(34.19,168.35,31.98),
                  (28.34,185.49,34.83),(22.11,198.93,38.93),(12.71,204.63,40.2),
                  (-7.3,206.36,39.02),(-18.91,206.88,36.91),(-23.4,209,31.6),
                  (-23.9,211.95,23.06)],1.77,'Red')
        self.stud('Negative terminal',-30,211.95,22.48,2.07,2.37,'BlackMetal')
        self.stud('Positive terminal',-23.9,211.95,22.48,2.07,2.37,'Red')

def create_electronics(add, lod):
    """Add the Nor-Cal equipment at inspection and chase distances."""
    if lod >= 2:
        return
    kit = _Kit(add,lod)
    kit.group='Electronics'
    kit.motor(kit.drive())
    kit.group='Battery'
    kit.battery()
    kit.group='Electronics'
    kit.esc()
    kit.radio()
    kit.wiring()
