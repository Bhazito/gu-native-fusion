// The hunting aids' drawing (runtime/hunt_aids.h): the damage numbers over the monsters and the monsters' health bars at
// the top (MH4U for Android's, the same look), on the overlay's background list (over the game's picture, under the
// touch controls and the menus), after the FPS plate. The overlay is drawn over each picture presented, the game's and frame generation's made ones alike,
// after the upscaler: none of them ever samples it.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "hud_parts.h"
#include "config.h"
#include "font_inter_digits.h"
#include "gametex_decode.h"
#include "hunt_aids.h"
extern "C" volatile int g_radial_open, g_radial_sel;
extern "C" volatile float g_radial_cx, g_radial_cy, g_radial_fx, g_radial_fy;
#include "imgui.h"
#include "imgui_internal.h"  // (ImGui::RegisterUserTexture: the game's own pictures)
#include "logwriter.h"
#include "perfstats.h"
#include "touch.h"
#include "user_png.h"

extern "C" uint64_t plat_now_ns(void);
extern "C" const char *romfs_host_path(const char *rpath);

namespace {

// The numbers: one size for all (Dear ImGui bakes the font at each size it is asked for: a size that changed every frame
// would bake glyphs every frame), of the screen's height by [Hunting Aids] DamageNumberSize (0 Medium, the default, 1
// Small, 2 Large: MH4U for Android's three), and a colour by DamageNumberColour, always with a dark outline
constexpr float SIZES[] = {.075f, .04f, .10f};
constexpr ImU32 COLOURS[] = {IM_COL32(255, 255, 255, 0), IM_COL32(255, 214, 40, 0), IM_COL32(255, 80, 64, 0),
                             IM_COL32(110, 200, 255, 0), IM_COL32(110, 230, 110, 0)};
constexpr float RISE = .08f;     // how far a number rises while it shows, of the screen's height (eased: fast at first)
constexpr float FADE = .6f;      // it fades from 60% of its time on
constexpr float JITTER = .006f;  // numbers at one place: up to 4 steps of this (of the width) apart, by their id

// The bars: MH4U for Android's, the same in every measure and colour (its app_native/hunt_bars.cpp; the owner: "identical
// to the 4U's"), of the game's picture's height where MH4U's are of its top screen's: a plate 46% long and 3% tall, one
// under the other, a third of a plate apart; the plate the FPS counter's (wine, a black edge, red and moss rules at the
// top and bottom), a groove in it the health fills in the FPS counter's green (over half), gold (over a quarter) or red,
// the numbers ("1234 / 2546") in ink at its right end; a monster in another zone of the map fainter. The monster's name
// (the owner's, both ports alike) at its left end in the numbers' ink and size, the groove between them, the name
// shortened with an ellipsis when it would take more than kName of the room left of the numbers
constexpr float kLength = .46f;
constexpr float kShortest = .32f;  // shorter than this beside the hunter's bars, they go under them
constexpr float kHeight = .03f;
constexpr float kMargin = .02f;    // from the top and right edges, and from the HUD's parts they keep clear of
constexpr float kGap = .3f;        // between two plates, of a plate's height
constexpr float kAway = .55f;      // a monster in another zone of the map
constexpr float kText = .64f;      // the numbers, of a plate's height
constexpr float kNumbers = 4.4f;   // the room they take at the plate's right end, of a plate's height
constexpr float kName = .45f;      // the most of the room left of the numbers a name takes (the groove keeps the rest)
constexpr ImU32 kWine = IM_COL32(50, 25, 24, 255), kRule = IM_COL32(176, 34, 30, 255), kMoss = IM_COL32(80, 142, 54, 255),
                kDeep = IM_COL32(28, 20, 15, 255), kInk = IM_COL32(244, 232, 200, 255),
                kGood = IM_COL32(132, 204, 96, 255), kGold = IM_COL32(222, 186, 96, 255),
                kBad = IM_COL32(236, 84, 64, 255);

ImU32 alpha_of(ImU32 c, float a) {
    return (c & 0x00ffffffu) | ((ImU32)std::clamp(((c >> 24) & 0xff) * a, 0.f, 255.f) << 24);
}

// A name in at most `most` pixels at `size`: whole, or cut at a character (UTF-8) with an ellipsis ("..." where the font
// has no U+2026); its width (0: no name, or not even one letter fits)
float fit_name(ImFont *font, float size, const char *in, float most, char *out, size_t cap) {
    out[0] = 0;
    if (!in || !*in || most <= 0) return 0;
    float w = font->CalcTextSizeA(size, 1e9f, 0, in).x;
    if (w <= most) {
        std::snprintf(out, cap, "%s", in);
        return w;
    }
    const char *dots = font->IsGlyphInFont(0x2026) ? "\xE2\x80\xA6" : "...";
    for (size_t n = std::strlen(in); n > 0;) {
        do n--; while (n > 0 && (in[n] & 0xC0) == 0x80);  // (back a whole character)
        size_t k = n;
        while (k > 0 && in[k - 1] == ' ') k--;  // (no space before the ellipsis)
        if (!k) break;
        char t[64];
        std::snprintf(t, sizeof t, "%.*s%s", (int)std::min(k, sizeof t - 8), in, dots);
        w = font->CalcTextSizeA(size, 1e9f, 0, t).x;
        if (w <= most) {
            std::snprintf(out, cap, "%s", t);
            return w;
        }
    }
    return 0;
}

// The game's picture in the window (touch.cpp's picture(): as wide as it fits in its own shape, centred)
struct Pic {
    float x0, y0, w, h;
};
Pic picture(float w, float h) {
    float a = g_render_aspect > 0 ? g_render_aspect : w / h, pw = w, ph = w / a;
    if (ph > h) ph = h, pw = h * a;
    return {(w - pw) * .5f, (h - ph) * .5f, pw, ph};
}

void outlined(ImDrawList *dl, ImFont *font, float size, ImVec2 at, ImU32 colour, int alpha, const char *text, float o) {
    static const float DX[8] = {-1, 0, 1, -1, 1, -1, 0, 1}, DY[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    for (int k = 0; k < 8; ++k)
        dl->AddText(font, size, ImVec2(at.x + DX[k] * o, at.y + DY[k] * o), IM_COL32(0, 0, 0, alpha * 3 / 4), text);
    dl->AddText(font, size, at, (colour & 0x00ffffffu) | IM_COL32(0, 0, 0, alpha), text);
}

// By hit (1.0.2, the owner's "complete" numbers, the colours the players asked for): a weak point (45 or more) orange, a
// normal hit white, a hard part (under 25, where a weapon bounces) grey, fixed damage (shells, bombs) blue-green, a drop
// with no hit read (poison, another hunter's) white; a critical hit a red spark at the top right, a negative one a blue
// line under it; the element's damage a second, smaller number in its colour
constexpr ImU32 KIND_COLOURS[] = {IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0), IM_COL32(255, 168, 36, 0),
                                  IM_COL32(150, 150, 150, 0), IM_COL32(64, 214, 196, 0)};
constexpr ImU32 ELEMENT_COLOURS[] = {IM_COL32(220, 220, 220, 0), IM_COL32(255, 104, 56, 0), IM_COL32(72, 156, 255, 0),
                                     IM_COL32(255, 224, 64, 0), IM_COL32(170, 236, 255, 0), IM_COL32(196, 104, 240, 0)};
constexpr ImU32 kSpark = IM_COL32(236, 40, 36, 0), kFeeble = IM_COL32(72, 128, 255, 0);
// ---- the damage numbers' looks (DamageNumberStyle): Classic as the port had them; Wilds and Rise recreate those games'
// looks (the shapes' measures taken from the games' own numbers; all of it drawn here, nothing of their art or code).
// The figures are Inter SemiBold's (runtime/font_inter_digits.h), baked once at one size: a number's pop and fade scale
// its vertices, never the font's size (Dear ImGui would bake every size it is asked for).

// The figures' font (added the first time, inside a frame: the atlas builds it as it is asked for); the overlay's own when
// that can't be done
ImFont *digit_font() {
    static ImFont *font = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        cfg.SizePixels = 32.f;
        font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(kInterDigits), (int)kInterDigitsSize, 0.f,
                                                          &cfg);
    }
    return font ? font : ImGui::GetFont();
}

float ease_out(float t) { t = std::clamp(t, 0.f, 1.f); return 1 - (1 - t) * (1 - t); }
float lerpf(float a, float b, float t) { return a + (b - a) * t; }
ImU32 rgba(int r, int g, int b, float a) {
    return IM_COL32(r, g, b, (int)std::clamp(a * 255.f + .5f, 0.f, 255.f));
}

// One triangle with a colour at each corner (the colours blend: the soft edges of the glows)
void tri(ImDrawList *dl, ImVec2 a, ImU32 ca, ImVec2 b, ImU32 cb, ImVec2 c, ImU32 cc) {
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve(3, 3);
    const ImDrawIdx i = (ImDrawIdx)dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(a, uv, ca), dl->PrimWriteVtx(b, uv, cb), dl->PrimWriteVtx(c, uv, cc);
    dl->PrimWriteIdx(i), dl->PrimWriteIdx((ImDrawIdx)(i + 1)), dl->PrimWriteIdx((ImDrawIdx)(i + 2));
}

// A soft ellipse: `a` at its middle to nothing at its rim, through a middle ring (a Gaussian's shoulder)
void glow(ImDrawList *dl, ImVec2 c, float rx, float ry, int r, int g, int b, float a) {
    if (a <= .003f || rx < .5f || ry < .5f) return;
    constexpr int N = 20;
    const ImU32 mid = rgba(r, g, b, a), shoulder = rgba(r, g, b, a * .36f), none = rgba(r, g, b, 0.f);
    for (int k = 0; k < N; k++) {
        const float a0 = 6.2831853f * k / N, a1 = 6.2831853f * (k + 1) / N;
        const ImVec2 p0(c.x + std::cos(a0) * rx * .5f, c.y + std::sin(a0) * ry * .5f),
            p1(c.x + std::cos(a1) * rx * .5f, c.y + std::sin(a1) * ry * .5f),
            q0(c.x + std::cos(a0) * rx, c.y + std::sin(a0) * ry), q1(c.x + std::cos(a1) * rx, c.y + std::sin(a1) * ry);
        tri(dl, c, mid, p0, shoulder, p1, shoulder);
        tri(dl, p0, shoulder, q0, none, q1, none);
        tri(dl, p0, shoulder, q1, none, p1, shoulder);
    }
}

// A ribbon along a line of points: at each point a half-width and a strength (the middle's colour at that strength, the
// edges clear), for the streaks and slashes
struct RibbonPt {
    ImVec2 at;
    float half, alpha;
};
void ribbon(ImDrawList *dl, const RibbonPt *p, int n, int r, int g, int b, float amount, float nx, float ny) {
    for (int i = 0; i + 1 < n; i++) {
        const ImU32 c0 = rgba(r, g, b, p[i].alpha * amount), c1 = rgba(r, g, b, p[i + 1].alpha * amount),
                    e0 = rgba(r, g, b, 0.f), e1 = rgba(r, g, b, 0.f);
        const ImVec2 l0(p[i].at.x - nx * p[i].half, p[i].at.y - ny * p[i].half),
            r0(p[i].at.x + nx * p[i].half, p[i].at.y + ny * p[i].half),
            l1(p[i + 1].at.x - nx * p[i + 1].half, p[i + 1].at.y - ny * p[i + 1].half),
            r1(p[i + 1].at.x + nx * p[i + 1].half, p[i + 1].at.y + ny * p[i + 1].half);
        tri(dl, l0, e0, p[i].at, c0, p[i + 1].at, c1), tri(dl, l0, e0, p[i + 1].at, c1, l1, e1);
        tri(dl, p[i].at, c0, r0, e0, r1, e1), tri(dl, p[i].at, c0, r1, e1, p[i + 1].at, c1);
    }
}

// Text at (x, y) = its left top as it would be drawn, then scaled by (sx, sy) about `pivot` (its vertices moved: the font
// is not baked at a new size), with an optional shear (x moves by `shear` of the distance above the pivot)
void text_xf(ImDrawList *dl, ImFont *font, float size, ImVec2 at, ImU32 col, const char *text, ImVec2 pivot, float sx,
             float sy) {
    const int v0 = dl->VtxBuffer.Size;
    dl->AddText(font, size, at, col, text);
    for (int i = v0; i < dl->VtxBuffer.Size; i++) {
        ImVec2 &q = dl->VtxBuffer[i].pos;
        q.x = pivot.x + (q.x - pivot.x) * sx, q.y = pivot.y + (q.y - pivot.y) * sy;
    }
}

// The figures with the look both games share: a soft dark glow round them (a ring of faint copies), a thin dark edge, then
// the figures. `glowk` the glow's strength, `edge` the edge's width in pixels, `sx` the widening (Rise's 1.08)
void figures(ImDrawList *dl, ImFont *font, float size, ImVec2 at, ImVec2 pivot, ImU32 ink, float alpha, const char *text,
             float scale, float sx, float glowk, float edge) {
    constexpr int N = 16, M = 12;
    static float C[N], S[N];
    static bool init = false;
    if (!init) {
        for (int k = 0; k < N; k++) C[k] = std::cos(6.2831853f * k / N), S[k] = std::sin(6.2831853f * k / N);
        init = true;
    }
    const float s = scale;
    if (glowk > 0) {  // (two rings of faint copies: a soft dark halo, round and not boxy)
        for (int ring = 2; ring >= 1; ring--) {
            const float r = size * .08f * (float)ring, a = glowk * (ring == 2 ? .055f : .085f) * alpha;
            for (int k = 0; k < N; k++)
                text_xf(dl, font, size, ImVec2(at.x + C[k] * r, at.y + S[k] * r), rgba(0, 0, 0, a), text, pivot, s * sx, s);
        }
    }
    for (int k = 0; k < M; k++) {
        const int j = k * N / M;
        text_xf(dl, font, size, ImVec2(at.x + C[j] * edge, at.y + S[j] * edge), rgba(10, 8, 6, .9f * alpha), text, pivot, s * sx, s);
    }
    text_xf(dl, font, size, at, (ink & 0x00ffffffu) | ((ImU32)std::clamp(alpha * 255.f, 0.f, 255.f) << 24), text, pivot, s * sx, s);
}

// Wilds' critical flare, over the figures: a four-point star with concave sides, a long thin streak through it and a short
// upright one, faint diagonal rays, a soft halo in the hit's colour (pink, blue for a negative one), a white core and a few
// small sparkles that twinkle. It flashes in (a quick swell), then settles and fades with the figures. `px` the figures'
// size reference, `k` the player's flare size, `secs` the hit's age
void wilds_flare(ImDrawList *dl, ImVec2 c, float px, float k, float alpha, bool negative, float secs) {
    const int r = negative ? 116 : 255, g = negative ? 156 : 120, b = negative ? 255 : 180;
    const float flash = secs < .09f ? secs / .09f : 1.f + .35f * std::exp(-(secs - .09f) * 7.f);  // (swells at once, then settles)
    const float R = 1.45f * px * k * flash, Rv = R * .62f, ri = R * .045f;
    // the halo: wide and faint, a tighter one in the middle
    glow(dl, c, R * 1.25f, R * .62f, r, g, b, .30f * alpha);
    glow(dl, c, R * .55f, R * .45f, r, g, b, .42f * alpha);
    // faint diagonal rays
    for (int d = 0; d < 4; d++) {
        const float an = 3.14159265f * (.25f + .5f * d), L = R * .42f;
        const ImVec2 e(c.x + std::cos(an) * L, c.y + std::sin(an) * L * .8f);
        RibbonPt ray[3] = {{c, std::max(.6f, R * .012f), .0f}, {ImVec2((c.x + e.x) * .5f, (c.y + e.y) * .5f), std::max(.8f, R * .018f), .8f}, {e, .5f, .0f}};
        ribbon(dl, ray, 3, r, g, b, .55f * alpha, 0.f, 1.f);
    }
    // the long streak through the middle: thin, strongest there, fading to both ends
    RibbonPt line[11];
    for (int q = 0; q < 11; q++) {
        const float t = (q - 5) / 5.f, f = std::pow(std::max(0.f, 1 - std::fabs(t)), 1.25f);
        line[q] = {ImVec2(c.x + t * R, c.y), std::max(.6f, .028f * R * (.2f + f)), f};
    }
    ribbon(dl, line, 11, r, g, b, .95f * alpha, 0.f, 1.f);
    ribbon(dl, line, 11, 255, 255, 255, .85f * alpha, 0.f, 1.f);
    RibbonPt up[7];  // the short upright one
    for (int q = 0; q < 7; q++) {
        const float t = (q - 3) / 3.f, f = std::pow(std::max(0.f, 1 - std::fabs(t)), 1.4f);
        up[q] = {ImVec2(c.x, c.y + t * Rv), std::max(.6f, .024f * R * (.2f + f)), f};
    }
    ribbon(dl, up, 7, r, g, b, .9f * alpha, 1.f, 0.f);
    ribbon(dl, up, 7, 255, 255, 255, .8f * alpha, 1.f, 0.f);
    // the star: four spikes with hollow sides (triangles from the middle to each spike's tip and the corners between)
    const float tipx[4] = {1.f, 0.f, -1.f, 0.f}, tipy[4] = {0.f, 1.f, 0.f, -1.f};
    for (int q = 0; q < 4; q++) {
        const float len = (q % 2 ? Rv : R) * .30f;
        const ImVec2 tip(c.x + tipx[q] * len, c.y + tipy[q] * len);
        const ImVec2 n1(c.x + (tipx[q] + tipx[(q + 1) % 4]) * ri, c.y + (tipy[q] + tipy[(q + 1) % 4]) * ri);
        const ImVec2 n2(c.x + (tipx[q] + tipx[(q + 3) % 4]) * ri, c.y + (tipy[q] + tipy[(q + 3) % 4]) * ri);
        dl->AddTriangleFilled(c, n1, tip, rgba(255, 255, 255, .92f * alpha));
        dl->AddTriangleFilled(c, tip, n2, rgba(255, 255, 255, .92f * alpha));
    }
    glow(dl, c, R * .10f, R * .10f, 255, 255, 255, .9f * alpha);
    dl->AddCircleFilled(c, std::max(1.2f, R * .035f), rgba(255, 255, 255, alpha));
    // sparkles: three small four-point stars off the middle, twinkling out of step
    static const float SX[3] = {.52f, -.40f, .16f}, SY[3] = {-.20f, .16f, -.36f};
    for (int q = 0; q < 3; q++) {
        const float tw = .5f + .5f * std::sin(secs * 18.f + (float)q * 2.1f), sr = R * (.050f + .030f * tw);
        const ImVec2 sc(c.x + SX[q] * R, c.y + SY[q] * R * .8f);
        const ImVec2 sp[4] = {ImVec2(sc.x, sc.y - sr), ImVec2(sc.x + sr * .22f, sc.y), ImVec2(sc.x, sc.y + sr), ImVec2(sc.x - sr * .22f, sc.y)};
        const ImVec2 sq[4] = {ImVec2(sc.x - sr, sc.y), ImVec2(sc.x, sc.y - sr * .22f), ImVec2(sc.x + sr, sc.y), ImVec2(sc.x, sc.y + sr * .22f)};
        dl->AddConvexPolyFilled(sp, 4, rgba(255, 255, 255, (.45f + .5f * tw) * alpha));
        dl->AddConvexPolyFilled(sq, 4, rgba(255, 255, 255, (.45f + .5f * tw) * alpha));
    }
}

// Rise's critical slash, behind the figures: a tall lens, a halo, a body and a bright core (red; purple for a negative one),
// leaning a little ("/" for a critical hit, "\" for a negative one)
void rise_slash(ImDrawList *dl, ImVec2 c, float px, float k, float alpha, bool negative) {
    const float length = 4.2f * px * k, half = length * .5f, lean = .14f * (negative ? -1.f : 1.f);
    const int hr = negative ? 165 : 255, hg = negative ? 55 : 35, hb = negative ? 255 : 30;
    const int cr = negative ? 246 : 255, cg = negative ? 233 : 240, cb = negative ? 255 : 233;
    constexpr int N = 24;
    RibbonPt halo[N + 1], body[N + 1], core[N + 1];
    for (int i = 0; i <= N; i++) {
        const float t = -1.f + 2.f * i / N, u = std::fabs(t);
        float env = std::clamp((1 - u) / .25f, 0.f, 1.f);
        env = 1 - (1 - env) * (1 - env) * (1 - env) * .87f;  // (about 1 - (1 - env)^1.9)
        const float ws = (2 + 16 * std::pow(std::clamp(1 - u, 0.f, 1.f), 2.15f)) / 18.f;
        const float sig = (2.6f * px * k / 64.f) * 7.f * std::max(ws, .12f);
        const ImVec2 at(c.x - lean * (t * half), c.y + t * half);
        halo[i] = {at, sig * 3.6f, env * .26f};
        body[i] = {at, sig * 2.1f, env * .95f};
        core[i] = {at, sig * .85f, env};
    }
    const float nx = 1.f, ny = 0.f;
    ribbon(dl, halo, N + 1, hr, hg, hb, alpha, nx, ny);
    ribbon(dl, body, N + 1, hr, hg, hb, alpha, nx, ny);
    ribbon(dl, core, N + 1, cr, cg, cb, alpha, nx, ny);
}

// Colours of a hit's kind in each look (the paper's whites a little warm in Wilds')
constexpr ImU32 WILDS_INK[] = {IM_COL32(244, 241, 236, 0), IM_COL32(244, 241, 236, 0), IM_COL32(242, 196, 91, 0),
                               IM_COL32(154, 154, 154, 0), IM_COL32(110, 214, 196, 0)};
constexpr ImU32 RISE_INK[] = {IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0), IM_COL32(240, 180, 30, 0),
                              IM_COL32(128, 128, 128, 0), IM_COL32(110, 214, 196, 0)};

