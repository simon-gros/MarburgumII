"""Build the two production-fit GLBs from preserved, hub-local five-part source meshes."""
import bpy, hashlib, json, sys
from pathlib import Path
from mathutils import Vector
origin=Path(sys.argv[sys.argv.index('--')+1]); sink=Path(sys.argv[sys.argv.index('--')+2]); out=sink/'SourceArt/Vehicles/Maribor1990s/drivable'
for car,shift in [('cimos_diana',.01),('fiat_punto_176',0.)]:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    source=origin/'meshes'/(car+'.glb'); info=json.loads((origin/(car+'.json')).read_text())
    assert hashlib.sha256(source.read_bytes()).hexdigest()==info['sha256']
    bpy.ops.import_scene.gltf(filepath=str(source))
    parts={o.name:o for o in bpy.context.scene.objects if o.type=='MESH'}
    assert set(parts)=={'Body','Wheel_FL','Wheel_FR','Wheel_RL','Wheel_RR'}
    assert all(o.location.length<1e-5 and o.rotation_euler.to_quaternion().angle<1e-5 and o.scale==Vector((1,1,1)) for o in parts.values())
    for v in parts['Body'].data.vertices:v.co+=Vector((shift,0,.026))
    dest=out/car;dest.mkdir(exist_ok=False,parents=True)
    path=dest/(car+'_production_parts.glb')
    bpy.ops.export_scene.gltf(filepath=str(path),export_format='GLB',export_materials='EXPORT')
    record=dict(source_local_glb_sha256=info['sha256'],source_assembled_glb_sha256=info['assembled_sha256'],sha256=hashlib.sha256(path.read_bytes()).hexdigest(),body_translation_cm=[shift*100,0,2.6],source_ue_hubs_cm=info['ue_component_offsets_cm'])
    (dest/'fit.json').write_text(json.dumps(record,indent=2)+chr(10),encoding='utf-8')
    print('PRODUCTION_FIT_GLTF',car,record['sha256'],flush=True)
