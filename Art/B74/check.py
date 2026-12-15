"""Blender 5.2. Verify the saved rig, assembly envelope and clearance to both shells."""
from mathutils.bvhtree import BVHTree
from mathutils import Vector
from itertools import product
import bpy
import numpy as np

def collision(group):
    points, triangles=[],[]
    for ob in bpy.data.collections[group].objects:
        if ob.type!='MESH': continue
        v=np.empty(3*len(ob.data.vertices),'f')
        ob.data.vertices.foreach_get('co',v)
        matrix=np.asarray(ob.matrix_world)
        offset=len(points)
        points.extend(v.reshape(-1,3)@matrix[:3,:3].T+matrix[:3,3])
        f=np.empty(len(ob.data.loop_triangles)*3,'i')
        ob.data.loop_triangles.foreach_get('vertices',f)
        triangles.extend(f.reshape(-1,3)+offset)
    return BVHTree.FromPolygons(points,triangles,all_triangles=True)

controls=bpy.data.objects['B74 | Pose']
assert all(img.has_data or img.size[0] for img in bpy.data.images if img.source=='FILE')
bpy.context.view_layer.update()
shells=[collision(g) for g in ('ShellStock','ShellCustom')]
kit=collision('Electronics')
assert all(not s.overlap(kit) for s in shells)
# Check travel against the original Fusion assembly in millimetres.
from pathlib import Path
import json
with np.load(Path(__file__).with_name('B74_cad.npz')) as cad:
    parts={}
    for n,title,k,matrix in json.loads(str(cad['assembly'])):
        if n in (6,9,10,13):
            m=np.array(matrix)
            parts[n,k]=cad['v'+str(n)]@m[:3,:3].T+m[:3,3]
case=parts[9,1]
np.testing.assert_allclose(case.max(0)-case.min(0),[46.5,95.8,19.8],atol=1e-5)
np.testing.assert_allclose((case.max(0)+case.min(0))/2,[29.983125,118.779987,11.9],atol=1e-5)
guard=parts[6,1]
lip=guard[(guard[:,1]<case[:,1].min()) & (guard[:,0]<case[:,0].max())]
rear=parts[13,1]
assert case[:,1].min()-4.1>lip[:,1].max()
assert rear[:,1].min()-4.1>lip[lip[:,2]>=rear[:,2].min(),1].max()
assert parts[13,2][:,1].max()+.88<parts[10,2][:,1].min()
for offset in (-4.1,-2.,0.,.88):
    controls['Battery (mm)']=offset
    controls.update_tag()
    bpy.context.view_layer.update()
    for group in ('Battery','PackLeads'):
        geometry=collision(group)
        assert all(not s.overlap(geometry) for s in shells),(group,offset)
    pack=bpy.data.objects['Battery'].matrix_world
    leads=bpy.data.objects['PackLeads'].matrix_world
    assert abs(pack.translation.x-.1*offset)<1e-5
    for station,shift in ((154.6,offset),(211.95,0)):
        x=(station-172.565)*.1
        assert abs((leads@Vector((x,0,0))).x-x-.1*shift)<1e-5
controls['Battery (mm)']=0.
for package in ('Custom','Stock'):
    s=bpy.data.collections['Shell'+package]
    assert s.hide_render==bpy.data.collections['Wing'+package].hide_render
    assert s.hide_render==(package=='Stock')

for key in ('FL','FR','BL','BR'):
    def obj(name):return bpy.data.objects[name+'_'+key]
    front=key[0]=='F'
    home=Vector((14.15 if front else -14.15,(11.715 if front else 10.43)*(1 if key[1]=='L' else -1),3.25))
    for steer,delta in product((-30,0,30) if front else (0,),(-6,0,6)):
        controls["Travel "+key+" (mm)"]=float(delta)
        controls["Roll (deg)"]=float(delta*10)
        controls["Steer (deg)"]=float(steer)
        controls.update_tag()
        bpy.context.view_layer.update()
        wheel=collision("Wheel_"+key)
        assert all(not wheel.overlap(shell) for shell in shells)
        assert not wheel.overlap(collision("Spring_"+key))
        assert not wheel.overlap(collision("Shock_"+key))
        actual=obj("Wheel").matrix_world.translation
        assert (actual-home-Vector((0,0,delta*.1))).length<.001
        spring=obj("Spring").matrix_world.to_scale().z
        print("POSE",key,steer,delta,"spring",round(spring,4))
        if delta:assert (1.-spring)*delta>0.
        else:assert abs(spring-1.)<.001
    controls["Travel "+key+" (mm)"]=0.
assert not [o for o in bpy.data.objects if o.animation_data and any(not fc.driver.is_valid for fc in o.animation_data.drivers)]
print("B74 BLENDER CHECK PASSED")