void numbers(ImDrawList *dl, const HuntView &v, const Pic &p, float h, uint64_t now) {
    const int style = std::clamp(v.number_style, 0, 2);
    const bool by_hit = v.number_colour == HUNT_COLOUR_BY_HIT;
    const float scale = std::clamp(v.number_scale, 50, 200) / 100.f, fscale = std::clamp(v.flare_scale, 50, 200) / 100.f;
    static const float SIZE_K[] = {1.f, .72f, 1.4f};  // (Medium, Small, Large)
    const float kind_size = SIZE_K[std::clamp(v.number_size, 0, 2)];
    ImFont *classic_font = ImGui::GetFont();
    ImFont *digits = style == HUNT_STYLE_CLASSIC ? classic_font : digit_font();
    // the sizes: Classic's as it was; the others a figure size 1.12 of the reference `px` (the games' own proportions)
    const float px = std::max(7.f, h * .0555f * kind_size * scale);
    const float base = style == HUNT_STYLE_CLASSIC
                           ? std::max(8.0f, std::floor(SIZES[std::clamp(v.number_size, 0, 2)] * h * scale + .5f))
                           : std::max(8.0f, std::floor(px * 1.12f + .5f));
    auto step = [&](float k) { return std::max(8.0f, std::floor(base * k + .5f)); };
    const float second = step(.6f);
    const ImU32 colour = COLOURS[std::clamp(v.number_colour, 0, 4)];
    const double life = (double)HUNT_NUMBER_NS;
    dl->PushClipRect(ImVec2(p.x0, p.y0), ImVec2(p.x0 + p.w, p.y0 + p.h), true);
    for (int i = 0; i < v.nnum; i++) {
        const HuntNumber &n = v.num[i];
        const float t = (float)((double)(now - n.born_ns) / life), secs = t * (float)(life / 1e9);
        if (!n.shown || t > 1 || now < n.born_ns) continue;
        const float jitter = (float)((int)(n.id * 37u % 9u) - 4) * JITTER * p.w * (style == HUNT_STYLE_CLASSIC ? 1.f : .6f);
        const int value = by_hit ? n.value : n.value + n.elem;  // (one colour: the whole damage, as it came)
        char text[16];
        std::snprintf(text, sizeof text, "%d", value);
        ImU32 ink = by_hit ? KIND_COLOURS[std::min<int>(n.kind, 4)] : colour;
        if (by_hit && style == HUNT_STYLE_WILDS) ink = WILDS_INK[std::min<int>(n.kind, 4)];
        if (by_hit && style == HUNT_STYLE_RISE) ink = RISE_INK[std::min<int>(n.kind, 4)];
        const bool crit = n.crit != 0;  // (the critical effects with any colour setting: they were only drawn with "By hit")
        const float cx = p.x0 + std::clamp(n.x, .04f, .96f) * p.w + jitter;
        {  // (the first draws: where on the display, how big, with which font; off the picture's top it is brought in)
            static int drawn;
            if (drawn < 30) {
                drawn++;
                rt_logf("[hunt] number %d drawn: x %.0f y %.0f of %.0fx%.0f (picture at %.0f %.0f), size %.1f, style %d, age %.2f s, font %s\n", value,
                    (double)cx, (double)(p.y0 + n.y * p.h), (double)p.w, (double)p.h, (double)p.x0, (double)p.y0, (double)base, style,
                    (double)secs, digits ? "ok" : "none");
            }
        }

        if (style == HUNT_STYLE_CLASSIC) {
            // (as the port had them: rising and fading, a dark outline)
            const float age = std::min(t, 1.f), rise = RISE * h * (1 - (1 - age) * (1 - age));
            const ImVec2 sz = classic_font->CalcTextSizeA(base, 1e9f, 0, text);
            const ImVec2 at(cx - sz.x * .5f, p.y0 + std::clamp(n.y, .06f, .94f) * p.h - rise - sz.y * .5f);
            const int a = (int)(255 * std::clamp(t < FADE ? 1 : 1 - (t - FADE) / (1 - FADE), 0.f, 1.f));
            const float o = std::max(1.f, base * .07f);
            outlined(dl, classic_font, base, at, ink, a, text, o);
            if (by_hit && n.elem > 0) {  // the element's part: smaller, in its colour
                char e[16];
                std::snprintf(e, sizeof e, "%d", n.elem);
                const ImVec2 es = classic_font->CalcTextSizeA(second, 1e9f, 0, e);
                outlined(dl, classic_font, second, ImVec2(at.x + sz.x - es.x * .3f, at.y + sz.y * .78f),
                         ELEMENT_COLOURS[std::min<int>(n.element, 5)], a, e, std::max(1.f, second * .08f));
            }
            if (n.crit > 0) {  // a critical hit: a red spark at the top right
                const float r = base * .2f * fscale, sx = at.x + sz.x + r * .6f, sy = at.y + r * .9f,
                            w = std::max(1.5f, base * .07f);
                const ImU32 c = (kSpark & 0x00ffffffu) | IM_COL32(0, 0, 0, a), s = IM_COL32(0, 0, 0, a * 3 / 4);
                for (int pass = 0; pass < 2; pass++) {
                    const float k = pass ? 1.f : 1.3f, ww = pass ? w : w + 2;
                    const ImU32 cc = pass ? c : s;
                    dl->AddLine(ImVec2(sx - r * k, sy), ImVec2(sx + r * k, sy), cc, ww);
                    dl->AddLine(ImVec2(sx, sy - r * k), ImVec2(sx, sy + r * k), cc, ww);
                    dl->AddLine(ImVec2(sx - r * .6f * k, sy - r * .6f * k), ImVec2(sx + r * .6f * k, sy + r * .6f * k), cc, ww * .7f);
                    dl->AddLine(ImVec2(sx - r * .6f * k, sy + r * .6f * k), ImVec2(sx + r * .6f * k, sy - r * .6f * k), cc, ww * .7f);
                }
            } else if (n.crit < 0) {  // a negative one: a blue line under it
                const float y = at.y + sz.y * .98f, w = std::max(2.f, base * .08f);
                dl->AddLine(ImVec2(at.x - 1, y + 1), ImVec2(at.x + sz.x + 1, y + 1), IM_COL32(0, 0, 0, a * 3 / 4), w + 2);
                dl->AddLine(ImVec2(at.x, y), ImVec2(at.x + sz.x, y), (kFeeble & 0x00ffffffu) | IM_COL32(0, 0, 0, a), w);
            }
            continue;
        }

        // Wilds: the figures start 1.2 times their size and settle to 1 in 0.2 s, stay, and in the last 0.2 s fade while
        // rising 30 px (of a 720 p picture). Rise: 0.64 -> 1.2 -> 0.88 -> 1 in a quarter second, fading in the last quarter.
        float pop, alpha = 1.f, lift = 0.f;
        const float k720 = h / 720.f;
        if (style == HUNT_STYLE_WILDS) {
            pop = lerpf(1.2f, 1.f, ease_out(secs / .2f));
            const float f = std::clamp((secs - .8f) / .2f, 0.f, 1.f);
            alpha = 1 - f, lift = 30.f * k720 * ease_out(f);
        } else {
            pop = secs < .08f ? lerpf(.64f, 1.2f, ease_out(secs / .08f))
                  : secs < .16f ? lerpf(1.2f, .88f, ease_out((secs - .08f) / .08f))
                                : lerpf(.88f, 1.f, ease_out((secs - .16f) / .1f));
            const float f = std::clamp((secs - .75f) / .25f, 0.f, 1.f);
            alpha = 1 - f, lift = 18.f * k720 * ease_out(f);
        }
        const float widen = style == HUNT_STYLE_RISE ? 1.08f : 1.f;
        const ImVec2 sz = digits->CalcTextSizeA(base, 1e9f, 0, text);
        const ImVec2 mid(cx, p.y0 + std::clamp(n.y, .06f, .94f) * p.h - lift);  // (the figures' middle)
        const ImVec2 at(mid.x - sz.x * .5f, mid.y - sz.y * .5f);
        const float baseline = mid.y + px * .38f;
        if (crit && style != HUNT_STYLE_WILDS) rise_slash(dl, mid, px * pop, fscale, alpha, n.crit < 0);  // (Rise's slash goes under the figures)
        const float edge = std::max(1.f, base * (style == HUNT_STYLE_WILDS ? .028f : .06f));
        figures(dl, digits, base, at, mid, ink, alpha, text, pop, widen, style == HUNT_STYLE_WILDS ? .8f : 1.4f, edge);
        if (crit && style == HUNT_STYLE_WILDS)  // (Wilds' flare over the figures)
            wilds_flare(dl, ImVec2(mid.x + sz.x * .5f * pop * .78f, mid.y - sz.y * .30f * pop), px * pop, fscale, alpha, n.crit < 0, secs);
        if (by_hit && n.elem > 0) {  // the element's part: smaller, in its colour, under the right end
            char e[16];
            std::snprintf(e, sizeof e, "%d", n.elem);
            const ImVec2 es = digits->CalcTextSizeA(second, 1e9f, 0, e);
            const ImVec2 ea(mid.x + (sz.x * .5f * widen - es.x * .3f) * pop, mid.y + sz.y * .28f * pop);
            figures(dl, digits, second, ImVec2(ea.x, ea.y), ImVec2(ea.x, ea.y), ELEMENT_COLOURS[std::min<int>(n.element, 5)], alpha,
                    e, 1.f, 1.f, 0.f, std::max(1.f, second * .04f));
        }
    }
    dl->PopClipRect();
}

// Where the bars were drawn last (display pixels: their plates' block) and when: the editors' frame for them
// (hunt_bars_rect)
std::atomic<float> g_rect[4];
std::atomic<uint64_t> g_rect_ns{0};

// A part of the game's HUD where it was drawn last (display pixels: touch_hud_zone, its art and a margin), else where the
// HUD puts it (hud_parts.h hud_box, with the player's moves); false while it is hidden
bool part_box(int part, const Pic &p, float w, float h, float r[4]) {
    if (touch_hud_zone(part, w, h, r)) return true;
    int prof = g_hud_prof_now;
    if (prof < 0 || prof >= HUD_PROFILES) prof = g_touch_hud ? HUD_TOUCH : HUD_PLAIN;
    if (g_hud_hidden[prof][part]) return false;
    float b[4];
    hud_box(part, prof, g_hud_arts_top, b);
    r[0] = p.x0 + b[0] * p.w / 1280.0f, r[1] = p.y0 + b[1] * p.h / 720.0f;
    r[2] = p.x0 + b[2] * p.w / 1280.0f, r[3] = p.y0 + b[3] * p.h / 720.0f;
    return true;
}

// Where the HUD leaves room for the bars at their own place (MH4U's hunt_bars_room, for MHGU's HUD): they end left of the
// target camera, in the top right corner (MH4U's: under the parts in the corner; here the minimap sits under the camera),
// and start after the hunter's health and stamina, or go under them
struct Room {
    float right, left, under;
};
Room room_of(const Pic &p, float w, float h) {
    const float m = kMargin * p.h;
    Room r{p.x0 + p.w - m, p.x0, p.y0};
    float z[4];
    if (part_box(HP_TARGET, p, w, h, z) && z[1] < p.y0 + .34f * p.h && z[0] > p.x0 + .5f * p.w)
        r.right = std::min(r.right, z[0] - m);
    if (part_box(HP_BARS, p, w, h, z) && z[1] < p.y0 + .34f * p.h) r.left = z[2], r.under = z[3];
    return r;
}

// ---- the Wilds look of the monster bars (MonsterBarStyle = Wilds): a line like the hunter's, not a plate: an emerald line
// with a pale twist (gold below half, red below a quarter), a tick where the fill ends, a salmon chunk for the damage just
// dealt that shortens by itself, a dark track, bone ornaments at both ends; the name over the line's left end and the
// figures over its right (all of it drawn here)
struct BarTrail {
    char name[48];
    float fill, trail;     // the fill drawn last frame, the chunk's far end (fractions)
    uint64_t hold_until, last_ns;
};
BarTrail g_trail[HUNT_BARS];

// the chunk of recent damage: stays at the old end for 0.7 s after a drop, then shortens
float trail_of(int slot, const char *name, float fill, uint64_t now) {
    BarTrail &t = g_trail[slot];
    if (std::strcmp(t.name, name) != 0 || now - t.last_ns > 1500000000ull) {  // (another monster here, or not drawn for a while)
        std::snprintf(t.name, sizeof t.name, "%s", name);
        t.fill = t.trail = fill, t.hold_until = 0;
    }
    const float dt = t.last_ns && now > t.last_ns ? (float)((double)(now - t.last_ns) / 1e9) : 0.f;
    if (fill < t.fill - 1e-4f) t.trail = std::max(t.trail, t.fill), t.hold_until = now + 700000000ull;
    if (fill >= t.trail) t.trail = fill;
    else if (now > t.hold_until) t.trail = std::max(fill, t.trail - dt * .30f);
    t.fill = fill, t.last_ns = now;
    return t.trail;
}

void bone_line(ImDrawList *dl, const ImVec2 *pts, int n, float a, float w) {
    dl->AddPolyline(pts, n, rgba(214, 204, 170, a), 0, w);
}

// A monster in another zone is drawn fainter (`a`)
// Text that reads over any scene: a soft dark halo, a dark outline, then the letters (white names vanish on pale scenery)
void legible(ImDrawList *dl, ImFont *font, float size, ImVec2 at, ImU32 col, const char *text, float a) {
    // (a thin outline: the thick one filled the small letters' counters and made the names hard to read)
    static const float DX[8] = {1, .7071f, 0, -.7071f, -1, -.7071f, 0, .7071f}, DY[8] = {0, .7071f, 1, .7071f, 0, -.7071f, -1, -.7071f};
    for (int k = 0; k < 8; k++) dl->AddText(font, size, ImVec2(at.x + DX[k] * size * .11f, at.y + DY[k] * size * .11f + size * .03f), rgba(0, 0, 0, .20f * a), text);
    for (int k = 0; k < 8; k += 1) dl->AddText(font, size, ImVec2(at.x + DX[k] * size * .038f, at.y + DY[k] * size * .038f), rgba(0, 0, 0, .78f * a), text);
    dl->AddText(font, size, at, col, text);
    dl->AddText(font, size, ImVec2(at.x + size * .012f, at.y), col, text);  // (a hair of weight: the letters read bolder inside the thin edge)
}

// Coloured dots over a monster's name for what it suffers (poison purple, paralysis yellow, sleep blue, stun orange, blast
// pink, tired teal) and a red pulsing one for its rage
void status_dots(ImDrawList *dl, float x, float y, float u, unsigned st, uint64_t now) {
    static const struct { unsigned bit; int r, g, b; } D[] = {{HUNT_ST_RAGE, 236, 48, 44}, {HUNT_ST_POISON, 176, 84, 230}, {HUNT_ST_PARALYSIS, 246, 220, 70},
                                                              {HUNT_ST_SLEEP, 90, 160, 255}, {HUNT_ST_STUN, 255, 150, 50}, {HUNT_ST_BLAST, 255, 120, 190}, {HUNT_ST_TIRED, 70, 214, 200}};
    const float pulse = (float)std::sin((double)now / 1e9 * 6) * .5f + .5f;
    int n = 0;
    for (const auto &d : D) {
        if (!(st & d.bit)) continue;
        const float cx = x + (3.2f + 7.f * n++) * u, r = (d.bit == HUNT_ST_RAGE ? 2.9f + .5f * pulse : 2.8f) * u;
        glow(dl, ImVec2(cx, y), r * 2.8f, r * 2.8f, d.r, d.g, d.b, d.bit == HUNT_ST_RAGE ? .35f + .25f * pulse : .22f);
        dl->AddCircleFilled(ImVec2(cx, y), r + .9f * u, rgba(0, 0, 0, .7f));
        dl->AddCircleFilled(ImVec2(cx, y), r, rgba(d.r, d.g, d.b, 1.f));
        dl->AddCircleFilled(ImVec2(cx - r * .3f, y - r * .35f), r * .35f, rgba(255, 255, 255, .6f));
    }
}

// A notice when a monster starts to suffer something or gets angry: its word in a strip that opens from the middle under the
// bars, holds a few seconds and fades (the dots that sat over the names are gone). Rage and tiredness are read; the
// ailments' bits come with the marks' decoding
struct Alert { int kind; unsigned bit; int r, g, b; uint64_t t0; };
Alert g_alert[4];
unsigned g_prev_state[8];
char g_prev_name[8][48];
bool g_prev_known[8];

const char *alert_word(unsigned bit, bool es) {
    switch (bit) {
    case HUNT_ST_RAGE: return es ? "ENFURECIDO" : "ENRAGED";
    case HUNT_ST_TIRED: return es ? "AGOTADO" : "EXHAUSTED";
    case HUNT_ST_POISON: return es ? "ENVENENADO" : "POISONED";
    case HUNT_ST_PARALYSIS: return es ? "PARALIZADO" : "PARALYZED";
    case HUNT_ST_SLEEP: return es ? "DORMIDO" : "ASLEEP";
    case HUNT_ST_STUN: return es ? "ATURDIDO" : "STUNNED";
    case HUNT_ST_BLAST: return es ? "EXPLOSION" : "BLASTBLIGHT";
    }
    return "";
}

void alerts_track(const HuntView &v, uint64_t now) {
    static const struct { unsigned bit; int r, g, b; } C[] = {{HUNT_ST_RAGE, 236, 56, 48}, {HUNT_ST_TIRED, 70, 214, 200}, {HUNT_ST_POISON, 176, 84, 230},
                                                              {HUNT_ST_PARALYSIS, 246, 220, 70}, {HUNT_ST_SLEEP, 90, 160, 255}, {HUNT_ST_STUN, 255, 150, 50},
                                                              {HUNT_ST_BLAST, 255, 120, 190}};
    for (int i = 0; i < v.nbar && i < 8; i++) {
        const HuntBar &b = v.bar[i];
        const bool same = g_prev_known[i] && std::strcmp(g_prev_name[i], b.name) == 0;
        const unsigned rise = same ? b.state & ~g_prev_state[i] : 0u;  // (a monster that comes in already angry: no notice)
        g_prev_known[i] = true, g_prev_state[i] = b.state;
        std::snprintf(g_prev_name[i], sizeof g_prev_name[i], "%s", b.name);
        for (const auto &c : C) {
            if (!(rise & c.bit)) continue;
            for (int k = 3; k > 0; k--) g_alert[k] = g_alert[k - 1];  // (the newest on top)
            g_alert[0] = {1, c.bit, c.r, c.g, c.b, now};
        }
    }
}

// letters with a little air between them, centred on `mid`
void spaced(ImDrawList *dl, ImFont *font, float size, ImVec2 mid, ImU32 col, const char *t, float air, float a) {
    float wd = 0;
    for (const char *c = t; *c; c++) wd += font->CalcTextSizeA(size, 1e9f, 0, c, c + 1).x + air;
    wd -= air;
    float x = mid.x - wd * .5f;
    for (const char *c = t; *c; c++) {
        const float cw = font->CalcTextSizeA(size, 1e9f, 0, c, c + 1).x;
        char one[2] = {*c, 0};
        legible(dl, font, size, ImVec2(x, mid.y - size * .5f), col, one, a);
        x += cw + air;
    }
}

void alerts_draw(ImDrawList *dl, ImFont *font, float cx, float y, float u, uint64_t now) {
    const bool es = config_language() == 1;
    float yy = y;
    for (auto &al : g_alert) {
        if (!al.kind) continue;
        const float secs = (float)((double)(now - al.t0) / 1e9), life = 3.6f;
        if (secs > life) {
            al.kind = 0;
            continue;
        }
        const float open = ease_out(std::clamp(secs / .22f, 0.f, 1.f)), fade = std::clamp((life - secs) / .5f, 0.f, 1.f);
        const float a = std::min(1.f, secs / .08f) * fade;
        const char *word = alert_word(al.bit, es);
        const float size = 15.f * u, air = 3.4f * u;
        float tw = 0;
        for (const char *c = word; *c; c++) tw += font->CalcTextSizeA(size, 1e9f, 0, c, c + 1).x + air;
        const float half = (tw * .5f + 34.f * u) * open, hh = 14.f * u, my = yy + hh;
        const ImU32 dark0 = rgba(8, 8, 10, 0.f), dark1 = rgba(8, 8, 10, .74f * a);
        // the strip: dark in the middle, fading to both ends; a fine line of the colour above and below it
        dl->AddRectFilledMultiColor(ImVec2(cx - half, my - hh), ImVec2(cx, my + hh), dark0, dark1, dark1, dark0);
        dl->AddRectFilledMultiColor(ImVec2(cx, my - hh), ImVec2(cx + half, my + hh), dark1, dark0, dark0, dark1);
        const ImU32 c0 = rgba(al.r, al.g, al.b, 0.f), c1 = rgba(al.r, al.g, al.b, .95f * a);
        for (int side = 0; side < 2; side++) {
            const float ly = side ? my + hh - 1.2f * u : my - hh;
            dl->AddRectFilledMultiColor(ImVec2(cx - half, ly), ImVec2(cx, ly + 1.2f * u), c0, c1, c1, c0);
            dl->AddRectFilledMultiColor(ImVec2(cx, ly), ImVec2(cx + half, ly + 1.2f * u), c1, c0, c0, c1);
        }
        // a diamond at each end of the word, the colour's
        for (int side = -1; side <= 1; side += 2) {
            const float dx = cx + side * (tw * .5f + 15.f * u) * open, r = 4.2f * u;
            const ImVec2 d[4] = {ImVec2(dx, my - r), ImVec2(dx + r, my), ImVec2(dx, my + r), ImVec2(dx - r, my)};
            dl->AddConvexPolyFilled(d, 4, rgba(al.r, al.g, al.b, a));
            dl->AddPolyline(d, 4, rgba(0, 0, 0, .55f * a), ImDrawFlags_Closed, 1.f);
        }
        if (open > .5f) spaced(dl, font, size, ImVec2(cx, my), rgba(255, 244, 232, a * std::clamp((open - .5f) * 2.f, 0.f, 1.f)), word, air, a);
        yy += hh * 2.f + 5.f * u;
    }
}

void bar_wilds(ImDrawList *dl, ImFont *font, ImFont *digits, float x, float cy, float bw, float u, int slot, const HuntBar &b,
               uint64_t now) {
    const float a = b.here ? 1.f : .5f, fr = b.max > 0 ? std::clamp((float)b.hp / (float)b.max, 0.f, 1.f) : 0.f;
    const float x0 = x + 14 * u, x1 = x + bw - 12 * u, xe = x0 + (x1 - x0) * fr;
    const float trail = std::min(1.f, trail_of(slot, b.name, fr, now));
    const int cr = fr > .5f ? 60 : fr > .25f ? 255 : 236, cg = fr > .5f ? 220 : fr > .25f ? 208 : 72, cb = fr > .5f ? 84 : fr > .25f ? 70 : 58;
    const int hr = fr > .5f ? 186 : fr > .25f ? 255 : 255, hg = fr > .5f ? 255 : fr > .25f ? 240 : 190, hb = fr > .5f ? 190 : fr > .25f ? 170 : 170;
    // the track: dark, from the fill's end to the right
    dl->AddLine(ImVec2(xe, cy), ImVec2(x1, cy), rgba(6, 10, 10, .78f * a), 5.6f * u);
    dl->AddLine(ImVec2(xe, cy), ImVec2(x1, cy), rgba(24, 30, 30, .67f * a), 3.4f * u);
    if (trail > fr + .002f) {  // the salmon chunk
        const float xt = x0 + (x1 - x0) * trail;
        dl->AddRectFilled(ImVec2(xe, cy - 4 * u), ImVec2(xt, cy + 4 * u), rgba(236, 122, 98, .80f * a));
        dl->AddRectFilled(ImVec2(xe, cy - 4 * u), ImVec2(xt, cy - 2.4f * u), rgba(255, 170, 140, .59f * a));
    }
    // the line: two strands with a twist (slow waves), a glow round them and a pale highlight
    const double sec = (double)now / 1e9;
    constexpr int N = 72;
    static ImVec2 s1[N + 1], s2[N + 1], hl[N + 1];
    const int n = std::clamp((int)((xe - x0) / (3.f * u)), 2, N);
    for (int i = 0; i <= n; i++) {
        const float t = (float)i / n, xx = x0 + (xe - x0) * t, env = std::sqrt(std::max(0.f, std::sin(3.14159265f * t)));
        const float w1 = 1.4f * env * std::sin(t * 14.f + (float)sec * 2.0f), w2 = 1.2f * env * std::sin(t * 11.f + 2.4f - (float)sec * 1.6f);
        s1[i] = ImVec2(xx, cy + w1 * u), s2[i] = ImVec2(xx, cy + w2 * u), hl[i] = ImVec2(xx, cy + w1 * u - .6f * u);
    }
    if (fr > 0) {
        dl->AddPolyline(s1, n + 1, rgba(cr, cg, cb, .20f * a), 0, 8.f * u);
        dl->AddPolyline(s1, n + 1, rgba(cr, cg, cb, .30f * a), 0, 5.6f * u);
        dl->AddPolyline(s1, n + 1, rgba(cr, cg, cb, a), 0, 3.6f * u);
        dl->AddPolyline(s2, n + 1, rgba(cr, cg, cb, .94f * a), 0, 3.0f * u);
        dl->AddPolyline(hl, n + 1, rgba(hr, hg, hb, .75f * a), 0, std::max(1.f, 1.0f * u));
    }
    // the tick where the fill ends: a thin bar and a small diamond
    dl->AddLine(ImVec2(xe, cy - 7 * u), ImVec2(xe, cy + 7 * u), rgba(cr, cg, cb, a), std::max(1.f, 1.6f * u));
    const ImVec2 dm[4] = {ImVec2(xe, cy - 8 * u), ImVec2(xe + 1.3f * u, cy), ImVec2(xe, cy + 8 * u), ImVec2(xe - 1.3f * u, cy)};
    dl->AddConvexPolyFilled(dm, 4, rgba(hr, hg, hb, .9f * a));
    // the bone ornaments: an arrow head with curls at the left, a three-pronged fan at the right
    const float ow = std::max(1.f, .9f * u), ax = x0 - 3 * u;
    const ImVec2 l1[3] = {ImVec2(ax, cy), ImVec2(ax - 6 * u, cy - 3.5f * u), ImVec2(ax - 9 * u, cy - 2.2f * u)};
    const ImVec2 l2[3] = {ImVec2(ax, cy), ImVec2(ax - 6 * u, cy + 3.5f * u), ImVec2(ax - 9 * u, cy + 2.2f * u)};
    const ImVec2 l3[2] = {ImVec2(ax - 11 * u, cy), ImVec2(ax - 1 * u, cy)};
    bone_line(dl, l1, 3, .78f * a, ow), bone_line(dl, l2, 3, .78f * a, ow), bone_line(dl, l3, 2, .62f * a, std::max(1.f, .7f * u));
    const float fx = x1 + 1 * u;
    for (int sgn = -1; sgn <= 1; sgn += 2) {
        const ImVec2 r[3] = {ImVec2(fx, cy), ImVec2(fx + 6 * u, cy + sgn * 4.5f * u), ImVec2(fx + 10 * u, cy + sgn * 3 * u)};
        bone_line(dl, r, 3, .86f * a, ow);
    }
    const ImVec2 r3[2] = {ImVec2(fx - 5 * u, cy), ImVec2(fx + 9 * u, cy)};
    bone_line(dl, r3, 2, .86f * a, ow);
    // the name over the line's left end, the figures over its right
    const float ns = std::max(7.f, std::floor(13.f * u + .5f)), ds = std::max(7.f, std::floor(11.5f * u + .5f));
    char name[64];
    const float nw = fit_name(font, ns, b.name, (x1 - x0) * .5f, name, sizeof name);
    if (nw > 0) {
        const ImVec2 at(x0 + 2 * u, cy - 7 * u - ns * .86f);
        legible(dl, font, ns, at, rgba(255, 252, 240, a), name, a);
    }
    char t[40];
    std::snprintf(t, sizeof t, "%d / %d", b.hp, b.max);
    const ImVec2 ts = digits->CalcTextSizeA(ds, 1e9f, 0, t);
    const ImVec2 at(x1 - 2 * u - ts.x, cy - 7 * u - ds * .86f);
    dl->AddText(digits, ds, ImVec2(at.x + ds * .06f, at.y + ds * .07f), rgba(0, 0, 0, .8f * a), t);
    dl->AddText(digits, ds, at, rgba(214, 218, 204, .92f * a), t);
}

