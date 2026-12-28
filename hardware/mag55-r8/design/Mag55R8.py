"""Mag55 R8. R7 rectangular wireless receiver cover with local sensor relief.
Units mm. Print +Z up. Sensor is at +X, original coil lead opening at -X.
Use Python 3.12, CadQuery 2.8, trimesh 5. The fit gauges are assumptions.
"""
from pathlib import Path
from itertools import combinations
import json, math, hashlib, sys
import cadquery as cq
import numpy as np
import trimesh as tm
HERE=Path(__file__).resolve().parent
NAME='R8_Cover_D55_Coil23x30_ALS'
JOINT,TOP,CROWN,FLAT,FLOOR=2.20,4.10,3.84,1.80,1.00
HALF_ANGLE=24.0
SHELF=1.96
TROUGH=1.16
START=16.50
END_RADIUS=.70
def read(p):
    s=cq.importers.importStep(str(p)).val()
    assert s.isValid() and len(s.Solids())==1
    return s.Solids()[0]
def volume(s):return sum(i.Volume() for i in s.Solids())
def diff(a,b):return volume(a.cut(b))+volume(b.cut(a))
def dims(s):
    b=s.BoundingBox()
    return [round(v,5) for v in (b.xlen,b.ylen,b.zlen)]
def rect(length,width,z0,z1,r=0,x=0,y=0):
    b=cq.Workplane('XY').box(length,width,z1-z0,centered=(True,True,False))
    if r:b=b.edges('|Z').fillet(r)
    return b.val().translate((x,y,z0))
def rev(points):return cq.Workplane('XZ').polyline(points).close().revolve().val()
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def height(s,x,y=0):
    line=cq.Edge.makeLine((x,y,-.5),(x,y,6))
    edges=s.intersect(line).Edges()
    return sorted([[round(v,5) for v in sorted([e.startPoint().z,e.endPoint().z])] for e in edges])
def sector(x,angle,zmin):
    slope=math.tan(math.radians(angle))
    return cq.Workplane("XY",origin=(0,0,zmin)).polyline([(x,-x*slope),(29,-29*slope),(29,29*slope),(x,x*slope)]).close().extrude(5.5)
def tool():
    prism=sector(START,HALF_ANGLE,.5).edges("|Z and <X").fillet(1.60).val()
    # 45 degree ramp to the minimum 0.96 mm web above the adhesive ring.
    # Run out into the inside of the curved lip, leave the outer arc intact.
    profile=[(0,TROUGH),(21.60,TROUGH),(22.40,SHELF),(25.50,SHELF),(26.2,SHELF+1.4),(26.2,5),(0,5)]
    cutter=rev(profile).rotate((0,0,0),(0,0,1),90)
    return cutter.intersect(prism).clean().Solids()[0]
def make_cover(old):
    part=old.cut(tool()).clean().Solids()[0]
    ends=[e for e in part.Edges() if abs(e.Center().z-TOP)<.001 and e.geomType()=='LINE' and e.Center().x>19 and abs(e.Length()-.58)<.01]
    assert len(ends)==2
    part=part.fillet(END_RADIUS,ends).clean().Solids()[0]
    mouth=[e for e in part.Edges() if abs(e.Center().z-FLAT)<.001 and abs(e.Center().x-START)<.001 and e.geomType()=='LINE' and e.Length()>10]
    assert len(mouth)==1
    shaped=part.chamfer(.16,None,mouth).clean()
    assert shaped.isValid() and len(shaped.Solids())==1
    return shaped.Solids()[0]
def gauges():
    # The petal follows the existing frame. Dimensions bound a hypothetical
    # bead and cable bundle. The photographed glue height is not known.
    bead=rev([(20.85,2.2),(25.10,2.2),(25.10,5.2),(20.85,5.2)]).intersect(rect(10,16,2,6,0,23))
    wires=rect(4,8,1.50,5.2,0,19.1)
    return {'rim_bead_width16':bead,'wires_width8':wires}
