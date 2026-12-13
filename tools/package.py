"""Merge and verify the ESP-IDF images. Never opens a serial device."""
from pathlib import Path
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys

build = Path(sys.argv[1] if len(sys.argv)>1 else 'build').resolve()
dest = Path(sys.argv[2] if len(sys.argv)>2 else 'release').resolve()
checks = dest / 'verification'
checks.mkdir(parents=True, exist_ok=True)
full_only = '--full-only' in sys.argv[3:]
tool = [sys.executable, '-m', 'esptool', '--chip', 'esp32s3']
def run(*cmd):
    return subprocess.run(tool+list(cmd), cwd=build, text=True,
                          capture_output=True, check=True).stdout
def check(value, desc):
    if not value:
        raise RuntimeError('Invalid '+desc)

project = json.loads((build/'project_description.json').read_text())
version = project['project_version']
check(project['project_name'] == 'TeslaDial175C' and project['target'] == 'esp32s3', 'project')
check(re.fullmatch(r'\d+\.\d+\.\d+', version), 'version')
prefix = f'TeslaDial-175C-v{version}'
app = build/'TeslaDial175C.bin'
boot = build/'bootloader/bootloader.bin'
parts = build/'partition_table/partition-table.bin'
for name, file in (('application',app),('bootloader',boot)):
    report=run('image_info','--version','2',str(file))
    check('ESP32-S3' in report and '32MB' in report and report.count('(valid)')>=2, name+' header or SHA')
    if name=='application':
        check('TeslaDial175C' in report and version in report, 'application version')
    (checks/(name+'.txt')).write_text(report)

data=parts.read_bytes()
for i,expected in enumerate([(1,2,0x9000,0x6000,b'nvs'),(1,1,0xf000,0x1000,b'phy_init'),(0,0,0x10000,0x800000,b'factory')]):
    magic,t,sub,off,n,label,flags=struct.unpack_from('<HBBII16sI',data,i*32)
    check(magic==0x50aa and (t,sub,off,n,label.rstrip(b'\0'))==expected, 'partition '+str(i))
check(boot.stat().st_size<=0x8000 and app.stat().st_size<=0x800000, 'partition fit')
merged=dest/(prefix+'-full-0x0.bin')
run('merge_bin','-o',str(merged),'@flash_args')
raw=merged.read_bytes()
for offset,file in [(0,boot),(0x8000,parts),(0x10000,app)]:
    check(raw[offset:offset+file.stat().st_size]==file.read_bytes(), file.name+' offset')
check(raw[0x9000:0x10000]==bytes([255])*0x7000,'NVS padding')
check(len(raw)==app.stat().st_size+0x10000,'image length')
images = [merged]
if not full_only:
    (dest/'upgrade').mkdir(exist_ok=True)
    upgrade=dest/'upgrade'/(prefix+'-app-0x10000.bin')
    shutil.copyfile(app,upgrade)
    images.append(upgrade)
digest=lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
(dest/'SHA256SUMS.txt').write_text(''.join(f'{digest(f)}  {f.relative_to(dest)}\n' for f in images))
print('Verified bootloader, partition table, NVS padding and app offsets')
for f in images:
    print(f.name, f.stat().st_size, digest(f))