// ---- the third look of the monster bars (MonsterBarStyle = Video): the bar of the user's modded game, recreated: a blue
// parallelogram leaning to the right with a lighter top half and faint segment marks, a thin orange line under it, the
// name over the left end, "health / most" under the name and the percent over the right end
void quad_grad(ImDrawList *dl, ImVec2 tl, ImVec2 tr, ImVec2 br, ImVec2 bl, ImU32 top, ImU32 bottom) {
    tri(dl, tl, top, tr, top, br, bottom);
    tri(dl, tl, top, br, bottom, bl, bottom);
}

void bar_video(ImDrawList *dl, ImFont *font, ImFont *digits, float x, float y, float bw, float u, const HuntBar &b) {
    const float a = b.here ? 1.f : .5f, fr = b.max > 0 ? std::clamp((float)b.hp / (float)b.max, 0.f, 1.f) : 0.f;
    const float x0 = x + 4 * u, x1 = x + bw - 8 * u, xe = x0 + (x1 - x0) * fr;
    const float by = y + 23 * u, bh = 5.5f * u, lean = 2.2f * u;  // (the bar's top, its height, how far the top leans right)
    // the track of what is lost: dark and faint
    quad_grad(dl, ImVec2(xe + lean, by), ImVec2(x1 + lean, by), ImVec2(x1, by + bh), ImVec2(xe, by + bh), rgba(8, 18, 36, .55f * a),
              rgba(8, 18, 36, .70f * a));
    if (fr > 0) {  // the blue: lighter on top, deeper below, a fine light rim along the top
        quad_grad(dl, ImVec2(x0 + lean, by), ImVec2(xe + lean, by), ImVec2(xe, by + bh), ImVec2(x0, by + bh), rgba(96, 188, 255, a),
                  rgba(30, 112, 226, a));
        dl->AddLine(ImVec2(x0 + lean, by + .4f * u), ImVec2(xe + lean, by + .4f * u), rgba(190, 228, 255, .55f * a), std::max(1.f, .8f * u));
        for (int k = 1; k < 10; k++) {  // the segment marks, leaning the same way
            const float tx = x0 + (x1 - x0) * (float)k / 10.f;
            if (tx >= xe - 1) break;
            dl->AddLine(ImVec2(tx + lean, by), ImVec2(tx, by + bh), rgba(10, 52, 140, .38f * a), std::max(1.f, .8f * u));
        }
    }
    // the thin orange line under it, a little longer than the bar's track on both sides
    const float oy = by + bh + 1.6f * u, oh = 2.0f * u;
    {  // (the line is the monster's stamina when the game says it: it runs out with its attacks and the line shortens; tired, it is teal)
        const float sf = b.stam >= 0.f ? b.stam : 1.f, lx0 = x0 + 2 * u + lean * .5f, lx1 = x1 + 4 * u + lean * .5f;
        const bool tired = (b.state & HUNT_ST_TIRED) != 0;
        if (b.stam >= 0.f) dl->AddRectFilled(ImVec2(lx0, oy), ImVec2(lx1, oy + oh), rgba(12, 14, 18, .55f * a));
        const float lw = (lx1 - lx0) * sf;
        quad_grad(dl, ImVec2(lx0, oy), ImVec2(lx0 + lw, oy), ImVec2(lx0 + lw - 2 * u, oy + oh), ImVec2(lx0 - 2 * u, oy + oh),
                  tired ? rgba(120, 226, 214, a) : rgba(244, 126, 56, a), tired ? rgba(60, 168, 160, a) : rgba(206, 84, 28, a));
    }
    // the name, "health / most", and the percent
    const float ns = std::max(7.f, std::floor(10.5f * u + .5f)), ds = std::max(7.f, std::floor(10.f * u + .5f));
    char name[64];
    if (fit_name(font, ns, b.name, (x1 - x0) * .6f, name, sizeof name) > 0) {
        const ImVec2 at(x0 + 1 * u, y + 1 * u);
        legible(dl, font, ns, at, rgba(236, 240, 244, a), name, a);
    }
    char cur[16], mx[24];
    std::snprintf(cur, sizeof cur, "%d", b.hp);
    std::snprintf(mx, sizeof mx, " / %d", b.max);
    const float hy = y + 1 * u + ns + 1.5f * u;
    const ImVec2 cs = digits->CalcTextSizeA(ds, 1e9f, 0, cur);
    legible(dl, digits, ds, ImVec2(x0 + 1 * u, hy), rgba(232, 236, 240, a), cur, a);
    legible(dl, digits, ds, ImVec2(x0 + 1 * u + cs.x, hy), rgba(170, 176, 184, a), mx, a);
    char pc[8];
    std::snprintf(pc, sizeof pc, "%d", (int)(fr * 100.f + .5f));
    const ImVec2 ps = digits->CalcTextSizeA(ds, 1e9f, 0, pc), ss = digits->CalcTextSizeA(ds * .8f, 1e9f, 0, " %");
    const float px = x1 - ps.x - ss.x;
    legible(dl, digits, ds, ImVec2(px, hy), rgba(232, 236, 240, a), pc, a);
    legible(dl, digits, ds * .8f, ImVec2(px + ps.x, hy + ds * .15f), rgba(170, 176, 184, a), " %", a);
}

// ---- the hunter's HUD as Monster Hunter Wilds draws it (HunterHud). Health: two thin strands of green that weave about each
// other over a dark edge, a round emblem at the left, a tick where the fill ends and a pair of rings at the far end. Stamina
// under it: one gold line with the same edge and a diamond emblem; while it is spent only a streak with an arrow head is lit
// and the emblem grows wings. Sharpness: a silver blade (curved tip, a ring on a rod for a guard) filled in the level's
// colour, a blue mark at the fill's end. The weapon's own gauge: a dark red bar with a bright red edge. Health lost is
// held as a thick salmon block that collapses into a thin red line shortening to the new end, the waves swell and settle;
// health gained sweeps a light along the line; low health makes the strands beat; everything slides in when a quest begins.
// The figures come from huntaids.c (HuntHunter: a part with no figure yet is not drawn)
struct HudAnim {
    int hp = -1, sh = -1;  // health and sharpness drawn last frame
    float old_end = 0;     // where the lost health began, in health units
    float old_sh = 0;      // where the lost sharpness began (0..1)
    float st = 1, wg = -1;
    uint64_t first_ns = 0, hit_ns = 0, heal_ns = 0, sh_ns = 0, wg_ns = 0, last_ns = 0, act_ns = 0;
    float sopen = 0;      // the stamina line alone: out under 35% so you know when to stop running
    float open = 0;       // how far the lines are out of the emblem (0 drawn back, 1 out)
    // (the reactive touches) a hard hit that leaves the hunter low: the alarm's start; a heal to full in one jump: the ring's;
    // the stamina's last refill: the gold flash's; the stamina of the last frame
    uint64_t alarm_ns = 0, rapid_ns = 0, stfull_ns = 0;
    float st_prev = -1;
};
HudAnim g_hud;

float smooth01(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3 - 2 * t); }

void sharp_colour(int level, int *r, int *g, int *b) {
    static const int C[7][3] = {{214, 62, 52}, {236, 134, 52}, {244, 214, 76}, {120, 200, 84}, {76, 140, 230}, {236, 240, 244}, {160, 100, 220}};
    const int *c = C[std::clamp(level, 0, 6)];
    *r = c[0], *g = c[1], *b = c[2];
}

// A convex shape filled from `top` colour to `bottom` colour by height
void fan_v(ImDrawList *dl, const ImVec2 *p, int n, float y0, float y1, ImU32 top, ImU32 bottom) {
    auto col = [&](float y) {
        const float t = std::clamp((y - y0) / std::max(.001f, y1 - y0), 0.f, 1.f);
        const ImVec4 a = ImGui::ColorConvertU32ToFloat4(top), b = ImGui::ColorConvertU32ToFloat4(bottom);
        return ImGui::GetColorU32(ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t));
    };
    for (int i = 1; i + 1 < n; i++) tri(dl, p[0], col(p[0].y), p[i], col(p[i].y), p[i + 1], col(p[i + 1].y));
}

// ---- the weapons' own gauges (HunterHud), one design for each, drawn in Wilds' manner: a dark body with a bright edge, the
// fill from the left, a pulse when full. Weapons whose HUD has no gauge of this port's (Sword and Shield, Hunting Horn, Lance,
// the bowguns) draw nothing here
// A rounded bar of `w` by `h` filled `f` of the way in a colour (the fill darker below, lit above), a glow behind it when `lit`
void pill(ImDrawList *dl, float x, float y, float w, float h, float f, int r, int g, int b, float ha, float u, float lit) {
    f = std::clamp(f, 0.f, 1.f);
    if (lit > .01f) glow(dl, ImVec2(x + w * .5f, y + h * .5f), w * .62f, h * 1.7f, r, g, b, .3f * lit * ha);
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), rgba(14, 10, 12, .9f * ha), h * .5f);
    if (f > 0) {
        dl->PushClipRect(ImVec2(x, y - 1), ImVec2(x + w * f + .5f, y + h + 1), true);
        dl->AddRectFilled(ImVec2(x + 1.2f * u, y + 1.2f * u), ImVec2(x + w - 1.2f * u, y + h - 1.2f * u), rgba((int)(r * .78f), (int)(g * .78f), (int)(b * .78f), ha), h * .42f);
        dl->AddRectFilled(ImVec2(x + 1.2f * u, y + 1.2f * u), ImVec2(x + w - 1.2f * u, y + h * .5f), rgba(std::min(255, r + 70), std::min(255, g + 70), std::min(255, b + 70), .5f * ha), h * .3f);
        dl->PopClipRect();
    }
    dl->AddRect(ImVec2(x + 1.8f * u, y + 1.8f * u), ImVec2(x + w - 1.8f * u, y + h - 1.8f * u), rgba(std::min(255, r + 60), std::min(255, g + 60), std::min(255, b + 60), .45f * ha), h * .4f, 0, std::max(1.f, .8f * u));
    dl->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), rgba(0, 0, 0, .8f * ha), h * .5f, 0, 2.6f * u);
    dl->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), rgba(std::min(255, r + 40), std::min(255, g + 40), std::min(255, b + 40), .95f * ha), h * .5f, 0, std::max(1.f, 1.1f * u));
}
// Marks across a bar at the given fractions
void ticks(ImDrawList *dl, float x, float y, float w, float h, const float *at, int n, float ha, float u) {
    for (int i = 0; i < n; i++) dl->AddLine(ImVec2(x + w * at[i], y - .6f * u), ImVec2(x + w * at[i], y + h + .6f * u), rgba(235, 235, 225, .75f * ha), std::max(1.f, .9f * u));
}
// A pip: shape 0 a diamond, 1 a disc, 2 a small rounded block
void pip(ImDrawList *dl, float cx, float cy, float rad, int shape, bool lit, int r, int g, int b, float ha, float u, float pulse) {
    if (lit) glow(dl, ImVec2(cx, cy), rad * 3.2f, rad * 3.2f, r, g, b, (.28f + .2f * pulse) * ha);
    const ImU32 body = lit ? rgba(r, g, b, ha) : rgba(30, 26, 28, .85f * ha), edge = lit ? rgba(std::min(255, r + 80), std::min(255, g + 80), std::min(255, b + 80), ha) : rgba(120, 112, 112, .8f * ha);
    if (shape == 0) {
        const ImVec2 d[4] = {ImVec2(cx, cy - rad), ImVec2(cx + rad * .8f, cy), ImVec2(cx, cy + rad), ImVec2(cx - rad * .8f, cy)};
        dl->AddConvexPolyFilled(d, 4, body), dl->AddQuad(d[0], d[1], d[2], d[3], edge, std::max(1.f, u));
    } else if (shape == 1)
        dl->AddCircleFilled(ImVec2(cx, cy), rad, body), dl->AddCircle(ImVec2(cx, cy), rad, edge, 0, std::max(1.f, u));
    else
        dl->AddRectFilled(ImVec2(cx - rad, cy - rad * .8f), ImVec2(cx + rad, cy + rad * .8f), body, rad * .35f), dl->AddRect(ImVec2(cx - rad, cy - rad * .8f), ImVec2(cx + rad, cy + rad * .8f), edge, rad * .35f, 0, std::max(1.f, u));
}

// A chamfered bar (slanted ends as Wilds' gauges), `f` filled: a dark body, the fill lit from the top, thin dark gaps at the marks `mk`,
// a bright edge and a bright tip; `lit` adds a glow and a sheen that runs along it
void bevel_bar(ImDrawList *dl, float x, float y, float w, float h, float f, int r, int g, int b, float ha, float u, float lit, const float *mk, int nmk, double sec) {
    f = std::clamp(f, 0.f, 1.f);
    const float sl = h * .5f, bw = w - sl;
    auto X = [&](float t, bool top) { return x + (top ? sl : 0.f) + bw * t; };
    if (lit > .01f) glow(dl, ImVec2(x + w * .5f, y + h * .5f), w * .6f, h * 1.9f, r, g, b, .3f * lit * ha);
    const ImVec2 body[4] = {ImVec2(X(0, true), y), ImVec2(X(1, true), y), ImVec2(X(1, false), y + h), ImVec2(X(0, false), y + h)};
    dl->AddConvexPolyFilled(body, 4, rgba(12, 12, 14, .9f * ha));
    if (f > .001f) {
        const ImVec2 fl[4] = {ImVec2(X(0, true), y), ImVec2(X(f, true), y), ImVec2(X(f, false), y + h), ImVec2(X(0, false), y + h)};
        fan_v(dl, fl, 4, y, y + h, rgba(std::min(255, r + 60), std::min(255, g + 60), std::min(255, b + 60), ha), rgba((int)(r * .62f), (int)(g * .62f), (int)(b * .62f), ha));
        dl->AddLine(ImVec2(X(0, true) + 1.5f * u, y + 1.5f * u), ImVec2(X(f, true), y + 1.5f * u), rgba(255, 255, 255, .45f * ha), std::max(1.f, .9f * u));
        if (lit > .01f) {  // a sheen running along the fill
            const float p = (float)std::fmod(sec * .7, 1.6) - .3f, t0 = p * f, t1 = t0 + .12f * f;
            const ImVec2 sh[4] = {ImVec2(X(std::clamp(t0, 0.f, f), true), y), ImVec2(X(std::clamp(t1, 0.f, f), true), y), ImVec2(X(std::clamp(t1, 0.f, f), false), y + h), ImVec2(X(std::clamp(t0, 0.f, f), false), y + h)};
            dl->AddConvexPolyFilled(sh, 4, rgba(255, 255, 255, .3f * lit * ha));
        }
        dl->AddLine(ImVec2(X(f, true), y), ImVec2(X(f, false), y + h), rgba(255, 255, 255, .85f * ha), std::max(1.f, 1.3f * u));
    }
    for (int i = 0; i < nmk; i++) dl->AddLine(ImVec2(X(mk[i], true), y - .5f * u), ImVec2(X(mk[i], false), y + h + .5f * u), rgba(8, 8, 10, .95f * ha), std::max(1.6f, 1.8f * u));
    dl->AddPolyline(body, 4, rgba(0, 0, 0, .85f * ha), ImDrawFlags_Closed, 2.8f * u);
    dl->AddPolyline(body, 4, rgba(std::min(255, r + 70), std::min(255, g + 70), std::min(255, b + 70), .9f * ha), ImDrawFlags_Closed, std::max(1.f, 1.f * u));
}
// A slanted slash mark (a level / charge stage), lit or dark
void slash_pip(ImDrawList *dl, float cx, float cy, float hh, bool lit, int r, int g, int b, float ha, float u, float pulse) {
    const float sl = hh * .45f, wd = 2.2f * u;
    const ImVec2 p[4] = {ImVec2(cx - hh * 0 + sl, cy - hh), ImVec2(cx + sl + wd, cy - hh), ImVec2(cx + wd - sl, cy + hh), ImVec2(cx - sl, cy + hh)};
    if (lit) glow(dl, ImVec2(cx, cy), hh * 1.8f, hh * 1.8f, r, g, b, (.28f + .2f * pulse) * ha);
    dl->AddConvexPolyFilled(p, 4, lit ? rgba(r, g, b, ha) : rgba(26, 24, 26, .85f * ha));
    dl->AddPolyline(p, 4, lit ? rgba(std::min(255, r + 80), std::min(255, g + 80), std::min(255, b + 80), ha) : rgba(120, 112, 112, .8f * ha), ImDrawFlags_Closed, std::max(1.f, .9f * u));
}
// A ring gauge: a dark ring, `f` of it lit clockwise from the top, tick marks around, and what is inside drawn by the caller
void ring_gauge(ImDrawList *dl, float cx, float cy, float rad, float f, int r, int g, int b, float ha, float u, float lit, int nticks) {
    f = std::clamp(f, 0.f, 1.f);
    if (lit > .01f) glow(dl, ImVec2(cx, cy), rad * 1.9f, rad * 1.9f, r, g, b, .3f * lit * ha);
    dl->AddCircleFilled(ImVec2(cx, cy), rad + 1.2f * u, rgba(10, 10, 12, .88f * ha), 40);
    const float a0 = -1.5707963f;
    dl->PathArcTo(ImVec2(cx, cy), rad - 1.6f * u, a0, a0 + 6.2831853f, 48), dl->PathStroke(rgba(40, 38, 40, .9f * ha), 0, 2.6f * u);
    if (f > .003f) {
        dl->PathArcTo(ImVec2(cx, cy), rad - 1.6f * u, a0, a0 + 6.2831853f * f, 48), dl->PathStroke(rgba(r, g, b, ha), 0, 2.6f * u);
        dl->PathArcTo(ImVec2(cx, cy), rad - 2.9f * u, a0, a0 + 6.2831853f * f, 48), dl->PathStroke(rgba(std::min(255, r + 90), std::min(255, g + 90), std::min(255, b + 90), .6f * ha), 0, std::max(1.f, .8f * u));
    }
    for (int i = 0; i < nticks; i++) {
        const float a = a0 + 6.2831853f * i / nticks, c = std::cos(a), sn = std::sin(a);
        dl->AddLine(ImVec2(cx + c * (rad + .4f * u), cy + sn * (rad + .4f * u)), ImVec2(cx + c * (rad + 2.6f * u), cy + sn * (rad + 2.6f * u)), rgba(220, 214, 190, .8f * ha), std::max(1.f, .9f * u));
    }
    dl->AddCircle(ImVec2(cx, cy), rad + 1.2f * u, rgba(0, 0, 0, .8f * ha), 40, 2.2f * u);
    dl->AddCircle(ImVec2(cx, cy), rad + 1.2f * u, rgba(200, 194, 170, .8f * ha), 40, std::max(1.f, .9f * u));
}

