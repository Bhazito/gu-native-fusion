// A small PNG reader for the player's own pictures (the clock's picture, mhgu-clock.png). Own code: zlib's inflate (RFC 1951) and the
// PNG filters, for 8-bit grey, grey+alpha, RGB, RGBA and palette images that are not interlaced. Returns RGBA8.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

namespace userpng {

struct Bits {
    const uint8_t *p;
    size_t n, pos = 0;
    uint32_t buf = 0;
    int cnt = 0;
    bool bad = false;
    uint32_t get(int k) {
        while (cnt < k) {
            if (pos >= n) { bad = true; return 0; }
            buf |= (uint32_t)p[pos++] << cnt, cnt += 8;
        }
        const uint32_t v = buf & ((1u << k) - 1);
        buf >>= k, cnt -= k;
        return v;
    }
};
struct Huff {
    uint16_t count[16], sym[320];
    void build(const uint8_t *len, int n) {
        memset(count, 0, sizeof count);
        for (int i = 0; i < n; i++) count[len[i]]++;
        count[0] = 0;
        uint16_t offs[16];
        offs[1] = 0;
        for (int i = 1; i < 15; i++) offs[i + 1] = offs[i] + count[i];
        for (int i = 0; i < n; i++)
            if (len[i]) sym[offs[len[i]]++] = (uint16_t)i;
    }
    int decode(Bits &b) const {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; l++) {
            code |= (int)b.get(1);
            if (b.bad) return -1;
            const int c = count[l];
            if (code - c < first) return sym[index + (code - first)];
            index += c, first += c, first <<= 1, code <<= 1;
        }
        return -1;
    }
};

