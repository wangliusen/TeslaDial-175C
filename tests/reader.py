"""Check the independent battery marker, including empty and corrupt packets."""
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import read86
from roadlog67 import fnv

def packet(values):
    body = b"L86,E," + b",".join(str(x).encode() for x in values)
    return body + b",%08x" % fnv(body)

empty = (0,)*21
never = (17,)+(0,)*20
park = (17,0,0,0,1)+(0,)*14+(4,461)
drive = (17,)+(0,)*12+(3,)+(0,)*5+(13,260)
for row in (empty,never,park,drive):
    assert read86.energy86(packet(row))==row
assert read86.energy86(packet(park)[:-1]+b"x") is None
assert read86.energy86(packet(drive[:-2]+(15,260))) is None
assert read86.energy86(packet(park[:-1])) is None
with TemporaryDirectory() as tmp:
    report=(None,)*4+(((20,),[(0,9,17)]),)
    summary=read86.describe86(Path(tmp),report,drive)
    assert "第 9 次" in summary[0] and "D 挡独立查询 3 次" in summary[1]
    assert "两项齐全" in summary[-1]
print("PASS lab8.6 energy telemetry, empty marker, interrupted output and boot matching")