void weapon_hud(ImDrawList *dl, const HuntHunter &H, float x, float y, float u, uint64_t now, float ha) {
    const double sec = (double)now / 1e9;
    const float pulse = (float)std::sin(sec * 5) * .5f + .5f, f = H.wg_max > 0 ? std::clamp(H.wg / H.wg_max, 0.f, 1.f) : 0.f;
    const float W = 96 * u, h = 9 * u;
    switch (H.weapon) {
    case 1: case 12: case 5: {  // Great Sword, Bow, Hammer: a charge in three stages (the marks), slash pips for the stage reached
        const float lv1 = H.weapon == 1 ? .33f : H.weapon == 5 ? .30f : .34f, lv2 = H.weapon == 1 ? .66f : H.weapon == 5 ? .59f : .67f;
        const int lvl = f >= .99f ? 3 : f >= lv2 ? 2 : f >= lv1 ? 1 : 0;
        const int cr[4][3] = {{210, 200, 190}, {240, 190, 70}, {244, 130, 50}, {240, 60, 50}};
        const float at[2] = {lv1, lv2};
        bevel_bar(dl, x, y, W, h, f, cr[lvl][0], cr[lvl][1], cr[lvl][2], ha, u, lvl == 3 ? .6f + .4f * pulse : 0.f, at, 2, sec);
        for (int i = 0; i < 3; i++) slash_pip(dl, x + W + (7 + 6.5f * i) * u, y + h * .5f, 4.4f * u, lvl > i, cr[i + 1][0], cr[i + 1][1], cr[i + 1][2], ha, u, pulse);
        break;
    }
    case 2: {  // Long Sword: the spirit gauge in three chained stages, white, then gold, orange and red as the level rises
        const int lvl = std::clamp(H.wlevel, 0, 3);
        const int cr[4][3] = {{236, 236, 230}, {255, 214, 90}, {255, 150, 60}, {236, 50, 48}};
        const float at[2] = {.3333f, .6667f};
        bevel_bar(dl, x, y, W, h, f, cr[lvl][0], cr[lvl][1], cr[lvl][2], ha, u, f > .98f ? .5f + .5f * pulse : 0.f, at, 2, sec);
        for (int i = 0; i < 3; i++) slash_pip(dl, x + W + (7 + 6.5f * i) * u, y + h * .5f, 4.4f * u, lvl > i, cr[i + 1][0], cr[i + 1][1], cr[i + 1][2], ha, u, pulse);
        break;
    }
    case 4: {  // Dual Blades: the demon gauge as a ring with a flame in it, and a short bar beside it that fills with the gauge
        const bool full = f > .98f;
        const float rad = 7.6f * u, cx = x + rad + 1.5f * u, cy = y + h * .5f + 1.5f * u;
        ring_gauge(dl, cx, cy, rad, f, full ? 255 : 214, full ? 110 : 38, full ? 60 : 48, ha, u, full ? .5f + .5f * pulse : 0.f, 12);
        const float fh = (4.6f + (full ? 1.2f * pulse : 0.f)) * u;  // (the flame: a teardrop, hot at its heart)
        const ImVec2 fp[6] = {ImVec2(cx, cy - fh), ImVec2(cx + 2.7f * u, cy - fh * .1f), ImVec2(cx + 2.1f * u, cy + fh * .55f), ImVec2(cx, cy + fh * .75f), ImVec2(cx - 2.1f * u, cy + fh * .55f), ImVec2(cx - 2.7f * u, cy - fh * .1f)};
        dl->AddConvexPolyFilled(fp, 6, full ? rgba(255, 130, 60, ha) : rgba(150, 40, 46, ha * (.5f + .5f * f)));
        dl->AddCircleFilled(ImVec2(cx, cy + fh * .3f), 1.5f * u, rgba(255, 226, 150, (full ? 1.f : .5f) * ha));
        const float at[1] = {.5f};
        bevel_bar(dl, cx + rad + 5 * u, y + h * .25f, W - 2 * rad - 6 * u, h * .6f, f, 214, 38, 48, ha, u, full ? .5f + .5f * pulse : 0.f, at, 1, sec);
        break;
    }
    case 8: {  // Gunlance: the shells as bullets (a case and a round tip), the barrel's heat as a thin bar below that reddens
        for (int i = 0; i < std::max(1, H.pips_max); i++) {
            const float bx = x + (4.5f + 9.5f * i) * u, by = y + h * .5f;
            const bool on = i < H.pips;
            if (on) glow(dl, ImVec2(bx, by), 7 * u, 8 * u, 255, 196, 70, (.26f + .16f * pulse) * ha);
            const ImU32 body = on ? rgba(236, 184, 64, ha) : rgba(26, 24, 26, .85f * ha), edge = on ? rgba(255, 236, 160, ha) : rgba(120, 112, 112, .8f * ha);
            dl->AddRectFilled(ImVec2(bx - 2.6f * u, by - .6f * u), ImVec2(bx + 2.6f * u, by + 5.2f * u), body, .8f * u);
            dl->PathArcTo(ImVec2(bx, by - .6f * u), 2.6f * u, 3.14159265f, 6.2831853f, 10), dl->PathFillConvex(body);
            dl->AddRect(ImVec2(bx - 2.6f * u, by - .6f * u), ImVec2(bx + 2.6f * u, by + 5.2f * u), edge, .8f * u, 0, std::max(1.f, .9f * u));
            dl->AddLine(ImVec2(bx - 2.6f * u, by + 3.6f * u), ImVec2(bx + 2.6f * u, by + 3.6f * u), edge, std::max(1.f, .8f * u));
        }
        if (H.wg_max > 0) {
            const float at[1] = {.5f};
            bevel_bar(dl, x, y + h + 4 * u, W, 4.4f * u, f, 255, (int)(190 - 150 * f), 60, ha, u, f > .9f ? pulse : 0.f, at, 1, sec);
        }
        break;
    }
    case 9: {  // Switch Axe: the phial gauge, teal, with a notch at the half; amped it burns bright and a bolt flares at its end
        const bool amp = f > .98f;
        const float at[1] = {.5f};
        bevel_bar(dl, x, y, W, h, f, amp ? 90 : 56, amp ? 240 : 190, amp ? 220 : 200, ha, u, amp ? .5f + .5f * pulse : 0.f, at, 1, sec);
        const float bx = x + W + 8 * u, by = y + h * .5f;
        const ImVec2 bolt[6] = {ImVec2(bx + 1.5f * u, by - 5.5f * u), ImVec2(bx - 2.6f * u, by + .6f * u), ImVec2(bx - .2f * u, by + .6f * u), ImVec2(bx - 1.6f * u, by + 5.5f * u), ImVec2(bx + 2.8f * u, by - .8f * u), ImVec2(bx + .3f * u, by - .8f * u)};
        if (amp) glow(dl, ImVec2(bx, by), 8 * u, 8 * u, 90, 240, 220, (.3f + .2f * pulse) * ha);
        dl->AddConvexPolyFilled(bolt, 6, amp ? rgba(150, 255, 238, ha) : rgba(30, 40, 42, .85f * ha));
        dl->AddPolyline(bolt, 6, amp ? rgba(230, 255, 250, ha) : rgba(110, 120, 122, .8f * ha), ImDrawFlags_Closed, std::max(1.f, .9f * u));
        break;
    }
    case 10: {  // Charge Blade, as Wilds shows it: the sword's energy bar (yellow, then red), five phials as vials that fill with the
                // colour the shield was charged with, and the shield's icon (it lights in that colour while it lasts, with a ring that runs out)
        const int lvl = std::clamp(H.wlevel, 0, 2), sc = std::clamp((int)H.ex[0], 0, 2);
        static const int EC[3][3] = {{206, 202, 190}, {255, 206, 64}, {244, 52, 46}};   // the energy: none, yellow, red
        static const int SC[3][3] = {{120, 128, 134}, {255, 206, 64}, {244, 60, 50}};   // the shield / vials: none, yellow, red
        pill(dl, x, y, W, h, f, EC[lvl][0], EC[lvl][1], EC[lvl][2], ha, u, lvl == 2 ? .5f + .5f * pulse : 0.f);
        const float at[2] = {.5f, 1.f};
        ticks(dl, x, y, W, h, at, 1, ha * .6f, u);
        const int vr = SC[sc ? sc : 1][0], vg = SC[sc ? sc : 1][1], vb = SC[sc ? sc : 1][2];
        for (int i = 0; i < 5; i++) {  // a vial: a rounded tube with a liquid inside and a glint
            const float vx = x + (5 + 14 * i) * u, vy = y + 12 * u, vw = 7.5f * u, vh = 16 * u;
            const bool on = i < H.pips;
            if (on) glow(dl, ImVec2(vx, vy + vh * .5f), 8 * u, 9 * u, vr, vg, vb, (.3f + .2f * pulse) * ha);
            dl->AddRectFilled(ImVec2(vx - vw * .5f, vy), ImVec2(vx + vw * .5f, vy + vh), rgba(14, 12, 14, .9f * ha), vw * .5f);
            if (on) {
                dl->AddRectFilled(ImVec2(vx - vw * .5f + 1.1f * u, vy + 2.6f * u), ImVec2(vx + vw * .5f - 1.1f * u, vy + vh - 1.1f * u), rgba(vr, vg, vb, ha), vw * .4f);
                dl->AddRectFilled(ImVec2(vx - vw * .5f + 1.1f * u, vy + 2.6f * u), ImVec2(vx - .2f * u, vy + vh - 2 * u), rgba(std::min(255, vr + 80), std::min(255, vg + 80), std::min(255, vb + 80), .55f * ha), vw * .3f);
            }
            dl->AddRect(ImVec2(vx - vw * .5f, vy), ImVec2(vx + vw * .5f, vy + vh), rgba(0, 0, 0, .8f * ha), vw * .5f, 0, 2.4f * u);
            dl->AddRect(ImVec2(vx - vw * .5f, vy), ImVec2(vx + vw * .5f, vy + vh), rgba(on ? 235 : 150, on ? 232 : 146, on ? 220 : 146, .95f * ha), vw * .5f, 0, std::max(1.f, 1.f * u));
            dl->AddRectFilled(ImVec2(vx - vw * .5f - .6f * u, vy - 1.2f * u), ImVec2(vx + vw * .5f + .6f * u, vy + .6f * u), rgba(176, 172, 160, .95f * ha), .5f * u);  // the cap
        }
        {  // the shield: a heater shape; charged it takes the charge's colour, and a ring around it runs out with the time left
            const float cx = x + W + 14 * u, cy = y + 16 * u, sw = 8.5f * u, sh = 10.5f * u;
            const float tl = H.wg2_max > 0 ? std::clamp(H.wg2 / H.wg2_max, 0.f, 1.f) : 0.f;
            const bool on = tl > 0.002f;
            const int rr = SC[on ? (sc ? sc : 1) : 0][0], gg = SC[on ? (sc ? sc : 1) : 0][1], bb = SC[on ? (sc ? sc : 1) : 0][2];
            if (on) glow(dl, ImVec2(cx, cy), 13 * u, 13 * u, rr, gg, bb, (.28f + (tl < .2f ? .25f * pulse : .1f)) * ha);
            const ImVec2 sp[6] = {ImVec2(cx - sw, cy - sh * .8f), ImVec2(cx + sw, cy - sh * .8f), ImVec2(cx + sw, cy + sh * .1f), ImVec2(cx + sw * .55f, cy + sh * .62f), ImVec2(cx, cy + sh), ImVec2(cx - sw * .55f, cy + sh * .62f)};
            ImVec2 sq[7];
            for (int i = 0; i < 6; i++) sq[i] = sp[i];
            sq[6] = ImVec2(cx - sw, cy + sh * .1f);
            dl->AddConvexPolyFilled(sq, 7, rgba(16, 16, 18, .92f * ha));
            if (on) {
                const ImVec2 in[7] = {ImVec2(cx - sw * .72f, cy - sh * .6f), ImVec2(cx + sw * .72f, cy - sh * .6f), ImVec2(cx + sw * .72f, cy + sh * .05f), ImVec2(cx + sw * .4f, cy + sh * .5f), ImVec2(cx, cy + sh * .78f), ImVec2(cx - sw * .4f, cy + sh * .5f), ImVec2(cx - sw * .72f, cy + sh * .05f)};
                fan_v(dl, in, 7, cy - sh * .6f, cy + sh * .8f, rgba(std::min(255, rr + 60), std::min(255, gg + 60), std::min(255, bb + 60), ha), rgba(rr * .75f, gg * .75f, bb * .75f, ha));
            }
            dl->AddPolyline(sq, 7, rgba(0, 0, 0, .85f * ha), ImDrawFlags_Closed, 2.8f * u);
            dl->AddPolyline(sq, 7, rgba(on ? std::min(255, rr + 50) : 150, on ? std::min(255, gg + 50) : 150, on ? std::min(255, bb + 50) : 150, .95f * ha), ImDrawFlags_Closed, std::max(1.f, 1.2f * u));
            if (on) {  // the ring: from the top, clockwise, the time that is left
                dl->PathArcTo(ImVec2(cx, cy), 14.5f * u, -1.5707963f, -1.5707963f + 6.2831853f * tl, 40);
                dl->PathStroke(rgba(rr, gg, bb, .95f * ha), 0, std::max(1.2f, 1.6f * u));
            }
        }
        break;
    }
    case 11: {  // Insect Glaive: the kinsect's bar in green and its three extracts (red, white, orange) as orbs in rings
        bevel_bar(dl, x, y, W, h, f, 120, 214, 90, ha, u, f > .98f ? .5f + .5f * pulse : 0.f, nullptr, 0, sec);
        static const int ex[3][3] = {{236, 70, 60}, {240, 240, 236}, {250, 150, 50}};
        for (int i = 0; i < 3; i++) {
            const float ox = x + (6 + 13 * i) * u, oy = y + h + 8 * u;
            const bool on = H.ex[i] > .02f;
            if (on) glow(dl, ImVec2(ox, oy), 8 * u, 8 * u, ex[i][0], ex[i][1], ex[i][2], (.28f + .18f * pulse) * ha);
            ring_gauge(dl, ox, oy, 4.4f * u, on ? std::clamp(H.ex[i], 0.f, 1.f) : 0.f, ex[i][0], ex[i][1], ex[i][2], ha, u, 0.f, 0);
            if (on) dl->AddCircleFilled(ImVec2(ox, oy), 1.9f * u, rgba(ex[i][0], ex[i][1], ex[i][2], ha));
        }
        break;
    }
    default: break;
    }
}

// The player's own picture for the clock: mhgu-clock.png next to the settings file, else nativeNX/image/Picture 1.png in the game's
// folder. Read once (the player's file, never part of this repository); null when there is none or it cannot be read.
static ImTextureData *user_clock_picture() {
    static bool tried = false;
    static ImTextureData *tex = nullptr;
    if (tried) return tex;
    tried = true;
    char path[600] = "";
    FILE *f = nullptr;
    {
        char ini[512];
        config_path(ini, sizeof ini);
        const char *sl = strrchr(ini, '/');
        if (!sl) sl = strrchr(ini, '\\');
        const size_t dir = sl ? (size_t)(sl - ini) + 1 : 0;
        if (dir + 20 < sizeof path) {
            memcpy(path, ini, dir);
            strcpy(path + dir, "mhgu-clock.png");
            f = fopen(path, "rb");
        }
    }
    if (!f) {
        const char *host = romfs_host_path("nativeNX/image/Picture 1.png");
        if (host) f = fopen(host, "rb");
    }
    if (!f) return nullptr;
    std::vector<uint8_t> raw, px;
    uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0 && raw.size() < (24u << 20)) raw.insert(raw.end(), buf, buf + n);
    fclose(f);
    int w = 0, h = 0;
    if (!userpng::decode(raw.data(), raw.size(), px, w, h)) {
        rt_logf("[hunt] clock picture: not a PNG this reader handles (8-bit, not interlaced)\n");
        return nullptr;
    }
    ImTextureData *t = IM_NEW(ImTextureData)();
    t->Create(ImTextureFormat_RGBA32, w, h);
    t->UseColors = true;
    memcpy(t->Pixels, px.data(), px.size());
    ImGui::RegisterUserTexture(t);
    tex = t;
    rt_logf("[hunt] clock picture: %dx%d\n", w, h);
    return tex;
}

