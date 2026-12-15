"""Build the small ROM glyph atlas from the Noto Sans SC Medium OpenType font.
Run with Pillow 13: python tools/font.py /path/to/NotoSansSC-Medium.otf
No font is loaded at runtime. See NotoSansSC-OFL.txt.
"""
from pathlib import Path
import hashlib, sys
from PIL import ImageFont
root = Path(__file__).resolve().parents[1]
source = Path(sys.argv[1])
ui = ''.join((root/'main'/source).read_text() for source in ('ui.cpp', 'faces.cpp', 'motion_face.hpp', 'matrix_face.hpp'))
chars = ''.join(sorted(set(chr(c) for c in range(32,127)) | {c for c in ui if ord(c)>127}))
atlas = bytearray()
glyphs = []
for size, stroke, subset in [(18,0,chars),(24,0,chars),(30,0,chars),
                             (40,1,'0123456789.%PRND-+ :°Ckm'),(52,1,'0123456789%- kmABCDEFGHJKLMNPRSTUVWXYZ'),
                             (70,1,'0123456789.%:-+ km'),(112,2,'0123456789.%PRND-+ :'),
                             (160,3,'0123456789-P'),(212,4,'0123456789-'),(232,4,'0123456789-')]:
    font=ImageFont.truetype(str(source),size)
    for c in sorted(set(subset)):
        mask,(x,y)=font.getmask2(c,mode='L',anchor='ls',stroke_width=stroke,stroke_filled=True)
        w,h=mask.size
        glyphs.append((size*65536+ord(c),len(atlas),w,h,x,y,round(font.getlength(c))))
        pixels=bytes(mask)
        for i in range(0,len(pixels),2):
            a=(pixels[i]+8)//17
            b=(pixels[i+1]+8)//17 if i+1<len(pixels) else 0
            atlas.append((a<<4)|b)
with (root/'main/glyphs.inc').open('w') as f:
    f.write('// Generated Noto Sans SC Medium subset, OFL 1.1. Source SHA256 '+hashlib.sha256(source.read_bytes()).hexdigest()+'\n')
    f.write('static constexpr Glyph glyphs[] = {\n')
    for g in sorted(glyphs): f.write('{'+','.join(map(str,g))+'},\n')
    f.write('};\nstatic constexpr uint8_t pixels[] = {\n')
    for i in range(0,len(atlas),48): f.write(','.join(map(str,atlas[i:i+48]))+',\n')
    f.write('};\n')
print(len(glyphs),'glyphs,',len(atlas),'bytes of 4-bit coverage')
