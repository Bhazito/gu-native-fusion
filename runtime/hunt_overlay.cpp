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
#include "hunt_aids.h"
#include "imgui.h"
#include "logwriter.h"
#include "perfstats.h"
#include "touch.h"

extern "C" uint64_t plat_now_ns(void);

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

// Wilds' critical flare, under the figures: a crisp pale diamond, a thin streak fading to both ends and a faint halo in
// the hit's colour (pink, blue for a negative one). `px` the figures' size reference, `k` the player's flare size
void wilds_flare(ImDrawList *dl, ImVec2 c, float px, float k, float alpha, bool negative) {
    const int r = negative ? 116 : 255, g = negative ? 156 : 120, b = negative ? 255 : 180;
    const float Ht = 1.8f * px * k, Wd = 3.3f * px * k;
    glow(dl, c, Wd * .56f, Ht * .8f, r, g, b, .5f * alpha);
    glow(dl, c, Wd * .5f, Ht * .2f, r, g, b, .55f * alpha);
    RibbonPt line[9];  // the streak: thin, strongest in the middle
    for (int i = 0; i < 9; i++) {
        const float u = (i - 4) / 4.f, f = std::pow(std::max(0.f, 1 - std::fabs(u)), .8f);
        line[i] = {ImVec2(c.x + u * Wd * .5f, c.y), std::max(.7f, .035f * Ht * (.25f + f)), f};
    }
    ribbon(dl, line, 9, 255, 255, 255, .85f * alpha, 0.f, 1.f);
    ribbon(dl, line, 9, r, g, b, .9f * alpha, 0.f, 1.f);
    const ImVec2 pts[4] = {ImVec2(c.x, c.y - .5f * Ht), ImVec2(c.x + .12f * Ht, c.y), ImVec2(c.x, c.y + .5f * Ht),
                           ImVec2(c.x - .12f * Ht, c.y)};
    dl->AddConvexPolyFilled(pts, 4, rgba(255, 255, 255, alpha));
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
        const bool crit = by_hit && n.crit != 0;
        const float cx = p.x0 + n.x * p.w + jitter;

        if (style == HUNT_STYLE_CLASSIC) {
            // (as the port had them: rising and fading, a dark outline)
            const float age = std::min(t, 1.f), rise = RISE * h * (1 - (1 - age) * (1 - age));
            const ImVec2 sz = classic_font->CalcTextSizeA(base, 1e9f, 0, text);
            const ImVec2 at(cx - sz.x * .5f, p.y0 + n.y * p.h - rise - sz.y * .5f);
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
            if (by_hit && n.crit > 0) {  // a critical hit: a red spark at the top right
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
            } else if (by_hit && n.crit < 0) {  // a negative one: a blue line under it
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
        const ImVec2 mid(cx, p.y0 + n.y * p.h - lift);  // (the figures' middle)
        const ImVec2 at(mid.x - sz.x * .5f, mid.y - sz.y * .5f);
        const float baseline = mid.y + px * .38f;
        if (crit) {  // the flare goes under the figures
            if (style == HUNT_STYLE_WILDS)
                wilds_flare(dl, ImVec2(mid.x, baseline + px * .30f * pop), px * pop, fscale, alpha, n.crit < 0);
            else
                rise_slash(dl, mid, px * pop, fscale, alpha, n.crit < 0);
        }
        const float edge = std::max(1.f, base * (style == HUNT_STYLE_WILDS ? .028f : .06f));
        figures(dl, digits, base, at, mid, ink, alpha, text, pop, widen, style == HUNT_STYLE_WILDS ? .8f : 1.4f, edge);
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
        dl->AddText(font, ns, ImVec2(at.x + ns * .06f, at.y + ns * .07f), rgba(0, 0, 0, .8f * a), name);
        dl->AddText(font, ns, at, rgba(238, 232, 214, a), name);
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
    quad_grad(dl, ImVec2(x0 + 2 * u + lean * .5f, oy), ImVec2(x1 + 4 * u + lean * .5f, oy), ImVec2(x1 + 4 * u, oy + oh), ImVec2(x0 + 2 * u, oy + oh),
              rgba(244, 126, 56, a), rgba(206, 84, 28, a));
    // the name, "health / most", and the percent
    const float ns = std::max(7.f, std::floor(10.5f * u + .5f)), ds = std::max(7.f, std::floor(10.f * u + .5f));
    char name[64];
    if (fit_name(font, ns, b.name, (x1 - x0) * .6f, name, sizeof name) > 0) {
        const ImVec2 at(x0 + 1 * u, y + 1 * u);
        dl->AddText(font, ns, ImVec2(at.x + ns * .07f, at.y + ns * .07f), rgba(0, 0, 0, .75f * a), name);
        dl->AddText(font, ns, at, rgba(222, 226, 230, a), name);
    }
    char cur[16], mx[24];
    std::snprintf(cur, sizeof cur, "%d", b.hp);
    std::snprintf(mx, sizeof mx, " / %d", b.max);
    const float hy = y + 1 * u + ns + 1.5f * u;
    const ImVec2 cs = digits->CalcTextSizeA(ds, 1e9f, 0, cur);
    dl->AddText(digits, ds, ImVec2(x0 + 1 * u + ds * .07f, hy + ds * .07f), rgba(0, 0, 0, .7f * a), cur);
    dl->AddText(digits, ds, ImVec2(x0 + 1 * u, hy), rgba(204, 208, 212, a), cur);
    dl->AddText(digits, ds, ImVec2(x0 + 1 * u + cs.x, hy), rgba(128, 134, 140, a), mx);
    char pc[8];
    std::snprintf(pc, sizeof pc, "%d", (int)(fr * 100.f + .5f));
    const ImVec2 ps = digits->CalcTextSizeA(ds, 1e9f, 0, pc), ss = digits->CalcTextSizeA(ds * .8f, 1e9f, 0, " %");
    const float px = x1 - ps.x - ss.x;
    dl->AddText(digits, ds, ImVec2(px + ds * .07f, hy + ds * .07f), rgba(0, 0, 0, .7f * a), pc);
    dl->AddText(digits, ds, ImVec2(px, hy), rgba(214, 218, 222, a), pc);
    dl->AddText(digits, ds * .8f, ImVec2(px + ps.x, hy + ds * .15f), rgba(128, 134, 140, a), " %");
}

// ---- the hunter's HUD as Monster Hunter Wilds draws it (HunterHud): a health line of two twisting green strands with a round
// emblem at its left, a gold stamina line under it (a diamond emblem; while it is spent only a tapering streak with an
// arrow head is lit), a knife-shaped sharpness gauge coloured by the sharpness level, and the weapon's own gauge under it.
// When health drops, a thick salmon block holds the lost part for a moment, then collapses into a thin red line that
// shortens toward the new end, and the strands' waves swell and settle. Drawn here; the figures come from huntaids.c
// (HuntHunter: a part with no figure yet is not drawn)
struct HudAnim {
    int hp = -1;          // the health drawn last frame
    float old_end = 0;    // where the lost part began, in health units
    uint64_t hit_ns = 0;  // when it was lost
    uint64_t last_ns = 0;
};
HudAnim g_hud;

float smooth01(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3 - 2 * t); }

// A line of points with a width, as a polyline
void strand(ImDrawList *dl, ImVec2 *pts, int n, ImU32 col, float w) { dl->AddPolyline(pts, n, col, 0, w); }

void sharp_colour(int level, int *r, int *g, int *b) {
    static const int C[7][3] = {{214, 62, 52}, {236, 134, 52}, {244, 214, 76}, {120, 200, 84}, {76, 140, 230}, {244, 244, 244}, {160, 100, 220}};
    const int *c = C[std::clamp(level, 0, 6)];
    *r = c[0], *g = c[1], *b = c[2];
}

// The whole HUD. (x, y) is the health line's left end (the emblem's middle), `len` its length at full health, `u` a canvas unit
void hunter_hud(ImDrawList *dl, const HuntHunter &H, float x, float y, float len, float u, uint64_t now) {
    const double sec = (double)now / 1e9;
    // ---- health
    if (H.hp_ok) {
        HudAnim &A = g_hud;
        if (A.hp < 0 || now - A.last_ns > 1500000000ull) A.hp = H.hp, A.hit_ns = 0;
        if (H.hp < A.hp) {
            const float since = A.hit_ns ? (float)((double)(now - A.hit_ns) / 1e9) : 9.f;
            A.old_end = (since < 1.3f) ? std::max(A.old_end, (float)A.hp) : (float)A.hp;
            A.hit_ns = now;
        } else if (H.hp > A.hp)
            A.hit_ns = 0;
        A.hp = H.hp, A.last_ns = now;
        const float e = A.hit_ns ? (float)((double)(now - A.hit_ns) / 1e9) : 9.f;
        const float fr = std::clamp((float)H.hp / (float)H.hp_max, 0.f, 1.f), full = len * std::clamp(H.hp_max / 150.f, .35f, 1.6f);
        const float lx0 = x + 12 * u, lx1 = lx0 + full, xe = lx0 + full * fr;
        const bool low = fr < .3f;
        const int sr = low ? 255 : 80, sg = low ? 120 : 232, sb = low ? 84 : 118;
        // the dark track beyond the fill
        dl->AddLine(ImVec2(xe, y), ImVec2(lx1, y), rgba(10, 14, 14, .55f), 3.2f * u);
        dl->AddLine(ImVec2(xe, y), ImVec2(lx1, y), rgba(30, 38, 36, .6f), 1.6f * u);
        // the lost part: a thick salmon block, then a thin line that shortens and fades
        if (A.hit_ns && e < 1.6f) {
            const float old_x = lx0 + full * std::clamp(A.old_end / (float)H.hp_max, 0.f, 1.f);
            const float thick = e < .25f ? 7.f : lerpf(7.f, 1.6f, smooth01((e - .25f) / .5f));
            const float end_x = e < .45f ? old_x : lerpf(old_x, xe, smooth01((e - .45f) / .85f));
            const float al = e < 1.2f ? 1.f : 1.f - (e - 1.2f) / .4f;
            if (end_x > xe + .5f) {
                dl->AddRectFilled(ImVec2(xe, y - (thick + 2.6f) * .5f * u), ImVec2(end_x, y + (thick + 2.6f) * .5f * u), rgba(255, 120, 90, .22f * al), 2 * u);
                dl->AddRectFilled(ImVec2(xe, y - thick * .5f * u), ImVec2(end_x, y + thick * .5f * u), rgba(244, 128, 100, .92f * al), 1.5f * u);
                dl->AddRectFilled(ImVec2(xe, y - thick * .5f * u), ImVec2(end_x, y - thick * .5f * u + std::max(1.f, thick * .22f * u)), rgba(255, 190, 160, .6f * al));
                if (e > .45f) dl->AddLine(ImVec2(xe, y), ImVec2(end_x, y), rgba(236, 60, 50, .9f * al), std::max(1.2f, 1.6f * u));
            }
        }
        // the strands: two that cross every so often; the waves swell after a hit and settle
        const float amp = 3.4f * u * (1.f + (A.hit_ns ? 1.9f * std::exp(-e / .55f) : 0.f));
        constexpr int N = 90;
        static ImVec2 s1[N + 1], s2[N + 1];
        const int n = std::clamp((int)((xe - lx0) / (3.f * u)), 2, N);
        for (int i = 0; i <= n; i++) {
            const float t = (float)i / n, xx = lx0 + (xe - lx0) * t, ph = (xx - lx0) / (62.f * u) * 3.14159265f + (float)sec * 1.3f;
            const float edge = std::min(1.f, std::min(t * (xe - lx0) / (14.f * u), (1 - t) * (xe - lx0) / (8.f * u)));
            const float w = amp * std::sin(ph) * std::max(.25f, edge);
            s1[i] = ImVec2(xx, y + w), s2[i] = ImVec2(xx, y - w);
        }
        if (fr > 0) {
            strand(dl, s1, n + 1, rgba(sr, sg, sb, .16f), 7.f * u);
            strand(dl, s2, n + 1, rgba(sr, sg, sb, .12f), 6.f * u);
            strand(dl, s2, n + 1, rgba(sr * .62f, sg * .72f, sb * .7f, .95f), 2.1f * u);
            strand(dl, s1, n + 1, rgba(sr, sg, sb, 1.f), 2.6f * u);
            strand(dl, s1, n + 1, rgba(190, 255, 205, .55f), std::max(1.f, .9f * u));
        }
        // the tick where the fill ends, and the knot at the line's far end
        if (fr < 1.f) dl->AddLine(ImVec2(xe, y - 6 * u), ImVec2(xe, y + 6 * u), rgba(sr, sg, sb, 1.f), std::max(1.f, 1.6f * u));
        dl->AddCircle(ImVec2(lx1 + 4 * u, y), 2.7f * u, rgba(214, 204, 170, .85f), 0, std::max(1.f, .9f * u));
        dl->AddCircle(ImVec2(lx1 + 9 * u, y), 2.7f * u, rgba(214, 204, 170, .85f), 0, std::max(1.f, .9f * u));
        // the emblem: a dark round plate with a bone ring and a small green mark
        dl->AddCircleFilled(ImVec2(x, y), 8.2f * u, rgba(16, 22, 22, .92f));
        dl->AddCircle(ImVec2(x, y), 8.2f * u, rgba(214, 204, 170, .95f), 0, std::max(1.f, 1.2f * u));
        dl->AddCircle(ImVec2(x, y), 5.3f * u, rgba(80, 150, 100, .6f), 0, std::max(1.f, .8f * u));
        dl->AddCircleFilled(ImVec2(x, y), 2.3f * u, rgba(sr, sg, sb, 1.f));
        // ---- stamina
        if (H.st_ok) {
            const float sy = y + 15 * u, sf = std::clamp(H.st / std::max(1.f, H.st_max), 0.f, 1.f), sfull = full;
            const float sx0 = x + 12 * u, sx1 = sx0 + sfull, se = sx0 + sfull * sf;
            dl->AddLine(ImVec2(se, sy), ImVec2(sx1, sy), rgba(10, 14, 14, .5f), 2.4f * u);
            constexpr int M = 24;
            const bool spent = sf < .995f;
            // gold, fading in from the left; spent: only a streak that tapers to its arrow head
            static ImVec2 g[M + 1];
            for (int i = 0; i <= M; i++) g[i] = ImVec2(sx0 + (se - sx0) * i / M, sy);
            RibbonPt rp[M + 1];
            for (int i = 0; i <= M; i++) {
                const float t = (float)i / M, ramp = spent ? std::pow(t, 1.6f) : std::min(1.f, t * 5.f);
                rp[i] = {g[i], (spent ? 1.0f + 1.4f * t : 2.0f) * u, ramp};
            }
            if (!spent) {  // whole: a gold line as long as the health's, two strands close together
                dl->AddLine(ImVec2(sx0, sy), ImVec2(se, sy), rgba(255, 190, 60, .18f), 7.f * u);
                dl->AddLine(ImVec2(sx0, sy - .8f * u), ImVec2(se, sy - .8f * u), rgba(214, 140, 30, 1.f), 2.2f * u);
                dl->AddLine(ImVec2(sx0, sy + .6f * u), ImVec2(se, sy + .6f * u), rgba(255, 200, 70, 1.f), 2.4f * u);
                dl->AddLine(ImVec2(sx0, sy - .3f * u), ImVec2(se, sy - .3f * u), rgba(255, 236, 160, .7f), std::max(1.f, .8f * u));
                dl->AddLine(ImVec2(se, sy - 5 * u), ImVec2(se, sy + 5 * u), rgba(255, 210, 90, 1.f), std::max(1.f, 1.6f * u));
                dl->AddCircle(ImVec2(sx1 + 4 * u, sy), 2.7f * u, rgba(214, 204, 170, .85f), 0, std::max(1.f, .9f * u));
                dl->AddCircle(ImVec2(sx1 + 9 * u, sy), 2.7f * u, rgba(214, 204, 170, .85f), 0, std::max(1.f, .9f * u));
            } else {
            ribbon(dl, rp, M + 1, 255, 190, 60, .9f, 0.f, 1.f);
            ribbon(dl, rp, M + 1, 255, 226, 130, .9f, 0.f, 1.f);
            }
            if (spent && sf > .01f) {
                const ImVec2 ah[3] = {ImVec2(se + 4 * u, sy), ImVec2(se - 1 * u, sy - 3.6f * u), ImVec2(se - 1 * u, sy + 3.6f * u)};
                dl->AddConvexPolyFilled(ah, 3, rgba(255, 214, 96, 1.f));
            }
            const ImVec2 dm[4] = {ImVec2(x, sy - 7 * u), ImVec2(x + 7 * u, sy), ImVec2(x, sy + 7 * u), ImVec2(x - 7 * u, sy)};
            dl->AddConvexPolyFilled(dm, 4, rgba(150, 158, 150, .85f));
            dl->AddQuad(dm[0], dm[1], dm[2], dm[3], rgba(214, 204, 170, .9f), std::max(1.f, 1.f * u));
            dl->AddCircleFilled(ImVec2(x, sy), 1.8f * u, rgba(255, 210, 90, spent ? .9f : .4f));
        }
        // ---- sharpness: a knife (a blade whose tip slants, a guard at its left), filled to the sharpness left in the
        // level's colour, a blue mark where the fill ends
        if (H.sh_ok && H.sh_level >= 0) {
            const float kx0 = x + 30 * u, kw = 112 * u, kh = 9 * u, ky = y + 33 * u;
            const float kf = std::clamp((float)H.sh / std::max(1, H.sh_max), 0.f, 1.f);
            int cr, cg, cb;
            sharp_colour(H.sh_level, &cr, &cg, &cb);
            const ImVec2 bl[4] = {ImVec2(kx0, ky), ImVec2(kx0 + kw, ky), ImVec2(kx0 + kw - 6 * u, ky + kh), ImVec2(kx0, ky + kh)};
            dl->AddConvexPolyFilled(bl, 4, rgba(24, 28, 30, .78f));
            const float fe = kx0 + kw * kf;
            const ImVec2 fl[4] = {ImVec2(kx0, ky), ImVec2(std::min(fe, kx0 + kw), ky), ImVec2(std::min(fe, kx0 + kw) - 6 * u * std::clamp((fe - (kx0 + kw - 6 * u)) / (6 * u), 0.f, 1.f), ky + kh), ImVec2(kx0, ky + kh)};
            quad_grad(dl, fl[0], fl[1], fl[2], fl[3], rgba(std::min(255, cr + 30), std::min(255, cg + 30), std::min(255, cb + 30), 1.f), rgba(cr * .86f, cg * .86f, cb * .86f, 1.f));
            for (int k = 0; k < 26; k++) {  // the blade's fine grain: short marks
                const float gx = kx0 + 6 * u + k * (kw - 20 * u) / 26.f;
                if (gx > fe - 2 * u) break;
                dl->AddLine(ImVec2(gx, ky + kh * (.34f + .3f * ((k * 37) % 7) / 7.f)), ImVec2(gx + 2.2f * u, ky + kh * (.36f + .3f * ((k * 37) % 7) / 7.f)), rgba(60, 66, 70, .35f), std::max(1.f, .7f * u));
            }
            dl->AddPolyline(bl, 4, rgba(150, 156, 160, .9f), ImDrawFlags_Closed, std::max(1.f, 1.3f * u));
            dl->AddLine(ImVec2(fe, ky - 1 * u), ImVec2(fe, ky + kh + 1 * u), rgba(60, 120, 240, 1.f), std::max(1.5f, 1.8f * u));
            dl->AddLine(ImVec2(kx0 - 16 * u, ky + kh * .5f), ImVec2(kx0, ky + kh * .5f), rgba(170, 176, 180, .9f), std::max(1.f, 1.1f * u));  // the guard: a ring on a rod
            dl->AddCircle(ImVec2(kx0 - 16 * u, ky + kh * .5f), 2.6f * u, rgba(214, 220, 224, .95f), 0, std::max(1.f, 1.f * u));
        }
        // ---- the weapon's own gauge: a dark red rounded bar, filled from the left
        if (H.wg_ok) {
            const float gx0 = x + 30 * u, gw = 80 * u, gh = 9 * u, gy = y + 52 * u, gf = std::clamp(H.wg / std::max(1.f, H.wg_max), 0.f, 1.f);
            dl->AddRectFilled(ImVec2(gx0, gy), ImVec2(gx0 + gw, gy + gh), rgba(52, 12, 16, .92f), gh * .5f, ImDrawFlags_RoundCornersRight);
            if (gf > 0)
                dl->AddRectFilled(ImVec2(gx0 + 1.2f * u, gy + 1.4f * u), ImVec2(gx0 + 1.2f * u + (gw - 2.4f * u) * gf, gy + gh - 1.4f * u), rgba(196, 30, 40, .96f), gh * .4f, ImDrawFlags_RoundCornersRight);
            dl->AddRect(ImVec2(gx0, gy), ImVec2(gx0 + gw, gy + gh), rgba(150, 70, 72, .85f), gh * .5f, ImDrawFlags_RoundCornersRight, std::max(1.f, 1.2f * u));
        }
    }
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
            dl->AddText(font, text, ImVec2(at.x + text * .05f, at.y + text * .06f), alpha_of(IM_COL32(0, 0, 0, 200), a), name);
            dl->AddText(font, text, at, alpha_of(kInk, a), name);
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
    dl->PopClipRect();
}

// What there is to draw now: the game side's view, and in an editor (the touch layout editor, the HUD editor) with the
// bars on, a stand-in bar while no monster has one (MH4U's: 1900 / 2546), so they can be placed outside a quest
bool what(HuntView *v, bool *editing) {
    bool any = huntaids_view(v);
    *editing = config_live_monster_bars() && touch_editor_open();
    if (!*editing) return any;
    if (!any) *v = HuntView{}, v->bar_style = config_live_bar_style();  // (the game side has nothing: the stand-in alone)
    if (!v->nbar) {
        v->bar[0].hp = 1900, v->bar[0].max = 2546, v->bar[0].here = true, v->nbar = 1;
        std::snprintf(v->bar[0].name, sizeof v->bar[0].name, "%s", config_language() == 1 ? "Monstruo" : "Monster");
    }
    return true;
}

// What a frame draws, for MHGU_PERF_OVERLAY_REUSE: 0 nothing, ~0 numbers (they move every frame) or an editor, else a
// hash of the bars and their place
uint64_t g_drawn;
uint64_t key_of(bool any, bool editing, const HuntView &v, float w, float h) {
    if (!any || w <= 0 || h <= 0 || (!editing && touch_game_menu())) return 0;
    if (v.nnum || editing || v.hunter.hp_ok || (v.nbar && v.bar_style == 1)) return ~0ull;  // (the Wilds line's waves move)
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
    HuntView v;
    bool editing, any = what(&v, &editing);
    uint64_t k = key_of(any, editing, v, w, h);
    return k != ~0ull && k == g_drawn;
}

extern "C" void hunt_overlay_draw(float w, float h) {
    HuntView v;
    bool editing, any = what(&v, &editing);
    g_drawn = key_of(any, editing, v, w, h);
    if (!g_drawn) return;
    const Pic p = picture(w, h);
    const uint64_t now = plat_now_ns();
    ImDrawList *dl = ImGui::GetBackgroundDrawList();  // (under the touch controls and the menus, as the FPS plate)
    if (v.nbar) bars(dl, v, p, w, h, now);
    if (v.hunter.hp_ok && v.hunter_hud) {
        float z[4];
        const float u = p.h / 720.f;
        if (part_box(HP_BARS, p, w, h, z)) hunter_hud(dl, v.hunter, z[0] + 14 * u, z[1] + 16 * u, 300 * u, u, now);
    }
    if (v.nnum) numbers(dl, v, p, h, now);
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