// (x, y): the emblem's middle; len: the health line's length; (kgx, kgy): the top left of the gauges' part (the sharpness's place)
static void wilds_clock(ImDrawList *dl, float cx, float cy, float r, float left, float total) {
    const float fr = total > 0 ? std::clamp(left / total, 0.f, 1.f) : 1.f;
    const int secs = (int)left, mm = secs / 60, ss = secs % 60;
    const bool low = left < 60.f || fr < .15f;
    const ImU32 ink = low ? IM_COL32(255, 120, 90, 255) : IM_COL32(236, 230, 205, 255);
    dl->AddCircleFilled(ImVec2(cx, cy), r, IM_COL32(14, 18, 16, 170), 40);
    dl->AddCircle(ImVec2(cx, cy), r, IM_COL32(150, 140, 110, 200), 40, r * .06f);
    const float a0 = -1.5708f;
    dl->PathArcTo(ImVec2(cx, cy), r * .8f, a0, a0 + 6.2832f * fr, 48);
    dl->PathStroke(low ? IM_COL32(255, 110, 80, 230) : IM_COL32(200, 190, 140, 230), 0, r * .12f);
    char t[16]; snprintf(t, sizeof t, "%02d:%02d", mm, ss);
    ImFont *font = ImGui::GetFont();
    if (ImTextureData *pic = user_clock_picture()) {  // the player's own picture inside the ring, the time under it
        const float ir = r * .70f, W = (float)pic->Width, H = (float)pic->Height, m = std::min(W, H);
        const ImVec2 uv0((W - m) / 2 / W, (H - m) / 2 / H), uv1((W + m) / 2 / W, (H + m) / 2 / H);  // (the middle square)
        dl->AddImageRounded(pic->GetTexRef(), ImVec2(cx - ir, cy - ir), ImVec2(cx + ir, cy + ir), uv0, uv1, IM_COL32(255, 255, 255, 255), ir);
        const float fs = r * .34f;
        const ImVec2 ts = font->CalcTextSizeA(fs, 1e9f, 0.f, t);
        const ImVec2 q(cx - ts.x / 2, cy + r * .62f - ts.y / 2);
        dl->AddRectFilled(ImVec2(q.x - fs * .3f, q.y - fs * .08f), ImVec2(q.x + ts.x + fs * .3f, q.y + ts.y + fs * .08f), IM_COL32(8, 10, 10, 190), fs * .3f);
        dl->AddText(font, fs, q, ink, t);
        return;
    }
    const float fs = r * .56f;
    ImVec2 ts = font->CalcTextSizeA(fs, 1e9f, 0.f, t);
    dl->AddText(font, fs, ImVec2(cx - ts.x / 2 + 1, cy - ts.y / 2 + 1), IM_COL32(0, 0, 0, 200), t);
    dl->AddText(font, fs, ImVec2(cx - ts.x / 2, cy - ts.y / 2), ink, t);
}
extern "C" volatile int g_hud_l_held;
void hunter_hud(ImDrawList *dl, const HuntHunter &H, float x, float y, float len, float kgx, float kgy, float u, uint64_t now, bool retract, bool busy) {
    if (!H.hp_ok) return;
    const double sec = (double)now / 1e9;
    HudAnim &A = g_hud;
    if (A.hp < 0 || now - A.last_ns > 1500000000ull) A = HudAnim{}, A.hp = H.hp, A.first_ns = now;
    // ---- what changed since the last frame
    if (H.hp < A.hp) {
        const float since = A.hit_ns ? (float)((double)(now - A.hit_ns) / 1e9) : 9.f;
        A.old_end = since < 1.3f ? std::max(A.old_end, (float)A.hp) : (float)A.hp;
        A.hit_ns = now, A.heal_ns = 0;
    } else if (H.hp > A.hp)
        A.heal_ns = now, A.hit_ns = 0;
    // out of combat the lines draw back into the emblem; they grow out again when a monster is near, a hit lands, or health or
    // stamina is not full (HunterHudRetract)
    {
        const float dt = A.last_ns ? std::min(.2f, (float)((double)(now - A.last_ns) / 1e9)) : 0.f;
        // out of combat only the emblem shows: the bars come out with a monster in the zone, or while L is held
        const bool l_held = g_hud_l_held != 0;
        if (!retract || busy) A.act_ns = now;
        const bool want = !retract || l_held || (now - A.act_ns) < 3000000000ull;
        A.open = std::clamp(A.open + (want ? dt / .7f : -dt / .9f), 0.f, 1.f);
        const bool low_st = H.st_ok && H.st < H.st_max * .35f;
        A.sopen = std::clamp(A.sopen + (low_st ? dt / .45f : -dt / .8f), 0.f, 1.f);
    }
    if (A.hp >= 0 && H.hp_max > 0) {  // (what the reactive touches wait for: a hard hit that leaves the hunter low; a heal to full at once)
        if (A.hp - H.hp > 3 && H.hp > 0 && (float)H.hp < .25f * (float)H.hp_max) A.alarm_ns = now;
        if (H.hp - A.hp >= .40f * (float)H.hp_max && H.hp >= H.hp_max) A.rapid_ns = now, A.alarm_ns = 0;
        if (H.hp >= H.hp_max * .5f) A.alarm_ns = 0;
    }
    if (H.st_ok) {  // (the stamina refilled to its end)
        if (A.st_prev >= 0 && A.st_prev < H.st_max * .98f && H.st >= H.st_max * .995f) A.stfull_ns = now;
        A.st_prev = (float)H.st;
    }
    A.hp = H.hp, A.last_ns = now;
    const float e = A.hit_ns ? (float)((double)(now - A.hit_ns) / 1e9) : 9.f, eh = A.heal_ns ? (float)((double)(now - A.heal_ns) / 1e9) : 9.f;
    const float in = ease_out((float)((double)(now - A.first_ns) / 1e9) / .55f);  // (slides in and fades in)
    const float op = smooth01(A.open), oa = std::clamp(op * 1.7f - .35f, 0.f, 1.f), ha = in * oa;
    x -= (1.f - in) * 22 * u;
    const float fr0 = std::clamp((float)H.hp / (float)H.hp_max, 0.f, 1.f);
    // below half health the health line alone zigzags up and down, more the less is left (as Wilds'); the rest stays still
    const float vib = fr0 < .5f ? (.5f - fr0) / .5f : 0.f;
    auto C = [&](int r, int g, int b, float a) { return rgba(r, g, b, a * ha); };
    const float fr = fr0, full = len * op;  // (the line is 150 health long: 100 is what a hunter without a boost has, the rest the boosts give)
    const float HS = 150.f, hm = std::min((float)H.hp_max, HS);
    const float lx0 = x + 12 * u, lx1 = lx0 + full, xe = lx0 + full * std::clamp((float)H.hp / HS, 0.f, 1.f), xm = lx0 + full * hm / HS;
    const bool low = fr < .3f;
    const float beat = vib > 0.f ? std::pow((float)std::sin(sec * (4.2 + 4.0 * vib)) * .5f + .5f, 3.f) * (.4f + .6f * vib) : 0.f;
    const float rcol = std::clamp((.45f - fr) / .2f, 0.f, 1.f);  // (green turns red as health goes below half)
    int sr = (int)lerpf(34, 255, rcol), sg = (int)lerpf(226, 118, rcol), sb = (int)lerpf(84, 86, rcol);
    if (H.ail) {  // what the hunter suffers (poison, an element's blight, the frenzy...): the line takes its colour, with a slow swell
        static const struct { unsigned bit; int r, g, b; } AC[] = {{HUNT_HA_POISON, 176, 84, 230}, {HUNT_HA_PARALYSIS, 232, 224, 60}, {HUNT_HA_SLEEP, 120, 110, 255},
                                                                   {HUNT_HA_STUN, 255, 150, 50}, {HUNT_HA_FIRE, 255, 96, 40}, {HUNT_HA_WATER, 60, 190, 255},
                                                                   {HUNT_HA_THUNDER, 255, 236, 60}, {HUNT_HA_ICE, 160, 230, 255}, {HUNT_HA_DEFDOWN, 150, 154, 166},
                                                                   {HUNT_HA_FRENZY, 214, 58, 150}};
        for (const auto &a : AC)
            if (H.ail & a.bit) {
                const float m = .78f + .22f * (float)std::sin(sec * 3.0);
                sr = (int)lerpf((float)sr, (float)a.r, m), sg = (int)lerpf((float)sg, (float)a.g, m), sb = (int)lerpf((float)sb, (float)a.b, m);
                break;
            }
    }
    (void)low;
    const float lw = std::max(1.f, u);
    // a soft shade behind the whole cluster so it reads over any scene
    if (H.sh_ok || H.st_ok) glow(dl, ImVec2(x + 100 * u * op, y + (H.wg_ok ? 38 : 28) * u), (30 + 100 * op) * u, (H.wg_ok ? 52 : 40) * u * op + 14 * u, 0, 0, 0, .38f * in * (.4f + .6f * oa));
    // the dark edge beyond the fill
    dl->AddLine(ImVec2(xe, y), ImVec2(xm, y), C(0, 8, 6, .5f), 3.4f * u);
    dl->AddLine(ImVec2(xe, y), ImVec2(xm, y), C(46, 62, 56, .55f), 1.3f * u);
    for (float dx = xm + 2.5f * u; dx < lx1 - 1.5f * u; dx += 6.f * u)  // (what a boost would add: a dashed track the health fills as it is gained)
        dl->AddLine(ImVec2(dx, y), ImVec2(std::min(dx + 3.4f * u, lx1), y), C(150, 164, 154, .38f), std::max(1.f, 1.2f * u));
    // ---- the lost part: a thick salmon block, then a thin line shortening to the new end, fading
    if (A.hit_ns && e < 1.7f) {
        const float old_x = lx0 + full * std::clamp(A.old_end / HS, 0.f, 1.f);
        const float thick = e < .28f ? 7.5f : lerpf(7.5f, 1.5f, smooth01((e - .28f) / .5f));
        const float end_x = e < .5f ? old_x : lerpf(old_x, xe, smooth01((e - .5f) / .9f));
        const float al = e < 1.3f ? 1.f : 1.f - (e - 1.3f) / .4f;
        if (end_x > xe + .5f) {
            glow(dl, ImVec2((xe + end_x) * .5f, y), (end_x - xe) * .6f + 6 * u, thick * 1.6f * u, 255, 110, 80, .22f * al * ha);
            dl->AddRectFilled(ImVec2(xe, y - (thick + 2.2f) * .5f * u), ImVec2(end_x, y + (thick + 2.2f) * .5f * u), C(30, 6, 6, .55f * al), 2 * u);
            dl->AddRectFilled(ImVec2(xe, y - thick * .5f * u), ImVec2(end_x, y + thick * .5f * u), C(244, 124, 98, .95f * al), 1.5f * u);
            dl->AddRectFilled(ImVec2(xe, y - thick * .5f * u), ImVec2(end_x, y - thick * .5f * u + std::max(1.f, thick * .25f * u)), C(255, 198, 170, .65f * al));
            if (e > .5f) dl->AddLine(ImVec2(xe, y), ImVec2(end_x, y), C(238, 58, 48, .95f * al), std::max(1.2f, 1.5f * u));
        }
    }
    // the red part above the health: what the natural recovery gives back
    if (H.hp_red > H.hp) {
        const float rx = lx0 + full * std::clamp((float)H.hp_red / HS, 0.f, 1.f);
        dl->AddLine(ImVec2(xe, y), ImVec2(rx, y), C(0, 0, 0, .55f), 3.2f * u);
        dl->AddLine(ImVec2(xe, y), ImVec2(rx, y), C(226, 52, 46, .95f), std::max(1.2f, 1.6f * u));
    }
    // ---- the strands (as the reference's video): three, in a bright pair and a pale one, whose swing breathes about once a second and
    // whose wavelength swells and tightens over a few seconds; they rise from nothing at the emblem; a soft fill lies between them and the
    // line's axis; the waves swell after a hit and settle; low health beats
    const float breath = .62f + .38f * (float)std::sin(sec * 2.3), hitamp = 1.f + (A.hit_ns ? 2.1f * std::exp(-e / .6f) : 0.f) + .35f * beat;
    const float amp = 4.3f * u * breath * hitamp;
    constexpr int N = 140;
    static ImVec2 s1[N + 1], s2[N + 1], s3[N + 1], ax[N + 1];
    const int n = std::clamp((int)((xe - lx0) / (2.0f * u)), 2, N);
    const float k1 = 1.f / (26 * u) * (1.f + .55f * (float)std::sin(sec * .55)), k2 = 1.f / (31 * u) * (1.f + .5f * (float)std::sin(sec * .43 + 1.7));
    for (int i = 0; i <= n; i++) {
        const float t = (float)i / n, xx = lx0 + (xe - lx0) * t, d = xx - lx0;
        const float edge = std::min(std::min(1.f, d / (22 * u)), std::min(1.f, (xe - xx) / (8 * u) + .15f));  // (up from nothing at the emblem, a little less at the end)
        const float p1 = d * k1 * 6.2831853f - (float)sec * 3.1f, p2 = d * k2 * 6.2831853f - (float)sec * 2.3f + 1.3f;
        const float w1 = amp * std::sin(p1) * edge, w2 = amp * .85f * std::sin(p2) * edge, w3 = amp * .5f * std::sin(p1 * .5f + p2 * .5f + 2.2f) * edge;
        // (a jagged triangle wave, its teeth ~5 px wide, jumping to a new phase a few times a second; all the strands in step)
        const float tph = xx / (5.2f * u) + (float)std::floor(sec * 14.0) * .37f, tri = std::abs(tph - std::floor(tph) - .5f) * 4.f - 1.f;
        const float tr = vib * (1.8f + 6.8f * vib + 2.4f * beat) * u * tri * std::max(.25f, edge);
        s1[i] = ImVec2(xx, y + w1 + tr), s2[i] = ImVec2(xx, y + w2 + tr), s3[i] = ImVec2(xx, y + w3 + tr), ax[i] = ImVec2(xx, y);
    }
    if (fr > 0) {
        for (int i = 0; i + 1 <= n; i++) {  // the fill: the first strand to the axis, translucent
            const ImVec2 q[4] = {s1[i], s1[i + 1], ax[i + 1], ax[i]};
            dl->AddConvexPolyFilled(q, 4, C((int)(sr * .45f), (int)(sg * .8f), (int)(sb * .5f), .2f));
        }
        const float pulse = .1f + .22f * beat + (eh < .8f ? .25f * (1 - eh / .8f) : 0.f);
        dl->AddPolyline(s1, n + 1, C(sr, sg, sb, pulse), 0, 8.5f * u);
        dl->AddPolyline(s2, n + 1, C(sr, sg, sb, pulse * .8f), 0, 6.5f * u);
        dl->AddPolyline(s3, n + 1, C(0, 14, 8, .5f), 0, 2.6f * u);
        dl->AddPolyline(s3, n + 1, C(sr * .8f + 40, sg * .9f + 20, sb * .9f + 40, .75f), 0, 1.1f * u);
        dl->AddPolyline(s2, n + 1, C(0, 14, 8, .62f), 0, 3.9f * u);
        dl->AddPolyline(s1, n + 1, C(0, 14, 8, .72f), 0, 4.4f * u);
        dl->AddPolyline(s2, n + 1, C(sr * .55f, sg * .8f, sb * .72f, .95f), 0, 1.7f * u);
        dl->AddPolyline(s1, n + 1, C(sr, sg, sb, 1.f), 0, 2.3f * u);
        dl->AddPolyline(s1, n + 1, C(205, 255, 220, .75f), 0, std::max(1.f, .9f * u));
        // a light that runs along the line now and then; and when health is gained, a quick bright sweep
        auto run = [&](float head, float wd, float amt, int rr, int gg, int bb) {
            RibbonPt rp[7];
            for (int k = 0; k < 7; k++) {
                const float t = std::clamp(head + (k - 3) * wd / 3.f, 0.f, 1.f);
                const int i = std::clamp((int)(t * n), 0, n);
                rp[k] = {s1[i], (k == 0 || k == 6 ? .4f : 3.4f) * u * (1.f - std::abs(k - 3) * .18f), (k == 0 || k == 6) ? 0.f : 1.f - std::abs(k - 3) * .32f};
            }
            ribbon(dl, rp, 7, rr, gg, bb, amt * ha, 0.f, 1.f);
        };
        const float cyc = (float)std::fmod(sec, 4.5) / 1.4f;
        if (cyc < 1.f) run(smooth01(cyc), .09f, .55f, 210, 255, 224);
        if (eh < .7f) run(ease_out(eh / .7f), .16f, .9f * (1.f - eh / .7f) + .1f, 230, 255, 238);
    }
    if (fr < 1.f) {
        dl->AddLine(ImVec2(xe, y - 6.5f * u), ImVec2(xe, y + 6.5f * u), C(0, 10, 6, .6f), std::max(2.f, 3.2f * u));
        dl->AddLine(ImVec2(xe, y - 6 * u), ImVec2(xe, y + 6 * u), C(sr, sg, sb, 1.f), std::max(1.f, 1.5f * u));
    }
    if (op > .02f) {  // the far end: a thin upright tick and a small stem with a flare, as the reference ends its lines
        const float ex = lx1 + 2 * u;
        dl->AddLine(ImVec2(ex, y - 7 * u), ImVec2(ex, y + 7 * u), C(0, 0, 0, .6f), std::max(2.f, 2.6f * u));
        dl->AddLine(ImVec2(ex, y - 6.4f * u), ImVec2(ex, y + 6.4f * u), C(220, 214, 190, .9f), std::max(1.f, 1.1f * u));
        dl->AddLine(ImVec2(ex, y), ImVec2(ex + 7 * u, y), C(200, 196, 176, .8f), std::max(1.f, .9f * u));
        const ImVec2 fl[4] = {ImVec2(ex + 7 * u, y - 2.4f * u), ImVec2(ex + 10 * u, y), ImVec2(ex + 7 * u, y + 2.4f * u), ImVec2(ex + 5.4f * u, y)};
        dl->AddConvexPolyFilled(fl, 4, C(214, 208, 184, .9f));
    }
    auto Ce = [&](int r, int g, int b, float al) { return rgba(r, g, b, al * in); };
    // ---- the reactive touches: after a hard hit that leaves him low, a red wave runs over the empty part of the line (and a
    // halo breathes at the emblem); a heal to full in one jump sends a green ring out of the emblem
    float alarm_halo = 0.f;
    if (A.alarm_ns) {
        const float age = (float)((double)(now - A.alarm_ns) / 1e9) - .49f;  // (the hit is told apart from the alarm: it waits)
        if (age >= 0.f && age < 1.3f) {
            const float t = age / 1.3f, env = std::sin(t * 3.1416f);
            alarm_halo = env;
            const float wx = xe + (lx1 - xe) * ease_out(t), wd = std::max(18.f * u, (lx1 - xe) * .22f);
            if (lx1 - xe > 4.f * u) {
                glow(dl, ImVec2(wx, y), wd, 7.f * u, 255, 48, 36, .5f * env * ha);
                dl->AddLine(ImVec2(std::max(xe, wx - wd * .5f), y), ImVec2(std::min(lx1, wx + wd * .15f), y), C(255, 70, 54, .9f * env), std::max(1.5f, 2.2f * u));
            }
        }
    }
    if (A.rapid_ns) {
        const float age = (float)((double)(now - A.rapid_ns) / 1e9) - .25f;  // (the line fills first; the ring follows)
        if (age >= 0.f && age < 1.12f) {
            const float t = age / 1.12f, rr = lerpf(7.f, 34.f, ease_out(t)) * u, al = (1.f - t) * (1.f - t * .4f);
            glow(dl, ImVec2(x, y), rr * 1.15f, rr * 1.15f, 90, 255, 150, .18f * al * in);
            dl->AddCircle(ImVec2(x, y), rr, rgba(10, 60, 30, .55f * al * in), 48, std::max(2.f, 3.4f * u));
            dl->AddCircle(ImVec2(x, y), rr, rgba(150, 255, 190, .9f * al * in), 48, std::max(1.f, 1.4f * u));
            dl->AddCircle(ImVec2(x, y), rr * .82f, rgba(90, 240, 140, .5f * al * in), 48, std::max(1.f, 1.f * u));
        }
    }
    // ---- the emblem, as the reference draws it: a dark disc in a bronze ring, a cream spiral with a stalk to its middle, five beads over the top
    // (the health's pips: they light with the health), a chevron and a tick above, an arc below, a bracket with a diamond where the line
    // starts, and a hooked flourish at the left. Flashes red when hit.
    {
        const float fl = A.hit_ns && e < .35f ? 1.f - e / .35f : 0.f;
        const float lwu = std::max(1.f, .95f * u);
        auto P = [&](float px, float py) { return ImVec2(x + px * u, y + py * u); };
        auto cream = [&](const ImVec2 *pts, int n) {  // (a stroke: dark edge, then cream)
            dl->AddPolyline(pts, n, Ce(8, 10, 10, .9f), 0, lwu * 2.5f);
            dl->AddPolyline(pts, n, Ce(206, 202, 168, .97f), 0, lwu * 1.35f);
        };
        glow(dl, ImVec2(x, y), 12 * u, 12 * u, 255, 80, 60, .35f * fl * in);
        glow(dl, ImVec2(x, y), 11 * u, 11 * u, 150, 40, 40, .12f * in);
        dl->AddCircleFilled(P(0, 0), 7.0f * u, Ce(34, 26, 18, .96f));
        dl->AddCircleFilled(P(0, 0), 6.2f * u, Ce(9, 12, 12, .97f));
        dl->AddCircle(P(0, 0), 6.6f * u, Ce(88, 68, 44, .9f), 0, std::max(1.f, 1.0f * u));
        {  // the spiral: an open ring (the gap at the lower right) and a stalk from the middle to the gap's end
            ImVec2 sp[26];
            for (int k = 0; k < 26; k++) {
                const float a = (70.f + 305.f * k / 25.f) * 0.0174533f;
                sp[k] = P(std::cos(a) * 3.5f, std::sin(a) * 3.5f);
            }
            cream(sp, 26);
            const ImVec2 stalk[2] = {P(0, 0), P(std::cos(.7854f) * 3.5f, std::sin(.7854f) * 3.5f)};
            cream(stalk, 2);
            dl->AddCircleFilled(P(0, 0), 1.25f * u, Ce(214, 210, 176, 1.f));
            dl->AddCircleFilled(P(-.35f, -.4f), .45f * u, Ce(255, 255, 240, .8f));
        }
        const int lit = (int)std::ceil(fr0 * 5.f - .001f);
        // the five lights change together, once every 1.01 s when his health is low: up in 0.16 s, held to 0.44 s, down by the next
        const float ph = (float)std::fmod(sec, 1.01), up = smooth01(ph / .16f), dn = 1.f - smooth01((ph - .44f) / (1.01f - .44f));
        const float all = vib > 0.f ? up * dn : 0.f;
        glow(dl, ImVec2(x, y), 11 * u, 11 * u, 255, 60, 50, .33f * alarm_halo * in);
        for (int k = 0; k < 5; k++) {  // the pips
            const float a = (-160.f + 35.f * k) * 0.0174533f;
            const ImVec2 c = P(std::cos(a) * 6.3f, std::sin(a) * 6.3f);
            const float part = std::clamp(fr0 * 5.f - k, 0.f, 1.f), pulse = vib > 0.f ? .55f + .45f * all : 1.f;
            dl->AddCircleFilled(c, 1.95f * u, Ce(6, 12, 8, .85f));
            if (part > 0.f) {
                glow(dl, c, 3.2f * u, 3.2f * u, sr, sg, sb, .4f * part * pulse * in);
                dl->AddCircleFilled(c, 1.5f * u, Ce((int)(sr * .8f), (int)(sg * .9f), (int)(sb * .8f), (.55f + .45f * part) * pulse));
                dl->AddCircleFilled(P(std::cos(a) * 6.3f - .35f, std::sin(a) * 6.3f - .45f), .55f * u, Ce(235, 255, 238, .8f * part));
            } else
                dl->AddCircleFilled(c, 1.35f * u, Ce(40, 52, 44, .8f));
        }
        { const ImVec2 ch[3] = {P(-3.8f, -8.5f), P(0, -10.3f), P(3.8f, -8.5f)};
          cream(ch, 3);
          const ImVec2 tk[2] = {P(0, -12.2f), P(0, -14.4f)};
          cream(tk, 2); }
        if (!H.st_ok) {
            ImVec2 ab[10];
            for (int k = 0; k < 10; k++) { const float a = (62.f + 56.f * k / 9.f) * 0.0174533f; ab[k] = P(std::cos(a) * 8.2f, std::sin(a) * 8.2f); }
            cream(ab, 10);
        }
        { ImVec2 b1[4] = {P(9.6f, -7.2f), P(10.3f, -5.4f), P(10.4f, -3.6f), P(10.2f, -2.2f)};
          ImVec2 b2[4] = {P(10.2f, 2.2f), P(10.4f, 3.6f), P(10.3f, 5.4f), P(9.6f, 7.2f)};
          cream(b1, 4);
          cream(b2, 4);
          const ImVec2 dd[4] = {P(9.1f, -1.1f), P(10.2f, 0), P(9.1f, 1.1f), P(8.0f, 0)};
          dl->AddConvexPolyFilled(dd, 4, Ce(236, 230, 204, .98f)); }
        { const ImVec2 hk[6] = {P(-8.3f, -2.5f), P(-10.8f, -.6f), P(-15.7f, 1.2f), P(-19.4f, 0.f), P(-16.4f, -1.4f), P(-15.0f, -.6f)};
          cream(hk, 6);
          const ImVec2 h2[2] = {P(-11.4f, 1.9f), P(-7.7f, 2.8f)};
          cream(h2, 2);
          const ImVec2 dd[4] = {P(-8.5f, -.7f), P(-7.8f, .1f), P(-8.5f, .9f), P(-9.2f, .1f)};
          dl->AddConvexPolyFilled(dd, 4, Ce(220, 214, 184, .95f)); }
    }
    // ---- stamina
    if (H.st_ok) {
        // out of combat the stamina line alone comes out under 35%; its length is in the same 150 units as the health's (600 is 100)
        const float sop = smooth01(A.sopen), sa = std::clamp(std::max(oa, sop * 1.7f - .35f), 0.f, 1.f), ha = in * sa, full = len * std::max(op, sop);
        auto C = [&](int r, int g, int b, float a) { return rgba(r, g, b, a * ha); };
        const float sy = y + 17 * u, sf = std::clamp(H.st / std::max(1.f, H.st_max), 0.f, 1.f);
        const float sx0 = x + 12 * u, sx1 = sx0 + full, se = sx0 + full * std::clamp(H.st / 6.f / 150.f, 0.f, 1.f), sm = sx0 + full * std::clamp(H.st_max / 6.f / 150.f, 0.f, 1.f);
        const bool spent = sf < .995f, empty = sf < .06f;
        const float ef = empty ? (float)std::sin(sec * 9) * .5f + .5f : 0.f;
        dl->AddLine(ImVec2(se, sy), ImVec2(sm, sy), C(0, 8, 6, .45f), 2.6f * u);
        dl->AddLine(ImVec2(se, sy), ImVec2(sm, sy), C(60, 54, 40, .5f), 1.1f * u);
        if (A.stfull_ns) {  // the refill done: a gold flash at the line's end
            const float p = (float)((double)(now - A.stfull_ns) / 1e9) / .46f;
            if (p >= 0.f && p < 1.f) {
                glow(dl, ImVec2(se, sy), (7.f + 12.f * p) * u, (5.f + 6.f * p) * u, 255, 214, 80, .7f * (1.f - p) * ha);
                dl->AddLine(ImVec2(se - 10 * u * p, sy), ImVec2(se, sy), C(255, 244, 190, .9f * (1.f - p)), std::max(1.5f, 2.4f * u));
            }
        }
        for (float dx = sm + 2.5f * u; dx < sx1 - 1.5f * u; dx += 6.f * u)  // (what a stamina boost would add)
            dl->AddLine(ImVec2(dx, sy), ImVec2(std::min(dx + 3.4f * u, sx1), sy), C(150, 164, 154, .34f), std::max(1.f, 1.1f * u));
        if (!spent) {
            const float rl = std::min(se - sx0, 46 * u), sxr = sx0 + rl;  // (it fades in from the left, over a thin grey track)
            dl->AddLine(ImVec2(sx0, sy), ImVec2(sxr, sy), C(78, 84, 74, .8f), 1.2f * u);
            dl->AddLine(ImVec2(sxr, sy), ImVec2(se, sy), C(255, 224, 30, .16f), 7.f * u);
            dl->AddLine(ImVec2(sxr, sy), ImVec2(se, sy), C(20, 16, 0, .6f), 3.8f * u);
            RibbonPt rr[9];
            for (int i = 0; i < 9; i++) rr[i] = {ImVec2(sx0 + rl * i / 8.f, sy), (2.1f + .5f * i / 8.f) * u, std::pow(i / 8.f, 1.1f)};
            ribbon(dl, rr, 9, 252, 224, 22, 1.f * ha, 0.f, 1.f);
            dl->AddLine(ImVec2(sxr, sy - .5f * u), ImVec2(se, sy - .5f * u), C(236, 200, 8, 1.f), 1.7f * u);
            dl->AddLine(ImVec2(sxr, sy + .6f * u), ImVec2(se, sy + .6f * u), C(255, 232, 36, 1.f), 1.7f * u);
            dl->AddLine(ImVec2(sxr, sy - .3f * u), ImVec2(se, sy - .3f * u), C(255, 250, 160, .6f), std::max(1.f, .6f * u));
            const float cyc = (float)std::fmod(sec + 1.7, 5.2) / 1.2f;
            if (cyc < 1.f) {
                RibbonPt rp[5];
                for (int k = 0; k < 5; k++) rp[k] = {ImVec2(sx0 + (se - sx0) * std::clamp(smooth01(cyc) + (k - 2) * .035f, 0.f, 1.f), sy), (k == 0 || k == 4 ? .3f : 3.f) * u, k == 0 || k == 4 ? 0.f : 1.f - std::abs(k - 2) * .4f};
                ribbon(dl, rp, 5, 255, 240, 190, .6f * ha, 0.f, 1.f);
            }
            dl->AddLine(ImVec2(se, sy - 5 * u), ImVec2(se, sy + 5 * u), C(255, 208, 80, 1.f), std::max(1.f, 1.5f * u));
        } else {  // spent: a streak growing from nothing to an arrow head
            constexpr int M = 28;
            RibbonPt rp[M + 1];
            for (int i = 0; i <= M; i++) {
                const float t = (float)i / M;
                rp[i] = {ImVec2(sx0 + (se - sx0) * t, sy), (.9f + 1.5f * t) * u, std::pow(t, 1.5f)};
            }
            ribbon(dl, rp, M + 1, 252, 222, 30, .95f * ha, 0.f, 1.f);
            ribbon(dl, rp, M + 1, 255, 248, 150, .8f * ha, 0.f, 1.f);
            if (sf > .01f) {
                const ImVec2 ah[3] = {ImVec2(se + 4.5f * u, sy), ImVec2(se - 1 * u, sy - 3.8f * u), ImVec2(se - 1 * u, sy + 3.8f * u)};
                dl->AddConvexPolyFilled(ah, 3, C(255, 222, 110, 1.f));
                glow(dl, ImVec2(se, sy), 7 * u, 5 * u, 255, 190, 60, .35f * ha);
            }
        }
        {
            const float ex = sx1 + 2 * u;
            dl->AddLine(ImVec2(ex, sy - 6 * u), ImVec2(ex, sy + 6 * u), C(0, 0, 0, .6f), std::max(2.f, 2.6f * u));
            dl->AddLine(ImVec2(ex, sy - 5.4f * u), ImVec2(ex, sy + 5.4f * u), C(255, 232, 60, .95f), std::max(1.f, 1.1f * u));
            const ImVec2 fl[4] = {ImVec2(ex + 3 * u, sy - 2.2f * u), ImVec2(ex + 6.2f * u, sy), ImVec2(ex + 3 * u, sy + 2.2f * u), ImVec2(ex + 1.6f * u, sy)};
            dl->AddConvexPolyFilled(fl, 4, C(214, 208, 184, .9f));
        }
        // the stamina's mark: five diamonds in a V (they light with the stamina, the last one breathing), a chevron over them, the bracket with its
        // diamond where the line starts and the same flourish at the left; spent: wings at its sides, and when empty it blinks red
        const float wing = spent ? std::clamp(1.f - sf, 0.f, 1.f) : 0.f;
        {
            const float k = .78f;  // (a little smaller than the health's: the rows are 17 apart)
            auto P = [&](float px, float py) { return ImVec2(x + px * k * u, sy + py * k * u); };
            const float lwu = std::max(1.f, .9f * u);
            auto cream = [&](const ImVec2 *pts, int n) {
                dl->AddPolyline(pts, n, C(8, 10, 10, .9f), 0, lwu * 2.4f);
                dl->AddPolyline(pts, n, C(206, 202, 168, .97f), 0, lwu * 1.3f);
            };
            static const float DX[5] = {0.f, -2.9f, 2.9f, -5.9f, 5.9f}, DY[5] = {-5.7f, -3.4f, -3.4f, -.9f, -.9f};
            const float step = 1.f / 5.f;
            for (int d = 0; d < 5; d++) {
                const float part = std::clamp(sf / step - (float)(4 - d), 0.f, 1.f);  // (the bottom ones empty last... they go out from the top)
                const ImVec2 c = P(DX[d], DY[d]);
                const float rd = 1.7f * k * u;
                const ImVec2 q[4] = {ImVec2(c.x, c.y - rd * 1.25f), ImVec2(c.x + rd * 1.25f, c.y), ImVec2(c.x, c.y + rd * 1.25f), ImVec2(c.x - rd * 1.25f, c.y)};
                dl->AddConvexPolyFilled(q, 4, C(8, 10, 8, .85f));
                const float br = part > 0.f ? (.65f + .35f * part) * (d == 0 && spent ? .8f + .2f * (float)std::sin(sec * 5) : 1.f) : 0.f;
                if (part > 0.f) {
                    glow(dl, c, 3.4f * u, 3.4f * u, 255, 190, 60, .32f * part * ha);
                    const ImVec2 q2[4] = {ImVec2(c.x, c.y - rd), ImVec2(c.x + rd, c.y), ImVec2(c.x, c.y + rd), ImVec2(c.x - rd, c.y)};
                    dl->AddConvexPolyFilled(q2, 4, C((int)(255 - ef * 40), (int)(204 * br + 30 - ef * 120), (int)(84 * br), 1.f));
                } else {
                    const ImVec2 q2[4] = {ImVec2(c.x, c.y - rd * .8f), ImVec2(c.x + rd * .8f, c.y), ImVec2(c.x, c.y + rd * .8f), ImVec2(c.x - rd * .8f, c.y)};
                    dl->AddConvexPolyFilled(q2, 4, C(52, 46, 34, .8f));
                }
            }
            const ImVec2 ch[3] = {P(-4.2f, -8.6f), P(0.f, -10.6f), P(4.2f, -8.6f)};
            cream(ch, 3);
            const ImVec2 b1[3] = {P(9.9f, -4.6f), P(10.3f, -2.8f), P(10.2f, -1.6f)}, b2[3] = {P(10.2f, 1.6f), P(10.3f, 2.8f), P(9.9f, 4.6f)};
            cream(b1, 3);
            cream(b2, 3);
            const ImVec2 dd[4] = {P(9.1f, -1.0f), P(10.1f, 0), P(9.1f, 1.0f), P(8.1f, 0)};
            dl->AddConvexPolyFilled(dd, 4, C(236, 230, 204, .98f));
            const ImVec2 hk[5] = {P(-10.8f, -1.0f), P(-13.2f, .6f), P(-17.2f, 1.6f), P(-19.4f, .2f), P(-16.6f, -.9f)};
            cream(hk, 5);
        }
        if (wing > 0)
            for (int sd = -1; sd <= 1; sd += 2) {
                const ImVec2 w3[3] = {ImVec2(x + sd * 6.8f * u, sy), ImVec2(x + sd * (6.8f + 6 * wing) * u, sy - 2.8f * u * wing), ImVec2(x + sd * (6.8f + 6 * wing) * u, sy + 2.8f * u * wing)};
                dl->AddConvexPolyFilled(w3, 3, C(214, 204, 170, .8f));
            }
        A.st = sf;
    }
    // ---- sharpness: a katana-like blade as the reference draws it: a straight back, a square heel, the tip curving up to the
    // back's end, a grey edge, a fine wavy grain along the blade, a blue mark at the fill's end, a squared guard with a
    // notch and a ring on a rod at its left
    if (H.sh_ok && H.sh_level >= 0) {
        const float kx0 = kgx + 20 * u, kw = 126 * u, kh = 13.5f * u, ky = kgy + 7 * u;
        const float kf = std::clamp((float)H.sh / std::max(1, H.sh_max), 0.f, 1.f);
        if (A.sh >= 0 && H.sh < A.sh) A.old_sh = std::max(A.old_sh * (A.sh_ns && now - A.sh_ns < 600000000ull ? 1.f : 0.f), (float)A.sh / std::max(1, H.sh_max)), A.sh_ns = now;
        A.sh = H.sh;
        const float es = A.sh_ns ? (float)((double)(now - A.sh_ns) / 1e9) : 9.f;
        const float shake = es < .3f ? (float)std::sin(es * 70) * 1.2f * u * (1.f - es / .3f) : 0.f;
        const float kx = kx0 + shake;
        int cr, cg, cb;
        sharp_colour(H.sh_level, &cr, &cg, &cb);
        static ImVec2 sh[12];
        int ns = 0;
        sh[ns++] = ImVec2(kx, ky);
        sh[ns++] = ImVec2(kx + kw, ky);
        for (int k = 1; k <= 8; k++) {  // the tip: a curve from the back's end down to the edge
            const float t = (float)k / 8, mt = 1 - t;
            const ImVec2 p0(kx + kw, ky), p1(kx + kw - 1.5f * u, ky + kh * .8f), p2(kx + kw - 17 * u, ky + kh);
            sh[ns++] = ImVec2(mt * mt * p0.x + 2 * mt * t * p1.x + t * t * p2.x, mt * mt * p0.y + 2 * mt * t * p1.y + t * t * p2.y);
        }
        sh[ns++] = ImVec2(kx, ky + kh);
        dl->AddConvexPolyFilled(sh, ns, C(24, 26, 28, .82f));
        const float fe = kx + kw * kf;
        dl->PushClipRect(ImVec2(kx - 1, ky - 2 * u), ImVec2(fe, ky + kh + 2 * u), true);
        // the body: a band of shade along the back, light across the middle, a grey band along the edge
        const bool pale = H.sh_level >= 5;
        const int tr = pale ? 214 : std::min(255, cr + 6), tg = pale ? 218 : std::min(255, cg + 6), tb = pale ? 216 : std::min(255, cb + 6);
        for (int band = 0; band < 3; band++) {
            const float y0 = band == 0 ? ky : band == 1 ? ky + kh * .24f : ky + kh * .84f, y1 = band == 0 ? ky + kh * .24f : band == 1 ? ky + kh * .84f : ky + kh;
            dl->PushClipRect(ImVec2(kx - 1, y0), ImVec2(fe, y1), true);
            const ImU32 c0 = band == 0 ? C(tr * .86f, tg * .86f, tb * .86f, 1.f) : band == 1 ? C(std::min(255, cr + 34), std::min(255, cg + 34), std::min(255, cb + 34), 1.f) : C(cr * .62f, cg * .62f, cb * .66f, 1.f);
            fan_v(dl, sh, ns, y0, y1, c0, band == 1 ? C(cr * .94f + 12, cg * .94f + 12, cb * .94f + 12, 1.f) : c0);
            dl->PopClipRect();
        }
        {  // the grain: a wavy line of the blade's temper, broken into dashes and dots
            const float gy = ky + kh * .38f;
            ImVec2 g[60];
            int n = 0;
            for (float gx = kx + 5 * u; gx < kx + kw - 14 * u && n < 60; gx += 2.1f * u) g[n++] = ImVec2(gx, gy + (float)std::sin((gx - kx) / (6.5f * u)) * 1.2f * u + (float)std::sin((gx - kx) / (2.3f * u)) * .5f * u);
            for (int i = 0; i + 1 < n; i++)
                if ((i % 5) != 4) dl->AddLine(g[i], g[i + 1], C(70, 76, 80, .55f), std::max(1.f, .8f * u));
            for (int i = 2; i < n; i += 7) dl->AddCircleFilled(ImVec2(g[i].x, g[i].y + 2.4f * u), .6f * u, C(90, 96, 100, .5f));
        }
        const float cyc = (float)std::fmod(sec + .6, 4.2) / 1.0f;  // a sheen that crosses the blade now and then
        if (cyc < 1.f) {
            const float cx = kx + kw * smooth01(cyc);
            RibbonPt rp[2] = {{ImVec2(cx + 4 * u, ky), 6.f * u, 1.f}, {ImVec2(cx - 4 * u, ky + kh), 6.f * u, 1.f}};
            ribbon(dl, rp, 2, 255, 255, 255, .5f * ha, 1.f, 0.f);
        }
        dl->PopClipRect();
        if (es < .6f && A.old_sh > kf) {  // sharpness lost: the lost part flashes white and fades
            const float a = 1.f - es / .6f, ox = kx + kw * std::min(1.f, A.old_sh);
            dl->PushClipRect(ImVec2(fe, ky - 2 * u), ImVec2(ox, ky + kh + 2 * u), true);
            fan_v(dl, sh, ns, ky, ky + kh, C(255, 255, 255, .9f * a), C(255, 220, 200, .55f * a));
            dl->PopClipRect();
        }
        dl->AddPolyline(sh, ns, C(8, 10, 10, .9f), ImDrawFlags_Closed, 3.4f * u);
        dl->AddPolyline(sh, ns, C(128, 134, 128, 1.f), ImDrawFlags_Closed, std::max(1.4f, 1.9f * u));
        dl->AddLine(ImVec2(fe, ky - 1.8f * u), ImVec2(fe, ky + kh + 1.2f * u), C(30, 90, 255, 1.f), std::max(1.5f, 2.1f * u));
        // the guard: a dark squared piece taller than the blade, a notch on top; a rod with a ring to its left
        const float gl = kx - 5.5f * u;
        dl->AddRectFilled(ImVec2(gl, ky - 2.6f * u), ImVec2(kx + .5f * u, ky + kh + 2.6f * u), C(60, 64, 62, 1.f), 1.2f * u);
        dl->AddRect(ImVec2(gl, ky - 2.6f * u), ImVec2(kx + .5f * u, ky + kh + 2.6f * u), C(150, 156, 150, 1.f), 1.2f * u, 0, std::max(1.f, 1.1f * u));
        dl->AddRectFilled(ImVec2(gl + 1.2f * u, ky - 4.4f * u), ImVec2(kx - 1.2f * u, ky - 2.4f * u), C(60, 64, 62, 1.f), .8f * u);
        dl->AddLine(ImVec2(gl - 14 * u, ky + kh * .5f), ImVec2(gl, ky + kh * .5f), C(10, 12, 12, .85f), std::max(2.f, 2.4f * u));
        dl->AddLine(ImVec2(gl - 14 * u, ky + kh * .5f), ImVec2(gl, ky + kh * .5f), C(176, 182, 176, 1.f), std::max(1.f, 1.1f * u));
        dl->AddCircle(ImVec2(gl - 15.5f * u, ky + kh * .5f), 2.7f * u, C(8, 10, 10, .85f), 0, 2.6f * u);
        dl->AddCircle(ImVec2(gl - 15.5f * u, ky + kh * .5f), 2.7f * u, C(214, 220, 214, 1.f), 0, std::max(1.f, 1.1f * u));
    }
    // ---- the weapon's own gauge (each weapon has its own design)
    if (false && (H.wg_ok || H.weapon == 8 || H.weapon == 10)) weapon_hud(dl, H, kgx + 20 * u, kgy + 30 * u, u, now, ha);
}