inline bool inflate(const uint8_t *src, size_t n, std::vector<uint8_t> &out, size_t cap) {
    static const uint16_t lb[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t le[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t db[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t de[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    Bits b{src, n};
    for (;;) {
        const uint32_t last = b.get(1), type = b.get(2);
        if (b.bad) return false;
        if (type == 0) {
            b.buf = 0, b.cnt = 0;
            if (b.pos + 4 > n) return false;
            const size_t len = src[b.pos] | (src[b.pos + 1] << 8);
            b.pos += 4;
            if (b.pos + len > n || out.size() + len > cap) return false;
            out.insert(out.end(), src + b.pos, src + b.pos + len);
            b.pos += len;
        } else if (type == 1 || type == 2) {
            Huff lit, dist;
            uint8_t len[320];
            if (type == 1) {
                int i = 0;
                for (; i < 144; i++) len[i] = 8;
                for (; i < 256; i++) len[i] = 9;
                for (; i < 280; i++) len[i] = 7;
                for (; i < 288; i++) len[i] = 8;
                lit.build(len, 288);
                for (i = 0; i < 30; i++) len[i] = 5;
                dist.build(len, 30);
            } else {
                const int nlen = (int)b.get(5) + 257, ndist = (int)b.get(5) + 1, ncode = (int)b.get(4) + 4;
                if (nlen > 286 || ndist > 30) return false;
                static const uint8_t ord[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
                uint8_t cl[19] = {0};
                for (int i = 0; i < ncode; i++) cl[ord[i]] = (uint8_t)b.get(3);
                Huff ch;
                ch.build(cl, 19);
                int i = 0;
                while (i < nlen + ndist) {
                    int s = ch.decode(b);
                    if (s < 0) return false;
                    if (s < 16) len[i++] = (uint8_t)s;
                    else {
                        int rep, v = 0;
                        if (s == 16) {
                            if (!i) return false;
                            v = len[i - 1], rep = 3 + (int)b.get(2);
                        } else if (s == 17) rep = 3 + (int)b.get(3);
                        else rep = 11 + (int)b.get(7);
                        if (i + rep > nlen + ndist) return false;
                        while (rep--) len[i++] = (uint8_t)v;
                    }
                }
                lit.build(len, nlen);
                dist.build(len + nlen, ndist);
            }
            for (;;) {
                int s = lit.decode(b);
                if (s < 0) return false;
                if (s < 256) {
                    if (out.size() >= cap) return false;
                    out.push_back((uint8_t)s);
                } else if (s == 256) break;
                else {
                    s -= 257;
                    if (s >= 29) return false;
                    const int l = lb[s] + (int)b.get(le[s]);
                    const int ds = dist.decode(b);
                    if (ds < 0 || ds >= 30) return false;
                    const size_t d = db[ds] + b.get(de[ds]);
                    if (b.bad || d > out.size() || out.size() + l > cap) return false;
                    for (int k = 0; k < l; k++) out.push_back(out[out.size() - d]);
                }
            }
        } else return false;
        if (last) return true;
    }
}

// px: RGBA8 (w*h*4). False for anything this reader does not handle (16-bit, interlaced, damaged).
inline bool decode(const uint8_t *f, size_t n, std::vector<uint8_t> &px, int &w, int &h) {
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    if (n < 33 || memcmp(f, sig, 8)) return false;
    auto be = [&](size_t o) { return ((uint32_t)f[o] << 24) | (f[o + 1] << 16) | (f[o + 2] << 8) | f[o + 3]; };
    int depth = 0, ctype = 0, inter = 0;
    std::vector<uint8_t> idat, pal, trns;
    w = h = 0;
    for (size_t o = 8; o + 12 <= n;) {
        const uint32_t len = be(o);
        const char *t = (const char *)f + o + 4;
        if (o + 12 + len > n) return false;
        const uint8_t *d = f + o + 8;
        if (!memcmp(t, "IHDR", 4) && len >= 13) w = (int)be(o + 8), h = (int)be(o + 12), depth = d[8], ctype = d[9], inter = d[12];
        else if (!memcmp(t, "PLTE", 4)) pal.assign(d, d + len);
        else if (!memcmp(t, "tRNS", 4)) trns.assign(d, d + len);
        else if (!memcmp(t, "IDAT", 4)) idat.insert(idat.end(), d, d + len);
        else if (!memcmp(t, "IEND", 4)) break;
        o += 12 + len;
    }
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || depth != 8 || inter || idat.size() < 8) return false;
    int ch;
    switch (ctype) { case 0: ch = 1; break; case 2: ch = 3; break; case 3: ch = 1; break; case 4: ch = 2; break; case 6: ch = 4; break; default: return false; }
    if (ctype == 3 && pal.empty()) return false;
    const size_t stride = (size_t)w * ch, want = (stride + 1) * h;
    std::vector<uint8_t> raw;
    raw.reserve(want);
    if (!inflate(idat.data() + 2, idat.size() - 2, raw, want) || raw.size() < want) return false;
    std::vector<uint8_t> img((size_t)stride * h);
    for (int y = 0; y < h; y++) {
        const uint8_t ft = raw[(size_t)y * (stride + 1)];
        const uint8_t *s = &raw[(size_t)y * (stride + 1) + 1];
        uint8_t *r = &img[(size_t)y * stride];
        const uint8_t *up = y ? r - stride : nullptr;
        for (size_t i = 0; i < stride; i++) {
            const int a = i >= (size_t)ch ? r[i - ch] : 0, b = up ? up[i] : 0, c = (up && i >= (size_t)ch) ? up[i - ch] : 0;
            int v = s[i];
            switch (ft) {
            case 1: v += a; break;
            case 2: v += b; break;
            case 3: v += (a + b) / 2; break;
            case 4: {
                const int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
                v += (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
                break;
            }
            case 0: break;
            default: return false;
            }
            r[i] = (uint8_t)v;
        }
    }
    px.assign((size_t)w * h * 4, 255);
    for (size_t i = 0; i < (size_t)w * h; i++) {
        const uint8_t *s = &img[i * ch];
        uint8_t *o = &px[i * 4];
        switch (ctype) {
        case 0: o[0] = o[1] = o[2] = s[0]; break;
        case 2: o[0] = s[0], o[1] = s[1], o[2] = s[2]; break;
        case 3:
            if ((size_t)s[0] * 3 + 2 < pal.size()) o[0] = pal[s[0] * 3], o[1] = pal[s[0] * 3 + 1], o[2] = pal[s[0] * 3 + 2];
            if (s[0] < trns.size()) o[3] = trns[s[0]];
            break;
        case 4: o[0] = o[1] = o[2] = s[0], o[3] = s[1]; break;
        case 6: memcpy(o, s, 4); break;
        }
    }
    return true;
}

}  // namespace userpng
