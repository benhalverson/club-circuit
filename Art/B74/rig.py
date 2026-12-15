"""Authoring rig. Local poses can be inspected without a live link to Unreal."""
import bpy
from mathutils import Vector,Matrix

def setup(buggy, spring_pose):
    controls=bpy.data.collections.new("Pose controls")
    buggy.children.link(controls)
    def empty(name,location):
        obj=bpy.data.objects.new(name,None)
        controls.objects.link(obj)
        obj.location=location
        obj.empty_display_size=.15
        return obj
    root=empty("B74 | Pose",(0,0,0))
    root.empty_display_type='CIRCLE'
    root.empty_display_size=10
    def channel(name,lo,hi):
        root[name]=0.
        root.id_properties_ui(name).update(min=lo,max=hi,default=0.)
    channel("Steer (deg)",-30,30)
    channel("Roll (deg)",-720,720)
    def drive(obj,path,index,key,expr):
        d=obj.driver_add(path,index).driver
        variable=d.variables.new()
        variable.name='v'
        variable.targets[0].id=root
        variable.targets[0].data_path='["'+key+'"]'
        d.expression=expr
    pack='Battery (mm)'
    channel(pack,-4.1,.88)
    drive(bpy.data.objects['Battery'],'location',0,pack,'v*.1')
    leads=bpy.data.objects['PackLeads']
    drive(leads,'scale',0,pack,'1-v/57.35')
    drive(leads,'location',0,pack,'3.9385*v/57.35')
    bpy.context.view_layer.update()
    for corner in ('FL','FR','BL','BR'):
        front=corner[0]=='F'
        sign=1 if corner[1]=='L' else -1
        travel='Travel '+corner+' (mm)'
        channel(travel,-6,6)
        def pt(x,y,z):
            return Vector(((y-172.565)*.1,x*sign*.1,(z+8.5)*.1))
        def group(name):
            return bpy.data.objects[name+'_'+corner]
        def pivot(name,point,rotation=Matrix.Identity(3)):
            obj=group(name)
            rest=Matrix.Translation(point)@rotation.to_4x4()
            offset=rest.inverted()@obj.matrix_world
            for child in obj.children:
                child.data.transform(offset)
            obj.matrix_world=rest
            return obj
        def follow(obj,point):
            drive(obj,'location',2,travel,str(point.z)+'+v*.1')
        def aim(obj,other):
            c=obj.constraints.new('DAMPED_TRACK')
            c.target=other
            c.track_axis='TRACK_Z'
        def along(name,a,b,to):
            rot=Vector((0,0,1)).rotation_difference(b-a).to_matrix()
            obj=pivot(name,a,rot)
            aim(obj,to)
            return obj
        wheel=group('Wheel')
        follow(wheel,wheel.location)
        drive(wheel,'rotation_euler',1,'Roll (deg)','radians(v)')
        knuckle=pt(100.36,314.05,24.77) if front else pt(92.42,30.46,23.23)
        hub=pivot('Hub',knuckle)
        follow(hub,knuckle)
        if front:
            for obj in (hub,wheel):
                drive(obj,'rotation_euler',2,'Steer (deg)','radians(v)')
        base=pt(22.4,318.08,8.41) if front else pt(22.23,26.52,7.61)
        arm=pivot('Arm',base)
        drive(arm,'rotation_euler',0,travel,'asin(v/%.4f)'%(sign*72.))
        tip=pt(88.1,304.4,42.05) if front else pt(87.55,29.7,41.3)
        target=empty('Camber ball '+corner,tip)
        follow(target,tip)
        along('Link',pt(23.72,301.,31.) if front else pt(22.51,33.3,22.8),tip,target)
        shaft=along('Shaft',pt(26.4,316.,21.8) if front else pt(26.6,25.8,19.),knuckle,hub)
        if front:
            tip=pt(94.52,298.96,21.64)
            target=empty('Steering ball '+corner,tip-knuckle)
            target.parent=hub
            along('Tie',pt(28.05,286.83,31.65),tip,target)
        top=pt(26.,316.65,60.83) if front else pt(33.60,51.98,62.74)
        bottom=pt(60.9,333.65,9.66) if front else pt(72.05,46.44,8.42)
        foot=empty('Eyelet '+corner,bottom-base)
        foot.parent=arm
        cap=empty('Cap '+corner,top)
        barrel=along('Shock',top,bottom,foot)
        ring=group('Collar')
        ring.parent=barrel
        ring.matrix_parent_inverse=barrel.matrix_world.inverted()
        rod=along('Rod',bottom,top,cap)
        rod.parent=arm
        rod.location=bottom-base
        r,t=spring_pose['Spring_'+corner]
        h=1.686 if front else 3.264
        upper=Vector(t*.1)+Vector(r[:,2])*(h*.5)
        lower=Vector(t*.1)-Vector(r[:,2])*(h*.5)
        spring=pivot('Spring',lower,Matrix(r))
        cup=empty('Cup '+corner,rod.rotation_euler.to_matrix().inverted()@(lower-bottom))
        cup.parent=rod
        collar=empty('Preload '+corner,barrel.rotation_euler.to_matrix().inverted()@(upper-top))
        collar.parent=barrel
        spring.constraints.new('COPY_LOCATION').target=cup
        aim(spring,collar)
        d=spring.driver_add('scale',2).driver
        v=d.variables.new()
        v.name='length'
        v.type='LOC_DIFF'
        v.targets[0].id=cup
        v.targets[1].id=collar
        d.expression='length/'+str(h)
    bpy.context.view_layer.update()
    root.select_set(True)
    bpy.context.view_layer.objects.active=root