// The bars (MH4U's hunt_bars_layout and hunt_bars_draw): at their own place, from the top, the right end left of the
// target camera, as long as they fit after the hunter's bars (under them at full length when that leaves less than
// kShortest), under the FPS plate if it is over them; placed in an editor (touch_bars_place: their top middle, the
// screen's fractions), there at full length, kept on the picture; times the editors' size
void bars(ImDrawList *dl, const HuntView &v, const Pic &p, float w, float h, uint64_t now) {
    float px, py, k;
    touch_bars_place(&px, &py, &k);
    k = std::clamp(k, .5f, 2.f);
    const bool wilds = v.bar_style == 1, video = v.bar_style == 2;
    const float u = k * p.h / 720.f;  // (the Wilds look's unit: a pixel of a 720 p picture, by the editors' size)
    const float bh = wilds ? 30.f * u : video ? 36.f * u : std::max(5.f, std::floor(kHeight * k * p.h + .5f)), m = kMargin * p.h;
    const float gap = wilds ? 12.f * u : video ? 8.f * u : std::max(2.f, std::floor(kGap * bh + .5f)), length = kLength * k * p.h;
    const float n = (float)v.nbar, block = n * bh + std::max(0.f, n - 1) * gap;
    float x, y, bw;
    if (px < 0 || py < 0) {
        const Room r = room_of(p, w, h);
        bw = std::min(length, r.right - std::max(r.left + m, p.x0 + m));
        y = p.y0 + m;
        if (bw < kShortest * k * p.h) {  // (no room beside the hunter's bars: under them)
            bw = std::min(length, r.right - (p.x0 + m));
            y = std::max(y, r.under + m);
        }
        x = r.right - bw;
        float f[4];  // (the FPS plate at the top over them: under it)
        if (perfstats_rect(f) && f[0] < x + bw && f[2] > x && f[1] < p.y0 + .2f * p.h && f[3] > y) y = f[3] + m * .5f;
    } else {
        bw = std::min(length, p.w);
        x = std::clamp(px * w - bw * .5f, p.x0, std::max(p.x0, p.x0 + p.w - bw));
        y = std::clamp(py * h, p.y0, std::max(p.y0, p.y0 + p.h - block));
    }
    y = std::floor(y);
    g_rect[0] = x, g_rect[1] = y, g_rect[2] = x + bw, g_rect[3] = y + block, g_rect_ns = now;
    const float l = std::max(1.f, std::floor(bh * .09f + .5f)), pad = std::max(2.f, std::floor(bh * .25f));
    const float text = std::max(6.f, std::floor(kText * bh)), groove = std::max(2.f, std::floor(bh * .36f));
    const float numbers = std::min(kNumbers * bh, bw * .55f);
    ImFont *font = ImGui::GetFont();
    dl->PushClipRect(ImVec2(p.x0, p.y0), ImVec2(p.x0 + p.w, p.y0 + p.h), true);
    alerts_track(v, now);
    for (int i = 0; i < v.nbar; i++, y += bh + gap) {
        const HuntBar &b = v.bar[i];
        if (wilds) {
            bar_wilds(dl, font, digit_font(), x, y + 19.f * u, bw, u, i, b, now);
            continue;
        }
        if (video) {
            bar_video(dl, font, digit_font(), x, y, bw, u, b);
            continue;
        }
        const float a = b.here ? 1.f : kAway, fill = b.max > 0 ? std::clamp((float)b.hp / (float)b.max, 0.f, 1.f) : 0.f;
        const ImU32 colour = fill > .5f ? kGood : fill > .25f ? kGold : kBad;
        const ImVec2 p0(x, y), p1(x + bw, y + bh);
        // the plate (the FPS counter's, perfstats.cpp: wine, a black edge, red and moss rules at the top and bottom)
        dl->AddRectFilled(p0, p1, alpha_of(kWine, a * .9f));
        dl->AddRect(p0, p1, alpha_of(IM_COL32(0, 0, 0, 255), a), 0.f, 0, l);
        dl->AddRectFilled(p0, ImVec2(p1.x, p0.y + l), alpha_of(kRule, a));
        dl->AddRectFilled(ImVec2(p0.x, p0.y + l), ImVec2(p1.x, p0.y + l * 1.7f), alpha_of(kMoss, a));
        dl->AddRectFilled(ImVec2(p0.x, p1.y - l * 1.7f), ImVec2(p1.x, p1.y - l), alpha_of(kMoss, a));
        dl->AddRectFilled(ImVec2(p0.x, p1.y - l), p1, alpha_of(kRule, a));
        // the name at the left (shortened to its room), then the groove and the health in it
        const float room = std::max(4.f, bw - numbers - 2 * pad);
        char name[64];
        const float nw = fit_name(font, text, b.name, kName * room, name, sizeof name);
        const float tw = std::max(4.f, room - (nw > 0 ? nw + pad : 0.f));
        const ImVec2 t0(x + pad + (nw > 0 ? nw + pad : 0.f), y + std::floor((bh - groove) * .5f)), t1(t0.x + tw, t0.y + groove);
        if (nw > 0) {
            const ImVec2 ns = font->CalcTextSizeA(text, 1e9f, 0, name);
            const ImVec2 at(x + pad, y + bh * .5f - ns.y * .5f);
            legible(dl, font, text, at, alpha_of(kInk, a), name, a);
        }
        dl->AddRectFilled(ImVec2(t0.x - l, t0.y - l), ImVec2(t1.x + l, t1.y + l), alpha_of(IM_COL32(0, 0, 0, 255), a * .8f));
        dl->AddRectFilled(t0, t1, alpha_of(kDeep, a));
        if (fill > 0) {
            const float fx = t0.x + tw * fill;
            dl->AddRectFilled(t0, ImVec2(fx, t1.y), alpha_of(colour, a));
            dl->AddRectFilled(t0, ImVec2(fx, t0.y + std::max(1.f, groove * .34f)), alpha_of(IM_COL32(255, 255, 255, 70), a));
        }
        // the numbers: ink on the plate, a shadow as the port's other texts
        char t[32];
        std::snprintf(t, sizeof t, "%d / %d", b.hp, b.max);
        const ImVec2 size = font->CalcTextSizeA(text, 1e9f, 0, t);
        const ImVec2 at(x + bw - pad - size.x, y + bh * .5f - size.y * .5f);
        dl->AddText(font, text, ImVec2(at.x + text * .05f, at.y + text * .06f), alpha_of(IM_COL32(0, 0, 0, 200), a), t);
        dl->AddText(font, text, at, alpha_of(kInk, a), t);
    }
    {
        float zone[4];  // (the notices under the bars, in the middle of them)
        alerts_draw(dl, font, x + bw * .5f, g_rect[3] + 8 * u, u, now);
        (void)zone;
    }
    dl->PopClipRect();
}

// What there is to draw now: the game side's view, and in an editor (the touch layout editor, the HUD editor) with the
// bars on, a stand-in bar while no monster has one (MH4U's: 1900 / 2546), so they can be placed outside a quest
bool what(HuntView *v, bool *editing) {
    bool any = huntaids_view(v);
    if (g_radial_open || v->map.ok) any = true;  // (the radial menu and the map are drawn with nothing else going)
    {
        HuntBagItem bi[3];
        if (hunt_bar_items(bi)) any = true;  // (the Wilds item bar)
    }
    *editing = config_live_monster_bars() && touch_editor_open();
    if (!*editing) return any;
    if (!any) *v = HuntView{}, v->bar_style = config_live_bar_style();  // (the game side has nothing: the stand-in alone)
    if (!v->nbar) {
        v->bar[0].hp = 1900, v->bar[0].max = 2546, v->bar[0].here = true, v->nbar = 1;
        std::snprintf(v->bar[0].name, sizeof v->bar[0].name, "%s", config_language() == 1 ? "Monstruo" : "Monster");
    }
    return true;
}


// ---- the item bar's radial menu (ItemRadial; the touch side, runtime/touch.cpp, opens it and tells the place pointed at): ten octagonal
// places on a ring round the item bar's middle, the first at the top and on clockwise, the nine first usable items of the pouch and the
// whetstone in the tenth; the one pointed at is lit amber and a stroke runs from the middle to it
}  // namespace
namespace {

void octagon(ImVec2 *o, ImVec2 c, float r) {
    for (int i = 0; i < 8; i++) {
        const float a = 3.14159265f / 8.f + i * 3.14159265f / 4.f;
        o[i] = ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r);
    }
}

// ---- the game's own pictures: a .tex read from the player's game files the first time it is wanted (gametex_decode.h), kept as
// one ImGui texture. Nothing of the art is in this repository. A name is tried in the game's language folders in turn.
struct GameSheet {
    char name[64] = "";
    ImTextureData *tex = nullptr;
    bool tried = false;
    std::vector<uint8_t> used;  // per 32x32 cell: has any picture in it
};
// rel: the file's name under GUI/99_texture (e.g. "HD_hud00_BM_NOMIP.tex", "map/HD_map_01dn_BM_NOMIP.tex")
GameSheet *game_sheet(const char *rel) {
    static GameSheet sheets[12];
    int k = 0;
    for (; k < 12 && sheets[k].name[0]; k++)
        if (!strcmp(sheets[k].name, rel)) break;
    if (k == 12) return nullptr;
    GameSheet &g = sheets[k];
    if (!g.name[0]) snprintf(g.name, sizeof g.name, "%s", rel);
    if (g.tried) return g.tex ? &g : nullptr;
    g.tried = true;
    static const char *const dirs[] = {"eng", "spa", "fre", "ger", "ita", ""};
    for (const char *d : dirs) {
        char rp[200];
        if (*d) snprintf(rp, sizeof rp, "nativeNX/%s/GUI/99_texture/%s", d, rel);
        else snprintf(rp, sizeof rp, "nativeNX/GUI/99_texture/%s", rel);
        const char *host = romfs_host_path(rp);
        FILE *f = host ? fopen(host, "rb") : nullptr;
        if (!f) continue;
        std::vector<uint8_t> raw;
        uint8_t buf[65536];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0 && raw.size() < (16u << 20)) raw.insert(raw.end(), buf, buf + n);
        fclose(f);
        std::vector<uint8_t> px;
        int w = 0, h = 0;
        if (!gametex::decode(raw.data(), raw.size(), px, w, h)) {
            rt_logf("[hunt] picture sheet %s: format not read\n", rp);
            continue;
        }
        if (!strncmp(rel, "map/", 4))  // (the game's sketch maps: graded to Wilds' umber and sand, the land lit and the dotted paths and numbers pale)
            for (size_t i = 0; i + 3 < px.size(); i += 4) {
                const float a = px[i + 3] / 255.f, lum = (.30f * px[i] + .59f * px[i + 1] + .11f * px[i + 2]) / 255.f;
                const float k = std::clamp(lum * 1.25f, 0.f, 1.f);
                const float gr = 34.f + 190.f * k, gg = 28.f + 160.f * k, gb = 22.f + 112.f * k;  // (dark umber .. sand: Wilds' parchment map)
                const float keep = .22f;  // (a little of the area's own colour stays, to tell them apart)
                px[i] = (uint8_t)(gr * (1 - keep) + px[i] * keep), px[i + 1] = (uint8_t)(gg * (1 - keep) + px[i + 1] * keep), px[i + 2] = (uint8_t)(gb * (1 - keep) + px[i + 2] * keep);
                px[i + 3] = (uint8_t)(a * 255.f);
            }
        ImTextureData *t = IM_NEW(ImTextureData)();
        t->Create(ImTextureFormat_RGBA32, w, h);
        t->UseColors = true;
        memcpy(t->Pixels, px.data(), px.size());
        ImGui::RegisterUserTexture(t);
        g.tex = t;
        g.used.assign((size_t)(w / 32) * (h / 32), 0);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                if (px[((size_t)y * w + x) * 4 + 3] > 24) g.used[(size_t)(y / 32) * (w / 32) + x / 32] = 1;
        rt_logf("[hunt] picture sheet %s: %dx%d\n", rp, w, h);
        return &g;
    }
    rt_logf("[hunt] picture sheet %s not found in the game files\n", rel);
    return nullptr;
}
// a rectangle of a sheet (pixels x, y, w, h) drawn between p0 and p1; false when the sheet is not there (the caller draws its own)
bool game_sprite(ImDrawList *dl, const char *sheet, int x, int y, int w, int h, ImVec2 p0, ImVec2 p1, ImU32 tint) {
    GameSheet *g = game_sheet(sheet);
    if (!g) return false;
    const float W = (float)g->tex->Width, H = (float)g->tex->Height;
    dl->AddImage(g->tex->GetTexRef(), p0, p1, ImVec2(x / W, y / H), ImVec2((x + w) / W, (y + h) / H), tint);
    return true;
}
// the 32x32 cell of HD_cmn_icon the item's number names, drawn at c with half size r in the item's tint; false: no picture there
bool game_item_picture(ImDrawList *dl, ImVec2 c, float r, int cell, ImU32 tint) {
    GameSheet *g = game_sheet("HD_cmn_icon_GSM_NOMIP.tex");
    if (!g || cell < 0) return false;
    const int cols = g->tex->Width / 32, rows = g->tex->Height / 32;
    if (cell >= cols * rows || !g->used[(size_t)cell]) return false;
    return game_sprite(dl, "HD_cmn_icon_GSM_NOMIP.tex", (cell % cols) * 32, (cell / cols) * 32, 32, 32, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), tint);
}
// pieces of the game's HUD sheet (HD_hud00): the dark octagon plate, the sun-like octagon, the button badges
constexpr const char *kHud00 = "HD_hud00_BM_NOMIP.tex";
bool hud_plate(ImDrawList *dl, ImVec2 c, float r, float a) {  // (r: the octagon's radius; the plate is 69x63 on the sheet)
    return game_sprite(dl, kHud00, 112, 2, 71, 65, ImVec2(c.x - r * 1.09f, c.y - r * 1.0f), ImVec2(c.x + r * 1.09f, c.y + r * 1.0f), rgba(255, 255, 255, a));
}
// a button's badge, centred at c, h tall: 0 L, 1 Y, 2 R
bool hud_button(ImDrawList *dl, ImVec2 c, float h, int which, float a) {
    static const int X[3] = {2, 35, 162}, Wd[3] = {29, 27, 30};
    const float w = h * Wd[which] / 25.f;
    return game_sprite(dl, kHud00, X[which], 412, Wd[which], 25, ImVec2(c.x - w * .5f, c.y - h * .5f), ImVec2(c.x + w * .5f, c.y + h * .5f), rgba(255, 255, 255, a));
}

