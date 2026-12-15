"""Build a self-contained, file:// compatible simulator with Zig 0.14.1."""
from pathlib import Path
import argparse, base64, json, re, shutil, subprocess, tempfile, sys

here = Path(__file__).resolve().parent
root = here.parent
parser = argparse.ArgumentParser()
parser.add_argument("--zig", default="zig")
parser.add_argument("--summer", action="store_true", help="start a new local library with Summer v2")
start = parser.add_mutually_exclusive_group()
start.add_argument("--retro", action="store_true", help="open the classic km/h and mph dial")
start.add_argument("--matrix", action="store_true", help="start a new local library on Matrix")
start.add_argument("--reel", action="store_true", help="open on the Halo camera sequence")
start.add_argument("--drive", action="store_true", help="open Halo in the G-driven driving simulation")
start.add_argument("--a3d", action="store_true", help="open the A3D driving comparison")
parser.add_argument("--wasm", type=Path, help="reuse an already compiled bridge")
parser.add_argument("--output", type=Path, default=root.parent/"outputs"/"TeslaDial-175C-表盘设计.html")
args = parser.parse_args()
zig = Path(shutil.which(args.zig) or args.zig).resolve()
designs = [here/"designs"/name for name in ("00-halo.dial.json", "01-jade.dial.json", "02-matrix.dial.json", "03-retro.dial.json")]
def compile_bridge():
    if args.wasm:
        return args.wasm.read_bytes()
    with tempfile.TemporaryDirectory() as tmp:
        out=Path(tmp)/"sim.wasm"
        subprocess.run([str(zig),"c++","-target","wasm32-wasi","-mexec-model=reactor","-std=c++20",
                        "-O3","-DNDEBUG",f"-DTESLADIAL_PREVIEW_FACES={len(designs)}","-fno-exceptions","-fno-rtti","-Wl,--strip-all",
                        "-I","main","-I","render/halo_a3d","-isystem","third_party/a3d/src","render/halo_a3d/halo.cpp","web/bridge.cpp",*[f"main/{name}.cpp" for name in ("ui","paint","faces","motion","glass","facepack")],
                        "-o",str(out)],cwd=root,check=True)
        return out.read_bytes()
def load(file):
    return (here/file).read_text(encoding="utf-8")
fields = re.search(r"enum Field\s*\{(.*?)\bfields\s*\}",load("bridge.cpp"),re.S).group(1)
keys=[name.strip() for name in fields.split(",") if name.strip()]
repo=root/"faces"
subprocess.run([sys.executable,"tools/round_font.py","--check"],cwd=root,check=True)
subprocess.run([sys.executable,"tools/halo_tables.py","--check"],cwd=root,check=True)
if shutil.which("node"):
    subprocess.run(["node","tools/faces.cjs","--check"],cwd=root,check=True)
    subprocess.run(["node","-e", """
        const sdk = require('./faces/sdk.js');
        const {compile} = require('./web/preview.js');
        for(const file of process.argv.slice(1)) compile(require(file),sdk);
        """, *designs],cwd=root,check=True)
bundle={"summer":json.loads((repo/"examples/Summer.dial.json").read_text()),"summerStart":args.summer or args.matrix or args.retro,
        "matrixStart":args.matrix, "retroStart":args.retro,
        "designs":[json.loads(f.read_text()) for f in designs]}
# Embed author files as data only, never executable JS.
encoded=base64.b64encode(json.dumps(bundle,ensure_ascii=False).encode("utf8")).decode("ascii")
script=(repo/"sdk.js").read_text()+"\n"+"\n".join(load(n) for n in ["icons.js","case.js","preview.js","halo-solid.js","halo-track.js","halo.js","comparison.js","app.js","feedback.js","library.js"])
script=script.replace("__START_A3D__",json.dumps(args.a3d)).replace("__START_REEL__",json.dumps(args.reel)).replace("__START_DRIVE__",json.dumps(args.drive)).replace("__FIELDS__",json.dumps(keys)).replace("__FACE_DATA__",encoded)
notices=[(root/"LICENSE").read_text(),"Noto Sans SC Medium glyphs, Copyright 2014-2021 Adobe.\n"+(root/"tools/NotoSansSC-OFL.txt").read_text()]
notices.extend((root/"third_party/a3d"/n).read_text() for n in ("NOTICE","LICENSE"))
licenses=here/"licenses"
for file in ["libcxx/LICENSE.TXT","libc/wasi/LICENSE","libc/wasi/LICENSE-APACHE","libc/wasi/LICENSE-APACHE-LLVM","libc/wasi/LICENSE-MIT"]:
    name=licenses/file.replace("/","-")
    if not name.exists():
        licenses.mkdir(exist_ok=True)
        shutil.copyfile(zig.parent/"lib"/file,name)
    notices.append(name.read_text())
doc=(load("index.html").replace("/*STYLES*/",load("style.css"))
     .replace("__FRONT_REFERENCE__",base64.b64encode((here/"175c-front.png").read_bytes()).decode())
     .replace("/*SCRIPT*/",script).replace("__BINARY__",base64.b64encode(compile_bridge()).decode())
     .replace("__LICENSES__","\n".join(notices).replace("-->", "-- >")))
args.output.parent.mkdir(exist_ok=True,parents=True)
args.output.write_text(doc,encoding="utf-8")
print("Standalone HTML",args.output,args.output.stat().st_size,"bytes")
