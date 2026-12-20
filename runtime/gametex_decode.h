// Reads the game's own .tex pictures (MT Framework "TEX", Switch build) at run time, from the player's game files: a
// 24-byte header, then one mip of pixels in the Switch's block-linear order, as RGBA8 (fmt 0x07), BC3 (0x17) or BC1 (0x13).
// Nothing of the game's art is kept in this repository; this only turns a file the player already has into RGBA pixels.
#pragma once
#include <stdint.h>
#include <string.h>
#include <vector>

namespace gametex {

inline uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// byte offset inside a 512-byte GOB of the byte at (x in 0..63, y in 0..7)
inline uint32_t gob_off(uint32_t x, uint32_t y) { return ((x % 64) / 32) * 256 + ((y % 8) / 2) * 64 + ((x % 32) / 16) * 32 + (y % 2) * 16 + (x % 16); }

inline void rgb565(uint16_t c, int o[3]) {
    o[0] = (((c >> 11) & 31) * 255 + 15) / 31;
    o[1] = (((c >> 5) & 63) * 255 + 31) / 63;
    o[2] = ((c & 31) * 255 + 15) / 31;
}
// one 4x4 colour block (BC1 / the colour half of BC3) -> 16 RGBA pixels; alpha4: BC3 (always 4 colours)
inline void bc_color(const uint8_t *b, bool alpha4, uint8_t out[16][4]) {
    const uint16_t c0 = (uint16_t)(b[0] | b[1] << 8), c1 = (uint16_t)(b[2] | b[3] << 8);
    int p[4][3];
    rgb565(c0, p[0]);
    rgb565(c1, p[1]);
    const bool four = alpha4 || c0 > c1;
    for (int k = 0; k < 3; k++) {
        if (four) p[2][k] = (2 * p[0][k] + p[1][k]) / 3, p[3][k] = (p[0][k] + 2 * p[1][k]) / 3;
        else p[2][k] = (p[0][k] + p[1][k]) / 2, p[3][k] = 0;
    }
    const uint32_t bits = le32(b + 4);
    for (int i = 0; i < 16; i++) {
        const int s = (bits >> (2 * i)) & 3;
        out[i][0] = (uint8_t)p[s][0], out[i][1] = (uint8_t)p[s][1], out[i][2] = (uint8_t)p[s][2];
        out[i][3] = (!four && s == 3) ? 0 : 255;
    }
}
inline void bc3_alpha(const uint8_t *b, uint8_t out[16]) {
    int a[8];
    a[0] = b[0], a[1] = b[1];
    if (a[0] > a[1]) for (int i = 1; i < 7; i++) a[1 + i] = ((7 - i) * a[0] + i * a[1]) / 7;
    else {
        for (int i = 1; i < 5; i++) a[1 + i] = ((5 - i) * a[0] + i * a[1]) / 5;
        a[6] = 0, a[7] = 255;
    }
    uint64_t bits = 0;
    for (int i = 0; i < 6; i++) bits |= (uint64_t)b[2 + i] << (8 * i);
    for (int i = 0; i < 16; i++) out[i] = (uint8_t)a[(bits >> (3 * i)) & 7];
}

// file bytes -> RGBA8 pixels (w*h*4); false when it isn't a texture this reads
inline bool decode(const uint8_t *d, size_t n, std::vector<uint8_t> &rgba, int &W, int &H) {
    if (n < 32 || d[0] != 'T' || d[1] != 'E' || d[2] != 'X') return false;
    const uint32_t b = le32(d + 8), c = le32(d + 12);
    const uint32_t w = (b >> 6) & 0x1fff, h = (b >> 19) & 0x1fff, fmt = (c >> 8) & 0xff;
    if (!w || !h || w > 4096 || h > 4096) return false;
    const uint32_t bpe = fmt == 0x07 ? 4 : fmt == 0x17 ? 16 : fmt == 0x13 ? 8 : 0;
    if (!bpe) return false;
    const uint32_t wb = fmt == 0x07 ? w : w / 4, hb = fmt == 0x07 ? h : h / 4;
    uint32_t bh = 1;
    while (bh < 16 && bh * 8 < hb) bh *= 2;
    const uint32_t pitch = wb * bpe, gobs_x = (pitch + 63) / 64;
    const uint8_t *data = d + 24;
    const size_t avail = n - 24;
    rgba.assign((size_t)w * h * 4, 0);
    W = (int)w, H = (int)h;
    for (uint32_t ey = 0; ey < hb; ey++) {
        const uint32_t gy = ey / 8, by = gy / bh, gin = gy % bh;
        for (uint32_t ex = 0; ex < wb; ex++) {
            const uint32_t xb = ex * bpe;
            const size_t off = (((size_t)by * gobs_x + xb / 64) * bh + gin) * 512 + gob_off(xb, ey);
            if (off + bpe > avail) continue;
            const uint8_t *e = data + off;
            if (fmt == 0x07) memcpy(&rgba[((size_t)ey * w + ex) * 4], e, 4);
            else {
                uint8_t px[16][4];
                if (fmt == 0x17) {
                    uint8_t al[16];
                    bc3_alpha(e, al);
                    bc_color(e + 8, true, px);
                    for (int i = 0; i < 16; i++) px[i][3] = al[i];
                } else bc_color(e, false, px);
                for (int i = 0; i < 16; i++) memcpy(&rgba[((size_t)(ey * 4 + i / 4) * w + ex * 4 + i % 4) * 4], px[i], 4);
            }
        }
    }
    return true;
}

}  // namespace gametex
