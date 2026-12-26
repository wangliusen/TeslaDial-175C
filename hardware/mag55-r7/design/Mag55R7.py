"""Mag55 R7 • W23 x L30.  Millimetres, Z=0 is the outside face of R6.
The only printable part is R7_Cover. Board, coil, example leads and ring are fit references.
Run with python Mag55R7.py [destination]. Requires CadQuery 2.8 & trimesh 5.
"""
from pathlib import Path
import json,math,hashlib,sys
import numpy as np
import cadquery as cq
import trimesh as tm
from itertools import combinations

HERE=Path(__file__).resolve().parent
NAME='R7_Cover_D55_Coil23x30'
JOINT=2.20
TOP=4.10
CROWN=3.84
FLAT=1.80
FLOOR=1.00
RECESS=.20
TOOL=21.50
W,L=23.,30.
MARGIN=.40
ADH1,ADH2=.10,.15
COIL_Z=.80
PCB_W,PCB_L,PCB_Z=15.,18.,1.90
LAND=FLOOR+ADH1
BRD=LAND+COIL_Z+ADH2
def read(p):
    s=cq.importers.importStep(str(p)).val()
    assert len(s.Solids())==1 and s.isValid()
    return s.Solids()[0]
def volume(s): return sum(p.Volume() for p in s.Solids())
def diff(a,b): return volume(a.cut(b))+volume(b.cut(a))
def dims(s):
    b=s.BoundingBox()
    return [round(v,5) for v in (b.xlen,b.ylen,b.zlen)]
def rev(points):
    return cq.Workplane('XZ').polyline(points).close().revolve().val()
def rect(length,width,z0,z1,r=0,x=0,y=0):
    b=cq.Workplane('XY').box(length,width,z1-z0,centered=(True,True,False))
    if r:b=b.edges('|Z').fillet(r)
    return b.val().translate((x,y,z0))
def readhash(f):return hashlib.sha256(f.read_bytes()).hexdigest()
def cover(r6):
    # Restore material in the entire former circular pocket AND old narrow wire slot.
    # The disk lies within the R6 flat and overlaps the solid below both floors.
    rebuilt=r6.fuse(cq.Solid.makeCylinder(TOOL,FLAT-.64,(0,0,.64))).clean()
    base=rect(L+2*MARGIN,W+2*MARGIN,FLOOR,3,.60)
    neck=rect(7.0,18.4,FLOOR,3,2.50,-16.30)
    blank=base.fuse(neck).clean().Solids()[0]
    corners=[e for e in blank.Edges() if abs(e.Center().x+15.4)<1e-5 and
             abs(abs(e.Center().y)-9.2)<1e-5 and e.BoundingBox().zlen>1]
    assert len(corners)==2
    blank=blank.fillet(.60,corners)
    s=rebuilt.cut(blank).clean().Solids()[0]
    edges=[e for e in s.Edges() if e.BoundingBox().zlen<1e-5 and
           abs(e.Center().z-FLAT)<1e-5 and e.BoundingBox().xlen<35]
    assert len(edges)>=12
    s=s.chamfer(.16,None,edges).clean()
    # Only the conductor transition below the coil is relieved.
    lead=rect(10.80,17.60,FLOOR-RECESS,1.38,1.85,-13.20)
    assert volume(lead.translate((0,0,.30)).cut(blank))<1e-6
    result=s.cut(lead).clean()
    assert len(result.Solids())==1 and result.isValid()
    return result.Solids()[0]
def wire(sign):
    # One possible return path, not a measured bend, wire diameter or solder point.
    # Round bends and tangent transitions. The form goes round the short edge.
    z0=LAND-.100;z1=BRD+PCB_Z-.45
    x0=-10.2 if sign>0 else -13.15
    y=5.1 if sign>0 else -6.3
    end=sign*1.5
    x=-16.1
    half=(z1-z0)/2
    v=cq.Vector
    a=v(x0,y,z0);b=v(x,y,z0);d=v(x,y,z1);e=v(-9.,end,z1)
    edges=[cq.Edge.makeLine(a,b),cq.Edge.makeThreePointArc(b,v(x-half,y,z0+half),d),
           cq.Edge.makeBezier([d,v(-13.2,y,z1),v(-12.1,end,z1),e])]
    path=cq.Wire.assembleEdges(edges)
    s=cq.Workplane('YZ',origin=a.toTuple()).circle(.1).sweep(path,isFrenet=False).val()
    assert s.isValid() and len(s.Solids())==1
    return s.Solids()[0]
def points(s,x,y):
    beam=cq.Edge.makeLine((x,y,-.4),(x,y,6))
    return [[round(t,5) for t in sorted([e.startPoint().z,e.endPoint().z])] for e in s.intersect(beam).Edges()]
