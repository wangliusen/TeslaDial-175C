"""Run after Mag55R8.py. First argument is original 1.75C DXF and STP directory.
Frame profile and board transform per R4. Test only the modeled geometry.
"""
from Mag55R8 import *
from itertools import combinations
import ezdxf
from ezdxf.path import make_path
from OCP.gp import gp_Trsf
from OCP.TopLoc import TopLoc_Location
src=Path(sys.argv[1])
out=Path(sys.argv[2]) if len(sys.argv)>2 else HERE.parent/'rebuild'
FRONT=12.35
frame=ezdxf.readfile(next(src.glob('*.dxf'))).entitydb['50E']
profile=[(float(23.103283-v.x),float(FRONT-v.y+56.83748331)) for v in make_path(frame).flattening(.00003)][::-1]
housing=cq.Workplane('XZ').moveTo(*profile[0]).spline(profile[1:],includeCurrent=True).lineTo(24.15,profile[-1][1]).lineTo(24.15,profile[0][1]).close().revolve().val()
x=gp_Trsf();x.SetValues(0,0,1,0,1,0,0,0,0,1,0,FRONT-2.07)
m=cq.importers.importStep(str(next(src.glob('*.stp')))).val().moved(cq.Location(TopLoc_Location(x)))
ss=m.Solids()
assembly=cq.importers.importStep(str(out/'models/Mag55_R8_Assembly.step')).val()
assert assembly.isValid() and len(assembly.Solids())==6
bodies=sorted(assembly.Solids(),key=volume,reverse=True)
p=dict(zip(['cap','ring','coil','board','lead_1','lead_2'],[s.translate((0,0,-JOINT)) for s in bodies]))
cap=p['cap']
assert dims(p['coil'])==[30.,23.,.8] and dims(p['board'])==[18.,15.,1.9]
overlap={a+'_'+b:volume(p[a].intersect(p[b])) for a,b in combinations(p,2)}
# Check all material outside the guide against the rotated DXF.
skirt=cap.intersect(rev([(24.51,-4),(29,-4),(29,3),(24.51,3)]))
raised=skirt.intersect(cq.Solid.makeCylinder(29,3,(0,0,0)))
overlap['shoulder_frame']=volume(cap.intersect(housing))
rim_clear=raised.distance(housing)
assert rim_clear>.32
assert max(overlap.values())<1e-5
zmin=min(s.BoundingBox().zmin for s in ss)
clear={k:round(zmin-s.BoundingBox().zmax,5) for k,s in p.items()}
assert min(clear.values())>0
# A second, local check using a swept footprint. No additional thickness claimed.
local={}
for key in ['board','coil']:
    a=p[key]; b=a.BoundingBox()
    column=cq.Solid.makeBox(b.xlen,b.ylen,16,(b.xmin,b.ymin,b.zmax))
    solids=[q for q in ss if q.BoundingBox().xmin<b.xmax and q.BoundingBox().xmax>b.xmin and q.BoundingBox().ymin<b.ymax and q.BoundingBox().ymax>b.ymin]
    for q in sorted(solids,key=lambda s:s.BoundingBox().zmin):
        if key in local and q.BoundingBox().zmin>b.zmax+local[key]+.0001:break
        test=q.intersect(column)
        if len(test.Solids()):
            local[key]=round(min(local.get(key,20.),test.BoundingBox().zmin-b.zmax),5)
    assert local[key]>=clear[key]-.0001
info={'local_clearance_over_rectangular_footprint_mm':local,'conservative_stack_budget_mm':round(zmin+JOINT-FLOOR,4),'original_solids':len(ss),'axial_gap_to_vendor_step_mm':clear,'overlap_mm3':overlap,
'raised_lip_to_DXF_mm':round(rim_clear,4),'overall_mm':FRONT+JOINT,'battery_removed':True,'ignored':['Inner thread geometry not supplied, verify fit by hand','Electronics heights are estimated. Actual optical sensor and potting shape, wire routing, solder, terminals, adhesive variation, printing and service loads are unverified.']}
print(info)
(out/'check/fit.json').write_text(json.dumps(info,indent=2))

# Independent check against the 20251218 drawing. Distances are measured on
# the two different orthographic projections, along the screen-normal axis.
from ezdxf import bbox
doc=ezdxf.readfile(next(src.glob('*.dxf')))
def extent(handle):
    return bbox.extents([doc.entitydb[handle]])
def xmin(handle):return extent(handle).extmin.x
def xmax(handle):return extent(handle).extmax.x
land=xmin('299')
starts={'USB_edge':xmin('25B')-xmin('25A'),'buttons':land-max(xmax(h) for h in ['28A','28B']),
        'speaker':land-max(xmax(h) for h in ['396','397','39C','39D','39E'])}
axial={k:round(v-(CROWN-JOINT),4) for k,v in starts.items()}
assert min(axial.values())>.45
dims={'original_height':round(xmin('29C')-xmin('278'),4),'seam_to_face':round(land-xmin('278'),4),
      'seam_diameter':round(xmax('2C9')-xmin('2C9'),4),'new_height':round(land-xmin('278')+JOINT,4)}
assert dims['original_height']==15.05 and dims['seam_to_face']==FRONT and dims['seam_diameter']==49.4
(out/'check/drawing.json').write_text(json.dumps(dict(reference='1.75C / 20251218 DXF orthographic views',
  measured_mm=dims,rim_above_seam_mm=round(CROWN-JOINT,4),axial_distances_from_rim_mm=axial,
  scope='Nominal projection only. Does not assess access to the flap, cable boot or travel of moving parts.'),indent=2))
print(dims,axial)
