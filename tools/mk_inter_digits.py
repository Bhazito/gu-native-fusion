# Builds runtime/font_inter_digits.h: Inter SemiBold (OFL 1.1) cut to digits and signs, made TrueType.
# python3 tools/mk_inter_digits.py Inter-SemiBold.otf out.ttf runtime/font_inter_digits.h
import sys
from fontTools.ttLib import TTFont, newTable
from fontTools import subset
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
src, out_ttf, out_h = sys.argv[1:4]
opt = subset.Options(); opt.layout_features=['kern','tnum']; opt.name_IDs=[0,1,2,3,4,5,6,13,14]; opt.notdef_outline=True
f = TTFont(src)
sub = subset.Subsetter(opt); sub.populate(text="0123456789+-x/%.,: ×"); sub.subset(f)
# CFF -> glyf
gs = f.getGlyphSet(); order = f.getGlyphOrder(); glyf = newTable("glyf"); glyf.glyphOrder = order; glyf.glyphs = {}
for n in order:
    pen = TTGlyphPen(gs); gs[n].draw(Cu2QuPen(pen, 1.0, reverse_direction=True)); glyf.glyphs[n] = pen.glyph()
f["loca"] = newTable("loca"); f["glyf"] = glyf
del f["CFF "]
if "VORG" in f: del f["VORG"]
f["maxp"] = newTable("maxp"); m = f["maxp"]; m.tableVersion = 0x00010000
for a in "maxZones maxTwilightPoints maxStorage maxFunctionDefs maxInstructionDefs maxStackElements maxSizeOfInstructions maxComponentElements".split(): setattr(m, a, 0)
m.maxZones = 1; m.maxComponentDepth = 0; m.maxPoints = m.maxContours = m.maxCompositePoints = m.maxCompositeContours = 0; m.numGlyphs = len(order)
f["head"].glyphDataFormat = 0; f["head"].indexToLocFormat = 0
f.sfntVersion = "\x00\x01\x00\x00"
post = f["post"]; post.formatType = 2.0; post.extraNames = []; post.mapping = {}; post.glyphOrder = order
f.save(out_ttf)
data = open(out_ttf, "rb").read()
with open(out_h, "w") as h:
    h.write("// Inter SemiBold (Rasmus Andersson, SIL Open Font License 1.1: THIRD_PARTY_NOTICES), cut down to the digits and a few\n// signs and made TrueType (tools/mk_inter_digits.py): the damage numbers' and the HUD's figures (runtime/hunt_overlay.cpp)\n#pragma once\n#include <stddef.h>\nstatic const unsigned char kInterDigits[] = {\n")
    for i in range(0, len(data), 24): h.write("    " + ",".join(str(b) for b in data[i:i+24]) + ",\n")
    h.write("};\nstatic const size_t kInterDigitsSize = sizeof kInterDigits;\n")
print(len(data))