// a small picture for an item: the game's own icon when its files are there, else a flask with the icon's colour (a whetstone: a slanted stone)
// The item's colour number (itemData.itm +17) as the game's own bar tints its icon. 2 and 3 are read off the game's bar in a recording
// (orange, lavender); the rest are placed in the same family and are corrected the same way when a recording shows them.
static const uint8_t ITEM_TINT[12][3] = {{240, 240, 240}, {240, 130, 150}, {230, 150, 85}, {105, 150, 240}, {120, 215, 120}, {240, 220, 90},
                                         {200, 150, 100}, {110, 215, 235}, {100, 140, 240}, {185, 130, 230}, {235, 120, 190}, {170, 170, 175}};
// Item pictures drawn here, one per kind of item the game's data names (its icon number); the colour is the item's own colour number.
// Own shapes: a bottle, a flask, meat, a herb, a mushroom, a bomb, ...; a kind not drawn here keeps the game's own glyph.
static bool item_glyph(ImDrawList *dl, ImVec2 c, float r, int icon, int R, int G, int B, float a) {
    const ImU32 fill = rgba(R, G, B, a), dark = rgba(R * .38f, G * .38f, B * .38f, a), ol = rgba(22, 20, 26, .92f * a), hi = rgba(255, 255, 255, .55f * a);
    const ImU32 cork = rgba(176, 128, 78, a), steel = rgba(196, 202, 212, a), bone = rgba(236, 228, 208, a);
    const float lw = std::max(1.f, r * .075f);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y + y * r); };
    auto poly = [&](std::initializer_list<ImVec2> pts, ImU32 f) {
        std::vector<ImVec2> v(pts);
        dl->AddConvexPolyFilled(v.data(), (int)v.size(), f);
        dl->AddPolyline(v.data(), (int)v.size(), ol, ImDrawFlags_Closed, lw);
    };
    auto disc = [&](float x, float y, float rr, ImU32 f) { dl->AddCircleFilled(P(x, y), rr * r, f, 24), dl->AddCircle(P(x, y), rr * r, ol, 24, lw); };
    auto box = [&](float x0, float y0, float x1, float y1, ImU32 f, float rd) { dl->AddRectFilled(P(x0, y0), P(x1, y1), f, rd * r), dl->AddRect(P(x0, y0), P(x1, y1), ol, rd * r, 0, lw); };
    auto line = [&](float x0, float y0, float x1, float y1, ImU32 col, float w) { dl->AddLine(P(x0, y0), P(x1, y1), col, w * r); };
    switch (icon) {
    case 22: case 33: case 51:  // a bottle (a square one: potions, drinks; an empty vial; oils)
        box(-.40f, -.12f, .40f, .78f, icon == 33 ? rgba(220, 230, 240, .35f * a) : fill, .16f);
        if (icon != 33) box(-.40f, .30f, .40f, .78f, dark, .16f), box(-.40f, -.12f, .40f, .40f, fill, .12f);
        box(-.16f, -.52f, .16f, -.10f, rgba(220, 230, 240, .5f * a), .06f);
        box(-.22f, -.74f, .22f, -.50f, cork, .08f);
        line(-.26f, -.02f, -.26f, .42f, hi, .06f);
        if (icon == 51) disc(.0f, .30f, .13f, rgba(250, 240, 200, a));
        return true;
    case 29: case 34:  // a round flask (pills, powders, life powders) / a horn
        if (icon == 34) {
            poly({P(-.70f, .5f), P(-.30f, -.50f), P(.20f, -.62f), P(.62f, -.30f), P(.20f, -.30f), P(-.20f, .10f), P(-.28f, .62f)}, bone);
            poly({P(.20f, -.62f), P(.62f, -.30f), P(.70f, -.50f)}, fill);
            return true;
        }
        line(0, -.50f, 0, -.20f, ol, .30f), box(-.12f, -.68f, .12f, -.20f, rgba(220, 230, 240, .6f * a), .04f), box(-.18f, -.80f, .18f, -.62f, cork, .06f);
        disc(0, .30f, .52f, fill);
        dl->PathClear(), dl->PathArcTo(P(0, .30f), r * .52f, .15f, 2.99f, 20), dl->PathLineTo(P(0, .30f)), dl->PathFillConvex(dark);
        disc(-.18f, .12f, .10f, hi);
        return true;
    case 4: {  // meat on the bone
        dl->AddEllipseFilled(P(-.12f, .02f), ImVec2(r * .62f, r * .46f), fill, -.5f, 24), dl->AddEllipse(P(-.12f, .02f), ImVec2(r * .62f, r * .46f), ol, -.5f, 24, lw);
        dl->AddEllipseFilled(P(-.22f, -.04f), ImVec2(r * .34f, r * .22f), dark, -.5f, 20);
        line(.34f, -.34f, .72f, -.72f, ol, .24f), line(.34f, -.34f, .72f, -.72f, bone, .14f);
        disc(.72f, -.62f, .10f, bone), disc(.60f, -.76f, .10f, bone);
        return true;
    }
    case 3: case 18:  // a herb / a worm
        if (icon == 18) {
            dl->PathClear();
            for (int k = 0; k <= 24; k++) dl->PathLineTo(P(-.72f + k * .06f, .12f * std::sin(k * .75f)));
            dl->PathStroke(ol, r * .34f);
            dl->PathClear();
            for (int k = 0; k <= 24; k++) dl->PathLineTo(P(-.72f + k * .06f, .12f * std::sin(k * .75f)));
            dl->PathStroke(fill, r * .20f);
            return true;
        }
        line(0, .76f, 0, -.60f, ol, .16f), line(0, .76f, 0, -.60f, dark, .08f);
        poly({P(0, .1f), P(-.66f, -.14f), P(-.46f, -.56f), P(-.06f, -.30f)}, fill);
        poly({P(0, .1f), P(.66f, -.14f), P(.46f, -.56f), P(.06f, -.30f)}, fill);
        poly({P(0, -.30f), P(-.20f, -.62f), P(0, -.84f), P(.20f, -.62f)}, fill);
        return true;
    case 1:  // a mushroom
        box(-.18f, .0f, .18f, .72f, bone, .06f);
        dl->PathClear(), dl->PathArcTo(P(0, .08f), r * .76f, 3.14159f, 6.28318f, 28), dl->PathFillConvex(fill);
        dl->PathClear(), dl->PathArcTo(P(0, .08f), r * .76f, 3.14159f, 6.28318f, 28), dl->PathStroke(ol, lw, ImDrawFlags_Closed);
        disc(-.28f, -.28f, .09f, hi), disc(.20f, -.40f, .07f, hi), disc(.34f, -.12f, .06f, hi);
        return true;
    case 2:  // a fish
        dl->AddEllipseFilled(P(-.08f, 0), ImVec2(r * .66f, r * .36f), fill, 0, 24), dl->AddEllipse(P(-.08f, 0), ImVec2(r * .66f, r * .36f), ol, 0, 24, lw);
        poly({P(.52f, 0), P(.86f, -.34f), P(.86f, .34f)}, dark);
        disc(-.40f, -.06f, .07f, ol);
        line(-.12f, -.22f, -.12f, .22f, dark, .05f), line(.10f, -.20f, .10f, .20f, dark, .05f);
        return true;
    case 5:  // honey: a drop in a pot
        box(-.50f, -.10f, .50f, .72f, rgba(206, 140, 52, a), .22f), box(-.56f, -.34f, .56f, -.08f, fill, .10f);
        poly({P(0, -.80f), P(.20f, -.50f), P(0, -.30f), P(-.20f, -.50f)}, fill);
        return true;
    case 6: case 18 + 100:  // a bug
        dl->AddEllipseFilled(P(0, .10f), ImVec2(r * .40f, r * .56f), fill, 0, 24), dl->AddEllipse(P(0, .10f), ImVec2(r * .40f, r * .56f), ol, 0, 24, lw);
        disc(0, -.56f, .22f, dark);
        for (int k = 0; k < 3; k++) line(-.38f, -.12f + k * .30f, -.78f, -.28f + k * .34f, ol, .09f), line(.38f, -.12f + k * .30f, .78f, -.28f + k * .34f, ol, .09f);
        line(0, -.40f, 0, .64f, dark, .05f);
        return true;
    case 7:  // a web
        for (int k = 0; k < 8; k++) { const float t = k * .7854f; line(0, 0, std::cos(t) * .8f, std::sin(t) * .8f, ol, .06f); }
        for (int q = 1; q <= 3; q++) dl->AddCircle(P(0, 0), r * q * .26f, rgba(R, G, B, a), 8, lw * .9f);
        return true;
    case 8:  // berries
        disc(-.28f, .20f, .32f, fill), disc(.30f, .24f, .30f, fill), disc(0, -.26f, .30f, fill);
        disc(-.34f, .12f, .07f, hi), disc(.20f, .16f, .06f, hi), disc(-.08f, -.34f, .06f, hi);
        poly({P(-.10f, -.62f), P(.20f, -.84f), P(.30f, -.60f)}, rgba(96, 170, 80, a));
        return true;
    case 9: case 45:  // ore / a stone
        poly({P(-.70f, .30f), P(-.46f, -.34f), P(0, -.70f), P(.52f, -.40f), P(.72f, .24f), P(.30f, .66f), P(-.34f, .62f)}, fill);
        poly({P(-.46f, -.34f), P(0, -.70f), P(.10f, -.08f), P(-.20f, .06f)}, hi);
        line(.10f, -.08f, .30f, .66f, dark, .06f), line(-.20f, .06f, -.34f, .62f, dark, .06f);
        return true;
    case 10:  // a claw
        poly({P(-.60f, .70f), P(-.52f, -.10f), P(-.10f, -.62f), P(.50f, -.80f), P(.26f, -.30f), P(.10f, .20f), P(.30f, .70f)}, bone);
        line(-.30f, .50f, -.22f, -.10f, hi, .06f);
        box(-.64f, .56f, .34f, .80f, fill, .08f);
        return true;
    case 14:  // a bone
        line(-.56f, .56f, .56f, -.56f, ol, .34f), line(-.56f, .56f, .56f, -.56f, bone, .22f);
        disc(-.72f, .44f, .15f, bone), disc(-.44f, .72f, .15f, bone), disc(.72f, -.44f, .15f, bone), disc(.44f, -.72f, .15f, bone);
        return true;
    case 15:  // an egg
        dl->AddEllipseFilled(P(0, .06f), ImVec2(r * .54f, r * .70f), fill, 0, 28), dl->AddEllipse(P(0, .06f), ImVec2(r * .54f, r * .70f), ol, 0, 28, lw);
        line(-.50f, -.10f, .50f, -.10f, dark, .09f), line(-.54f, .20f, .54f, .20f, dark, .09f);
        disc(-.20f, -.34f, .08f, hi);
        return true;
    case 16:  // a dung pile
        disc(0, .46f, .46f, rgba(R * .8f, G * .7f, B * .6f, a)), disc(0, 0.04f, .34f, rgba(R * .85f, G * .75f, B * .65f, a)), disc(0, -.36f, .22f, rgba(R * .9f, G * .8f, B * .7f, a));
        disc(-.10f, -.40f, .05f, hi);
        return true;
    case 19:  // a net
        line(.0f, .84f, .0f, .20f, ol, .20f), line(.0f, .84f, .0f, .20f, cork, .11f);
        dl->AddCircleFilled(P(0, -.30f), r * .52f, rgba(R, G, B, .35f * a), 24), dl->AddCircle(P(0, -.30f), r * .52f, ol, 24, lw * 1.4f);
        for (int k = -1; k <= 1; k++) line(k * .20f, -.82f, k * .20f, .22f, rgba(R, G, B, a), .04f), line(-.50f, -.30f + k * .22f, .50f, -.30f + k * .22f, rgba(R, G, B, a), .04f);
        return true;
    case 21:  // a pickaxe
        line(0, .80f, 0, -.34f, ol, .24f), line(0, .80f, 0, -.34f, cork, .14f);
        dl->PathLineTo(P(-.84f, -.06f)), dl->PathBezierCubicCurveTo(P(-.64f, -.62f), P(-.30f, -.80f), P(0, -.74f)), dl->PathBezierCubicCurveTo(P(.30f, -.80f), P(.64f, -.62f), P(.84f, -.06f)), dl->PathLineTo(P(.60f, -.24f)), dl->PathBezierCubicCurveTo(P(.40f, -.50f), P(-.40f, -.50f), P(-.60f, -.24f)), dl->PathFillConvex(steel);
        return true;
    case 24: case 23:  // a trap
        poly({P(-.76f, .46f), P(-.40f, -.20f), P(0, .46f), P(.40f, -.20f), P(.76f, .46f)}, fill);
        box(-.80f, .44f, .80f, .70f, dark, .06f);
        return true;
    case 25: case 26:  // a barrel / a barrel bomb
        dl->AddEllipseFilled(P(0, .06f), ImVec2(r * .56f, r * .66f), icon == 26 ? rgba(R, G, B, a) : cork, 0, 24), dl->AddEllipse(P(0, .06f), ImVec2(r * .56f, r * .66f), ol, 0, 24, lw);
        line(-.52f, -.20f, .52f, -.20f, ol, .07f), line(-.52f, .34f, .52f, .34f, ol, .07f);
        if (icon == 26) { line(0, -.62f, .18f, -.82f, ol, .08f), disc(.22f, -.84f, .09f, rgba(255, 190, 60, a)); }
        return true;
    case 27: case 28: case 41: {  // a ball: smoke, a bomb or a paintball
        disc(0, .16f, .58f, icon == 28 ? rgba(R * .6f, G * .6f, B * .6f, a) : fill);
        disc(-.2f, -.02f, .13f, hi);
        line(.18f, -.34f, .40f, -.66f, ol, .10f), disc(.44f, -.70f, .10f, rgba(255, 190, 60, a));
        return true;
    }
    case 35:  // a boomerang
        dl->PathClear(), dl->PathLineTo(P(-.80f, -.50f)), dl->PathBezierCubicCurveTo(P(-.20f, -.30f), P(.20f, .30f), P(.20f, .78f)), dl->PathLineTo(P(.52f, .70f)), dl->PathBezierCubicCurveTo(P(.50f, .10f), P(0, -.46f), P(-.66f, -.74f)), dl->PathFillConvex(fill);
        dl->PathClear(), dl->PathLineTo(P(-.80f, -.50f)), dl->PathBezierCubicCurveTo(P(-.20f, -.30f), P(.20f, .30f), P(.20f, .78f)), dl->PathLineTo(P(.52f, .70f)), dl->PathBezierCubicCurveTo(P(.50f, .10f), P(0, -.46f), P(-.66f, -.74f)), dl->PathStroke(ol, lw, ImDrawFlags_Closed);
        return true;
    case 37:  // a throwing knife
        poly({P(-.10f, .10f), P(.62f, -.72f), P(.46f, -.10f), P(.10f, .26f)}, steel);
        line(-.64f, .62f, .0f, .0f, ol, .22f), line(-.64f, .62f, .0f, .0f, cork, .13f);
        line(-.14f, .20f, .26f, -.20f, ol, .10f);
        return true;
    case 39:  // binoculars
        box(-.64f, -.28f, -.10f, .50f, rgba(R * .6f, G * .6f, B * .6f, a), .12f), box(.10f, -.28f, .64f, .50f, rgba(R * .6f, G * .6f, B * .6f, a), .12f);
        box(-.12f, -.06f, .12f, .20f, fill, .04f);
        disc(-.37f, -.34f, .20f, steel), disc(.37f, -.34f, .20f, steel);
        disc(-.37f, -.34f, .10f, rgba(40, 60, 90, a)), disc(.37f, -.34f, .10f, rgba(40, 60, 90, a));
        return true;
    case 43:  // a book
        box(-.54f, -.70f, .54f, .72f, fill, .08f), box(-.54f, -.70f, -.38f, .72f, dark, .04f);
        box(-.24f, -.46f, .36f, -.12f, bone, .04f), line(-.20f, .16f, .34f, .16f, bone, .06f), line(-.20f, .36f, .22f, .36f, bone, .06f);
        return true;
    case 0: case 30: case 32:  // ammo: a shell
        box(-.30f, -.10f, .30f, .70f, icon == 0 ? cork : fill, .06f);
        dl->PathClear(), dl->PathArcTo(P(0, -.10f), r * .30f, 3.14159f, 6.28318f, 16), dl->PathFillConvex(rgba(214, 170, 70, a));
        dl->PathClear(), dl->PathArcTo(P(0, -.10f), r * .30f, 3.14159f, 6.28318f, 16), dl->PathStroke(ol, lw, ImDrawFlags_Closed);
        box(-.34f, .58f, .34f, .76f, rgba(214, 170, 70, a), .04f);
        return true;
    default: return false;
    }
}

void item_icon(ImDrawList *dl, ImVec2 c, float r, const HuntBagItem &it, bool whet, float a) {
    const uint8_t *tn = ITEM_TINT[(unsigned)it.colour % 12];
    if (!whet && game_item_picture(dl, c, r, it.icon, rgba(tn[0], tn[1], tn[2], a))) return;
    if (!whet && item_glyph(dl, c, r * .86f, it.icon, tn[0], tn[1], tn[2], a)) return;
    float cr, cg, cb;
    {
        float hh, ss, vv;
        ImGui::ColorConvertRGBtoHSV(tn[0] / 255.f, tn[1] / 255.f, tn[2] / 255.f, hh, ss, vv);
        ImGui::ColorConvertHSVtoRGB(hh, std::min(1.f, ss * 1.2f + .1f), .95f, cr, cg, cb);
    }
    const int R = (int)(cr * 255), G = (int)(cg * 255), B = (int)(cb * 255);
    if (whet) {
        const ImVec2 q[4] = {ImVec2(c.x - r * .62f, c.y + r * .20f), ImVec2(c.x - r * .30f, c.y - r * .34f), ImVec2(c.x + r * .62f, c.y - r * .12f), ImVec2(c.x + r * .30f, c.y + r * .42f)};
        dl->AddConvexPolyFilled(q, 4, rgba(138, 142, 150, a));
        const ImVec2 t[4] = {q[1], q[2], ImVec2(q[2].x, q[2].y + r * .12f), ImVec2(q[1].x, q[1].y + r * .12f)};
        dl->AddConvexPolyFilled(t, 4, rgba(214, 218, 226, a));
        dl->AddPolyline(q, 4, rgba(24, 26, 30, .8f * a), ImDrawFlags_Closed, 1.2f);
        return;
    }
    glow(dl, c, r * 1.1f, r * 1.1f, R, G, B, .25f * a);
    const ImVec2 body(c.x, c.y + r * .16f);
    dl->AddCircleFilled(body, r * .50f, rgba(R, G, B, a), 20);
    dl->AddCircleFilled(ImVec2(body.x - r * .16f, body.y - r * .16f), r * .17f, rgba(255, 255, 255, .55f * a), 12);
    dl->AddCircle(body, r * .50f, rgba(20, 20, 24, .85f * a), 20, std::max(1.f, r * .06f));
    dl->AddRectFilled(ImVec2(c.x - r * .17f, c.y - r * .62f), ImVec2(c.x + r * .17f, c.y - r * .22f), rgba(226, 222, 210, a), r * .04f);
    dl->AddRect(ImVec2(c.x - r * .17f, c.y - r * .62f), ImVec2(c.x + r * .17f, c.y - r * .22f), rgba(20, 20, 24, .85f * a), r * .04f, 0, std::max(1.f, r * .06f));
}

