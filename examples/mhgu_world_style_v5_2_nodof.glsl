#version 450

// =====================================================================
//  MHGU "World Style" v5.2 - TANPA Depth of Field
//  Sama dengan v5.2 + parameter, tetapi seluruh DoF (dan pemakaian depthTex)
//  dibuang. Tersisa: sharpen -> soft bloom -> split-toning -> warna natural
//  -> filmic -> vignette -> dither. Vulkan GLSL 450, single-pass.
//  Input: t (gambar game), uv, o. depthTex tidak dideklarasikan.
//
//  FORMAT PARAMETER (sama seperti file v5.2 params)
//    //@group <nama grup>
//    #ifndef NAMA
//    #define NAMA <default>   //@param <min> <max> <step> <label>
//    #endif
//  - Tanpa override, default dipakai. Override = baris "#define NAMA <nilai>"
//    yang disisipkan SETELAH baris "#version 450", lalu compile ulang.
//  - Tulis nilai integer bila default tanpa titik desimal, selain itu dengan
//    titik. Batasi ke [min, max] dan bulatkan ke kelipatan step.
//  - Warna vec3 (BLOOM_TINT, FOLIAGE_SHIFT, SHADOW_TINT, HIGHLIGHT_TINT)
//    tidak diparameterkan; edit di file.
// =====================================================================

layout(set = 0, binding = 0) uniform sampler2D t;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 o;

// ------------------------- PARAMETER ---------------------------------

//@group Sharpen
#ifndef SHARPEN
#define SHARPEN 0.50   //@param 0.0 2.0 0.05 Kekuatan sharpen (0 mati)
#endif
#ifndef SHARPEN_LIMIT
#define SHARPEN_LIMIT 0.10   //@param 0.0 0.5 0.01 Batas sharpen
#endif

//@group Bloom
#ifndef BLOOM_STRENGTH
#define BLOOM_STRENGTH 0.45   //@param 0.0 2.0 0.05 Kekuatan bloom (0 mati)
#endif
#ifndef BLOOM_THRESHOLD
#define BLOOM_THRESHOLD 0.60   //@param 0.0 1.0 0.01 Ambang bloom
#endif
#ifndef BLOOM_KNEE
#define BLOOM_KNEE 0.35   //@param 0.01 1.0 0.01 Kelembutan ambang bloom
#endif
#ifndef BLOOM_SIZE
#define BLOOM_SIZE 1.00   //@param 0.25 3.0 0.05 Ukuran bloom
#endif
#ifndef BLOOM_JITTER
#define BLOOM_JITTER 1.00   //@param 0.0 1.0 0.05 Jitter bloom
#endif

//@group Warna
#ifndef GAMMA
#define GAMMA 2.2   //@param 1.6 2.8 0.05 Gamma
#endif
#ifndef EXPOSURE
#define EXPOSURE 0.96   //@param 0.5 1.5 0.01 Eksposur
#endif
#ifndef SATURATION
#define SATURATION 0.78   //@param 0.0 2.0 0.01 Saturasi
#endif
#ifndef VIBRANCE
#define VIBRANCE 0.12   //@param 0.0 1.0 0.01 Vibrance
#endif
#ifndef FOLIAGE
#define FOLIAGE 1.00   //@param 0.0 2.0 0.05 Pergeseran warna dedaunan
#endif
#ifndef SKY_DEEPEN
#define SKY_DEEPEN 0.60   //@param 0.0 2.0 0.05 Langit lebih dalam
#endif
#ifndef CONTRAST
#define CONTRAST 0.55   //@param 0.0 1.0 0.01 Kontras filmic
#endif
#ifndef BLACK_LIFT
#define BLACK_LIFT 0.020   //@param 0.0 0.1 0.005 Angkat hitam
#endif

//@group Vignette & dither
#ifndef VIGNETTE
#define VIGNETTE 0.42   //@param 0.0 1.0 0.01 Vignette
#endif
#ifndef DITHER
#define DITHER 1.0   //@param 0.0 4.0 0.25 Dither
#endif

// ------------------- TIDAK DIPARAMETERKAN ----------------------------

const vec3  BLOOM_TINT     = vec3(1.00, 0.93, 0.80);
const vec3  FOLIAGE_SHIFT  = vec3(1.10, 0.90, 0.78);
const vec3  SHADOW_TINT    = vec3(0.90, 0.99, 1.08);
const vec3  HIGHLIGHT_TINT = vec3(1.08, 1.00, 0.88);

// ---------------------------------------------------------------------
// Kernel bloom: (x, y, bobot), offset dalam fraksi tinggi layar, bobot total = 1.
const vec3 BLOOM_KERNEL[12] = vec3[12](
    vec3(0.00138, 0.00354, 0.20970),
    vec3(-0.00589, -0.00291, 0.14057),
    vec3(0.00815, -0.00237, 0.09423),
    vec3(-0.00521, 0.00858, 0.06316),
    vec3(-0.00221, -0.01117, 0.04234),
    vec3(0.00329, 0.00847, 0.12934),
    vec3(-0.01411, -0.00696, 0.09720),
    vec3(0.01951, -0.00568, 0.07304),
    vec3(-0.01248, 0.02055, 0.05489),
    vec3(-0.00530, -0.02674, 0.04125),
    vec3(0.02429, 0.01784, 0.03100),
    vec3(-0.03257, 0.00354, 0.02329)
);

