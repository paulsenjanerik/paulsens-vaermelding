"""Lager LVGL 9-fonter (.c) fra en TTF-fil med Pillow, uten nettverk eller npm.

Bruk:
  python lag_font.py <font.ttf> <størrelse_px> <navn> <fallback|-> [linjehøyde grunnlinje]

Linjehøyde/grunnlinje kan settes lik LVGL sin innebygde font, så layouten ikke flytter seg
(Montserrat: 12 -> 15 3, 14 -> 16 3, 16 -> 18 3, 42 -> 46 8).

Eksempel:
  python lag_font.py Montserrat-Medium.ttf 14 lv_font_montserrat_latin_14 lv_font_montserrat_14

Tegnsett: ASCII, Latin-1 (æøå, é, ü ...), tankestreker, typografiske anførselstegn, «», …, •, →, €.
Bitmaps er 4 bpp, ukomprimert. Ingen kerning.
"""
import sys
from PIL import ImageFont

CHARS = (list(range(0x20, 0x7F)) + list(range(0xA0, 0x100)) +
         list(range(0x2010, 0x2015)) + list(range(0x2018, 0x201F)) +
         [0x2022, 0x2026, 0x2192, 0x20AC])


def main():
    global CHARS
    args = []
    tight = False
    for a in sys.argv[1:]:
        if a.startswith("--chars="):      # bare disse tegnene, f.eks. --chars=0123456789-°C
            CHARS = sorted(set(ord(c) for c in a[8:]))
        elif a.startswith("--cps="):      # bare disse kodepunktene (hex), f.eks. --cps=E30D,E32B
            CHARS = sorted(set(int(c, 16) for c in a[6:].split(",")))
        elif a == "--tight":              # linjehøyde = akkurat høyden til tegnene
            tight = True
        else:
            args.append(a)
    sys.argv = [sys.argv[0]] + args
    ttf, size, name, fallback = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
    out = name + ".c"
    fixed = (int(sys.argv[5]), int(sys.argv[6])) if len(sys.argv) > 6 else None
    font = ImageFont.truetype(ttf, size)
    ascent, descent = font.getmetrics()

    bitmap = bytearray()
    dscs = []  # (bitmap_index, adv_w, box_w, box_h, ofs_x, ofs_y)
    cps = []
    max_top, min_bottom = 0, 0
    for cp in CHARS:
        ch = chr(cp)
        if font.getmask(ch).getbbox() is None and cp not in (0x20, 0xA0):
            # Fonten mangler tegnet (tom glyf) -> la fallback-fonten ta det
            continue
        adv = round(font.getlength(ch) * 16)
        mask, (ox, oy) = font.getmask2(ch, mode="L", anchor="ls")
        w, h = mask.size
        bb = mask.getbbox()
        if bb is None or cp in (0x20, 0xA0):
            dscs.append((len(bitmap), adv, 0, 0, 0, 0))
            cps.append(cp)
            continue
        x0, y0, x1, y1 = bb
        bw, bh = x1 - x0, y1 - y0
        top = oy + y0              # piksler under grunnlinjen til toppen (negativ = over)
        ofs_x = ox + x0
        ofs_y = -(top + bh)        # LVGL: avstand fra grunnlinjen opp til bunnen av boksen
        max_top = max(max_top, -top)
        min_bottom = min(min_bottom, ofs_y)
        idx = len(bitmap)
        nibbles = []
        for y in range(y0, y1):
            for x in range(x0, x1):
                nibbles.append((mask.getpixel((x, y)) + 8) // 17)  # 0..255 -> 0..15
        if len(nibbles) % 2:
            nibbles.append(0)
        for i in range(0, len(nibbles), 2):
            bitmap.append((nibbles[i] << 4) | nibbles[i + 1])
        dscs.append((idx, adv, bw, bh, ofs_x, ofs_y))
        cps.append(cp)

    line_height = max(ascent + descent, max_top - min_bottom)
    base_line = max(descent, -min_bottom)
    if tight:
        line_height, base_line = max_top - min_bottom, -min_bottom
    if fixed:
        line_height, base_line = fixed

    start = cps[0]
    L = []
    L.append("/* Laget av lag_font.py: %s, %d px, 4 bpp */" % (ttf.replace("\\", "/").split("/")[-1], size))
    L.append('#include "lvgl.h"\n')
    L.append("static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {")
    for i in range(0, len(bitmap), 16):
        L.append("    " + ", ".join("0x%02x" % b for b in bitmap[i:i + 16]) + ",")
    if not bitmap:
        L.append("    0x00,")
    L.append("};\n")
    L.append("static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {")
    L.append("    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0},")
    for (bi, adv, bw, bh, ox, oy), cp in zip(dscs, cps):
        L.append("    {.bitmap_index = %d, .adv_w = %d, .box_w = %d, .box_h = %d, .ofs_x = %d, .ofs_y = %d}, /* U+%04X */"
                 % (bi, adv, bw, bh, ox, oy, cp))
    L.append("};\n")
    L.append("static const uint16_t unicode_list_0[] = {")
    offs = [cp - start for cp in cps]
    for i in range(0, len(offs), 12):
        L.append("    " + ", ".join("0x%x" % o for o in offs[i:i + 12]) + ",")
    L.append("};\n")
    L.append("static const lv_font_fmt_txt_cmap_t cmaps[] = {")
    L.append("    {.range_start = %d, .range_length = %d, .glyph_id_start = 1, .unicode_list = unicode_list_0,"
             % (start, cps[-1] - start + 1))
    L.append("     .glyph_id_ofs_list = NULL, .list_length = %d, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}" % len(cps))
    L.append("};\n")
    L.append("static const lv_font_fmt_txt_dsc_t font_dsc = {")
    L.append("    .glyph_bitmap = glyph_bitmap, .glyph_dsc = glyph_dsc, .cmaps = cmaps, .kern_dsc = NULL,")
    L.append("    .kern_scale = 0, .cmap_num = 1, .bpp = 4, .kern_classes = 0, .bitmap_format = 0,")
    L.append("};\n")
    if fallback != "-":
        L.append("extern const lv_font_t %s;\n" % fallback)
    L.append("const lv_font_t %s = {" % name)
    L.append("    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,")
    L.append("    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,")
    L.append("    .line_height = %d," % line_height)
    L.append("    .base_line = %d," % base_line)
    L.append("    .subpx = LV_FONT_SUBPX_NONE,")
    L.append("    .underline_position = -1,")
    L.append("    .underline_thickness = 1,")
    L.append("    .dsc = &font_dsc,")
    L.append("    .fallback = %s," % ("&" + fallback if fallback != "-" else "NULL"))
    L.append("    .user_data = NULL,")
    L.append("};")
    open(out, "w", encoding="utf-8", newline="\n").write("\n".join(L) + "\n")
    print("%s: %d tegn, %d byte bitmap, line_height %d, base_line %d" % (out, len(cps), len(bitmap), line_height, base_line))


if __name__ == "__main__":
    main()
