"""Package a self-contained web preview using the project's existing screen assets."""
from pathlib import Path
import base64, json, re, sys, subprocess, tempfile

here = Path(__file__).resolve().parent
ref = here.parent
dest = Path(sys.argv[1]) if len(sys.argv)>1 else here / 'index.html'
dest.parent.mkdir(parents=True,exist_ok=True)
def src(path):
    return (here/path).read_text(encoding='utf8')
def b64(data):
    return base64.b64encode(data).decode('ascii')
# Use the exact 4-bit masks and label metrics from the display renderer.
meta, raw=(ref/'main/glyphs.inc').read_text().split('static constexpr uint8_t pixels[] = {')
atlas=bytes(int(x) for x in re.findall('[0-9]+',raw))
glyphs={}
for row in re.findall(r'\{([0-9,-]+)\}',meta):
    key, start, w, h, x, y, advance=map(int,row.split(','))
    size, code=divmod(key,65536)
    ch=chr(code)
    if (size==18 and ch in '0123456789') or (size,ch) in ((160,'P'),(18,'D'),(24,'k'),(24,'m'),(18,'k'),(18,'m')) or (size in (160,232) and ch in '0123456789-') or (size in (40,52) and ch in '0123456789-% km'):
        glyphs[str(size)+ch]=[x,y,w,h,advance,b64(atlas[start:start+(w*h+1)//2])]
assert all(k in glyphs for k in ('160P','18D','24k','24m','18k','18m'))
assert all('18'+ch in glyphs for ch in '0123456789')
for size in [40,52,160,232]:
    for ch in ('0123456789- km%' if size<100 else '0123456789-'):
        assert str(size)+ch in glyphs
# Import the static face dimensions, colors and original SVG outlines from Summer R5.
summer=json.loads((ref/'faces/examples/Summer.dial.json').read_text())
spec={k:summer['style'][k] for k in ('height','triple','stagger','ticks','maxSpeed','scale','glow')}
spec['colors']=summer['colors']
# The black R5 face only uses the lower half of the static light map.
rows=(ref/'main/summer_material.inc').read_text().splitlines()[1:]
assert len(rows)==466
light=bytes(int(n) for row in rows[233:] for n in row.rstrip(',').split(','))
assert len(light)==466*233
outlines=json.loads((ref/'tools/round-paths.json').read_text())
assert len(outlines)==12
# Use the product case renderer unchanged. It draws only the housing, never the dial.
case=(ref/'web/case.js').read_text().split('// Composite thumbnails')[0]
# The public preview shares the on-device decoder and original generator.
subprocess.run([sys.executable, ref/'tools/standby.py'],check=True)
videos=[]
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'frames'
    subprocess.run(['c++','-std=c++20','-O2','-I',ref/'main',here/'frames.cpp',
                    ref/'main/idle83.cpp','-o',exe],check=True)
    for index in range(3):
        output=Path(tmp)/'loop.mp4'
        path=ref/'main'/('movies.bin' if not index else 'idle83.bin')
        with subprocess.Popen([exe,str(index),path],stdout=subprocess.PIPE) as frames:
            subprocess.run(['ffmpeg','-v','error','-nostdin','-y','-f','rawvideo','-pix_fmt',
                'rgb565le','-s','466x466','-framerate','60','-i','pipe:0','-an','-c:v','libx264',
                '-pix_fmt','yuv420p','-crf','15','-preset','fast','-movflags','+faststart',output],
                stdin=frames.stdout,check=True)
            if frames.wait():
                raise RuntimeError('Standby loop decoding failed')
        videos.append(b64(output.read_bytes()))
page=(src('preview.html')
    .replace('__STYLES__',src('preview.css')+'\n'+src('settings.css'))
    .replace('__MENUHTML__',src('settings.html').replace('__QRCODE__',src('preview-qr.svg')))
    .replace('__MENUJS__',src('settings.js'))
    .replace('__LOGIC__',src('logic.js'))
    .replace('__SUMMERSPEC__',json.dumps(spec,separators=(',',':')))
    .replace('__SUMMERLIGHT__',b64(light))
    .replace('__ROUNDPATHS__',json.dumps(outlines,separators=(',',':')))
    .replace('__SUMMERJS__',src('summer.js'))
    .replace('__MATRIXJS__',src('matrix.js'))
    .replace('__PANEL__',src('panel.js')+'\n')
    .replace('__CASE__',case)
    .replace('__DIGITS__',json.dumps(glyphs,separators=(',',':')))
    .replace('__STANDBY__',videos[0])
    .replace('__ORBIT__',videos[1])
    .replace('__STAR__',videos[2])
    .replace('__PHOTO__',b64((ref/'web/175c-front.png').read_bytes()))
    .replace('__OFL__',(ref/'tools/NotoSansSC-OFL.txt').read_text()+'\n'+(ref/'licenses/SourceHanSansSC-OFL.txt').read_text()))
assert not re.search(r'__[A-Z]+__',page)
if '--idle' in sys.argv[2:]:
    page=page.replace('<body>','<body data-start="idle">',1)
if '--matrix' in sys.argv[2:]:
    page=page.replace('<body>','<body data-start="matrix">',1)
dest.write_text(page,encoding='utf8')
print(dest.name,len(page),'chars',len(glyphs),'glyphs')
