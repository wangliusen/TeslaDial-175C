"""Mag55 R5 / mm. Z=0 is the mating face of the ring and the exposed centre.
Z=2.20 is the case shoulder. The R4 thread is never rebuilt, moved, or scaled.
Python 3.12, CadQuery 2.8, trimesh 5, NumPy, SciPy, networkx, rtree.
"""
from pathlib import Path
import sys, json, math, hashlib
import cadquery as cq
import numpy as np
import trimesh as tm
from CheckThread import measure

HERE=Path(__file__).resolve().parent
REF=HERE/'R4_ref.step'
OD,ID,THICK,GLUE=55.0,45.0,1.00,0.00
PILOT_CLEAR=.10  # radial clearance per side
DEPTH=THICK+GLUE
PILOT=ID/2-PILOT_CLEAR
SEAT_R=24.50
JOINT=2.20
# Smooth rim. In axial section the 4 Bezier spans have common tangents.
# The OD starts tangent to the outside wall of the ring, then curves
# toward the housing. Only the original shoulder contacts the joint.
CROWN=3.84
LOW=1.97
RIM=[
 [(27.50,2.55),(27.50,CROWN),(26.94,CROWN)],
 [(26.94-.56*math.sqrt(.135/(CROWN-2.55)),CROWN),(26.67,3.705),(26.56,3.54)],
 [(26.14,2.91),(25.42,LOW),(24.88,LOW)],
 [(24.63,LOW),(24.50,LOW),(24.50,2.12)]]
LEAD=.12

def rev(points):
    return cq.Workplane('XZ').polyline(points).close().revolve().val()
def read(path):
    a=cq.importers.importStep(str(path)).val()
    assert a.isValid() and len(a.Solids())==1
    return a.Solids()[0]
def shelf_patch():
    # All four marks are entirely on the 1.80 mm flat, clear of both chamfers.
    return cq.Solid.makeBox(12,4.70,.40,(-6.0,16.30,1.40))

def build():
    old=read(REF)
    r=OD/2
    assert 0<LEAD<DEPTH and ID/2>=PILOT and OD==55
    assert LOW-DEPTH>=.80 and CROWN<4.1
    start=np.array([r,DEPTH])
    tangent=np.array([0.,1.])
    for span in RIM:
        a,b,end=map(np.asarray,span)
        u=a-start
        assert abs(tangent[0]*u[1]-tangent[1]*u[0])<1e-8 and np.dot(tangent,u)>0
        start,tangent=end,end-b
    assert abs(tangent[0])<1e-9 and tangent[1]>0
    # Strip only the R4 flare outboard of the Ø49 shoulder.
    blank=old.cut(rev([(SEAT_R,-1),(33,-1),(33,2.18),(SEAT_R,2.18)]))
    wall=(cq.Workplane('XZ').moveTo(SEAT_R-.1,0).lineTo(r,0).lineTo(r,DEPTH))
    for span in RIM:
        wall=wall.bezier(span,includeCurrent=True)
    flange=wall.lineTo(SEAT_R-.1,2.12).close().revolve().val()
    blank=blank.fuse(flange).clean()
    # The OD is shared. The ring is located by its bore, with no outer wall.
    groove=rev([(PILOT-LEAD,-.25),(r+1,-.25),(r+1,DEPTH),(PILOT,DEPTH),
                (PILOT,LEAD),(PILOT-LEAD,0)])
    cap=blank.cut(groove).clean()
    # Fill only the R4 digit pockets and unify coplanar faces.
    cap=cap.fuse(shelf_patch()).clean()
    ring=rev([(ID/2,0),(r,0),(r,THICK),(ID/2,THICK)])
    for part in (cap, ring):
        assert part.isValid() and len(part.Solids())==1
    return old, cap.Solids()[0], ring.Solids()[0]
def stats(a):
    b=a.BoundingBox()
    return dict(bbox_mm=[round(x,5) for x in (b.xlen,b.ylen,b.zlen)],V=round(a.Volume(),5),faces=len(a.Faces()),solids=len(a.Solids()),valid=a.isValid())
def checked_mesh(a,path):
    assert a.exportStl(str(path),tolerance=.005,angularTolerance=.049,relative=False)
    m=tm.load_mesh(path)
    print(path.name,'mesh',len(m.faces),m.is_volume,m.body_count,m.area_faces.min(),m.volume,a.Volume(),flush=True)
    assert m.is_volume and m.is_watertight and m.is_winding_consistent and m.body_count==1
    assert abs(m.volume/a.Volume()-1)<.001 and m.area_faces.min()>1e-11
    return m
def volume(a):
    return sum(s.Volume() for s in a.Solids())
