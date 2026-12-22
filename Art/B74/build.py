"""Blender 5.2 background build. Output units are centimetres, +X forward, +Y left."""
import json,sys,math,os
from pathlib import Path
from collections import defaultdict
import numpy as np
import bpy, bmesh
from mathutils import Vector, Matrix
root=Path(__file__).resolve().parent
sys.path.insert(0,str(root))
from cad import create_cad,to_blender,parts
from geometry_groups import GEOMETRY_GROUPS
from wheels import create_wheels
from electronics import create_electronics
from finish import FINISH

bpy.ops.wm.read_factory_settings(use_empty=True)
scene=bpy.context.scene
scene.unit_settings.system='METRIC'
scene.unit_settings.scale_length=.01
scene.unit_settings.length_unit='MILLIMETERS'
scene.view_settings.view_transform='AgX'
scene.view_settings.look='AgX - Medium High Contrast'
out=root/'FBX'
out.mkdir(exist_ok=True)
catalog={}
for key in ('Parts','Shell'):
    mat=bpy.data.materials.new('M_B74_'+key)
    mat.use_nodes=True
    mat.diffuse_color=(.77,.78,.82,1) if key=='Shell' else (.14,.15,.16,1)
    nt=mat.node_tree
    shader=nt.nodes.get('Principled BSDF')
    shader.location=(100,240)
    nt.nodes.get('Material Output').location=(510,240)
    for j,channel in enumerate(('Base','ORM','N')):
        image=bpy.data.images.load(str(root/'Textures'/f'T_B74_{key}_{channel}.png'))
        if j:image.colorspace_settings.name='Non-Color'
        img=nt.nodes.new('ShaderNodeTexImage')
        img.image=image;img.location=(-820,350-j*330)
        if j==0:nt.links.new(img.outputs[0],shader.inputs['Base Color'])
        if j==1:
            split=nt.nodes.new('ShaderNodeSeparateColor');split.location=(-410,0)
            nt.links.new(img.outputs[0],split.inputs[0])
            nt.links.new(split.outputs[1],shader.inputs['Roughness'])
            nt.links.new(split.outputs[2],shader.inputs['Metallic'])
        if j==2:
            normal=nt.nodes.new('ShaderNodeNormalMap');normal.location=(-340,-340)
            nt.links.new(img.outputs[0],normal.inputs['Color'])
            nt.links.new(normal.outputs[0],shader.inputs['Normal'])
    if key=='Shell':
        shader.inputs['Coat Weight'].default_value=.42
        shader.inputs['Coat Roughness'].default_value=.14
    catalog[key]=mat

def new_collection(title,parent):
    c=bpy.data.collections.new(title)
    parent.children.link(c)
    return c

buggy=new_collection('Buggy',scene.collection)
temporary=new_collection('Export',scene.collection)
spring_pose={}
for n,name,k,m in parts:
    if n in (137,138):
        m=np.array(m)
        pos=lambda z: to_blender([m[:3,3]+m[:3,2]*z])[0]
        a,b=pos(-.57),pos(16.29 if n==137 else 32.07)
        g='Spring_'+('F' if n==137 else 'B')+('L' if a[1]>0 else 'R')
        R=Vector((0,0,1)).rotation_difference(Vector(a-b)).to_matrix()
        spring_pose[g]=(np.asarray(R),(a+b)*.5)

def add(group,name,verts,faces,material,smooth=False):
    v=np.array(verts,dtype=float)
    if not group.startswith('Wheel_'):v=to_blender(v)
    if group.startswith('Spring_'):
        rot,center=spring_pose[group]
        v=(v-center)@rot
    by_group[group].append((name,v*.1,faces,material,smooth))

