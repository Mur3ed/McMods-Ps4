# Genera src/ar_font.h: glifos arabes (formas de presentacion) para los 3 roles x 5 tamanos.
from PIL import ImageFont, Image, ImageDraw
from fontTools.ttLib import TTFont
import sys
FONTS=["IBMPlexSansArabic-Medium.ttf","IBMPlexSansArabic-Bold.ttf","IBMPlexSansArabic-Medium.ttf"]
SIZES=[18,22,28,40,56]
cm=TTFont("IBMPlexSansArabic-Medium.ttf").getBestCmap()
cps=sorted([c for c in range(0xFE70,0xFF00) if c in cm]+[c for c in (0x060C,0x061F,0x0640) if c in cm])
LATIN=["/usr/share/fonts/opentype/inter/Inter-Medium.otf","PlusJakartaSans-SemiBold.ttf","JetBrainsMono-Medium.ttf"]  # letras con acento (U+00A0..U+00FF) en cada rol
bits=bytearray(); faces=[]
for ri,path in enumerate(FONTS):
    for si,px in enumerate(SIZES):
        f=ImageFont.truetype(path,int(round(px*1.04)))
        gl=[]
        lf=ImageFont.truetype(LATIN[ri],px); lcm=TTFont(LATIN[ri]).getBestCmap()
        for cp in range(0xA0,0x100):
            if cp==0xAD or cp not in lcm: continue
            ch=chr(cp); adv=int(round(lf.getlength(ch)*16)); l,t,r,b=lf.getbbox(ch,anchor="ls"); w,h=r-l,b-t; off=len(bits)
            if w>0 and h>0:
                im=Image.new("L",(w,h),0); ImageDraw.Draw(im).text((-l,-t),ch,font=lf,fill=255,anchor="ls")
                for a in im.tobytes(): bits.append(min(255,int((a/255.0)**0.85*255+0.5)))
            else: w=h=0
            gl.append((cp,off,w,h,l,t,adv))
        for cp in cps:
            ch=chr(cp)
            adv=int(round(f.getlength(ch)*16))
            l,t,r,b=f.getbbox(ch,anchor="ls"); w,h=r-l,b-t; off=len(bits)
            if w>0 and h>0:
                im=Image.new("L",(w,h),0); ImageDraw.Draw(im).text((-l,-t),ch,font=f,fill=255,anchor="ls")
                for a in im.tobytes(): bits.append(min(255,int((a/255.0)**0.85*255+0.5)))
            else: w=h=0
            gl.append((cp,off,w,h,l,t,adv))
        gl.sort(key=lambda g:g[0])
        faces.append((ri,si,gl))
with open(sys.argv[1],"w") as o:
    o.write("// GENERADO por tools/gen_arabic.py (fuente Tajawal, SIL OFL). No editar.\n#pragma once\n#include <stdint.h>\n")
    o.write("struct AGlyph { uint16_t cp; uint32_t off; uint8_t w, h; int8_t xo, yo; uint16_t adv16; };\nstruct AFace { int n; const AGlyph *g; };\n")
    o.write("static const unsigned char AR_BITS[%d] = {\n"%len(bits))
    for i in range(0,len(bits),40): o.write(",".join(str(b) for b in bits[i:i+40])+",\n")
    o.write("};\n")
    for ri,si,gl in faces:
        o.write("static const AGlyph AR_G_%d_%d[%d] = {\n"%(ri,si,len(gl))+",".join("{%d,%d,%d,%d,%d,%d,%d}"%g for g in gl)+"};\n")
    o.write("static const AFace AR_FACES[3][5] = {\n")
    for ri in range(3): o.write("{"+",".join("{%d,AR_G_%d_%d}"%(len([f for f in faces if f[0]==ri and f[1]==si][0][2]),ri,si) for si in range(5))+"},\n")
    o.write("};\n")
print(len(cps),"glyphs/face",len(bits),"bytes")