def test_fit(old,cap):
    out={}
    for name,item in gauges().items():
        assert item.isValid() and len(item.Solids())==1
        before=volume(item.intersect(old))
        assert before>0
        trial=[]
        for deg in (0,-1,1):
            test=item.rotate((0,0,0),(0,0,1),deg)
            gap=cap.distance(test)
            assert gap>.05 and volume(test.intersect(cap))<1.e-6
            trial.append((deg,round(gap,5)))
        out[name]=dict(overlap_R7_mm3=round(before,4),overlap_R8_mm3=0,angles_deg_min_gaps_mm=trial)
    return out
def build(root):
    out=root/'models'; checks=root/'check'
    for d in (out,checks):d.mkdir(exist_ok=True,parents=True)
    ref=HERE/'R7_ref.step'; asm=HERE/'R7_assembly_ref.step'
    assert sha(ref)=='33e2b2e0e96b16d866bffc442cc1bca7d95ca18f9f9ccf86f601e3fd132c8e35'
    assert sha(asm)=='b0809ab40181c5b8cc3114303f06c375bb73bfa5144fa8d4ac0cd29215796e3c'
    old=read(ref)
    s=make_cover(old)
    s.exportStep(str(out/(NAME+'.step')))
    cap=read(out/(NAME+'.step'))
    exact=dims(cap)
    assert exact==[55.,55.,4.1] and abs(volume(cap)-volume(s))<.0002
    print('STEP',exact,volume(cap),flush=True)
    # Broad, independent exclusion test. Everything below Z1.08, inside X16.20,
    # beyond radius 26.10, or beyond +/-27 degrees must be unchanged.
    mask=sector(16.2,27,1.08).val().intersect(cq.Solid.makeCylinder(26.1,5,(0,0,1.08)))
    delta=diff(cap.cut(mask).clean(),old.cut(mask).clean())
    added=volume(cap.cut(old))
    print('outside-mask change / additions',delta,added,flush=True)
    assert max(delta,added)<1.e-5
    seat=[f for f in cap.Faces() if f.geomType()=='PLANE' and abs(f.Center().z-JOINT)<1e-5]
    land_fraction=sum(e.Area() for e in seat)/(math.pi*(24.5**2-23.3**2))
    assert abs(land_fraction-(1-HALF_ANGLE/180))<.00001
    print('remaining land',land_fraction,flush=True)
    heights={}
    for x,lo,hi in [(0,0,1.),(-18.4,0,.8),(-12.1,0,.8),(-19.67,0,1.),(15.25,0,1.),(16,0,1.8),
                     (17.,0,TROUGH),(21.5,0,TROUGH),(22.,0,1.56),(22.7,1,SHELF),(23.,1,SHELF),
                     (24.3,1,SHELF),(25.45,1,SHELF)]:
        a=height(cap,x);assert a==[[lo,hi]],(x,a)
        heights[str(x)]=a
    for y in [0,6,8,9,10,12]:
        x=math.sqrt(22.85**2-y*y)
        assert height(cap,x,y)==[[1.,SHELF if y<=9 else TOP]]
    for angle in [0.0,15.,21.,23.,23.8]:
        for r in [22.41,22.9,23.5,24.,25.,25.45]:
            a=math.radians(angle)
            z=height(cap,r*math.cos(a),r*math.sin(a))
            assert z==[[1,SHELF]],(angle,r,z)
    assumptions=test_fit(old,cap)
    print('test fixtures',assumptions,flush=True)
    refs=sorted(cq.importers.importStep(str(asm)).val().Solids(),key=volume,reverse=True)
    assert len(refs)==6 and diff(refs[0],old)<1.e-6
    parts=dict(zip(['R8_Cover','Ring_55x45x1','RX_Coil_23x30_envelope','RX_PCB_15x18_envelope','Lead_A_example','Lead_B_example'],[cap]+refs[1:]))
    colors=[(.135,.17,.20),(.76,.78,.81),(.245,.212,.18),(.06,.39,.27),(.91,.47,.18),(.91,.47,.18)]
    assy=cq.Assembly(name='Mag55_R8')
    for (name,part),col in zip(parts.items(),colors): assy.add(part,name=name,color=cq.Color(*col))
    asmfile=out/'Mag55_R8_Assembly.step';assy.export(str(asmfile))
    reread=cq.importers.importStep(str(asmfile)).val()
    assert reread.isValid() and len(reread.Solids())==6
    matches=sorted(reread.Solids(),key=volume,reverse=True)
    assert all(abs(volume(a)-volume(b))<.0001 for a,b in zip(matches,sorted(parts.values(),key=volume,reverse=True)))
    pairs={}
    for a,b in combinations(parts,2):
        d=parts[a].distance(parts[b]);vi=volume(parts[a].intersect(parts[b]))
        assert vi<1.e-6
        pairs[a+' / '+b]=dict(min_gap_mm=round(d,4),intersection_mm3=round(vi,8))
    assert abs(cap.distance(refs[2])-.10)<.00001 and abs(refs[2].distance(refs[3])-.15)<.00001
    assert cap.distance(refs[1])<1.e-6
    gauge=rect(30,23,FLOOR,6)
    wall=cap.intersect(cq.Solid.makeCylinder(22.17,3,(0,0,FLOOR+.001)))
    clearance=wall.distance(gauge)
    assert clearance>.31
    for x in [-.20,0,.20]:
        for y in [-.20,0,.20]:
            assert volume(cap.intersect(gauge.translate((x,y,0))))<1.e-6
    meshfile=out/(NAME+'.stl')
    assert cap.exportStl(str(meshfile),tolerance=.004,angularTolerance=.040,relative=False)
    mesh=tm.load_mesh(meshfile)
    print('mesh',mesh,mesh.body_count,mesh.is_volume,mesh.is_watertight,mesh.is_winding_consistent,mesh.area_faces.min(),flush=True)
    assert mesh.body_count==1 and mesh.is_volume and mesh.is_watertight and mesh.is_winding_consistent
    assert mesh.area_faces.min()>1e-11 and abs(mesh.volume/volume(cap)-1)<.0005
    chord=2*22.4*math.sin(math.radians(HALF_ANGLE))
    data=dict(R7_cover_sha256=sha(ref),R7_assembly_sha256=sha(asm),
        cover=dict(dims_mm=exact,step_valid=cap.isValid(),solids=1,volume_mm3=volume(cap),
            removed_mm3=volume(old)-volume(cap),added_mm3=added,outside_exclusion_delta_mm3=delta,
            pocket_mm=[23.8,30.8,.8],opening_deg=2*HALF_ANGLE,guide_chord_at_inner_wall_mm=round(chord,5),
            location='+X, opposite the wide -X wire exit',remaining_flat_land_fraction=round(land_fraction,6),
            height_from_back_surface_mm=SHELF,guide_height_removed_mm=round(TOP-SHELF,4),
            local_depth_below_seam_mm=round(JOINT-SHELF,4),local_web_above_ring_mm=round(SHELF-1.,4),
            wire_floor_mm=TROUGH,wire_depth_mm=round(FLAT-TROUGH,3),end_radius_mm=END_RADIUS,
            clearance_to_nominal_sharp_coil_mm=round(clearance,5),samples_at_y0_mm=heights),
        STL=dict(watertight=True,connected=1,consistent_winding=True,triangles=len(mesh.faces),volume_mm3=float(mesh.volume),
                 dims_mm=mesh.extents.round(5).tolist()),nominal_fit=pairs,assumed_gauges=assumptions,
        exclusion={'x_min':16.20,'half_angle_deg':27,'radius_max':26.1,'z_min':1.08},
        scope='CAD test only. Fit fixtures with estimated potting and wire clearance. No sensor height measurements or physical trial.')
    (checks/'geometry.json').write_text(json.dumps(data,indent=2))
    return parts
if __name__=='__main__':build(Path(sys.argv[1]) if len(sys.argv)>1 else HERE.parent/'rebuild')