float luma(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

// ------------------------------ Bloom --------------------------------

vec3 bloomTap(vec2 p) {
    vec3 s = textureLod(t, clamp(p, vec2(0.0), vec2(1.0)), 0.0).rgb;
    float m = smoothstep(BLOOM_THRESHOLD, BLOOM_THRESHOLD + BLOOM_KNEE, luma(s));
    return s * s * m;
}

vec3 bloomGather(float aspect, vec2 rs) {
    vec3 acc = vec3(0.0);
    for (int i = 0; i < 12; i++) {
        vec3 k = BLOOM_KERNEL[i];
        vec2 d = vec2(k.x * rs.x - k.y * rs.y, k.x * rs.y + k.y * rs.x) * BLOOM_SIZE;
        d.x /= aspect;
        acc += bloomTap(uv + d) * k.z;
    }
    return acc;
}

void main() {
    vec2 sz = vec2(textureSize(t, 0));
    vec2 px = 1.0 / sz;
    float aspect = sz.x / sz.y;

    // noise per-pixel: jitter bloom + dither
    float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));

    vec3 orig = textureLod(t, uv, 0.0).rgb;
    vec3 base = orig;

    // 1) Sharpen halus
    if (SHARPEN > 0.0) {
        vec3 nb = textureLod(t, uv + vec2(0.0, -px.y), 0.0).rgb
                + textureLod(t, uv + vec2(0.0,  px.y), 0.0).rgb
                + textureLod(t, uv + vec2(-px.x, 0.0), 0.0).rgb
                + textureLod(t, uv + vec2( px.x, 0.0), 0.0).rgb;
        float edge = luma(orig) - luma(nb * 0.25);
        base += clamp(edge * SHARPEN, -SHARPEN_LIMIT, SHARPEN_LIMIT);
        base = clamp(base, 0.0, 1.0);
    }

    // 2) Soft bloom (12 tap, kernel konstan + rotasi per-pixel)
    vec3 bloom = vec3(0.0);
    if (BLOOM_STRENGTH > 0.0) {
        float ang = 6.2831853 * ign * BLOOM_JITTER;
        bloom = bloomGather(aspect, vec2(cos(ang), sin(ang))) * BLOOM_TINT * BLOOM_STRENGTH;
    }

    // 3) Ruang linear: split-toning + bloom (screen blend)
    vec3 lin = pow(base, vec3(GAMMA)) * EXPOSURE;
    float ll = luma(lin);
    float sw = 1.0 - smoothstep(0.0, 0.35, ll);
    float hw = smoothstep(0.25, 0.90, ll);
    lin *= mix(vec3(1.0), SHADOW_TINT, sw);
    lin *= mix(vec3(1.0), HIGHLIGHT_TINT, hw);
    lin = clamp(lin, 0.0, 1.0);
    lin = vec3(1.0) - (vec3(1.0) - lin) * (vec3(1.0) - clamp(bloom, 0.0, 1.0));

    // 4) Kembali ke gamma untuk grading
    vec3 c = pow(lin, vec3(1.0 / GAMMA));

    // Foliage: hijau lime MHGU -> olive yang lebih dalam
    float fol = smoothstep(0.02, 0.15, c.g - max(c.r, c.b));
    c *= mix(vec3(1.0), FOLIAGE_SHIFT, fol * FOLIAGE);

    // Saturasi + vibrance
    float lg = luma(c);
    float mx = max(max(c.r, c.g), c.b);
    float mn = min(min(c.r, c.g), c.b);
    float vib = 1.0 + VIBRANCE * (1.0 - (mx - mn));
    c = mix(vec3(lg), c, SATURATION * vib);

    // Langit: kurangi cyan, biru lebih dalam
    float sky = smoothstep(0.10, 0.40, c.b - c.r);
    c.g *= 1.0 - 0.10 * sky * SKY_DEEPEN;
    c.r *= 1.0 - 0.06 * sky * SKY_DEEPEN;
    c = clamp(c, 0.0, 1.0);

    // Kurva filmic + black lift
    vec3 sc = c * c * (3.0 - 2.0 * c);
    c = mix(c, sc, CONTRAST);
    c = c * (1.0 - BLACK_LIFT) + BLACK_LIFT;

    // 5) Vignette
    vec2 pv = uv - 0.5;
    float vig = smoothstep(0.10, 0.50, dot(pv, pv));
    c *= 1.0 - VIGNETTE * vig;

    // 6) Dither
    c += (ign - 0.5) * (DITHER / 255.0);

    o = vec4(clamp(c, 0.0, 1.0), 1.0);
}
