"""Import/reopen the two placeable Marburgum II cars. No map packages are saved."""
import hashlib,json,os
from pathlib import Path
import unreal as u
root=Path(u.Paths.project_dir()).resolve(); assert (root/'MarburgumII.uproject').is_file()
mode=os.environ['MARBURGUM_PERIOD_CAR_MODE']; names=('Wheel_FL','Wheel_FR','Wheel_RL','Wheel_RR')
configs=[('cimos_diana','CimosDiana',29.8,(201.15,88.9),91.15),('fiat_punto_176','FiatPunto176',28.,(188.9,88.9),87.15)]
parent=u.load_class(None,'/Script/MarburgumII.MarburgumVehicle'); assert parent
lib=u.EditorAssetLibrary; sync=u.AssetToolsHelpers.get_asset_tools()
if mode=='reopen':u.EditorLoadingAndSavingUtils.new_blank_map(False)
result={}
for car,asset,radius,extents,z_center in configs:
    dest='/Game/Vehicles/Generated/'+asset; bp_path=dest+'/BP_'+asset
    folder=root/'SourceArt/Vehicles/Maribor1990s/drivable'/car
    glb=folder/(car+'_production_parts.glb'); fit=json.loads((folder/'fit.json').read_text()); assert hashlib.sha256(glb.read_bytes()).hexdigest()==fit['sha256']
    if mode=='import':
        assert not lib.does_directory_exist(dest),dest
        task=u.AssetImportTask()
        for k,v in dict(filename=str(glb),destination_path=dest,automated=True,save=True,replace_existing=False).items():task.set_editor_property(k,v)
        sync.import_asset_tasks([task])
        meshes={a.get_name():a for a in task.get_objects() if isinstance(a,u.StaticMesh)}
        assert set(meshes)=={'Body',*names},set(meshes)
        factory=u.BlueprintFactory();factory.set_editor_property('parent_class',parent)
        bp=sync.create_asset('BP_'+asset,dest,u.Blueprint,factory);assert bp
        u.BlueprintEditorLibrary.compile_blueprint(bp)
        cls=lib.load_blueprint_class(bp_path); assert cls
        defaults=u.get_default_object(cls);defaults.modify()
        defaults.set_editor_property('definition_id',u.Name('city_hatchback_a'))
        defaults.set_editor_property('imported_tuning_id',u.Name(car))
        defaults.set_editor_property('generated_shell',meshes['Body'])
        defaults.set_editor_property('generated_wheels',[meshes[n] for n in names])
        assert lib.save_loaded_asset(bp,only_if_is_dirty=False)
        print('PERIOD_CAR_IMPORT',car,bp.get_path_name(),flush=True)
    else:
        assert mode=='reopen'
        cls=lib.load_blueprint_class(bp_path);assert cls,bp_path
        defaults=u.get_default_object(cls)
        assert str(defaults.get_editor_property('imported_tuning_id'))==car
        assert str(defaults.get_editor_property('definition_id'))=='city_hatchback_a'
        actor=u.get_editor_subsystem(u.EditorActorSubsystem).spawn_actor_from_class(cls,u.Vector(0,0,500));assert actor
        shell=actor.get_editor_property('generated_shell'); wheels=list(actor.get_editor_property('generated_wheels'))
        assert shell.get_name()=='Body' and [w.get_name() for w in wheels]==list(names)
        assert all(m.get_path_name().startswith(dest+'/') for m in [shell,*wheels])
        assert all(len(m.get_editor_property('static_materials'))>0 for m in [shell,*wheels])
        bounds=shell.get_bounds()
        assert max(abs(bounds.box_extent.x-extents[0]),abs(bounds.box_extent.y-extents[1]),abs(bounds.origin.z-z_center))<.15,(car,bounds)
        linked={c.get_editor_property('static_mesh').get_name():c for c in actor.get_components_by_class(u.StaticMeshComponent) if c.get_editor_property('static_mesh') in [shell,*wheels]}
        assert set(linked)=={'Body',*names},list(linked)
        assert all(c.get_collision_enabled()==u.CollisionEnabled.NO_COLLISION for c in linked.values())
        pbody=linked['Body'].get_editor_property('relative_location')
        assert abs(pbody.x)<.01 and abs(pbody.y)<.01 and abs(pbody.z+45+radius)<.01,(car,pbody)
        hubs={}
        for n,mesh in zip(names,wheels):
            b=mesh.get_bounds();assert abs(b.origin.x)<.01 and abs(b.origin.z)<.01 and abs(b.box_extent.z-radius)<.01,(car,n,b)
            pos=linked[n].get_editor_property('relative_location');x,y,z=fit['source_ue_hubs_cm'][n];sx,sy,sz=fit['body_translation_cm']
            loaded=pos-pbody+u.Vector(0,0,4.)-u.Vector(sx,sy,sz)
            assert (loaded-u.Vector(x,y,z)).length()<.02,(car,n,loaded,(x,y,z))
            assert abs(pos.z+45)<.01,(car,n,pos)
            hubs[n]=[loaded.x,loaded.y,loaded.z]
        boxes=actor.get_components_by_class(u.BoxComponent); assert len(boxes)==1,len(boxes)
        e=boxes[0].get_unscaled_box_extent();assert abs(e.x-extents[0])<.15 and abs(e.y-extents[1])<.15,(car,e)
        result[car]=dict(blueprint=bp_path,wheel_radius_cm=radius,loaded_hubs_in_source_body_cm=hubs,body_mesh_bounds_cm=[bounds.box_extent.x,bounds.box_extent.y,bounds.box_extent.z],collision_box_half_extent_cm=[e.x,e.y,e.z])
        print('PERIOD_CAR_REOPEN_PASS',car,bp_path,flush=True)
if mode=='reopen':
    (root/'Saved/period-car-verify.json').write_text(json.dumps(result,indent=2),encoding='utf-8')
print('PERIOD_CAR_COMPLETE',mode,flush=True)
