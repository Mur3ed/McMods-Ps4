# Genera src/ttf_font.h: atlas de glifos anti-aliasing (ASCII 32..126) para 3 roles x 5 tamanos.
# Roles: 0 = Inter Medium (cuerpo), 1 = Plus Jakarta Sans SemiBold (titulos/pestanas/botones), 2 = JetBrains Mono Medium (cifras).
from PIL import ImageFont, Image, ImageDraw
import sys
ROLES = [("/usr/share/fonts/opentype/inter/Inter-Medium.otf","Inter"),
         ("PlusJakartaSans-SemiBold.ttf","Jakarta"),
         ("JetBrainsMono-Medium.ttf","JBMono")]
SIZES = [18, 22, 28, 40, 56]
bits = bytearray(); out = []
faces = []
for ri, (path, nm) in enumerate(ROLES):
    for si, px in enumerate(SIZES):
        f = ImageFont.truetype(path, px)
        cap = -f.getbbox("H", anchor="ls")[1]
        glyphs = []
        for code in range(32, 127):
            ch = chr(code)
            adv = int(round(f.getlength(ch) * 16))  # 1/16 px
            l, t, r, b = f.getbbox(ch, anchor="ls")
            w, h = r - l, b - t
            off = len(bits)
            if w > 0 and h > 0 and ch != " ":
                im = Image.new("L", (w, h), 0)
                ImageDraw.Draw(im).text((-l, -t), ch, font=f, fill=255, anchor="ls")
                for a in im.tobytes():
                    bits.append(min(255, int((a / 255.0) ** 0.85 * 255 + 0.5)))
            else:
                w = h = 0
            glyphs.append((off, w, h, l, t, adv))
        faces.append((ri, si, px, cap, glyphs))
with open(sys.argv[1], "w") as o:
    o.write("// GENERADO por tools/gen_fonts.py - no editar a mano.\n// Fuentes (SIL OFL): Inter, Plus Jakarta Sans, JetBrains Mono.\n#pragma once\n#include <stdint.h>\n")
    o.write("struct TGlyph { uint32_t off; uint8_t w, h; int8_t xo, yo; uint16_t adv16; };\n")
    o.write("struct TFace { int px, cap; const TGlyph *g; };\n")
    o.write("static const unsigned char TF_BITS[%d] = {\n" % len(bits))
    for i in range(0, len(bits), 40):
        o.write(",".join(str(b) for b in bits[i:i+40]) + ",\n")
    o.write("};\n")
    for ri, si, px, cap, glyphs in faces:
        o.write("static const TGlyph TF_G_%d_%d[95] = {\n" % (ri, si))
        o.write(",".join("{%d,%d,%d,%d,%d,%d}" % g for g in glyphs))
        o.write("};\n")
    o.write("static const TFace TF_FACES[3][5] = {\n")
    for ri in range(3):
        o.write("{" + ",".join("{%d,%d,TF_G_%d_%d}" % (SIZES[si], [f for f in faces if f[0]==ri and f[1]==si][0][3], ri, si) for si in range(5)) + "},\n")
    o.write("};\n")
print(len(bits), "bytes of bitmap")