def cutline(s,r):
    # Axial thickness through solid, at the positive X radius
    line=cq.Edge.makeLine((r,0,-1),(r,0,6))
    return [[round(float(p),5) for p in sorted((e.startPoint().z,e.endPoint().z))] for e in s.intersect(line).Edges()]
def export(root):
    out=root/'models'
    c=root/'check'
    for d in [out,c]: d.mkdir(exist_ok=True,parents=True)
    old,cap,ring=build()
    print('original',stats(old),'cap',stats(cap),'ring',stats(ring),flush=True)
    info={'ref_sha256':hashlib.sha256(REF.read_bytes()).hexdigest(),'cad':{},'mm':dict(od=OD,ring_id=ID,ring_t=THICK,pilot=2*PILOT,radial_clearance=PILOT_CLEAR,
          seat_depth=DEPTH,glue_extra=GLUE,recess_web_min=LOW-DEPTH,rim_from_joint=CROWN-JOINT,outer_profile=RIM)}
    asm=cq.Assembly(name='Mag55_R5')
    for name, shape, col in [('R5_Cover_D55_THREAD48',cap,(.145,.192,.232)),('Ring_55x45x1',ring,(.79,.80,.81))]:
        p=out/(name+'.step')
        shape.exportStep(str(p))
        chk=read(p)
        info['cad'][name]=stats(chk)
        assert abs(chk.Volume()-shape.Volume())<.01
        asm.add(shape,name=name,color=cq.Color(*col))
    assembly=out/'Mag55_R5_Assembly.step'
    asm.export(str(assembly))
    back=cq.importers.importStep(str(assembly)).val()
    assert back.isValid() and len(back.Solids())==2
    cap,ring=sorted(back.Solids(),key=lambda s:s.Volume(),reverse=True)
    intrusion=volume(cap.intersect(ring))
    assert intrusion<1e-6
    assert abs(cap.distance(ring)-GLUE)<1e-6
    assert abs(ring.Volume()-math.pi/4*(OD**2-ID**2)*THICK)<.0001
    assert all(abs(o-e)<1e-4 for o,e in zip(stats(cap)['bbox_mm'],[OD,OD,4.1]))
    info['assembly']={'components':2,'ring_cover_overlap_mm3':intrusion,'contact_gap_mm':round(cap.distance(ring),6),'flush_z_delta':round(cap.BoundingBox().zmin-ring.BoundingBox().zmin,6)}
    patch=shelf_patch()
    missing=volume(patch.cut(cap))
    added=volume(patch.cut(old))
    assert missing < 1e-7 and added>0
    info['unmarked_shelf']={'flat_z_mm':1.80,'recess_vol_mm3':missing,'backfilled_mm3':added}
    # Compare only the shoulder and thread, using two independent imported solids.
    clip=cq.Solid.makeCylinder(SEAT_R+.005,2.5,(0,0,2.15))
    a,b=(s.intersect(clip) for s in (old,cap))
    diff=volume(a.cut(b))+volume(b.cut(a))
    print('symmetric difference of R4 and R5 above Z2.15',diff,flush=True)
    assert diff<1e-5 and abs(volume(a)-volume(b))<1e-5
    info['R4_R5_thread_and_shoulder']={'symmetric_difference_mm3':diff,'zone_z_min':2.15,'zone_r_max':SEAT_R+.005,'R4_mm3':volume(a),'R5_mm3':volume(b)}
    info['section_at_r_mm']={str(x):cutline(cap,x) for x in [0.5,16,22.2,22.45,22.6,23.4,24.3,24.7,25.5,27.29,27.49]}
    m=checked_mesh(read(out/'R5_Cover_D55_THREAD48.step'),out/'R5_Cover_D55_THREAD48.stl')
    info['stl']={'watertight':bool(m.is_watertight),'single_volume':bool(m.is_volume),'V':round(m.volume,4),'triangles':len(m.faces)}
    u,v,diam=measure(out/'R5_Cover_D55_THREAD48.stl',JOINT)
    pitch=float(np.diff(u)[0])
    advance=float(v[0]-u[0])
    assert abs(diam-48)<.005 and abs(pitch-.80)<.004 and abs(advance-.2)<.004
    info['stl_thread']={'crest_diameter':diam,'pitch':pitch,'advance_per_90deg':advance,'right_hand':True,'engagement_section':round(float(m.bounds[1,2])-JOINT,4)}
    print(info,flush=True)
    (c/'geometry.json').write_text(json.dumps(info,indent=2))
if __name__=='__main__':
    export(Path(sys.argv[1]) if len(sys.argv)>1 else HERE.parent/'rebuild')