void radial_draw(ImDrawList *dl, float w, float h, uint64_t now) {
    static uint64_t opened;
    static int was;
    const int open = g_radial_open;
    if (open && !was) opened = now;
    was = open;
    if (!open) return;
    HuntBagItem it[10];
    hunt_bag_items(it);
    const float k = config_live_radial_size() / 100.f, R = .19f * h * k, rs = R * .31f;
    const float grow = .35f + .65f * ease_out(std::clamp((float)((double)(now - opened) / 1e9) / .16f, 0.f, 1.f));  // (never 0: a font of no size asserts)
    const ImVec2 c(g_radial_cx * w, g_radial_cy * h), f(g_radial_fx * w, g_radial_fy * h);
    const int sel = g_radial_sel;
    ImFont *font = ImGui::GetFont();
    ImFont *digits = digit_font();
    const float u = h / 720.f * k;
    // a soft dark pool under the whole menu, so the places read over any scene
    glow(dl, c, R * 1.75f * grow, R * 1.75f * grow, 0, 0, 0, .55f);
    dl->AddCircle(c, R * grow, rgba(255, 255, 255, .10f), 64, 1.2f * u);
    for (int i = 0; i < 10; i++) {
        const float ang = -1.5707963f + i * 0.62831853f;
        const ImVec2 p(c.x + std::cos(ang) * R * grow, c.y + std::sin(ang) * R * grow);
        const bool has = it[i].slot >= 0, lit = i == sel, whet = i == 9;
        const float sc = lit ? 1.14f : 1.f, a = (has ? 1.f : .45f) * grow;
        ImVec2 o[8];
        octagon(o, p, rs * sc);
        if (lit) glow(dl, p, rs * 1.9f, rs * 1.9f, 255, 190, 50, .42f);
        if (!hud_plate(dl, p, rs * sc, (lit ? 1.f : .86f) * a)) dl->AddConvexPolyFilled(o, 8, lit ? rgba(54, 44, 22, .93f * grow) : rgba(14, 17, 22, .84f * a));
        else if (lit) dl->AddConvexPolyFilled(o, 8, rgba(255, 190, 60, .20f * grow));
        ImVec2 inner[8];
        octagon(inner, p, rs * sc * .86f);
        dl->AddPolyline(inner, 8, rgba(255, 255, 255, (lit ? .22f : .08f) * a), ImDrawFlags_Closed, 1.f * u);
        dl->AddPolyline(o, 8, lit ? rgba(255, 204, 70, grow) : whet ? rgba(214, 190, 120, .8f * a) : rgba(196, 202, 208, .55f * a), ImDrawFlags_Closed, (lit ? 2.8f : 1.6f) * u);
        if (has) {
            item_icon(dl, p, rs * .82f * sc, it[i], whet, grow);
            char q[12];
            std::snprintf(q, sizeof q, "%d", it[i].qty);
            const float ds = rs * .46f;
            const ImVec2 ts = digits->CalcTextSizeA(ds, 1e9f, 0, q);
            const ImVec2 at(p.x + rs * sc * .78f - ts.x, p.y + rs * sc * .66f - ts.y * .8f);  // (the count at the place's lower right corner)
            dl->AddText(digits, ds, ImVec2(at.x + ds * .06f, at.y + ds * .07f), rgba(0, 0, 0, .85f * grow), q);
            dl->AddText(digits, ds, at, lit ? rgba(255, 224, 120, grow) : rgba(236, 238, 232, grow), q);
        } else {
            dl->AddLine(ImVec2(p.x - rs * .28f, p.y), ImVec2(p.x + rs * .28f, p.y), rgba(200, 204, 210, .28f * grow), 1.6f * u);
        }
    }
    // the middle: an octagon with the use button's letter, and under it the name of the item pointed at
    ImVec2 mo[8];
    octagon(mo, c, R * .27f * grow);
    if (!hud_button(dl, c, R * .5f * grow, 1, grow)) {
        dl->AddConvexPolyFilled(mo, 8, rgba(10, 12, 16, .88f * grow));
        dl->AddPolyline(mo, 8, rgba(230, 232, 236, .75f * grow), ImDrawFlags_Closed, 1.6f * u);
        const float ls = R * .26f * grow;
        const ImVec2 lsz = font->CalcTextSizeA(ls, 1e9f, 0, "Y");
        legible(dl, font, ls, ImVec2(c.x - lsz.x * .5f, c.y - lsz.y * .5f), rgba(255, 214, 90, grow), "Y", grow);
    }
    // the stroke: from the middle toward the finger, tapered; amber and to the place's edge when one is pointed at
    {
        const float dx = f.x - c.x, dy = f.y - c.y, dist = std::sqrt(dx * dx + dy * dy);
        if (dist > R * .32f) {
            ImVec2 e = f;
            if (sel >= 0) {
                const float ang = -1.5707963f + sel * 0.62831853f;
                e = ImVec2(c.x + std::cos(ang) * R * .82f, c.y + std::sin(ang) * R * .82f);
            } else if (dist > R * 1.05f)
                e = ImVec2(c.x + dx / dist * R * 1.05f, c.y + dy / dist * R * 1.05f);
            const ImVec2 s0(c.x + (e.x - c.x) * .30f, c.y + (e.y - c.y) * .30f);
            const float nx = -(e.y - s0.y), ny = e.x - s0.x, nl = std::max(1.f, std::sqrt(nx * nx + ny * ny));
            RibbonPt line[6];
            for (int q = 0; q < 6; q++) {
                const float t = q / 5.f;
                line[q] = {ImVec2(s0.x + (e.x - s0.x) * t, s0.y + (e.y - s0.y) * t), std::max(1.f, (2.0f + 4.5f * t) * u), .35f + .65f * t};
            }
            const int r = sel >= 0 ? 255 : 220, g = sel >= 0 ? 200 : 224, b = sel >= 0 ? 70 : 230;
            ribbon(dl, line, 6, r, g, b, .95f * grow, nx / nl, ny / nl);
            dl->AddCircleFilled(e, (sel >= 0 ? 4.2f : 3.2f) * u, rgba(255, 244, 214, grow), 12);
        }
    }
    // the name and the count of the item pointed at, under the circle
    if (sel >= 0 && it[sel].slot >= 0) {
        char t[64];
        std::snprintf(t, sizeof t, "%s  x%d", it[sel].name, it[sel].qty);
        const float ns = 17.f * u;
        const ImVec2 tsz = font->CalcTextSizeA(ns, 1e9f, 0, t);
        const float ty = std::min(c.y + R + rs * 1.15f, h - tsz.y - 4.f);
        legible(dl, font, ns, ImVec2(c.x - tsz.x * .5f, ty), rgba(255, 248, 226, grow), t, grow);
    }
}


// ---- the item bar as Wilds draws it (ItemBarHud), in the game's own place: the selected item in an octagon with its count, its
// neighbours smaller beside it, a name strip under it, the "L" that turns the bar and the "Y" that uses it
void item_bar_draw(ImDrawList *dl, const float z[4], const HuntBagItem it[3], uint64_t now) {
    const float bx = (z[0] + z[2]) * .5f, by = (z[1] + z[3]) * .5f;
    const float u = std::max(.5f, (z[3] - z[1]) / 112.f);
    ImFont *font = ImGui::GetFont();
    ImFont *digits = digit_font();
    const bool es = config_language() == 1;
    const HuntBagItem &cur = it[1];
    const ImVec2 c(bx, by - 8 * u);
    // the neighbours: smaller and dimmer, the quantity at their corner
    for (int side = -1; side <= 1; side += 2) {
        const HuntBagItem &n = it[side < 0 ? 0 : 2];
        const ImVec2 p(c.x + side * 52 * u, c.y + 3 * u);
        ImVec2 o[8];
        octagon(o, p, 17 * u);
        if (!hud_plate(dl, p, 17 * u, n.slot >= 0 ? .85f : .45f)) {
            dl->AddConvexPolyFilled(o, 8, rgba(14, 17, 22, .72f));
            dl->AddPolyline(o, 8, rgba(196, 202, 208, n.slot >= 0 ? .45f : .2f), ImDrawFlags_Closed, 1.3f * u);
        }
        if (n.slot >= 0) {
            item_icon(dl, p, 14 * u, n, (n.icon == 0x2a), .75f);
            char q[12];
            std::snprintf(q, sizeof q, "%d", n.qty);
            const float ds = 10.f * u;
            const ImVec2 ts = digits->CalcTextSizeA(ds, 1e9f, 0, q);
            dl->AddText(digits, ds, ImVec2(p.x + 14 * u - ts.x, p.y + 10 * u), rgba(230, 232, 226, .85f), q);
        }
    }
    // the selected place: the octagon with a yellow edge, a second fine one inside it
    ImVec2 o[8], in[8];
    octagon(o, c, 29 * u);
    octagon(in, c, 25 * u);
    glow(dl, c, 44 * u, 44 * u, 255, 190, 50, cur.slot >= 0 ? .20f : .08f);
    if (!hud_plate(dl, c, 29 * u, 1.f)) {
        dl->AddConvexPolyFilled(o, 8, rgba(12, 14, 18, .88f));
        dl->AddPolyline(in, 8, rgba(255, 255, 255, .10f), ImDrawFlags_Closed, 1.f * u);
    }
    dl->AddPolyline(o, 8, rgba(255, 204, 70, 1.f), ImDrawFlags_Closed, 2.6f * u);
    if (cur.slot >= 0) {
        item_icon(dl, c, 22 * u, cur, cur.icon == 0x2a, 1.f);
        char q[12];
        std::snprintf(q, sizeof q, "%d", cur.qty);
        const float ds = 15.f * u;
        const ImVec2 ts = digits->CalcTextSizeA(ds, 1e9f, 0, q);
        const ImVec2 at(c.x - 25 * u, c.y + 13 * u);  // (lower left: the "Y" takes the lower right)
        (void)ts;
        dl->AddText(digits, ds, ImVec2(at.x + ds * .06f, at.y + ds * .07f), rgba(0, 0, 0, .9f), q);
        dl->AddText(digits, ds, at, rgba(255, 238, 190, 1.f), q);
    }
    // the buttons: "L" at the upper left (turns the bar), "Y" at the lower right (uses it)
    static const char *const GL[2] = {"L", "Y"};
    for (int k = 0; k < 2; k++) {
        const ImVec2 p(c.x + (k ? 26 : -26) * u, c.y + (k ? 22 : -22) * u);
        if (hud_button(dl, p, 19.f * u, k, 1.f)) continue;
        ImVec2 g[8];
        octagon(g, p, 8.5f * u);
        dl->AddConvexPolyFilled(g, 8, rgba(10, 12, 16, .95f));
        dl->AddPolyline(g, 8, rgba(230, 232, 236, .8f), ImDrawFlags_Closed, 1.1f * u);
        const float ls = 10.5f * u;
        const ImVec2 sz = font->CalcTextSizeA(ls, 1e9f, 0, GL[k]);
        dl->AddText(font, ls, ImVec2(p.x - sz.x * .5f, p.y - sz.y * .5f), rgba(255, 214, 90, 1.f), GL[k]);
    }
    // the name strip: dark, fading to both ends, a fine amber line over it
    const char *name = cur.slot >= 0 ? cur.name : es ? "(Ningún objeto)" : "(No Item)";
    const float ns = 13.f * u;
    const ImVec2 tsz = font->CalcTextSizeA(ns, 1e9f, 0, name);
    const float half = std::max(70.f * u, tsz.x * .5f + 22.f * u), sy = c.y + 36 * u, sh = 11.f * u;
    const ImU32 d0 = rgba(8, 8, 10, 0.f), d1 = rgba(8, 8, 10, .78f);
    dl->AddRectFilledMultiColor(ImVec2(bx - half, sy - sh), ImVec2(bx, sy + sh), d0, d1, d1, d0);
    dl->AddRectFilledMultiColor(ImVec2(bx, sy - sh), ImVec2(bx + half, sy + sh), d1, d0, d0, d1);
    const ImU32 a0 = rgba(255, 204, 70, 0.f), a1 = rgba(255, 204, 70, .9f);
    dl->AddRectFilledMultiColor(ImVec2(bx - half, sy - sh), ImVec2(bx, sy - sh + 1.2f * u), a0, a1, a1, a0);
    dl->AddRectFilledMultiColor(ImVec2(bx, sy - sh), ImVec2(bx + half, sy - sh + 1.2f * u), a1, a0, a0, a1);
    legible(dl, font, ns, ImVec2(bx - tsz.x * .5f, sy - tsz.y * .5f), cur.slot >= 0 ? rgba(255, 250, 236, 1.f) : rgba(190, 194, 200, 1.f), name, 1.f);
    (void)now;
}

// ---- the map (MapHud), as Wilds draws it: the game's own picture of the quest's map (HD_map_NNdn, read at run time and graded to umber and sand here) in a disc round the hunter, with his arrow and view cone, a compass ring and a fog toward the rim; a red vignette breathes along
// the rim while a monster has noticed him. It stands in the game's map place and size (the HUD editor moves and sizes it)
void map_draw(ImDrawList *dl, ImVec2 c, float R, const decltype(HuntView::map) &m, uint64_t now) {
    const float u = R / 85.f;  // (one unit: the disc is 170 across at the game's own map size)
    const double t = (double)now / 1e9;
    const float breath = .62f + .38f * (float)std::sin(t * 4.2);
    glow(dl, c, R * 1.22f, R * 1.22f, 0, 0, 0, .40f);
    dl->AddCircleFilled(c, R, rgba(28, 22, 16, .92f), 72);
    char rel[64];
    GameSheet *g = nullptr;
    float half = .21f;
    if (m.area >= 0) {  // (the area's own picture, which the positions are each area's own for; else the whole map's)
        std::snprintf(rel, sizeof rel, "map/HD_m%02da%02ddn_BM_NOMIP.tex", m.id, m.area);
        if ((g = game_sheet(rel))) half = .30f;
    }
    if (!g) {
        std::snprintf(rel, sizeof rel, "map/HD_map_%02ddn_BM_NOMIP.tex", m.id);
        g = game_sheet(rel);
    }
    float cu = std::clamp(m.u, half, 1.f - half), cv = std::clamp(m.v, half, 1.f - half);
    if (g) {
        // a window .42 of the picture wide lies round the hunter, kept inside the picture at its edges
        const ImVec2 q0(c.x - R * .97f, c.y - R * .97f), q1(c.x + R * .97f, c.y + R * .97f);
        dl->AddImageRounded(g->tex->GetTexRef(), q0, q1, ImVec2(cu - half, cv - half), ImVec2(cu + half, cv + half), rgba(255, 255, 255, .97f), R * .97f);
    } else {  // no picture of the game's for this map (a mod's own map): parchment, a faint grid that slides with him and the way he came
        cu = m.u, cv = m.v;
        static int tid = -1, tarea = -2, tn = 0;
        static float tr[96][2];
        if (tid != m.id || tarea != m.area) tid = m.id, tarea = m.area, tn = 0;
        if (!tn || std::fabs(tr[(tn - 1) % 96][0] - m.u) + std::fabs(tr[(tn - 1) % 96][1] - m.v) > .006f) tr[tn % 96][0] = m.u, tr[tn % 96][1] = m.v, tn++;
        static const uint8_t AREA_TINT[5][3] = {{226, 214, 150}, {236, 196, 150}, {176, 206, 204}, {224, 170, 158}, {232, 226, 212}};
        const uint8_t *at = AREA_TINT[(unsigned)std::max(m.area, 0) % 5];
        const float rr = R * .97f;
        dl->AddCircleFilled(c, rr, rgba(at[0], at[1], at[2], .94f), 72);
        const float cell = rr * .5f;  // (one grid square)
        const float ox = std::fmod(m.u / half * rr, cell), oy = std::fmod(m.v / half * rr, cell);
        dl->PushClipRect(ImVec2(c.x - rr, c.y - rr), ImVec2(c.x + rr, c.y + rr), true);
        for (float x = -ox - cell * 3; x < rr * 1.2f; x += cell) dl->AddLine(ImVec2(c.x + x, c.y - rr), ImVec2(c.x + x, c.y + rr), rgba(96, 70, 40, .16f), 1.f * u);
        for (float y = -oy - cell * 3; y < rr * 1.2f; y += cell) dl->AddLine(ImVec2(c.x - rr, c.y + y), ImVec2(c.x + rr, c.y + y), rgba(96, 70, 40, .16f), 1.f * u);
        ImVec2 prev;
        bool have = false;
        for (int k = std::max(0, tn - 96); k < tn; k++) {
            const ImVec2 q(c.x + (tr[k % 96][0] - m.u) / half * rr, c.y + (tr[k % 96][1] - m.v) / half * rr);
            if (have) dl->AddLine(prev, q, rgba(250, 242, 214, .95f), 3.2f * u), dl->AddLine(prev, q, rgba(70, 48, 28, .55f), 1.1f * u);
            prev = q, have = true;
        }
        dl->PopClipRect();
    }
    {
        const float px = c.x + (m.u - cu) / half * R * .97f, py = c.y + (m.v - cv) / half * R * .97f;
        const float ca = std::cos(m.heading), sa = std::sin(m.heading);
        auto rot = [&](float x, float y) { return ImVec2(px + (x * ca - y * sa) * u, py + (x * sa + y * ca) * u); };
        // the view cone: a soft wedge ahead of him
        for (int i = 0; i < 6; i++) {
            const float f = i / 5.f, len = 34.f - f * 20.f, wd = 15.f - f * 8.f;
            dl->AddTriangleFilled(rot(0, -2), rot(-wd, -len), rot(wd, -len), rgba(190, 240, 255, .05f + .03f * f));
        }
        dl->AddTriangleFilled(rot(0, -11), rot(-7.5f, 8), rot(7.5f, 8), rgba(4, 10, 14, .9f));
        dl->AddTriangleFilled(rot(0, -9), rot(-5.5f, 6.5f), rot(0, 3), rgba(255, 156, 82, 1.f));
        dl->AddTriangleFilled(rot(0, -9), rot(5.5f, 6.5f), rot(0, 3), rgba(226, 104, 44, 1.f));
    }
    // fog toward the rim: the edge sinks into the dark, as the map's range does
    for (int i = 0; i < 6; i++) {
        const float f = i / 5.f;
        dl->AddCircle(c, R * (.985f - f * .26f), rgba(20, 14, 8, .55f * (1.f - f) * (1.f - f)), 72, R * .05f);
    }
    // the vignette: a soft red from the rim inward, stronger and breathing while a monster has noticed him
    const float vig = m.combat ? .62f * breath : 0.f;
    if (vig > 0.f)
        for (int i = 0; i < 8; i++) {
            const float f = i / 7.f;
            dl->AddCircle(c, R * (.985f - f * .34f), rgba(214, 20, 24, vig * (1.f - f) * (1.f - f)), 72, R * .05f);
        }
    // the rim: a dark outer line, a light one, and a fine inner one
    dl->AddCircle(c, R + 1.6f * u, rgba(0, 0, 0, .75f), 72, 3.2f * u);
    dl->AddCircle(c, R, m.combat ? rgba(244, 84, 70, .97f) : rgba(222, 196, 120, .95f), 72, 2.f * u);
    dl->AddCircle(c, R * .955f, m.combat ? rgba(244, 84, 70, .35f) : rgba(222, 196, 120, .30f), 72, 1.f * u);
    // the compass: ticks every thirty degrees, the north one amber and longer
    for (int i = 0; i < 12; i++) {
        const float a = -1.5707963f + i * .5235988f, in = i % 3 ? .93f : .88f;
        dl->AddLine(ImVec2(c.x + std::cos(a) * R * .955f, c.y + std::sin(a) * R * .955f), ImVec2(c.x + std::cos(a) * R * in, c.y + std::sin(a) * R * in),
                    i == 0 ? rgba(255, 204, 70, 1.f) : rgba(222, 196, 120, i % 3 ? .45f : .8f), (i == 0 ? 2.6f : i % 3 ? 1.f : 1.6f) * u);
    }
}

// What a frame draws, for MHGU_PERF_OVERLAY_REUSE: 0 nothing, ~0 numbers (they move every frame) or an editor, else a
// hash of the bars and their place
uint64_t g_drawn;
uint64_t key_of(bool any, bool editing, const HuntView &v, float w, float h) {
    if (!any || w <= 0 || h <= 0) return 0;
    if (g_radial_open) return ~0ull;
    {
        HuntBagItem bi[3];
        if (hunt_bar_items(bi)) return ~0ull;  // (the item bar: its glow and the count change as the hunter plays)
    }
    // (a menu of the game's open: the monsters' bars and the numbers stay away from its windows, but the Hunter HUD stays, as the
    // game's own status shows with them; it lies at the top left, off the windows)
    if (!editing && touch_game_menu() && !(v.hunter.hp_ok && v.hunter_hud)) return 0;
    if (v.nnum || editing || v.hunter.hp_ok || v.map.ok || (v.nbar && v.bar_style == 1)) return ~0ull;  // (the Wilds line's waves move)
    uint64_t k = 1469598103934665603ull;  // (FNV-1a)
    auto mix = [&k](const void *p, size_t n) {
        for (size_t i = 0; i < n; i++) k = (k ^ ((const unsigned char *)p)[i]) * 1099511628211ull;
    };
    float place[3];
    touch_bars_place(&place[0], &place[1], &place[2]);
    mix(&w, sizeof w), mix(&h, sizeof h), mix(place, sizeof place), mix(&v.nbar, sizeof v.nbar);
    for (int i = 0; i < v.nbar; i++)
        mix(&v.bar[i].hp, sizeof(int)), mix(&v.bar[i].max, sizeof(int)), mix(&v.bar[i].here, 1),
            mix(v.bar[i].name, std::strlen(v.bar[i].name));
    return k == 0 || k == ~0ull ? 1 : k;
}

}  // namespace

extern "C" bool hunt_overlay_unchanged(float w, float h) {
    HuntView v{};
    bool editing, any = what(&v, &editing);
    uint64_t k = key_of(any, editing, v, w, h);
    return k != ~0ull && k == g_drawn;
}

extern "C" void hunt_overlay_draw(float w, float h) {
    HuntView v{};
    bool editing, any = what(&v, &editing);
    g_drawn = key_of(any, editing, v, w, h);
    if (!g_drawn) {
        g_hunter_hud_replace = 0;
        return;
    }
    const Pic p = picture(w, h);
    const uint64_t now = plat_now_ns();
    ImDrawList *dl = ImGui::GetBackgroundDrawList();  // (under the touch controls and the menus, as the FPS plate)
    const bool menu = !editing && touch_game_menu();
    if (menu) v.nbar = v.nnum = 0;  // (only the Hunter HUD with a game menu open)
    if (v.nbar) bars(dl, v, p, w, h, now);
    if (v.hunter.hp_ok && v.hunter_hud) {  // (in the game's own place and length; its parts are not drawn then)
        float z[4], gz[4];
        const float u = p.h / 720.f;
        int mask = 0;
        if (part_box(HP_BARS, p, w, h, z)) {
            const bool gauges = false && !hunt_mod_changes_weapon_hud() && v.hunter.sh_ok && part_box(HP_GAUGES, p, w, h, gz) && (v.hunter.wg_ok || v.hunter.weapon == 3 || v.hunter.weapon == 7);
            if (!gauges) gz[0] = z[0] + 8 * u, gz[1] = z[1] + 28 * u;
            const bool st = v.hunter.st_ok;
            if (st) mask |= 1 << HP_BARS;
            if (gauges) mask |= 1 << HP_GAUGES;
            bool busy = false;  // (a monster of this zone is near, or a hit landed lately)
            for (int i = 0; i < v.nbar; i++) busy = busy || v.bar[i].here;
            for (int i = 0; i < v.nnum; i++) busy = busy || now - v.num[i].last_ns < 8000000000ull;
            if (st) {
                HuntHunter hh = v.hunter;
                if (!gauges) hh.sh_ok = false, hh.wg_ok = false;
                hunter_hud(dl, hh, z[0] + 10 * u, z[1] + 12 * u, (z[2] - z[0]) - 42 * u, z[0] + 10 * u, z[1] + 35 * u, u, now, v.hunter_retract != 0, busy);  // (the rows stack under the health's: none lies on another)
            }
        }
        float cz[4];
        if (v.hunter_clock && v.clock_left >= 0.f && part_box(HP_CLOCK, p, w, h, cz)) {
            wilds_clock(dl, (cz[0] + cz[2]) / 2, (cz[1] + cz[3]) / 2, std::min(cz[2] - cz[0], cz[3] - cz[1]) * .36f, v.clock_left, v.clock_total);
            mask |= 1 << HP_CLOCK;
        }
        g_hunter_hud_replace = mask;
    } else
        g_hunter_hud_replace = 0;
    {  // the item bar (ItemBarHud): in the game's place, which the game's own then leaves (not drawn with a menu of the game's open)
        HuntBagItem bi[3];
        float iz[4];
        if (!menu && hunt_bar_items(bi) && part_box(HP_ITEMS, p, w, h, iz)) {
            item_bar_draw(dl, iz, bi, now);
            g_hunter_hud_replace = g_hunter_hud_replace | (1 << HP_ITEMS);
        }
    }
    if (!menu && v.map.ok) {  // the map (MapHud): in the game's map place and size, which the game's own then leaves
        float mz[4];
        ImVec2 mc(w - .157f * h, .17f * h);
        float mr = .118f * h;
        if (part_box(HP_MAP, p, w, h, mz)) {
            mc = ImVec2((mz[0] + mz[2]) * .5f, (mz[1] + mz[3]) * .5f), mr = std::min(mz[2] - mz[0], mz[3] - mz[1]) * .5f;
            g_hunter_hud_replace = g_hunter_hud_replace | (1 << HP_MAP);
        }
        map_draw(dl, mc, mr, v.map, now);
    }
    if (v.nnum) numbers(dl, v, p, h, now);
    radial_draw(dl, w, h, now);
    static int cost = -1;  // ((debug) MHGU_HUNT_COST=1: this drawing's time too, every 10 s, as huntaids.c's step)
    if (cost < 0) cost = getenv("MHGU_HUNT_COST") && atoi(getenv("MHGU_HUNT_COST")) > 0;
    if (cost) {
        static uint64_t sum, most, since, frames;
        uint64_t t = plat_now_ns() - now;
        sum += t, frames++, most = std::max(most, t);
        if (!since) since = now;
        if (now - since >= 10000000000ull) {
            rt_logf("[hunt] drawing: %.2f us a frame drawn on average, %.1f at most (%llu frames, %d numbers, %d bars now)\n",
                    sum / 1e3 / (double)frames, most / 1e3, (unsigned long long)frames, v.nnum, v.nbar);
            sum = most = frames = 0, since = now;
        }
    }
}

extern "C" bool hunt_bars_rect(float r[4]) {
    uint64_t at = g_rect_ns.load();
    if (!at || plat_now_ns() - at > 400000000ull) return false;
    for (int i = 0; i < 4; i++) r[i] = g_rect[i].load();
    return true;
}
