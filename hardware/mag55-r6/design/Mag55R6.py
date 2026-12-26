"""R6, direct-fit bonded back. All lengths in mm. Z=0 at exposed face.
Python 3.12, CadQuery 2.8, trimesh 5, numpy, scipy, networkx, rtree, ezdxf.
"""
import json, sys, hashlib, math
from pathlib import Path
import cadquery as cq
import numpy as np
import trimesh as tm

HERE=Path(__file__).resolve().parent
JOINT=2.2
TOP=4.1
CROWN=3.84
ROOT=23.552
RADIUS=23.30
INNER=22.40
LEAD=.20
SEAT=24.50
LIMIT=24.15
NAME='R6_Cover_D55_Slip46p6'
def read(p):
    a=cq.importers.importStep(str(p)).val()
    assert a.isValid() and len(a.Solids())==1
    return a.Solids()[0]
def rev(points):
    return cq.Workplane('XZ').polyline(points).close().revolve().val()
def volume(shape):
    return sum(x.Volume() for x in shape.Solids())
def dims(s):
    b=s.BoundingBox()
    return [round(v,5) for v in (b.xlen,b.ylen,b.zlen)]
def diff(x,y):
    return volume(x.cut(y))+volume(y.cut(x))
def build(root):
    out=root/'models'
    checks=root/'check'
    for d in (out,checks):d.mkdir(exist_ok=True,parents=True)
    ref=HERE/'R5_ref.step'
    r5=read(ref)
    assert INNER+.80<=RADIUS<=ROOT-.20
    assert RADIUS-LEAD>INNER+.12+.50
    # Bore-side shoulder, coil pocket, wire relief, skirt and back are untouched.
    cutter=rev([(RADIUS,JOINT),(LIMIT,JOINT),(LIMIT,TOP+1),
                (RADIUS-LEAD,TOP+1),(RADIUS-LEAD,TOP),(RADIUS,TOP-LEAD)])
    new=r5.cut(cutter).clean()
    assert new.isValid() and len(new.Solids())==1
    new.Solids()[0].exportStep(str(out/(NAME+'.step')))
    cap=read(out/(NAME+'.step'))
    ring=read(HERE/'Ring_ref.step')
    (out/'Ring_55x45x1.step').write_bytes((HERE/'Ring_ref.step').read_bytes())
    assert dims(cap)==[55.,55.,4.1] and dims(ring)==[55.,55.,1.]
    assert abs(volume(new)-volume(cap))<.001
    # Independent analytic check. Entire neck above the mating land must be a
    # surface of revolution, including the original inner lead and new outer lead.
    zone=cq.Solid.makeCylinder(LIMIT,3,(0,0,JOINT))
    ideal=rev([(INNER,JOINT),(RADIUS,JOINT),(RADIUS,TOP-LEAD),
        (RADIUS-LEAD,TOP),(INNER+.12,TOP),(INNER,TOP-.12)])
    neck=cap.intersect(zone)
    dev=diff(neck,ideal)
    assert dev<1e-6
    assert all(f.geomType() in ('CYLINDER','PLANE','CONE') for f in neck.Faces())
    # No edits below the mating face or outside the previous thread envelope.
    base=r5.cut(zone).clean()
    delta=diff(base,cap.cut(zone).clean())
    assert delta<1e-5
    assert abs(volume(base)+volume(ideal)-volume(cap))<.001
    land=[f for f in cap.Faces() if f.geomType()=='PLANE' and abs(f.Center().z-JOINT)<1e-5]
    assert len(land)==1 and abs(land[0].Area()-math.pi*(SEAT**2-RADIUS**2))<1e-5
    # Check the axial insertion envelope against the former thread root. This
    # envelope is a reference only: the vendor STEP does not model the female thread.
    limit=rev([(ROOT,JOINT),(LIMIT,JOINT),(LIMIT,TOP+3),(ROOT,TOP+3)])
    assert volume(cap.intersect(limit))<1e-6
    assert (limit.distance(neck)>ROOT-RADIUS-1e-5)
    asm=cq.Assembly(name='Mag55_R6')
    asm.add(cap,name='R6_smooth_cover',color=cq.Color(.14,.175,.21))
    asm.add(ring,name='Ring_55x45x1',color=cq.Color(.76,.78,.81))
    ap=out/'Mag55_R6_Assembly.step';asm.export(str(ap))
    asm=cq.importers.importStep(str(ap)).val()
    assert asm.isValid() and len(asm.Solids())==2
    cover2,ring2=sorted(asm.Solids(),key=lambda x:x.Volume(),reverse=True)
    assert diff(cap,cover2)<1e-6 and diff(ring,ring2)<1e-6
    overlap=volume(cover2.intersect(ring2))
    assert overlap<1e-6 and cover2.distance(ring2)<1e-6
    assert abs(cover2.BoundingBox().zmin-ring2.BoundingBox().zmin)<1e-5
    cad_size=dims(cap)
    stl=out/(NAME+'.stl')
    assert cap.exportStl(str(stl),tolerance=.004,angularTolerance=.04,relative=False)
    m=tm.load_mesh(stl)
    assert m.is_watertight and m.is_volume and m.is_winding_consistent and m.body_count==1
    assert m.area_faces.min()>1e-11 and abs(m.volume/cap.Volume()-1)<.0005
    rr=np.linalg.norm(m.vertices[:,:2],axis=1); zz=m.vertices[:,2]
    s=(rr<LIMIT)&(zz>JOINT+.001)
    assert abs(rr[s].max()-RADIUS)<1e-4 and abs(rr[s].min()-INNER)<1e-4
    measurements={}
    for z in [2.25,2.7,3.,3.5,3.89,4.,4.075]:
        xy=tm.intersections.mesh_plane(m,[0.,0.,1.],[0.,0.,z]).reshape(-1,3)
        r=np.linalg.norm(xy[:,:2],axis=1);r=r[r<LIMIT]
        expected=RADIUS-max(0,z-TOP+LEAD)
        assert abs(max(r)-expected)<.002
        measurements[str(z)]=round(float(max(r)*2),4)
    doc={'source_sha256':hashlib.sha256(ref.read_bytes()).hexdigest(),'step':{'xyz_mm':cad_size,
        'volume_mm3':cap.Volume(),'solids':len(cap.Solids()),'removed_mm3':r5.Volume()-cap.Volume()},
        'nominal_mm':dict(guide_od=2*RADIUS,guide_id=2*INNER,wall=round(RADIUS-INNER,2),
            height=round(TOP-JOINT,2),entry_chamfer=LEAD,annular_land_width=round(SEAT-RADIUS,2),
            previous_root=2*ROOT,radial_relief_vs_root=round(ROOT-RADIUS,3)),
        'checks':{'neck_vs_smooth_revolution_delta_mm3':dev,'unchanged_geometry_delta_mm3':delta,
            'ring_intersection_mm3':overlap,'back_flush':True,'assembly_parts':len(asm.Solids()),
            'guide_faces':sorted(set(f.geomType() for f in neck.Faces()))},
        'mesh':dict(watertight=True,consistent=True,connected=1,faces=len(m.faces),
            volume_mm3=float(m.volume),bbox=m.extents.round(4).tolist(),guide_od_by_z_mm=measurements),
        'scope':'Root diameter is from R5, not a measurement of the mating bore. Verify fit without adhesive.'}
    (checks/'geometry.json').write_text(json.dumps(doc,indent=2))
    print(json.dumps(doc,indent=2))
if __name__=='__main__':build(Path(sys.argv[1]) if len(sys.argv)>1 else HERE.parent/'rebuild')
