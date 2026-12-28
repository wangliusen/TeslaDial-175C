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

import light89
sample = "ALS89 lux10=664 base=37 manual=76 panel=42 errors=0"
status = light89.describe(sample)
assert "66.4 lx" in status and "基准 37%" in status and "手动 76%" in status and "屏幕 42%" in status
assert "暂无" in light89.describe("ALS89 lux10=-1 base=0 manual=76 panel=76 errors=2")
assert "0.0 lx" in light89.describe(sample.replace("=664", "=0"))
for bad in ("", "TD80 tick_x10=600", sample[:-1], sample.replace("panel=42", "panel=105")):
    assert light89.describe(bad) is None
for version in (86,87,88,89):
    read = read86.Read()
    for fragment in (b'', b'partial', sample.encode(), packet(park), b'L67,H,0', b'TD1,H,1,2,broken'):
        assert read.add(fragment) is None
    assert read.version is None and read.pending is None
    body = f"TD1,H,1,100,100,-50,1,{version},0,0,100000".encode()
    read.add(body + b",%08x" % fnv(body))
    read.add(packet(park))
    assert read.version == version and read.pending == park
print("PASS lab8.9 sensor output, partial startup lines and backward-compatible energy reader")
