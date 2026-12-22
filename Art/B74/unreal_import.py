"""Build the two PBR materials and articulated B74 mesh kit in UE 5.9."""
from pathlib import Path
import json
import sys
import unreal as ue

art=Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_dir()))/'Art'/'B74'
sys.path.insert(0,str(art))
from geometry_groups import GEOMETRY_GROUPS
hero='/Game/ClubCircuit/B74/Hero'
tools=ue.AssetToolsHelpers.get_asset_tools()
assets=ue.get_editor_subsystem(ue.EditorAssetSubsystem)
meshes=ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem)
edit=ue.MaterialEditingLibrary
def task_for(file,subfolder):
    task=ue.AssetImportTask()
    task.filename=str(file)
    task.destination_path=hero+'/'+subfolder
    task.automated=True
    task.replace_existing=True
    task.replace_existing_settings=True
    task.save=False
    if file.suffix=='.fbx':
        options=ue.FbxImportUI()
        options.automated_import_should_detect_type=False
        options.import_as_skeletal=False
        options.mesh_type_to_import=ue.FBXImportType.FBXIT_STATIC_MESH
        options.import_mesh=True
        options.import_materials=False
        options.import_textures=False
        options.import_animations=False
        data=options.static_mesh_import_data
        data.set_editor_property("combine_meshes",True)
        data.set_editor_property("generate_lightmap_u_vs",False)
        data.set_editor_property("auto_generate_collision",False)
        data.set_editor_property("build_nanite",False)
        data.set_editor_property("normal_import_method",ue.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
        data.set_editor_property("convert_scene",True)
        task.options=options
        task.factory=ue.FbxFactory()
    return task

def load(task):
    tools.import_asset_tasks([task])
    objs=task.get_objects()
    assert len(objs)==1,(task.filename,objs)
    return objs[0]

def mesh(file,mat):
    sm=load(task_for(file,'Meshes'))
    b=sm.get_bounds()
    ue.log('HERO IMPORT '+str((file.stem,b.origin,b.box_extent)))
    for idx in (1,2,3):
        other=file.parent.parent/f'LOD{idx}'/file.name
        if not other.exists():break
        assert meshes.import_lod(sm,idx,str(other))==idx,(file.stem,idx)
    levels=meshes.get_lod_count(sm)
    ue.log('HERO LODS '+str((levels, [meshes.get_number_verts(sm,k) for k in range(levels)])))
    # Use physical screen coverage, with thresholds scaled to each moving part.
    size=min(1.0,b.sphere_radius/19.)
    screens=[1.0,.58*size,.19*size,.056*size][:levels]
    assert meshes.set_lod_screen_sizes(sm,screens)
    if mat:sm.set_material(0,mat)
    assert assets.save_loaded_asset(sm,False)
    return sm

def material(group):
    path=hero+'/Materials'
    name='M_B74_'+group
    mat=assets.load_asset(path+'/'+name) if assets.does_asset_exist(path+'/'+name) else tools.create_asset(name,path,ue.Material,ue.MaterialFactoryNew())
    edit.delete_all_material_expressions(mat)
    P=ue.MaterialProperty
    if group=='Shell':
        mat.set_editor_property('shading_model',ue.MaterialShadingModel.MSM_CLEAR_COAT)
        mat.set_editor_property('two_sided',True)
        for i,(prop,v) in enumerate([(P.MP_CUSTOM_DATA0,.44),(P.MP_CUSTOM_DATA1,.14)]):
            e=edit.create_material_expression(mat,ue.MaterialExpressionConstant,-370,630+i*130)
            e.set_editor_property('r',v)
            assert edit.connect_material_property(e,'',prop)
    for idx,channel in enumerate(('Base','ORM','N')):
        filename=art/'Textures'/f'T_B74_{group}_{channel}.png'
        t=load(task_for(filename,'Textures'))
        if channel=='ORM':
            t.set_editor_property('srgb',False)
            t.set_editor_property('compression_settings',ue.TextureCompressionSettings.TC_MASKS)
        elif channel=='N':
            t.set_editor_property('srgb',False)
            t.set_editor_property('compression_settings',ue.TextureCompressionSettings.TC_NORMALMAP)
            t.set_editor_property('flip_green_channel',True)
        else:
            t.set_editor_property('compression_settings',ue.TextureCompressionSettings.TC_DEFAULT)
            t.set_editor_property('srgb',True)
        assert assets.save_loaded_asset(t,False)
        sample=edit.create_material_expression(mat,ue.MaterialExpressionTextureSample,-660,-350+idx*340)
        sample.set_editor_property('texture',t)
        T=ue.MaterialSamplerType
        sample.set_editor_property('sampler_type',[T.SAMPLERTYPE_COLOR,T.SAMPLERTYPE_MASKS,T.SAMPLERTYPE_NORMAL][idx])
        pins=[('RGB',P.MP_BASE_COLOR)] if channel=='Base' else [('RGB',P.MP_NORMAL)] if channel=='N' else [('R',P.MP_AMBIENT_OCCLUSION),('G',P.MP_ROUGHNESS),('B',P.MP_METALLIC)]
        for pin,property in pins:
            assert edit.connect_material_property(sample,pin,property),(pin,property)
    edit.recompile_material(mat)
    assert assets.save_loaded_asset(mat,False)
    return mat

ue.log('HERO IMPORT BEGIN')
cmd=ue.SystemLibrary.get_command_line()
if '-MeshOnly' in cmd:
    mats={key:assets.load_asset(hero+'/Materials/M_B74_'+key) for key in ['Shell','Parts']}
else:
    mats={key:material(key) for key in ['Shell','Parts']}
# The setup board and vehicle use a single instanced washer mesh.
parts=mats['Parts']
if not parts.get_editor_property('used_with_instanced_static_meshes'):
    parts.set_editor_property('used_with_instanced_static_meshes',True)
    edit.recompile_material(parts)
    assert assets.save_loaded_asset(parts,False)
if '-TexturesOnly' not in cmd:
    files=sorted((art/'FBX'/'LOD0').glob('SM_B74_*.fbx'))
    assert {file.stem[7:] for file in files}==set(json.loads((art/'triangles.json').read_text()))
    for file in files:
        if '-GeometryOnly' in cmd and file.stem[7:] not in GEOMETRY_GROUPS:continue
        if '-PowerOnly' in cmd and file.stem[7:] not in {'Chassis','Battery','Electronics','PackLeads'}:continue
        if '-StudsOnly' in cmd and file.stem[7:] not in {'Chassis','Stud_FL','Stud_FR','Nut_FL','Nut_FR','Spacer'}:continue
        if '-CollarsOnly' in cmd and not file.stem.startswith(('SM_B74_Collar_', 'SM_B74_Shock_')):continue
        if '-HornOnly' in cmd and file.stem!='SM_B74_Horn':continue
        if '-SteeringOnly' in cmd and file.stem[7:] not in {
                'Chassis','Hub_FL','Hub_FR','Caster_FL','Caster_FR','Horn','HornBall',
                'ServoLink','CrankL','CrankR','Rack'}:continue
        part=mesh(file,mats['Shell' if '_Shell' in file.stem else 'Parts'])
        assert meshes.get_lod_count(part)==(2 if file.stem[7:] in ('Electronics','PackLeads') else 4)
        assert part.get_material(0) is not None
ue.log('HERO IMPORT DONE')