def build(root):
    model=root/'models'; check=root/'check'
    for p in [model,check]: p.mkdir(exist_ok=True,parents=True)
    ref=HERE/'R6_ref.step';source=readhash(ref)
    assert source=='7e34f36c91a68095cce527137f5ef952cd6fe3ab9e50a339dd99c5f3cbdee943'
    r6=read(ref)
    s=cover(r6)
    s.exportStep(str(model/(NAME+'.step')))
    cap=read(model/(NAME+'.step'))
    ring=read(HERE/'Ring_ref.step')
    exact_dims=dims(cap)
    assert exact_dims==[55.,55.,4.1] and abs(volume(cap)-volume(s))<.0001
    window=cq.Solid.makeCylinder(TOOL,FLAT-.64,(0,0,.64))
    delta=diff(cap.cut(window).clean(),r6.cut(window).clean())
    assert delta<1e-6
    collar=rev([(22.40,JOINT),(23.30,JOINT),(23.30,3.90),(23.1,TOP),(22.52,TOP),(22.4,3.98)])
    neckdiff=diff(cap.intersect(cq.Solid.makeCylinder(24.15,3,(0,0,JOINT))),collar)
    assert neckdiff<1.e-6
    land=[f for f in cap.Faces() if f.geomType()=='PLANE' and abs(f.Center().z-JOINT)<1e-5]
    assert len(land)==1 and abs(land[0].Area()-math.pi*(24.5**2-23.3**2))<1e-5
    # Check full sharp-corner gauge, not just the radiused visual placeholder.
    gauge=rect(L,W,FLOOR,6)
    wall=cap.intersect(cq.Solid.makeCylinder(22.17,3,(0,0,FLOOR+.001)))
    clear=wall.distance(gauge)
    assert clear>.31 and volume(gauge.intersect(cap))<1e-6
    for x in [-.20,.20]:
        for y in [-.20,.20]:
            assert volume(cap.intersect(gauge.translate((x,y,0))))<1e-6
    # No residual old pocket, floor, wire or ring errors in the sampled sections.
    samples=[(0,0,1.),(15.34,0,1.),(15.70,0,1.80),(0,11.85,1.),(0,12.2,1.8),(0,-13.2,1.8),
             (-13.2,8.71,.8),(-13.2,-8.71,.8),(-18.4,0,.8),(-19.67,0,1.),(-20.35,0,1.8),
             (-9.2,6,.8),(-7.5,0,1.),(15.,11.5,1.),(-15.,-11.5,1.)]
    depths={}
    for x,y,z in samples:
        depths[str((x,y))]=points(cap,x,y)
        assert depths[str((x,y))]==[[0,z]],(x,y,z,depths)
    coil=rect(L,W,LAND,LAND+COIL_Z,3.10)
    pcb=rect(PCB_L,PCB_W,BRD,BRD+PCB_Z)
    parts={'R7_Cover':cap,'Ring_55x45x1':ring,'RX_Coil_23x30_envelope':coil,'RX_PCB_15x18_envelope':pcb,
           'Lead_A_example':wire(1),'Lead_B_example':wire(-1)}
    colors=[(.135,.17,.20),(.76,.78,.81),(.245,.212,.18),(.06,.39,.27),(.91,.47,.18),(.91,.47,.18)]
    asm=cq.Assembly(name='Mag55_R7')
    for (name,part),col in zip(parts.items(),colors): asm.add(part,name=name,color=cq.Color(*col))
    asmfile=model/'Mag55_R7_Assembly.step';asm.export(str(asmfile))
    reread=cq.importers.importStep(str(asmfile)).val()
    assert reread.isValid() and len(reread.Solids())==len(parts)
    matches=sorted(reread.Solids(),key=volume,reverse=True)
    for a,b in zip(matches,sorted(parts.values(),key=volume,reverse=True)):
        assert abs(volume(a)-volume(b))<1e-4
    pairs={}
    for a,b in combinations(parts,2):
        u=parts[a];v=parts[b]
        d=u.distance(v);vint=volume(u.intersect(v))
        assert vint<1e-6,(a,b,vint)
        pairs[a+' / '+b]=dict(min_gap_mm=round(d,5),intersection_mm3=round(vint,8))
    assert all(abs(coil.distance(parts[n]))<1e-6 for n in ('Lead_A_example','Lead_B_example'))
    assert abs(cap.distance(coil)-ADH1)<1e-6 and abs(coil.distance(pcb)-ADH2)<1e-6
    assert abs(cap.distance(ring))<1e-6 and abs(ring.BoundingBox().zmin)<1e-6
    meshfile=model/(NAME+'.stl')
    assert cap.exportStl(str(meshfile),tolerance=.004,angularTolerance=.040,relative=False)
    mesh=tm.load_mesh(meshfile)
    assert mesh.body_count==1 and mesh.is_volume and mesh.is_watertight and mesh.is_winding_consistent
    assert mesh.area_faces.min()>1e-11 and abs(mesh.volume/cap.Volume()-1)<.0005
    data={'R6_sha256':source,'cover':{'dims_mm':exact_dims,'step_valid':cap.isValid(),'solids':len(cap.Solids()),
          'volume_mm3':volume(cap),'outer_geometry_delta_mm3':delta,'guide_vs_ideal_delta_mm3':neckdiff,
          'pocket_mm':[23.8,30.8,.8],'entry_chamfer_mm':.16,'corner_R_mm':.60,
          'coil_exit_width_mm':18.4,'wire_relief_mm':[17.6,10.8,.20],'wall_samples_xyz_mm':depths,
          'square_corner_gauge_min_wall_clearance_mm':round(clear,5),'square_gauge_axial_insertion_clear':True,'square_gauge_simultaneous_xy_offsets_checked_mm':[-.20,.20]},
          'STL':{'watertight':True,'connected':1,'consistent_winding':True,'triangles':len(mesh.faces),
          'extents_mm':mesh.extents.round(4).tolist(),'volume_mm3':float(mesh.volume)},
          'reference_parts':{'brep_verified':True,'count':len(parts),'coil_mm':dims(coil),'receiver_mm':dims(pcb),
          'adhesives_mm':[ADH1,ADH2],'illustration_only':['wire bends and 0.20 mm wire diameter','coil corner radii','board envelope and thickness']},
          'nominal_fit':pairs}
    (check/'geometry.json').write_text(json.dumps(data,indent=2))
    print(data['cover'],data['STL'],pairs,flush=True)
    return parts
if __name__=='__main__':build(Path(sys.argv[1]) if len(sys.argv)>1 else HERE.parent/'rebuild')
