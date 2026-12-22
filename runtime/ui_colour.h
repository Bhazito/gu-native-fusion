// [Application] InterfaceColour: the colour of the touch controls and of the settings menu. The look's own colours (bronze and
// gold on dark leather, or the menu's theme) are kept as they are; any other choice moves their hue (the lightness and
// the strength of each stay), and Silver takes the colour out of them. Greys, whites and blacks are left as they are.
#pragma once
#include <math.h>
#include <stdint.h>

#include "config.h"

static inline uint32_t ui_colour_tint(uint32_t c, int mode) {
    if (mode <= UI_COLOUR_DEFAULT || mode > UI_COLOUR_SILVER) return c;
    float r = (c & 0xff) / 255.0f, g = ((c >> 8) & 0xff) / 255.0f, b = ((c >> 16) & 0xff) / 255.0f;
    uint32_t a = c & 0xff000000u;
    float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), d = mx - mn;
    if (d < 0.04f) return c;  // (a grey, a white, a black)
    float s = mx > 0 ? d / mx : 0, v = mx;
    static const float HUE[] = {0, 205.0f, 128.0f, 352.0f, 268.0f, 0};
    if (mode == UI_COLOUR_SILVER) {
        float k = 0.10f;  // (a cold grey: the strength kept a little)
        float rr = v * (1 - s * k) + 0.0f, bb = v;
        float gg = v * (1 - s * k * 0.6f);
        auto q = [](float x) { return (uint32_t)(fminf(fmaxf(x, 0.0f), 1.0f) * 255.0f + 0.5f); };
        return a | q(rr) | (q(gg) << 8) | (q(bb) << 16);
    }
    float h = HUE[mode] / 60.0f, f = h - floorf(h);
    int i = (int)floorf(h) % 6;
    float p = v * (1 - s), qq = v * (1 - s * f), t = v * (1 - s * (1 - f));
    float R, G, B;
    switch (i) {
    case 0: R = v, G = t, B = p; break;
    case 1: R = qq, G = v, B = p; break;
    case 2: R = p, G = v, B = t; break;
    case 3: R = p, G = qq, B = v; break;
    case 4: R = t, G = p, B = v; break;
    default: R = v, G = p, B = qq; break;
    }
    auto q8 = [](float x) { return (uint32_t)(fminf(fmaxf(x, 0.0f), 1.0f) * 255.0f + 0.5f); };
    return a | q8(R) | (q8(G) << 8) | (q8(B) << 16);
}