def mesh_data(title,pieces):
    vs,fs,uvs,sm=[],[],[],[]
    for name,v,f,mat,smooth in pieces:
        n=len(vs)
        vs.extend(v.tolist())
        fs.extend([[int(i)+n for i in face] for face in f])
        sm.extend([smooth]*len(f))
        if mat=='Lexan':
            x,y,z=v.T*10
            u=(x+172.565-48)/256
            t=-y*(1+.032*(65-(z-8.5)))
            tex=np.stack((u,(.75 if title=='ShellCustom' else .25)+np.clip(t,-145,145)/584),1)
            ids=np.asarray(f).ravel()
            uvs.extend(tex[ids])
        else:
            if mat not in FINISH:raise ValueError(mat)
            # Box-project each component to its own padded swatch in a shared atlas.
            key=list(FINISH).index(mat)
            mid=(v.min(0)+v.max(0))*.5
            unit=(v-mid)/np.maximum(np.ptp(v,axis=0).max(),.12)*.86
            abc=np.array([list(row[:3]) for row in f])
            a,b,c=v[abc].transpose(1,0,2)
            dominant=np.abs(np.cross(b-a,c-a)).argmax(axis=1)
            axes=np.array([[1,2],[0,2],[0,1]])[dominant]
            loopids=np.fromiter((i for row in f for i in row),dtype=int)
            proj=unit[loopids[:,None],np.repeat(axes,[len(row) for row in f],axis=0)]
            uvs.extend((proj+np.array([key%4+.5,key//4+.5]))*.25)
    me=bpy.data.meshes.new(title)
    me.from_pydata(vs,[],fs,shade_flat=True)
    me.materials.append(catalog['Shell' if title.startswith('Shell') else 'Parts'])
    uv=me.uv_layers.new(name='Surface')
    uv.data.foreach_set('uv',np.asarray(uvs,dtype='f').ravel())
    me.polygons.foreach_set('use_smooth',np.asarray(sm,dtype=bool))
    me.validate(verbose=False,clean_customdata=False)
    me.update()
    me.set_sharp_from_angle(angle=math.radians(40))
    return me

def new_obj(name,me,col):
    obj=bpy.data.objects.new(name,me)
    col.objects.link(obj)
    return obj

def reduce_mesh(ob,ratio):
    if ratio>=1:return
    mod=ob.modifiers.new('Simplify','DECIMATE')
    mod.ratio=ratio;mod.use_collapse_triangulate=True
    bpy.context.view_layer.update()
    dg=bpy.context.evaluated_depsgraph_get()
    me=bpy.data.meshes.new_from_object(ob.evaluated_get(dg),depsgraph=dg)
    ob.modifiers.clear()
    old=ob.data;ob.data=me
    bpy.data.meshes.remove(old)
    me.set_sharp_from_angle(angle=math.radians(45))

def export(group,lod,pieces):
    name='SM_B74_'+group
    ob=new_obj(name,mesh_data(group,pieces),temporary)
    if group.startswith('Shell'):
        target=[25000,11000,4400,990][lod]
        ratio=min(1,target/max(1,len(ob.data.polygons)))
    elif group.startswith('Wheel') or group in ('Electronics','Battery','PackLeads'):
        ratio=1
    elif group.startswith('Wing'):
        ratio=[1,.75,.41,.18][lod]
    elif group.startswith('Spring'):
        ratio=[1,.57,.27,.075][lod]
    else:
        ratio=[1,.63,.33,.085][lod]
    reduce_mesh(ob,ratio)
    m=ob.data
    m.calc_loop_triangles()
    report.setdefault(group,[]).append(len(m.loop_triangles))
    folder=out/f'LOD{lod}';folder.mkdir(exist_ok=True)
    bpy.context.view_layer.objects.active=ob
    ob.select_set(True)
    bpy.ops.export_scene.fbx(filepath=str(folder/(name+'.fbx')),use_selection=True,
        object_types={'MESH'},axis_forward='-Y',axis_up='Z',global_scale=1.0,
        apply_unit_scale=True,apply_scale_options='FBX_SCALE_UNITS',use_mesh_modifiers=False,
        mesh_smooth_type='FACE',use_triangles=True,bake_anim=False,add_leaf_bones=False,
        path_mode='STRIP',use_custom_props=False)
    bpy.data.objects.remove(ob,do_unlink=True)
    bpy.data.meshes.remove(m)

def master():
    for g,pieces in sorted(by_group.items()):
        if g=="Spacer":continue
        col=new_collection(g,buggy)
        pivot=new_obj(g,None,col);pivot.empty_display_size=.55
        if g in spring_pose:
            r,t=spring_pose[g]
            pivot.matrix_world=Matrix.Translation(Vector(t*.1))@Matrix(r).to_4x4()
        if g.startswith('Wheel'):
            suffix=g.split('_')[1]
            front=suffix.startswith('F')
            pivot.location=(14.15 if front else -14.15,(11.715 if front else 10.43)*(1 if suffix.endswith('L') else -1),3.25)
        for objname,vertices,faces,material,smooth in pieces:
            obj=new_obj(objname,mesh_data(g,[(objname,vertices,faces,material,smooth)]),col)
            obj.data.name=objname
            obj.parent=pivot
            if g.startswith('Wheel'):
                obj.data.transform(Matrix.Translation(-pivot.location))
            obj['Finish']=material
        if g.endswith('Stock'):
            col.hide_render=True
            col.hide_viewport=True
    bpy.data.collections.remove(temporary)
    import rig
    rig.setup(buggy,spring_pose)
    for image in bpy.data.images:
        if image.source=='FILE':image.filepath='//Textures/'+Path(image.filepath).name
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type=='VIEW_3D':
                view=area.spaces.active
                view.overlay.show_overlays=False
                view.clip_start=.03
                view.region_3d.view_distance=64
                view.region_3d.view_location=(0,0,5)
                view.region_3d.view_rotation=Vector((-1.1,1.45,-.73)).to_track_quat('-Z','Y')
                view.shading.color_type='TEXTURE'
                view.shading.show_cavity=True
                view.shading.cavity_type='BOTH'
                view.shading.light='STUDIO'
    scene.world=bpy.data.worlds.new('Studio')
    bpy.context.preferences.filepaths.save_version=0
    bpy.ops.wm.save_as_mainfile(filepath=str(root/'B74.blend'),compress=True,relative_remap=False)

report={}
steering={'Chassis','Hub_FL','Hub_FR','Caster_FL','Caster_FR','Horn','HornBall',
          'ServoLink','CrankL','CrankR','Rack'}
for lod in (3,2,1,0):
    by_group=defaultdict(list)
    create_cad(add,lod,articulated=True)
    create_wheels(add,lod)
    create_electronics(add,lod)
    for g,pieces in sorted(by_group.items()):
        if '--geometry' in sys.argv and g not in GEOMETRY_GROUPS:continue
        if '--power' in sys.argv and g not in {'Chassis','Battery','Electronics','PackLeads'}:continue
        if '--studs' in sys.argv and g not in {'Chassis','Stud_FL','Stud_FR','Nut_FL','Nut_FR','Spacer'}:continue
        if '--collars' in sys.argv and not g.startswith(('Collar_', 'Shock_')):continue
        if '--steering' in sys.argv and g not in steering:continue
        if '--horn-only' in sys.argv and g!='Horn':continue
        if '--master-only' not in sys.argv:export(g,lod,pieces)
    print('LOD',lod,len(by_group),flush=True)
if report:
    report={g:v[::-1] for g,v in report.items()}
    if '--geometry' in sys.argv:assert report.keys()==GEOMETRY_GROUPS
    if any(flag in sys.argv for flag in ('--steering','--horn-only','--collars','--studs','--power','--geometry')):
        report={**json.loads((root/'triangles.json').read_text()),**report}
    (root/'triangles.json').write_text(json.dumps(report,indent=2),newline='\n')
    print('ACTIVE CUSTOM TRIANGLES', [sum(v[l] for g,v in report.items() if 'Stock' not in g and g!='Spacer' and len(v)>l) for l in range(4)])
if not any(flag in sys.argv for flag in ('--collars','--studs','--power','--geometry')):
    by_group=defaultdict(list)
    create_cad(add,0)
    create_wheels(add,0)
    create_electronics(add,0)
    master()
