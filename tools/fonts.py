"""Subset original Noto masks, adding missing captions from the BSP's OFL Source Han font."""
import re
from pathlib import Path
from PIL import ImageFont
base=Path(__file__).resolve().parents[1]
d=base/'main'
src=(base/'main/glyphs.inc').read_text()
first,raw=src.split('static constexpr uint8_t pixels[] = {')
data=bytes(int(x) for x in re.findall('[0-9]+',raw))
fontpath=base/'managed_components/lvgl__lvgl/scripts/built_in_font/SourceHanSansSC-Normal.otf'
strings=''.join((d/u).read_text() for u in ('ui.cpp','sheets.cpp','dials.cpp'))
chars=set(chr(i) for i in range(32,127))|set(c for c in strings if ord(c)>127)
table={}
for row in re.findall(r'\{([0-9,-]+)\}',first):
    key,start,w,h,x,y,a=map(int,row.split(','))
    size,ch=key//65536,chr(key%65536)
    if size in [18,24,30] and ch in chars or size in [40,52,160,232] and ch in '0123456789- km%P':
        table[key]=(w,h,x,y,a,data[start:start+(w*h+1)//2])
for size in [18,24,30]:
    font=ImageFont.truetype(fontpath,size)
    for c in chars:
        k=ord(c)+size*65536
        if k in table:continue
        mask,(x,y)=font.getmask2(c,mode='L',anchor='ls')
        pixels=bytes(mask)+bytes([0])
        b=bytes((((pixels[i]+8)//17)<<4)|((pixels[i+1]+8)//17) for i in range(0,len(mask),2))
        table[k]=(*mask.size,x,y,round(font.getlength(c)),b)
for n in [40,52,232]:
    for c in ('0123456789-P' if n==232 else '0123456789-% km'):
        if c=='P' and n==232:continue
        assert n*65536+ord(c) in table,(n,c)
rom=bytearray()
with (d/'glyphs.inc').open('w') as out:
    out.write('// Noto Sans SC and Source Han Sans SC. OFL 1.1. See tools/fonts.py.\nstatic constexpr Glyph glyphs[]={\n')
    for k,(w,h,x,y,a,b) in sorted(table.items()):
        out.write('{%d,%d,%d,%d,%d,%d,%d},\n'%(k,len(rom),w,h,x,y,a))
        rom.extend(b)
    out.write('};\nstatic constexpr uint8_t pixels[] = {\n')
    for i in range(0,len(rom),64):out.write(','.join(map(str,rom[i:i+64]))+',\n')
    out.write('};\n')
print(len(table),'glyphs',len(rom),'bytes')
