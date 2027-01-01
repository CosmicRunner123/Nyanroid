#include "diesel/renderer.hpp"

#include <optional>
#include <unordered_map>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <cstddef>

#include "nyan/common/error.hpp"
#include "nyan/diesel/between.hpp"
#include "nyan/diesel/image.hpp"

namespace nyan::render::dieselr {

namespace {

// A textured mesh's triangles (DrawItem::mesh: D3D11 clip space) as the sprite program's vertices
// on a target of w x h: each triangle cut where D3D11 clips it in depth (0 <= z <= w; the program
// draws at z 0, so GL would not), then turned to the target's pixels with its w kept. `du` / `dv`:
// the sprite's UV offset. `dropClear`: leave out triangles whose three corners have alpha 0 (only
// for blends weighted by the source alpha, where they change nothing; a smoke ribbon's quads are
// wide and many are, so this saves fill on the tablet).
void meshVertices(const std::vector<diesel::ParticleVertex>& mesh, float w, float h, float du, float dv,
                  bool dropClear, std::vector<Vertex>& out) {
    out.clear();
    out.reserve(mesh.size());
    auto put = [&](const diesel::ParticleVertex& p) {
        const float iw = p.w != 0.0f ? 1.0f / p.w : 0.0f;
        out.push_back({(p.x * iw + 1.0f) * 0.5f * w, (1.0f - p.y * iw) * 0.5f * h, p.w, p.u + du, p.v + dv, p.color[0],
                       p.color[1], p.color[2], p.color[3]});
    };
    auto mix = [](const diesel::ParticleVertex& a, const diesel::ParticleVertex& b, float t) {
        diesel::ParticleVertex r;
        r.x = a.x + (b.x - a.x) * t, r.y = a.y + (b.y - a.y) * t, r.z = a.z + (b.z - a.z) * t, r.w = a.w + (b.w - a.w) * t;
        r.u = a.u + (b.u - a.u) * t, r.v = a.v + (b.v - a.v) * t;
        for (size_t k = 0; k < 4; ++k) r.color[k] = a.color[k] + (b.color[k] - a.color[k]) * t;
        return r;
    };
    std::vector<diesel::ParticleVertex> poly, next;
    for (size_t i = 0; i + 2 < mesh.size(); i += 3) {
        const diesel::ParticleVertex* t = &mesh[i];
        if (dropClear && t[0].color[3] <= 0.0f && t[1].color[3] <= 0.0f && t[2].color[3] <= 0.0f) continue;
        bool inside = true;
        for (int k = 0; k < 3; ++k) inside = inside && t[k].z >= 0.0f && t[k].z <= t[k].w;
        if (inside) {
            for (int k = 0; k < 3; ++k) put(t[k]);
            continue;
        }
        // Against z >= 0, then w - z >= 0.
        poly.assign(t, t + 3);
        for (int plane = 0; plane < 2 && !poly.empty(); ++plane) {
            auto dist = [plane](const diesel::ParticleVertex& p) { return plane == 0 ? p.z : p.w - p.z; };
            next.clear();
            for (size_t k = 0; k < poly.size(); ++k) {
                const auto& a = poly[k];
                const auto& b = poly[(k + 1) % poly.size()];
                const float da = dist(a), db = dist(b);
                if (da >= 0.0f) next.push_back(a);
                if ((da >= 0.0f) != (db >= 0.0f)) next.push_back(mix(a, b, da / (da - db)));
            }
            poly.swap(next);
        }
        for (size_t k = 1; k + 1 < poly.size(); ++k) {
            put(poly[0]);
            put(poly[k]);
            put(poly[k + 1]);
        }
    }
}

// Positions are back-buffer pixels with y down; the back buffer keeps row 0 at the top of the
// picture (present() turns it the right way up). w goes into the clip position so the texture is
// interpolated as the projective quad asks.
const char* kVs = R"(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;
uniform vec2 uSize;
out vec2 vUv;
out vec4 vColor;
void main() {
    vec2 ndc = vec2(aPos.x / uSize.x * 2.0 - 1.0, aPos.y / uSize.y * 2.0 - 1.0);
    gl_Position = vec4(ndc * aPos.z, 0.0, aPos.z);
    vUv = aUv;
    vColor = aColor;
}
)";

#include "diesel/model_shaders.inc"

// Particles (Mware's vsParticle / psParticle_<blend>_<colour>): the vertices come in D3D11's clip
// space (y up, 0 <= z <= w); y turns over for the back buffer's rows and z goes to GL's -w .. w, so
// GL clips them as D3D11 would. The texture and the vertex colour combine by the file's colour mode
// (multiply; add or subtract the colour, the alphas multiplied); the multiply blend fades the colour
// towards white by its alpha, the screen blend premultiplies (the shaders' last steps; their soft
// particle part is off). Dither as the sprites' (below).
const char* kParticleVs = R"(#version 300 es
layout(location = 0) in vec4 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;
out vec2 vUv;
out vec4 vColor;
void main() {
    gl_Position = vec4(aPos.x, -aPos.y, aPos.z * 2.0 - aPos.w, aPos.w);
    vUv = aUv;
    vColor = aColor;
}
)";
const char* kParticleFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
in vec4 vColor;
uniform sampler2D uTex;
uniform int uCalc;
uniform int uGroup;
uniform bool uDither;
uniform sampler2D uDitherTex;
uniform vec2 uDitherSize;
uniform vec2 uDitherOffset;
out vec4 oColor;
void main() {
    vec4 t = texture(uTex, vUv);
    vec4 c = uCalc == 1 ? vec4(t.rgb + vColor.rgb, t.a * vColor.a)
           : uCalc == 2 ? vec4(t.rgb - vColor.rgb, t.a * vColor.a)
                        : t * vColor;
    // Dither (g_DitherEnable): dropped where the alpha is below the pattern, else opaque; the
    // multiply and screen steps keep the alpha from before.
    float a = c.a;
    if (uDither) {
        if (a < texture(uDitherTex, (gl_FragCoord.xy + uDitherOffset) / uDitherSize).r) discard;
        c.a = 1.0;
    }
    if (uGroup == 1) c.rgb = c.rgb * a + (1.0 - a);
    else if (uGroup == 2) c.rgb = c.rgb * a;
    oColor = clamp(c, 0.0, 1.0);
}
)";

// The texture (createColor's primitive: white) times the corner colour. Multiply draws its colour faded
// towards white by its alpha for a dst * src blend; screen premultiplies for src + dst * (1 - src)
// (psSprite_Mul_Normal / psSprite_Screen_Normal and their psPrimitive twins: s.rgb * s.a + (1 - s.a)
// and s.rgb * s.a, the dither's discard first in Muramasa's and Phantom's; You and Me and Her's older
// shaders have no dither branch, and none of its scenes dithers).
const char* kFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
in vec4 vColor;
uniform sampler2D uTex;
uniform bool uTextured;
uniform bool uGlyph;
uniform int uMode;
uniform vec2 uSize;
uniform sampler2D uRule;
uniform bool uTransition;
uniform float uTransNow;
uniform float uTransRate;
uniform sampler2D uMask;
uniform bool uMasked;
uniform bool uMaskInverse;
uniform sampler2D uDst;
uniform bool uDither;
uniform sampler2D uDitherTex;
uniform vec2 uDitherSize;
uniform vec2 uDitherOffset;
uniform bool uDisplaced;
uniform sampler2D uDisplacement;
uniform vec2 uDisplaceScale;
out vec4 oColor;
// The modes that read the picture so far (psSprite_<Mode>_Normal, Mware's pipeline mode + 1): s the
// sprite's colour, d the target's under the pixel; the result goes to the target clamped (UNORM),
// a NaN as 0, and is mixed in by the source alpha.
float either(bool low, float a, float b) { return low ? a : b; }
vec3 mixMode(int mode, vec3 s, vec3 d) {
    vec3 f = s;
    if (mode == 6 || mode == 12) {  // overlay (by d) / hard light (by s)
        vec3 by = mode == 6 ? d : s;
        vec3 hi = 1.0 - 2.0 * (1.0 - d) * (1.0 - s);
        for (int i = 0; i < 3; ++i) f[i] = either(by[i] < 0.5, 2.0 * d[i] * s[i], hi[i]);
    } else if (mode == 7) {  // colour dodge
        f = d / (1.0 - s);
    } else if (mode == 8) {  // linear dodge
        f = s + d;
    } else if (mode == 9) {  // colour burn
        f = 1.0 - (1.0 - d) / s;
    } else if (mode == 10) {  // linear burn
        f = s + d - 1.0;
    } else if (mode == 11) {  // soft light: d^(2(1 - s)) below a half, d^(0.5 / s) above
        for (int i = 0; i < 3; ++i) {
            float l = log2(abs(d[i]));
            f[i] = either(s[i] < 0.5, exp2(2.0 * (1.0 - s[i]) * l), exp2(l * (0.5 / s[i])));
        }
    } else if (mode == 13) {  // vivid light
        for (int i = 0; i < 3; ++i) {
            float lo = 1.0 - 2.0 * s[i], hi = 2.0 - 2.0 * s[i];
            f[i] = either(s[i] < 0.5, lo >= d[i] ? 0.0 : (d[i] - lo) / (2.0 * s[i]), d[i] < hi ? d[i] / hi : 1.0);
        }
    } else if (mode == 14) {  // linear light
        for (int i = 0; i < 3; ++i) {
            float lo = 1.0 - 2.0 * s[i], hi = 2.0 - 2.0 * s[i], l = 2.0 * s[i] + d[i] - 1.0;
            f[i] = either(s[i] < 0.5, lo >= d[i] ? 0.0 : l, d[i] < hi ? l : 1.0);
        }
    } else if (mode == 15) {  // pin light
        for (int i = 0; i < 3; ++i) f[i] = either(s[i] < 0.5, min(d[i], s[i] + s[i]), max(2.0 * s[i] - 1.0, d[i]));
    } else if (mode == 16) {  // hard mix
        vec3 x = s + d;
        for (int i = 0; i < 3; ++i) f[i] = x[i] < 1.0 ? 0.0 : x[i];
    } else if (mode == 17) {
        f = min(s, d);
    } else if (mode == 18) {
        f = max(s, d);
    } else if (mode == 19) {
        f = abs(d - s);
    } else if (mode == 20) {
        f = -(s * d) * 2.0 + (s + d);
    }
    for (int i = 0; i < 3; ++i) f[i] = isnan(f[i]) ? 0.0 : clamp(f[i], 0.0, 1.0);
    return f;
}
// Mware's rule ramp (psUpdateTransitionRule, written for each of the table's 256 texels u; with no
// softness psUpdateTransitionRule_Rate0: now >= u), the steps as the shader takes them.
float ramp(float u) {
    if (uTransRate == 0.0) return uTransNow >= u ? 1.0 : 0.0;
    float k = 1.0 / uTransRate;
    k = k + k;
    float a = 1.0 / k + 1.0;
    a = -uTransNow * a + 1.0;
    float b = k * uTransNow;
    return clamp(u * (-k * a - b) + b, 0.0, 1.0);
}
// The table sampled at the rule's value with CSprite2D's point / clamp sampler (+0xfc, slot 4): the
// texel the value falls in.
float rule(float r) {
    return ramp((clamp(floor(r * 256.0), 0.0, 255.0) + 0.5) / 256.0);
}
void main() {
    // A displacement map (psSprite_*_DisplacementMap*): its red and blue where the pixel is on the
    // target, x 2 - 1, times the map's scale, move the texture coordinate.
    vec2 uv = vUv;
    if (uDisplaced) {
        vec4 m = texture(uDisplacement, gl_FragCoord.xy / uSize);
        uv += (vec2(m.r, m.b) * 2.0 - 1.0) * uDisplaceScale;
    }
    vec4 c = uGlyph ? vec4(vColor.rgb, vColor.a * texture(uTex, uv).r)
                    : (uTextured ? texture(uTex, uv) : vec4(1.0)) * vColor;
    // A transition: the rule picture where the pixel is on the screen (the back buffer is the screen,
    // row 0 at the top as the picture's), its red through the ramp, scales the alpha.
    if (uTransition) c.a *= rule(texture(uRule, gl_FragCoord.xy / uSize).r);
    // A mask: its texture where the pixel is on its target times the colour, its alpha (or 1 - it)
    // times the alpha (psSprite_*_Mask).
    if (uMasked) {
        vec4 m = texture(uMask, gl_FragCoord.xy / uSize);
        c = vec4(c.rgb * m.rgb, c.a * (uMaskInverse ? 1.0 - m.a : m.a));
    }
    // The texture shaders of modes 0 .. 3 (psSprite_Blend_*: Mware's technique 2 for them, 0x10016190;
    // the other modes have shaders of their own, primitives none of this) drop a pixel whose alpha is
    // below 1/255.
    if (uMode >= 0 && uMode <= 3 && (uTextured || uGlyph) && c.a < 0.00392157) discard;
    // Dither (setDither: g_DitherEnable, g_DitherPatternScale): the pattern's red where the pixel is
    // on its target (the pattern repeating from the top-left, moved by the offset; point sampled);
    // the pixel is dropped where its alpha is below it, else drawn opaque. Multiply and screen mix
    // the colour by the alpha from before.
    float a = c.a;
    if (uDither) {
        if (a < texture(uDitherTex, (gl_FragCoord.xy + uDitherOffset) / uDitherSize).r) discard;
        c.a = 1.0;
    }
    if (uMode == 4) c.rgb = mix(vec3(1.0), c.rgb, a);
    else if (uMode == 5) c.rgb = c.rgb * a;
    else if (uMode >= 6 && uMode <= 20) c.rgb = mixMode(uMode, c.rgb, texelFetch(uDst, ivec2(gl_FragCoord.xy), 0).rgb);
    oColor = c;
}
)";

const char* kPresentVs = R"(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
out vec2 vUv;
void main() {
    gl_Position = vec4(aPos.xy, 0.0, 1.0);
    vUv = aUv;
}
)";

const char* kPresentFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
out vec4 oColor;
void main() {
    oColor = vec4(texture(uTex, vUv).rgb, 1.0);
}
)";

// The texture filters (Mware's CTextureFilter and CPostEffectDX11; section 5o): each pass draws a
// triangle over a buffer the texture's size and reads the previous picture; uv as Direct3D's (row 0
// of the texture at v 0). The maths are those of shader/PostEffect/ps*.cso, read from their DXBC.
const char* kFilterVs = R"(#version 300 es
out vec2 vUv;
void main() {
    vec2 p = vec2(float((gl_VertexID & 1) << 1), float(gl_VertexID & 2));
    vUv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

// psRipple: pixels pushed along the line from the centre by a sine of the distance, damped inside
// the first quarter wave.
const char* kRippleFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uAspect;
uniform float uPhase, uFrequency, uPower;
uniform vec2 uCenter;
uniform int uBorder;
out vec4 oColor;
void main() {
    vec2 d = (uCenter - vUv) * uAspect;
    float r2 = dot(d, d);
    float r = sqrt(r2);
    vec2 n = r2 > 0.0 ? d * inversesqrt(r2) : vec2(0.0);
    float k = r * uFrequency;
    vec2 off = n * sin(k - uPhase) * uPower;
    float s = sin(k);
    off *= max(abs(k) >= 1.5708 ? 1.0 : 0.0, s * s);
    vec2 uv = vUv + off / uAspect;
    bool outside = uBorder == 1 && (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0);
    oColor = outside ? vec4(0.0) : texture(uTex, uv);
}
)";

// psRaster: pixels pushed along uDir.xy by a sine travelling along uDir.zw. Ripple and raster read
// through a border sampler (0 outside the texture: uBorder) or a wrapping one.
const char* kRasterFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uAspect;
uniform float uPhase, uFrequency, uPower;
uniform vec4 uDir;
uniform int uBorder;
out vec4 oColor;
void main() {
    float p = dot(uDir.zw, vUv) * uFrequency + uPhase;
    vec2 uv = vUv + sin(p) * uPower * uDir.xy / uAspect;
    bool outside = uBorder == 1 && (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0);
    oColor = outside ? vec4(0.0) : texture(uTex, uv);
}
)";

// psLens: inside the radius, pixels pulled towards the centre by the sphere's height there times
// the distance.
const char* kLensFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uAspect;
uniform float uDistance, uRadius;
uniform vec2 uCenter;
out vec4 oColor;
void main() {
    vec2 d = (vUv - uCenter) * uAspect;
    float h = sqrt(max(uRadius * uRadius - dot(d, d), 0.0));
    float l2 = dot(d, d) + h * h;
    vec2 off = l2 > 0.0 ? -d * inversesqrt(l2) * max(h * uDistance, 0.0) : vec2(0.0);
    oColor = texture(uTex, vUv + off / uAspect);
}
)";

// psRadialBlur / psDirectionalBlur: ten taps along a step (towards the centre, as long as the
// distance times the power, in texels; or the direction), weights 0.19, 0.17 .. 0.01.
const char* kBlurFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
uniform int uRadial;
uniform vec2 uCenter;
uniform float uPower;
uniform vec2 uInvTexSize;
uniform vec2 uStep;
out vec4 oColor;
void main() {
    vec2 st = uStep;
    if (uRadial == 1) {
        vec2 dd = uCenter - vUv;
        float l2 = dot(dd, dd);
        st = l2 > 0.0 ? dd * inversesqrt(l2) * uInvTexSize * (sqrt(l2) * uPower) : vec2(0.0);
    }
    vec4 c = texture(uTex, vUv) * 0.19;
    c += texture(uTex, vUv + st) * 0.17;
    c += texture(uTex, vUv + st * 2.0) * 0.15;
    c += texture(uTex, vUv + st * 3.0) * 0.13;
    c += texture(uTex, vUv + st * 4.0) * 0.11;
    c += texture(uTex, vUv + st * 5.0) * 0.09;
    c += texture(uTex, vUv + st * 6.0) * 0.07;
    c += texture(uTex, vUv + st * 7.0) * 0.05;
    c += texture(uTex, vUv + st * 8.0) * 0.03;
    c += texture(uTex, vUv + st * 9.0) * 0.01;
    oColor = c;
}
)";

// The colour filters (psNegaposi, psMonochrome, psSepia, psColorLevel, psHSV). Their luma takes
// (0.114, 0.587, 0.299) of (r, g, b), as the shaders do.
const char* kColorFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
uniform int uKind;    // 0 negaposi, 1 monochrome, 2 sepia, 3 colour level, 4 HSV
uniform vec4 uParam;
out vec4 oColor;
void main() {
    vec4 c = texture(uTex, vUv);
    vec3 o = c.rgb;
    float y = dot(c.rgb, vec3(0.114, 0.587, 0.299));
    if (uKind == 0) {
        o = uParam.x * (c.rgb * -2.0 + 1.0) + c.rgb;
    } else if (uKind == 1) {
        vec3 m = vec3(y + 1.402 * uParam.z, y - 0.34414 * uParam.y - 0.71414 * uParam.z, y + 1.772 * uParam.y);
        o = uParam.x * (m - c.rgb) + c.rgb;
    } else if (uKind == 2) {
        o = uParam.x * (vec3(y + 0.117647, y + 0.117647, y) - c.rgb) + c.rgb;
    } else if (uKind == 3) {
        vec3 v = max((c.rgb - uParam.x) / (uParam.y - uParam.x + 0.001), vec3(0.0));
        o = exp2(log2(v) * uParam.z);
    } else {
        float mx = max(c.r, max(c.g, c.b));
        float d = mx - min(c.r, min(c.g, c.b));
        float sat = mx != 0.0 ? d / mx : 0.0;
        vec3 t = vec3(c.g - c.b, c.b - c.r, c.r - c.g) / d + vec3(0.0, 2.0, 4.0);
        float h6 = c.r == mx ? t.x : (c.g == mx ? t.y : t.z);
        float h = h6 < 0.0 ? h6 * 0.166667 + 1.0 : h6 * 0.166667;
        vec3 hsv = clamp(vec3(h, sat, mx), 0.0, 1.0);
        float s2 = hsv.y + uParam.y;
        s2 = s2 >= 1.0 ? 1.0 : max(s2, 0.0);
        float v2 = c.a * uParam.w + hsv.z;
        if (s2 == 0.0) {
            o = vec3(v2);
        } else {
            float h2 = hsv.x + uParam.x;
            h2 = h2 >= 1.0 ? h2 - 1.0 : (0.0 >= h2 ? h2 + 1.0 : h2);
            h2 = h2 >= 1.0 ? h2 - 1.0 : h2;
            float i = floor(h2 * 6.0);
            float f = h2 * 6.0 - i;
            float p = (1.0 - s2) * v2;
            float q = (1.0 - s2 * f) * v2;
            float u = (1.0 - s2 * (1.0 - f)) * v2;
            if (i < 1.0) o = vec3(v2, u, p);
            else if (i < 2.0) o = vec3(q, v2, p);
            else if (i < 3.0) o = vec3(p, v2, u);
            else if (i < 4.0) o = vec3(p, q, v2);
            else if (i < 5.0) o = vec3(u, p, v2);
            else o = vec3(v2, p, q);
        }
        o += uParam.z;
    }
    oColor = vec4(o, c.a);
}
)";

// Shading's passes: psGaussianBlur_X / _Y (sixteen taps: weight i at −i and at +(i + 1) steps),
// psDownSample_2x2 (the 2 x 2 texels' mean, dropped where the alpha is 0) and
// psMultipleGaussianBlurCommit (the full-size blur moved towards each smaller copy by its weight).
const char* kGaussFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
uniform float uWeight[8];
uniform vec2 uStep;
out vec4 oColor;
void main() {
    vec4 c = vec4(0.0);
    for (int i = 0; i < 8; ++i) {
        c += texture(uTex, vUv - uStep * float(i)) * uWeight[i];
        c += texture(uTex, vUv + uStep * float(i + 1)) * uWeight[i];
    }
    oColor = c;
}
)";
const char* kDownFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uTexel;
out vec4 oColor;
void main() {
    vec4 c = texture(uTex, vUv - uTexel) + texture(uTex, vUv + vec2(0.0, -uTexel.y)) +
             texture(uTex, vUv + vec2(-uTexel.x, 0.0)) + texture(uTex, vUv);
    if (0.0 >= c.a) discard;
    oColor = c * 0.25;
}
)";
const char* kCommitFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
uniform sampler2D uLevel0, uLevel1, uLevel2, uLevel3;
uniform vec4 uWeights;
out vec4 oColor;
void main() {
    vec4 c = texture(uTex, vUv);
    c = uWeights.x * (texture(uLevel0, vUv) - c) + c;
    c = uWeights.y * (texture(uLevel1, vUv) - c) + c;
    c = uWeights.z * (texture(uLevel2, vUv) - c) + c;
    c = uWeights.w * (texture(uLevel3, vUv) - c) + c;
    if (0.0 >= c.a) discard;
    oColor = c;
}
)";

GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[1024];
        glGetShaderInfoLog(s, sizeof buf, nullptr, buf);
        fail(std::string("Diesel shader compile failed: ") + buf);
    }
    return s;
}

GLuint link(const char* vs, const char* fs) {
    GLuint p = glCreateProgram();
    GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs);
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[1024];
        glGetProgramInfoLog(p, sizeof buf, nullptr, buf);
        fail(std::string("Diesel shader link failed: ") + buf);
    }
    return p;
}

GLuint makeSampler(GLint filter) {
    GLuint s = 0;
    glGenSamplers(1, &s);
    glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, filter);
    glSamplerParameteri(s, GL_TEXTURE_MAG_FILTER, filter);
    glSamplerParameteri(s, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(s, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return s;
}

// A new picture is about to cover the whole colour buffer: what it holds need not be kept (a
// tile-based GPU would read it back in first).
void discardColor() {
    const GLenum colour = GL_COLOR_ATTACHMENT0;
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &colour);
}

// The filters without the values of those that do not run (a phase goes on turning at power 0), so
// that two that draw the same compare equal.
diesel::TextureFilter runningFilters(const diesel::TextureFilter& f) {
    const diesel::TextureFilter off;
    diesel::TextureFilter r = f;
    if (!f.radial()) r.radialCenter = off.radialCenter, r.radialPower = off.radialPower;
    if (!f.directionalBlur()) r.directional = off.directional, r.directionalPower = off.directionalPower;
    if (!f.ripple()) {
        r.rippleCenter = off.rippleCenter;
        r.ripplePhase = off.ripplePhase, r.rippleFrequency = off.rippleFrequency, r.ripplePower = off.ripplePower;
    }
    if (!f.raster()) {
        r.rasterRotate = off.rasterRotate, r.rasterPhase = off.rasterPhase;
        r.rasterFrequency = off.rasterFrequency, r.rasterPower = off.rasterPower;
    }
    if (!f.ripple() && !f.raster()) r.wrap = off.wrap;
    if (!f.lens()) r.lensCenter = off.lensCenter, r.lensRadius = off.lensRadius, r.lensDistance = off.lensDistance;
    if (!f.shading()) {
        r.shadingPower = off.shadingPower, r.shadingLevel = off.shadingLevel, r.shadingDensity = off.shadingDensity;
    }
    if (!f.negaposiOn()) r.negaposi = off.negaposi;
    if (!f.monochromeOn()) r.monochrome = off.monochrome;
    if (!f.sepiaOn()) r.sepia = off.sepia;
    return r;
}

bool sameFilters(const diesel::TextureFilter& a, const diesel::TextureFilter& b) {
    return a.radialCenter == b.radialCenter && a.radialPower == b.radialPower && a.directional == b.directional &&
           a.directionalPower == b.directionalPower && a.rippleCenter == b.rippleCenter && a.ripplePhase == b.ripplePhase &&
           a.rippleFrequency == b.rippleFrequency && a.ripplePower == b.ripplePower && a.rasterRotate == b.rasterRotate &&
           a.rasterPhase == b.rasterPhase && a.rasterFrequency == b.rasterFrequency && a.rasterPower == b.rasterPower &&
           a.lensCenter == b.lensCenter && a.lensRadius == b.lensRadius && a.lensDistance == b.lensDistance &&
           a.wrap == b.wrap && a.shadingPower == b.shadingPower && a.shadingLevel == b.shadingLevel &&
           a.shadingDensity == b.shadingDensity && a.negaposi == b.negaposi && a.monochrome == b.monochrome &&
           a.sepia == b.sepia && a.colorLevel == b.colorLevel && a.hsv == b.hsv;
}

int filterCount(const diesel::TextureFilter& f) {
    return f.ripple() + f.raster() + f.radial() + f.directionalBlur() + f.shading() + f.negaposiOn() + f.monochromeOn() +
           f.sepiaOn() + f.colorLevelOn() + f.hsvOn() + f.lens();
}

bool anyAlpha(const diesel::DrawItem& d) {
    for (const auto& c : d.color) {
        if (c[3] > 0.0f) return true;
    }
    return false;
}

bool opaquePicture(const diesel::Image& img) {
    for (size_t i = 3; i < img.rgba.size(); i += 4) {
        if (img.rgba[i] != 255) return false;
    }
    return !img.rgba.empty();
}

// Whether nothing but a picture that stays (a file's, one in memory) or a target's goes into the item.
bool plainItem(const diesel::DrawItem& d) {
    using Kind = diesel::DrawItem::Kind;
    return (d.kind == Kind::Texture || d.kind == Kind::Color || d.kind == Kind::Target) && !d.mesh;
}

// Whether two plain items draw the same, with the same pictures behind their names: every field of
// DrawItem that the renderer reads for them.
bool sameDrawing(const diesel::DrawItem& a, const diesel::DrawItem& b) {
    return a.kind == b.kind && a.target == b.target && a.texture == b.texture && a.picture == b.picture &&
           a.subresource == b.subresource && a.subRect == b.subRect && a.srcX == b.srcX && a.srcY == b.srcY &&
           a.srcW == b.srcW && a.srcH == b.srcH && a.quad.corner == b.quad.corner && a.partUv == b.partUv && a.uv == b.uv &&
           a.color == b.color && a.blendMode == b.blendMode && a.filtering == b.filtering && a.uvOffsetX == b.uvOffsetX &&
           a.uvOffsetY == b.uvOffsetY && sameFilters(a.filter, b.filter) && a.transitionRule == b.transitionRule &&
           a.transitionNow == b.transitionNow && a.transitionRate == b.transitionRate && a.dither == b.dither &&
           a.ditherTexture == b.ditherTexture && a.ditherX == b.ditherX && a.ditherY == b.ditherY &&
           a.displacementMap == b.displacementMap && a.displacementScaleX == b.displacementScaleX &&
           a.displacementScaleY == b.displacementScaleY && a.mask == b.mask && a.maskInverse == b.maskInverse &&
           a.renderTarget == b.renderTarget;
}

// Whether the item leaves nothing of what was under it on a target of w x h (`opaque`: its texture has
// no pixel that is not).
bool coversAll(const diesel::DrawItem& d, int w, int h, bool opaque) {
    if (!opaque || (d.blendMode != 0 && d.blendMode != 1) || d.mask || d.dither || !d.transitionRule.empty() || d.filter.any() || d.mesh)
        return false;
    for (const auto& c : d.color) {
        if (c[3] != 1.0f) return false;
    }
    const auto& c = d.quad.corner;
    return c[0][2] == 1.0f && c[1][2] == 1.0f && c[2][2] == 1.0f && c[3][2] == 1.0f && c[0][0] == c[2][0] && c[1][0] == c[3][0] &&
           c[0][1] == c[1][1] && c[2][1] == c[3][1] && c[0][0] <= 0.0f && c[0][1] <= 0.0f && c[3][0] >= static_cast<float>(w) &&
           c[3][1] >= static_cast<float>(h);
}

// Whether the frame takes that capture.
bool takes(const std::vector<diesel::DrawItem>& items, uint32_t screen) {
    return std::any_of(items.begin(), items.end(), [&](const auto& d) {
        return d.kind == diesel::DrawItem::Kind::Screen && d.capture && d.screen == screen && d.target == 0;
    });
}

// A target the frame draws from scratch: nothing of its last picture is in it.
bool drawnAfresh(const diesel::RenderTarget& t) {
    return t.draw && t.reset && !t.copyFrom && t.width > 0 && t.height > 0 && !t.delayed;
}

// Whether each target the frame draws is drawn before whatever reads it, so that nothing shows a
// target's last picture by coming first: no delayed target, no two that read each other.
bool targetsInOrder(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets) {
    std::set<uint32_t> open;  // not yet known to come before their readers
    std::set<std::pair<uint32_t, uint32_t>> reads;
    for (const auto& t : targets) {
        if (t.delayed) return false;
        open.insert(t.id);
        if (t.copyFrom) reads.insert({t.id, t.copyFrom});
    }
    for (const auto& d : items) {
        if (!d.target) continue;
        if (d.kind == diesel::DrawItem::Kind::Target) reads.insert({d.target, d.renderTarget});
        reads.insert({d.target, d.mask});
        reads.insert({d.target, d.displacementMap});
    }
    for (bool found = true; found && !open.empty();) {
        found = false;
        for (auto it = open.begin(); it != open.end();) {
            const bool waits = std::any_of(reads.begin(), reads.end(),
                                           [&](const auto& r) { return r.first == *it && open.count(r.second); });
            if (waits) {
                ++it;
            } else {
                it = open.erase(it);
                found = true;
            }
        }
    }
    return open.empty();
}

// The targets whose pictures can be seen in the frame: shown by, or masking or displacing, something
// visible that is on the screen or in one of them. (What draws itself counts as visible.)
std::set<uint32_t> seenTargets(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets) {
    using Kind = diesel::DrawItem::Kind;
    std::map<uint32_t, std::vector<uint32_t>> reads;
    for (const auto& t : targets) {
        if (t.copyFrom) reads[t.id].push_back(t.copyFrom);
    }
    for (const auto& d : items) {
        if (!anyAlpha(d) && d.kind != Kind::Shadow && d.kind != Kind::Particles && d.kind != Kind::Model) continue;
        auto& r = reads[d.target];
        if (d.kind == Kind::Target) r.push_back(d.renderTarget);
        if (d.mask) r.push_back(d.mask);
        if (d.displacementMap) r.push_back(d.displacementMap);
    }
    std::set<uint32_t> seen;
    std::vector<uint32_t> open{0};
    while (!open.empty()) {
        const uint32_t id = open.back();
        open.pop_back();
        for (uint32_t t : reads[id]) {
            if (t && seen.insert(t).second) open.push_back(t);
        }
    }
    return seen;
}

}  // namespace

Renderer::Renderer(int screenW, int screenH, ReadFile read, Log log, OpenFile open)
    : screenW_(screenW), screenH_(screenH), read_(std::move(read)), log_(std::move(log)) {
    if (open) movies_ = std::make_unique<diesel::MovieFrames>(std::move(open), log_);
    prog_ = link(kVs, kFs);
    progPresent_ = link(kPresentVs, kPresentFs);
    uSize_ = Uniform(prog_, "uSize");
    uMode_ = Uniform(prog_, "uMode");
    uTextured_ = Uniform(prog_, "uTextured");
    uGlyph_ = Uniform(prog_, "uGlyph");
    uTransition_ = Uniform(prog_, "uTransition");
    uTransNow_ = Uniform(prog_, "uTransNow");
    uTransRate_ = Uniform(prog_, "uTransRate");
    uMasked_ = Uniform(prog_, "uMasked");
    uMaskInverse_ = Uniform(prog_, "uMaskInverse");
    spriteDither_ = {Uniform(prog_, "uDither"), Uniform(prog_, "uDitherSize"), Uniform(prog_, "uDitherOffset")};
    glUseProgram(prog_);
    glUniform1i(glGetUniformLocation(prog_, "uTex"), 0);
    glUniform1i(glGetUniformLocation(prog_, "uRule"), 1);
    glUniform1i(glGetUniformLocation(prog_, "uMask"), 2);
    glUniform1i(glGetUniformLocation(prog_, "uDst"), 3);
    glUniform1i(glGetUniformLocation(prog_, "uDitherTex"), kDitherUnit);
    glUniform1i(glGetUniformLocation(prog_, "uDisplacement"), kDisplacementUnit);
    uDisplaced_ = Uniform(prog_, "uDisplaced");
    uDisplaceScale_ = Uniform(prog_, "uDisplaceScale");
    glUseProgram(progPresent_);
    glUniform1i(glGetUniformLocation(progPresent_, "uTex"), 0);
    progRipple_ = link(kFilterVs, kRippleFs);
    progRaster_ = link(kFilterVs, kRasterFs);
    progLens_ = link(kFilterVs, kLensFs);
    progBlur_ = link(kFilterVs, kBlurFs);
    progColor_ = link(kFilterVs, kColorFs);
    progGauss_ = link(kFilterVs, kGaussFs);
    progDown_ = link(kFilterVs, kDownFs);
    progCommit_ = link(kFilterVs, kCommitFs);
    glUseProgram(progCommit_);
    for (int i = 0; i < 4; ++i) {
        glUniform1i(glGetUniformLocation(progCommit_, ("uLevel" + std::to_string(i)).c_str()), 2 + i);
    }
    for (GLuint p : {progRipple_, progRaster_, progLens_, progBlur_, progColor_, progGauss_, progDown_, progCommit_}) {
        glUseProgram(p);
        glUniform1i(glGetUniformLocation(p, "uTex"), 0);
    }
    glGenVertexArrays(1, &filterVao_);
    progParticle_ = link(kParticleVs, kParticleFs);
    glUseProgram(progParticle_);
    glUniform1i(glGetUniformLocation(progParticle_, "uTex"), 0);
    uParticleCalc_ = Uniform(progParticle_, "uCalc");
    uParticleGroup_ = Uniform(progParticle_, "uGroup");
    particleDither_ = {Uniform(progParticle_, "uDither"), Uniform(progParticle_, "uDitherSize"),
                       Uniform(progParticle_, "uDitherOffset")};
    glUniform1i(glGetUniformLocation(progParticle_, "uDitherTex"), kDitherUnit);
    progModel_ = link(kModelVs, kModelFs);
    glUseProgram(progModel_);
    glUniform1i(glGetUniformLocation(progModel_, "uTex"), 0);
    initModelSamplers();
    glGenVertexArrays(1, &particleVao_);
    glGenBuffers(1, &particleVbo_);
    glBindVertexArray(particleVao_);
    glBindBuffer(GL_ARRAY_BUFFER, particleVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(diesel::ParticleVertex),
                          reinterpret_cast<void*>(offsetof(diesel::ParticleVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(diesel::ParticleVertex),
                          reinterpret_cast<void*>(offsetof(diesel::ParticleVertex, u)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(diesel::ParticleVertex),
                          reinterpret_cast<void*>(offsetof(diesel::ParticleVertex, color)));
    glBindVertexArray(0);

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, u)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, r)));
    {
        std::vector<uint16_t> index;
        index.reserve(kStreamQuads * 6);
        for (size_t q = 0; q < kStreamQuads; ++q) {
            for (size_t k : {0u, 1u, 2u, 2u, 1u, 3u}) index.push_back(static_cast<uint16_t>(q * 4 + k));
        }
        glGenBuffers(1, &quadIndices_);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, quadIndices_);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(index.size() * sizeof(uint16_t)), index.data(),
                     GL_STATIC_DRAW);
    }
    glBindVertexArray(0);

    samplerNearest_ = makeSampler(GL_NEAREST);
    samplerLinear_ = makeSampler(GL_LINEAR);
    // CSprite2D's wrapping samplers (Mware 0x100214c0: +0x108 linear / wrap, +0x100 point / wrap).
    samplerRepeat_ = makeSampler(GL_LINEAR);
    glSamplerParameteri(samplerRepeat_, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glSamplerParameteri(samplerRepeat_, GL_TEXTURE_WRAP_T, GL_REPEAT);
    samplerRepeatNearest_ = makeSampler(GL_NEAREST);
    glSamplerParameteri(samplerRepeatNearest_, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glSamplerParameteri(samplerRepeatNearest_, GL_TEXTURE_WRAP_T, GL_REPEAT);
    // The dither pattern's sampler (Mware 0x100570b0(1, 0): point, wrap).
    samplerDither_ = makeSampler(GL_NEAREST);
    glSamplerParameteri(samplerDither_, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glSamplerParameteri(samplerDither_, GL_TEXTURE_WRAP_T, GL_REPEAT);
    // The default pattern (the graphics' vtable +0x80: a 4 x 4 ordered dither, its red 15 .. 240).
    static const uint8_t kBayer[16] = {0x0f, 0x87, 0x2d, 0xa5, 0xc3, 0x4b, 0xe1, 0x69,
                                       0x3c, 0xb4, 0x1e, 0x96, 0xf0, 0x78, 0xd2, 0x5a};
    glGenTextures(1, &ditherDefault_);
    glBindTexture(GL_TEXTURE_2D, ditherDefault_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 4, 4, 0, GL_RED, GL_UNSIGNED_BYTE, kBayer);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    glGenTextures(1, &backTex_);
    glBindTexture(GL_TEXTURE_2D, backTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, screenW_, screenH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenTextures(1, &atlas_);
    glBindTexture(GL_TEXTURE_2D, atlas_);
    {
        std::vector<uint8_t> zero(static_cast<size_t>(kAtlasSize) * kAtlasSize, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kAtlasSize, kAtlasSize, 0, GL_RED, GL_UNSIGNED_BYTE, zero.data());
    }
    glGenFramebuffers(1, &backFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, backFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, backTex_, 0);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

Renderer::~Renderer() {
    for (auto& [key, m] : meshBuffers_) {
        glDeleteVertexArrays(1, &m.vao);
        glDeleteBuffers(1, &m.vbo);
        glDeleteBuffers(1, &m.ibo);
        glDeleteBuffers(1, &m.extraVbo);
    }
    for (auto& [fbo, d] : depthBuffers_) glDeleteRenderbuffers(1, &d.rb);
    if (dstTex_) glDeleteTextures(1, &dstTex_);
    for (auto& [id, t] : screens_) {
        if (t.tex) glDeleteTextures(1, &t.tex);
    }
    for (auto& [id, t] : targets_) {
        if (t.tex) glDeleteTextures(1, &t.tex);
        if (t.fbo) glDeleteFramebuffers(1, &t.fbo);
    }
    for (auto& [id, t] : movieTextures_) {
        if (t.tex) glDeleteTextures(1, &t.tex);
    }
    for (auto& [path, t] : textures_) {
        if (t.tex) glDeleteTextures(1, &t.tex);
    }
    for (auto& [key, p] : pictures_) {
        if (p.t.tex) glDeleteTextures(1, &p.t.tex);
    }
    glDeleteFramebuffers(1, &backFbo_);
    glDeleteTextures(1, &backTex_);
    if (displayFbo_) glDeleteFramebuffers(1, &displayFbo_);
    if (displayTex_) glDeleteTextures(1, &displayTex_);
    for (auto& [id, t] : displayScreens_) {
        if (t.tex) glDeleteTextures(1, &t.tex);
    }
    for (auto& [id, t] : displayTargets_) {
        if (t.tex) glDeleteTextures(1, &t.tex);
        if (t.fbo) glDeleteFramebuffers(1, &t.fbo);
    }
    glDeleteTextures(1, &atlas_);
    if (glyphFilterTex_) glDeleteTextures(1, &glyphFilterTex_);
    glyphFilterTex_ = 0;
    if (shadowFbo_) glDeleteFramebuffers(1, &shadowFbo_);
    if (shadowTex_) glDeleteTextures(1, &shadowTex_);
    shadowW_ = shadowH_ = 0;
    glDeleteSamplers(1, &samplerNearest_);
    glDeleteSamplers(1, &samplerLinear_);
    glDeleteSamplers(1, &samplerRepeat_);
    glDeleteSamplers(1, &samplerRepeatNearest_);
    glDeleteSamplers(1, &samplerDither_);
    glDeleteTextures(1, &ditherDefault_);
    glDeleteBuffers(1, &vbo_);
    glDeleteBuffers(1, &quadIndices_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteBuffers(1, &particleVbo_);
    glDeleteVertexArrays(1, &particleVao_);
    glDeleteProgram(progParticle_);
    glDeleteProgram(prog_);
    glDeleteProgram(progPresent_);
    for (GLuint p : {progRipple_, progRaster_, progLens_, progBlur_, progColor_, progGauss_, progDown_, progCommit_}) {
        glDeleteProgram(p);
    }
    for (auto& r : filtered_) dropSurface(r.out);
    for (auto& [size, b] : filterBuffers_) dropBuffers(b);
    glDeleteVertexArrays(1, &filterVao_);
}

Renderer::Texture* Renderer::texture(const std::string& path, const std::array<int, 4>* rect) {
    // (A bitmap font's text asks for its page once a character.)
    if (lastTexture_ && lastTextureWhole_ == !rect && (!rect || *rect == lastTextureRect_) && path == lastTexturePath_) {
        lastTexture_->lastUsed = draws_;
        return lastTexture_->failed ? nullptr : lastTexture_;
    }
    std::string key = path;
    if (rect) key += "\x1f" + std::to_string((*rect)[0]) + "," + std::to_string((*rect)[1]) + "," + std::to_string((*rect)[2]) + "," + std::to_string((*rect)[3]);
    auto [it, fresh] = textures_.try_emplace(key);
    Texture& t = it->second;
    t.lastUsed = draws_;
    lastTexture_ = &t;
    lastTexturePath_ = path;
    lastTextureWhole_ = !rect;
    if (rect) lastTextureRect_ = *rect;
    if (!fresh) return t.failed ? nullptr : &t;
    try {
        auto data = read_(path);
        if (!data) fail("not found");
        diesel::Image img = diesel::decodeImage(*data);
        if (rect) {
            // createSubresource's texture: that part of the picture (Fitted: transparent outside it).
            const int rx = (*rect)[0], ry = (*rect)[1], rw = (*rect)[2], rh = (*rect)[3];
            if (rw <= 0 || rh <= 0) fail("empty part");
            diesel::Image part;
            part.width = rw;
            part.height = rh;
            part.rgba.assign(static_cast<size_t>(rw) * static_cast<size_t>(rh) * 4, 0);
            for (int y = 0; y < rh; ++y) {
                int sy = ry + y;
                if (sy < 0 || sy >= img.height) continue;
                for (int x = 0; x < rw; ++x) {
                    int sx = rx + x;
                    if (sx < 0 || sx >= img.width) continue;
                    std::memcpy(&part.rgba[(static_cast<size_t>(y) * static_cast<size_t>(rw) + static_cast<size_t>(x)) * 4],
                                &img.rgba[(static_cast<size_t>(sy) * static_cast<size_t>(img.width) + static_cast<size_t>(sx)) * 4], 4);
                }
            }
            img = std::move(part);
        }
        // The upload leaves the active unit's texture as it was: a rule or dither picture loads while
        // the item's own texture is bound to unit 0 (bindTransition, bindDither), and binding the new
        // one there drew the item with the rule's picture on the frame the rule first showed.
        GLint bound = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
        glGenTextures(1, &t.tex);
        glBindTexture(GL_TEXTURE_2D, t.tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.width, img.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(bound));
        t.w = img.width;
        t.h = img.height;
        t.opaque = opaquePicture(img);
    } catch (const std::exception& e) {
        t.failed = true;
        if (log_) log_("texture " + path + ": " + e.what());
        return nullptr;
    }
    return &t;
}

Renderer::Texture* Renderer::pictureTexture(const std::shared_ptr<const diesel::Image>& picture) {
    auto [it, fresh] = pictures_.try_emplace(picture.get());
    PictureTexture& p = it->second;
    p.t.lastUsed = draws_;
    if (!fresh) return p.t.failed ? nullptr : &p.t;
    p.picture = picture;
    if (picture->width <= 0 || picture->height <= 0) {
        p.t.failed = true;
        return nullptr;
    }
    glGenTextures(1, &p.t.tex);
    glBindTexture(GL_TEXTURE_2D, p.t.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, picture->width, picture->height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 picture->rgba.data());
    p.t.w = picture->width;
    p.t.h = picture->height;
    return &p.t;
}

Renderer::MovieTexture* Renderer::movieTexture(const diesel::DrawItem& d) {
    if (!movies_) return nullptr;
    const diesel::MovieFrames::Picture* p = movies_->picture(d);
    if (!p || p->width <= 0 || p->height <= 0) return nullptr;
    MovieTexture& t = movieTextures_[d.movie];
    t.lastUsed = draws_;
    if (t.serial != p->serial) {
        flushQuads();
        if (!t.tex) glGenTextures(1, &t.tex);
        glBindTexture(GL_TEXTURE_2D, t.tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        if (t.w != p->width || t.h != p->height) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, p->width, p->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, p->rgba.data());
            t.w = p->width;
            t.h = p->height;
        } else {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, p->width, p->height, GL_RGBA, GL_UNSIGNED_BYTE, p->rgba.data());
        }
        t.serial = p->serial;
    }
    return &t;
}

const Renderer::GlyphSlot* Renderer::glyphSlot(const std::shared_ptr<const diesel::GlyphImage>& g) {
    if (auto it = glyphSlots_.find(g.get()); it != glyphSlots_.end()) return &it->second;
    int w = g->pitch, h = g->rows;
    if (w <= 0 || h <= 0 || w + 2 > kAtlasSize || h + 2 > kAtlasSize) return nullptr;
    if (atlasX_ + w + 1 > kAtlasSize) {
        atlasX_ = 1;
        atlasY_ += atlasRow_ + 1;
        atlasRow_ = 0;
    }
    if (atlasY_ + h + 1 > kAtlasSize) {
        // Full: start again (the glyphs still in use come back on demand).
        flushQuads();
        glyphSlots_.clear();
        atlasX_ = atlasY_ = 1;
        atlasRow_ = 0;
    }
    GlyphSlot slot{g, atlasX_, atlasY_};
    glBindTexture(GL_TEXTURE_2D, atlas_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, slot.x, slot.y, w, h, GL_RED, GL_UNSIGNED_BYTE, g->alpha.data());
    atlasX_ += w + 1;
    atlasRow_ = std::max(atlasRow_, h);
    return &glyphSlots_.emplace(g.get(), std::move(slot)).first->second;
}

void Renderer::releaseIdle() {
    for (auto it = meshBuffers_.begin(); it != meshBuffers_.end();) {
        if (draws_ - it->second.lastUsed > static_cast<uint64_t>(kTextureIdleDraws)) {
            glDeleteVertexArrays(1, &it->second.vao);
            glDeleteBuffers(1, &it->second.vbo);
            glDeleteBuffers(1, &it->second.ibo);
            glDeleteBuffers(1, &it->second.extraVbo);
            it = meshBuffers_.erase(it);
        } else {
            ++it;
        }
    }
    // (Smooth motion's display copies too: they go once it is off or nothing moves in them any more.)
    for (auto* list : {&targets_, &displayTargets_}) {
        for (auto it = list->begin(); it != list->end();) {
            if (draws_ - it->second.lastUsed > static_cast<uint64_t>(kTextureIdleDraws)) {
                if (it->second.tex) glDeleteTextures(1, &it->second.tex);
                if (it->second.fbo) glDeleteFramebuffers(1, &it->second.fbo);
                it = list->erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto* list : {&screens_, &displayScreens_}) {
        for (auto it = list->begin(); it != list->end();) {
            if (draws_ - it->second.lastUsed > static_cast<uint64_t>(kTextureIdleDraws)) {
                if (it->second.tex) glDeleteTextures(1, &it->second.tex);
                it = list->erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto it = movieTextures_.begin(); it != movieTextures_.end();) {
        if (draws_ - it->second.lastUsed > static_cast<uint64_t>(diesel::MovieFrames::kIdleFrames)) {
            if (it->second.tex) glDeleteTextures(1, &it->second.tex);
            it = movieTextures_.erase(it);
        } else {
            ++it;
        }
    }
    // (The filters' results before the textures they were made from.)
    std::erase_if(filtered_, [&](Filtered& r) {
        if (draws_ - r.lastUsed <= static_cast<uint64_t>(kFilterIdleDraws)) return false;
        dropSurface(r.out);
        return true;
    });
    for (auto it = filterBuffers_.begin(); it != filterBuffers_.end();) {
        if (draws_ - it->second.lastUsed <= static_cast<uint64_t>(kFilterIdleDraws)) {
            ++it;
            continue;
        }
        dropBuffers(it->second);
        it = filterBuffers_.erase(it);
    }
    lastTexture_ = nullptr;
    for (auto it = textures_.begin(); it != textures_.end();) {
        if (draws_ - it->second.lastUsed > static_cast<uint64_t>(kTextureIdleDraws)) {
            if (it->second.tex) glDeleteTextures(1, &it->second.tex);
            it = textures_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = pictures_.begin(); it != pictures_.end();) {
        if (draws_ - it->second.t.lastUsed > static_cast<uint64_t>(kTextureIdleDraws)) {
            if (it->second.t.tex) glDeleteTextures(1, &it->second.t.tex);
            it = pictures_.erase(it);
        } else {
            ++it;
        }
    }
}

// The blend modes (BLEND_MODE_*, CSprite +0x110): 0 none, 1 normal, 2 add, 3 subtract, 4 multiply
// (psSprite_Mul: colour faded to white by alpha, times the target), 5 screen (psSprite_Screen:
// premultiplied, plus the target times one minus it). 6 .. 20 (overlay, colour dodge, linear dodge,
// colour burn, linear burn, soft / hard / vivid / linear / pin light, hard mix, darken, lighten,
// difference, exclusion) read the picture so far (psSprite_<Mode>_Normal's Texture_Destination) and
// are mixed in by their alpha.
// Mware's blend states (CSprite2D 0x10022180 -> CBlend 0x100573c0 / 0x100574c0): the colour factors
// below (modes 1 and 6 .. 20 SRC_ALPHA / INV_SRC_ALPHA; 2 SRC_ALPHA + ONE; 3 the same reversed; 4
// DEST_COLOR x 0; 5 INV_DEST_COLOR + ONE over the shader's premultiplied colour, which is the same as
// ONE + INV_SRC_COLOR here); the alpha is written only into a render target (the draw 0x10021930
// takes the second state when the target asks for it), where it adds, ONE + ONE, in every mode, and
// the screen's alpha is left as it is. Mode 0 turns blending off: red, green and blue written on the
// screen, all four into a render target, from the normal shader (the technique of modes 1 .. 3). A flag
// at CSprite2D +0xe8 (vtable +0x148) would draw every mode with blending off through the WriteAlpha
// technique (the vertex colour, the texture's alpha plus the target's); the exes only ever clear it.
void Renderer::setBlend(int mode) {
    const bool target = currentFbo_ != backFbo_;
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, target ? GL_TRUE : GL_FALSE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    switch (mode) {
    case 0: glDisable(GL_BLEND); break;
    case 2: glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE); break;
    case 3:
        glBlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT, GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE);
        break;
    case 4: glBlendFuncSeparate(GL_DST_COLOR, GL_ZERO, GL_ONE, GL_ONE); break;
    case 5: glBlendFuncSeparate(GL_ONE_MINUS_DST_COLOR, GL_ONE, GL_ONE, GL_ONE); break;
    default:
        if (mode != 1 && !readsTarget(mode) && unsupportedModes_.insert(mode).second && log_) {
            log_("blend mode " + std::to_string(mode) + " drawn as normal");
        }
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
        break;
    }
}

GLuint Renderer::ditherPattern(const diesel::DrawItem& d, std::array<float, 4>& sizeOffset) {
    if (!d.dither) return 0;
    GLuint tex = ditherDefault_;
    int w = 4, h = 4;
    Texture* t = d.ditherTexture.empty() ? nullptr : texture(d.ditherTexture);
    if (t && t->w > 0 && t->h > 0) tex = t->tex, w = t->w, h = t->h;
    sizeOffset = {static_cast<float>(w), static_cast<float>(h), d.ditherX, d.ditherY};
    return tex;
}

void Renderer::bindDither(GLuint pattern, const std::array<float, 4>& sizeOffset, DitherUniforms& u) {
    u.on.set(pattern ? 1 : 0);
    if (!pattern) return;
    glActiveTexture(GL_TEXTURE0 + kDitherUnit);
    glBindTexture(GL_TEXTURE_2D, pattern);
    glBindSampler(kDitherUnit, samplerDither_);
    glActiveTexture(GL_TEXTURE0);
    u.size.set(sizeOffset[0], sizeOffset[1]);
    u.offset.set(sizeOffset[2], sizeOffset[3]);
}

void Renderer::itemState(const diesel::DrawItem& d, SpriteState& s, bool displace) {
    if (!d.transitionRule.empty()) {
        if (Texture* rule = texture(d.transitionRule); rule && rule->w > 0 && rule->h > 0) {
            s.rule = rule->tex;
            s.transNow = d.transitionNow, s.transRate = d.transitionRate;
        }
    }
    s.dither = ditherPattern(d, s.ditherSizeOffset);
    auto targetPicture = [&](uint32_t id) -> GLuint {
        if (!id) return 0;
        auto it = targets_.find(id);
        return it != targets_.end() && it->second.w > 0 ? it->second.tex : 0;
    };
    if (displace) s.displacement = targetPicture(d.displacementMap);
    if (s.displacement) {
        // The map with CSprite2D's point / clamp sampler (+0xfc, slot 5); the texture then with the
        // linear / clamp one (+0x104), whatever its filtering.
        s.sampler = samplerLinear_;
        s.displaceScale = {d.displacementScaleX, d.displacementScaleY};
    }
    s.mask = targetPicture(d.mask);
    s.maskInverse = s.mask && d.maskInverse;
}

void Renderer::applyState(const SpriteState& s) {
    auto bind = [](int unit, GLuint tex, GLuint sampler) {
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
        glBindTexture(GL_TEXTURE_2D, tex);
        glBindSampler(static_cast<GLuint>(unit), sampler);
    };
    uTransition_.set(s.rule ? 1 : 0);
    if (s.rule) {
        bind(1, s.rule, samplerLinear_);
        uTransNow_.set(s.transNow);
        uTransRate_.set(s.transRate);
    }
    uMasked_.set(s.mask ? 1 : 0);
    if (s.mask) {
        bind(2, s.mask, samplerLinear_);
        uMaskInverse_.set(s.maskInverse ? 1 : 0);
    }
    uDisplaced_.set(s.displacement ? 1 : 0);
    if (s.displacement) {
        bind(kDisplacementUnit, s.displacement, samplerNearest_);
        uDisplaceScale_.set(s.displaceScale[0], s.displaceScale[1]);
    }
    bindDither(s.dither, s.ditherSizeOffset, spriteDither_);
    glActiveTexture(GL_TEXTURE0);
    if (s.tex) bind(0, s.tex, s.sampler);
    uTextured_.set(s.textured ? 1 : 0);
    uGlyph_.set(s.glyph ? 1 : 0);
    uMode_.set(s.mode);
    setBlend(s.mode);
}

GLint Renderer::stream(const Vertex* v, size_t count) {
    constexpr size_t kRoom = kStreamQuads * 4;
    if (count > kRoom) {
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(count * sizeof(Vertex)), v, GL_STREAM_DRAW);
        streamAt_ = kRoom;
        return 0;
    }
    if (streamAt_ + count > kRoom) {
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(kRoom * sizeof(Vertex)), nullptr, GL_STREAM_DRAW);
        streamAt_ = 0;
    }
    const auto at = static_cast<GLintptr>(streamAt_ * sizeof(Vertex));
    const auto bytes = static_cast<GLsizeiptr>(count * sizeof(Vertex));
    void* p = glMapBufferRange(GL_ARRAY_BUFFER, at, bytes,
                               GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    if (p) std::memcpy(p, v, static_cast<size_t>(bytes));
    // (Unmapping fails if the memory was lost meanwhile.)
    if (!p || !glUnmapBuffer(GL_ARRAY_BUFFER)) glBufferSubData(GL_ARRAY_BUFFER, at, bytes, v);
    const auto first = static_cast<GLint>(streamAt_);
    streamAt_ += (count + 3) & ~static_cast<size_t>(3);  // quads begin at a multiple of 4, as quadIndices_ has them
    return first;
}

void Renderer::drawQuads(const Vertex* v, size_t quads) {
    const GLint first = stream(v, quads * 4);
    if (quads == 1) {
        glDrawArrays(GL_TRIANGLE_STRIP, first, 4);
        return;
    }
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(quads * 6), GL_UNSIGNED_SHORT,
                   reinterpret_cast<void*>(static_cast<uintptr_t>(first) / 4 * 6 * sizeof(uint16_t)));
}

void Renderer::addQuad(const SpriteState& s, const Vertex (&v)[4]) {
    if (!batch_.empty() && (batch_.size() >= kStreamQuads * 4 || !(s == batchState_))) flushQuads();
    if (batch_.empty()) batchState_ = s;
    batch_.insert(batch_.end(), v, v + 4);
}

void Renderer::flushQuads() {
    if (batch_.empty()) return;
    applyState(batchState_);
    drawQuads(batch_.data(), batch_.size() / 4);
    ++counts_.batches;
    counts_.quads += batch_.size() / 4;
    batch_.clear();
}

// The texture a glyph batch's material filters is the batch's own glyph texture (sweetpool.exe's
// CSpriteList: one Mware sprite, +0x54, for all its quads, made by 0x50e1c0); Nyanroid filters each
// glyph's coverage alone, white as the font atlases are drawn (Fitted: what lies round a glyph in
// the exe's texture, which a blur (shading) would reach, is not known; here it is transparent).
GLuint Renderer::filteredGlyph(const diesel::DrawItem& d, float uv[4]) {
    const diesel::GlyphImage& g = *d.glyph;
    const size_t pitch = static_cast<size_t>(std::max(g.pitch, 0)), rows = static_cast<size_t>(std::max(g.rows, 0));
    if (pitch == 0 || rows == 0 || g.alpha.size() < pitch * rows) return 0;
    const size_t w = pitch + 2, h = rows + 2;
    glyphFilterPixels_.assign(w * h * 4, 255);
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            const bool inside = x > 0 && y > 0 && x <= pitch && y <= rows;
            glyphFilterPixels_[(y * w + x) * 4 + 3] = inside ? g.alpha[(y - 1) * pitch + (x - 1)] : 0;
        }
    }
    if (!glyphFilterTex_) glGenTextures(1, &glyphFilterTex_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, glyphFilterTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const int iw = static_cast<int>(w), ih = static_cast<int>(h);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, iw, ih, 0, GL_RGBA, GL_UNSIGNED_BYTE, glyphFilterPixels_.data());
    const GLuint filtered = applyFilter(glyphFilterTex_, iw, ih, d.filter, false, {0, 0, iw, ih});
    const float fw = static_cast<float>(w), fh = static_cast<float>(h);
    uv[0] = 1.0f / fw, uv[1] = 1.0f / fh;
    uv[2] = (1.0f + static_cast<float>(pitch)) / fw, uv[3] = (1.0f + static_cast<float>(rows)) / fh;
    return filtered;
}

// A text's shadow (CText 0x4d92a0 / 0x4d9300 / 0x4d94a0): its target cleared to white with alpha 0,
// the glyphs drawn white at their offsets with the render target's blend (their alpha adds up,
// clamped), then the target over the frame as a sprite in the shadow's colour and alpha. The shadow's
// target is the size of the one the text is drawn on: `setSurface` makes it again at its surface's
// size (0x4d6190: the size the surface's +0xbc gives, the graphics' +0x74 making the target, +0x98
// its sprite), and the sprite covers the whole target it is drawn on (0x4d94a0: the quad from -1 to 1),
// so the shadow lies on the text's target pixel for pixel. Nyanroid keeps one buffer as large as the
// largest such target and uses its corner. The glyphs
// go through the glyph batches, whose material has the text's mask (CText::setMask 0x4d8100 hands
// it to both): the mask clips the shadow's glyphs on the shadow's target, and the sprite laid over
// the frame (+0x788, never given the mask) shows only what they left. Phantom's backlog hides the
// lines scrolled out of its window this way.
//
// Only the part its glyphs lie in is drawn and laid over the frame: the rest has alpha 0, which the
// sprite's shader drops (but not under a dither, whose pattern may be 0). Shadows whose parts lie apart
// share the buffer: those are drawn before the target's pass begins (shadowsAhead), as each change of
// framebuffer within it has a tile-based GPU store the target and load it again.
bool Renderer::shadowPart(const diesel::DrawItem& d, int w, int h, Part& part) {
    const diesel::ShadowBatch& batch = *d.shadow;
    part = {0, 0, w, h};
    if (d.dither) return false;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (size_t i = 0; i < batch.glyphs.size() && i < batch.offsets.size(); ++i) {
        if (batch.glyphs[i].filter.any()) return false;
        for (const auto& q : batch.glyphs[i].quad.corner) {
            if (!(q[2] > 0.0f)) return false;
            for (const auto& o : batch.offsets[i]) {
                x0 = std::min(x0, q[0] + o[0]), y0 = std::min(y0, q[1] + o[1]);
                x1 = std::max(x1, q[0] + o[0]), y1 = std::max(y1, q[1] + o[1]);
            }
        }
    }
    auto within = [](float v, int most) { return static_cast<int>(std::clamp(v, 0.0f, static_cast<float>(most))); };
    part = {within(std::floor(x0) - 1.0f, w), within(std::floor(y0) - 1.0f, h), within(std::ceil(x1) + 1.0f, w),
            within(std::ceil(y1) + 1.0f, h)};
    return true;
}

// The shadow buffer, large enough, cleared and bound for shadows of a target of the current size.
void Renderer::beginShadows() {
    if (!shadowTex_ || shadowW_ < currentW_ || shadowH_ < currentH_) {
        if (!shadowTex_) glGenTextures(1, &shadowTex_);
        if (!shadowFbo_) glGenFramebuffers(1, &shadowFbo_);
        shadowW_ = std::max(shadowW_, currentW_);
        shadowH_ = std::max(shadowH_, currentH_);
        glBindTexture(GL_TEXTURE_2D, shadowTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, shadowW_, shadowH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, shadowTex_, 0);
    }
    shadowsReady_.clear();
    currentFbo_ = shadowFbo_;  // (a target: its alpha is written and adds up)
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glViewport(0, 0, currentW_, currentH_);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(1, 1, 1, 0);
    glClear(GL_COLOR_BUFFER_BIT);
}

void Renderer::shadowsAhead(const std::vector<const diesel::DrawItem*>& list, int w, int h) {
    std::vector<std::pair<const diesel::DrawItem*, Part>> apart;
    for (const auto* d : list) {
        if (d->kind != diesel::DrawItem::Kind::Shadow || !d->shadow) continue;
        Part p{};
        const bool overlaps = !shadowPart(*d, w, h, p) || std::any_of(apart.begin(), apart.end(), [&](const auto& o) {
            return p[0] < o.second[2] && o.second[0] < p[2] && p[1] < o.second[3] && o.second[1] < p[3];
        });
        if (overlaps) break;  // it and those after it when their turn comes, when these are on the frame
        apart.emplace_back(d, p);
    }
    if (apart.empty()) return;
    // The glyphs new to the atlas go in as the list has them, not the shadows' first: a glyph drawn
    // between pixels can come out a level off from another place in the atlas. Where they might fill
    // it, so that it starts again, everything is drawn in its turn.
    std::vector<const std::shared_ptr<const diesel::GlyphImage>*> glyphs;
    int wide = 0, tall = atlasRow_;
    int64_t across = 0;
    bool fresh = false;
    auto see = [&](const diesel::DrawItem& g, bool shadows) {
        if (g.kind == diesel::DrawItem::Kind::Texture || !g.glyph || g.filter.any() || glyphSlots_.count(g.glyph.get())) return;
        glyphs.push_back(&g.glyph);
        wide = std::max(wide, g.glyph->pitch), tall = std::max(tall, g.glyph->rows);
        across += g.glyph->pitch + 1;
        fresh = fresh || shadows;
    };
    for (const auto* d : list) {
        if (d->kind == diesel::DrawItem::Kind::Glyph) see(*d, false);
        if (d->kind != diesel::DrawItem::Kind::Shadow || !d->shadow) continue;
        for (const auto& g : d->shadow->glyphs) see(g, true);
        if (d == apart.back().first) break;
    }
    if (fresh) {
        const int64_t rows = across / std::max(1, kAtlasSize - wide - 2) + 2;
        if (atlasY_ + rows * (tall + 1) > kAtlasSize) return;
        for (const auto* g : glyphs) glyphSlot(*g);
    }
    currentW_ = w, currentH_ = h;
    uSize_.set(static_cast<float>(w), static_cast<float>(h));
    beginShadows();
    for (const auto& [d, p] : apart) {
        if (p[2] > p[0] && p[3] > p[1]) shadowsReady_[d] = drawShadowGlyphs(*d);
        else shadowsReady_[d] = samplerNearest_;
    }
}

void Renderer::drawShadow(const diesel::DrawItem& d) {
    Part p{};
    const bool part = shadowPart(d, currentW_, currentH_, p);
    if (p[2] <= p[0] || p[3] <= p[1]) return;
    GLuint sampler = samplerNearest_;
    if (auto ready = shadowsReady_.find(&d); ready != shadowsReady_.end()) {
        sampler = ready->second;
    } else {
        const GLuint frame = currentFbo_;
        beginShadows();
        sampler = drawShadowGlyphs(d);
        currentFbo_ = frame;
        glBindFramebuffer(GL_FRAMEBUFFER, currentFbo_);
        glViewport(0, 0, currentW_, currentH_);
    }
    // The corner of the buffer that is the target's size, laid over the whole target. The shadow's
    // sprite (CText +0x788) has the text's dither too.
    SpriteState s;
    s.tex = shadowTex_;
    s.sampler = sampler;
    s.textured = true;
    s.dither = ditherPattern(d, s.ditherSizeOffset);
    const float w = static_cast<float>(currentW_), h = static_cast<float>(currentH_);
    const float su = w / static_cast<float>(shadowW_), sv = h / static_cast<float>(shadowH_);
    const auto& c = d.shadow->color;
    const Vertex v[4] = {{0, 0, 1, 0, 0, c[0], c[1], c[2], c[3]},
                         {w, 0, 1, su, 0, c[0], c[1], c[2], c[3]},
                         {0, h, 1, 0, sv, c[0], c[1], c[2], c[3]},
                         {w, h, 1, su, sv, c[0], c[1], c[2], c[3]}};
    if (part) {
        glScissor(p[0], p[1], p[2] - p[0], p[3] - p[1]);
        glEnable(GL_SCISSOR_TEST);
    }
    addQuad(s, v);
    flushQuads();
    glDisable(GL_SCISSOR_TEST);
}

// The glyphs of a text's shadow into the shadow buffer; returns the sampler the last one was drawn
// with, which its sprite keeps.
GLuint Renderer::drawShadowGlyphs(const diesel::DrawItem& d) {
    const diesel::ShadowBatch& batch = *d.shadow;
    SpriteState masked;
    itemState(d, masked, false);
    GLuint sampler = samplerNearest_;
    for (size_t i = 0; i < batch.glyphs.size(); ++i) {
        const auto& g = batch.glyphs[i];
        // The glyph batches draw the shadow with their material, a transition's rule and dither
        // included, and their texture filters (sweetpool.exe: the shadow pass 0x499d20 draws the
        // batches through vtable +0x2c8, the Mware sprite's draw 0x10024830 -> 0x10020ee0, with the
        // colour override, white, whose vertex shader leaves out the balance).
        SpriteState s;
        float uv[4] = {};
        // A bitmap font's glyph (its page's part) goes through the same batch, its page the
        // batch's texture: drawn textured, white, as the coverage glyphs are.
        const bool page = g.kind == diesel::DrawItem::Kind::Texture;
        if (page) {
            Texture* t = itemTexture(g);
            if (!t || t->w <= 0 || t->h <= 0) continue;
            s.tex = t->tex;
            s.textured = true;
            uv[0] = static_cast<float>(g.srcX) / static_cast<float>(t->w);
            uv[1] = static_cast<float>(g.srcY) / static_cast<float>(t->h);
            uv[2] = static_cast<float>(g.srcX + g.srcW) / static_cast<float>(t->w);
            uv[3] = static_cast<float>(g.srcY + g.srcH) / static_cast<float>(t->h);
        } else if (g.glyph && g.filter.any() && (s.tex = filteredGlyph(g, uv))) {
            s.textured = true;
        } else {
            const GlyphSlot* slot = g.glyph ? glyphSlot(g.glyph) : nullptr;
            if (!slot) continue;
            s.tex = atlas_;
            s.glyph = true;
            glyphUv(*slot, uv);
        }
        s.sampler = page && g.filtering ? samplerLinear_ : samplerNearest_;
        itemState(g, s, true);
        s.mask = masked.mask, s.maskInverse = masked.maskInverse;
        sampler = s.sampler;
        if (i >= batch.offsets.size()) continue;
        const float us[4] = {uv[0], uv[2], uv[0], uv[2]}, vs[4] = {uv[1], uv[1], uv[3], uv[3]};
        for (const auto& o : batch.offsets[i]) {
            Vertex v[4];
            for (size_t k = 0; k < 4; ++k) {
                const auto& q = g.quad.corner[k];
                v[k] = {q[0] + o[0], q[1] + o[1], q[2], us[k], vs[k], 1.0f, 1.0f, 1.0f, g.color[k][3]};
            }
            addQuad(s, v);
        }
    }
    flushQuads();
    return sampler;
}

// The picture under an item, copied from the target being drawn into the destination texture at
// the same place (its quad's bounds), for the modes that read it.
void Renderer::copyDestination(const diesel::DrawItem& d) {
    if (!dstTex_ || dstW_ < currentW_ || dstH_ < currentH_) {
        if (!dstTex_) glGenTextures(1, &dstTex_);
        dstW_ = std::max(dstW_, currentW_);
        dstH_ = std::max(dstH_, currentH_);
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D, dstTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, dstW_, dstH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glActiveTexture(GL_TEXTURE0);
    }
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const auto& c : d.quad.corner) {
        x0 = std::min(x0, c[0]), y0 = std::min(y0, c[1]);
        x1 = std::max(x1, c[0]), y1 = std::max(y1, c[1]);
    }
    int ix0 = std::clamp(static_cast<int>(std::floor(x0)) - 1, 0, currentW_);
    int iy0 = std::clamp(static_cast<int>(std::floor(y0)) - 1, 0, currentH_);
    int ix1 = std::clamp(static_cast<int>(std::ceil(x1)) + 1, 0, currentW_);
    int iy1 = std::clamp(static_cast<int>(std::ceil(y1)) + 1, 0, currentH_);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, dstTex_);
    if (ix1 > ix0 && iy1 > iy0) glCopyTexSubImage2D(GL_TEXTURE_2D, 0, ix0, iy0, ix0, iy0, ix1 - ix0, iy1 - iy0);
    glActiveTexture(GL_TEXTURE0);
}

void Renderer::bindTarget(GLuint fbo, int w, int h) {
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);  // setBlend masks the screen's alpha per item
    currentFbo_ = fbo;
    currentW_ = w;
    currentH_ = h;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, w, h);
    uSize_.set(static_cast<float>(w), static_cast<float>(h));
}

Renderer::TargetTexture* Renderer::targetTexture(const diesel::RenderTarget& t) {
    TargetTexture& tt = targets_[t.id];
    tt.lastUsed = draws_;
    if (tt.w != t.width || tt.h != t.height) {
        if (!tt.tex) glGenTextures(1, &tt.tex);
        if (!tt.fbo) glGenFramebuffers(1, &tt.fbo);
        glBindTexture(GL_TEXTURE_2D, tt.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, t.width, t.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glBindFramebuffer(GL_FRAMEBUFFER, tt.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tt.tex, 0);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        tt.w = t.width;
        tt.h = t.height;
        tt.ink = {};
        tt.made.reset();
        tt.serial = ++serials_;
    }
    return &tt;
}

void Renderer::draw(const std::vector<diesel::DrawItem>& items) { draw(items, {}); }

// The frame: each render target and mask drawn into its texture first, a target before whatever
// shows it or is masked by it (the task's draw orders them so, 0x4861b0), then the screen; a delayed
// target (RenderTarget::delayed) is drawn when the screen's pass reaches the item showing it. A
// capture on the screen takes the screen as drawn so far when its turn comes (captureNow); one drawn
// into a target, or turned off, keeps what it had; a picture loaded from a save, and the app's screen
// fade's copy of the last frame, are put in before the frame is drawn (captureScreens).
Renderer::ScreenTexture& Renderer::screenTexture(const diesel::DrawItem& d) {
    ScreenTexture& st = screens_[d.screen];
    st.lastUsed = draws_;
    if (!st.tex) {
        glGenTextures(1, &st.tex);
        glBindTexture(GL_TEXTURE_2D, st.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, screenW_, screenH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    }
    return st;
}

void Renderer::captureScreens(const std::vector<diesel::DrawItem>& items) {
    for (const auto& d : items) {
        if (d.kind != diesel::DrawItem::Kind::Screen || !d.screen) continue;
        ScreenTexture& st = screenTexture(d);
        if (d.takeLastFrame) {
            // The last frame as shown (the back buffer before this frame is drawn).
            glBindFramebuffer(GL_FRAMEBUFFER, backFbo_);
            glBindTexture(GL_TEXTURE_2D, st.tex);
            glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, screenW_, screenH_);
            st.taken = true;
            st.picture = nullptr;
            continue;
        }
        if (!d.capture && d.screenPicture && d.screenPicture.get() != st.picture && d.screenPicture->width == screenW_ &&
            d.screenPicture->height == screenH_) {
            // The picture's rows are from the top, as the captures' textures keep them (copied from
            // the back buffer, whose row 0 is the top of the picture).
            glBindTexture(GL_TEXTURE_2D, st.tex);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, screenW_, screenH_, GL_RGBA, GL_UNSIGNED_BYTE,
                            d.screenPicture->rgba.data());
            st.taken = true;
            st.picture = d.screenPicture.get();
        }
    }
}

// SQSprite vtable +0x7c (0x50d4b0): the device copies the screen as it stands into the capture's
// texture (`current` the framebuffer being drawn into, bound again after).
void Renderer::captureNow(const diesel::DrawItem& d, GLuint current) {
    ScreenTexture& st = screenTexture(d);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, backFbo_);
    glBindTexture(GL_TEXTURE_2D, st.tex);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, screenW_, screenH_);
    st.taken = true;
    st.picture = nullptr;
    glBindFramebuffer(GL_FRAMEBUFFER, current);
}

bool Renderer::readScreen(uint32_t screen, int width, int height, std::vector<uint8_t>& rgba) {
    if (width <= 0 || height <= 0) return false;
    GLuint fbo = backFbo_, tmp = 0;
    if (screen && waiting_.on && takes(waiting_.items, screen)) drawWaiting();
    auto it = screens_.find(screen);
    if (screen && it != screens_.end() && it->second.taken) {
        glGenFramebuffers(1, &tmp);
        glBindFramebuffer(GL_FRAMEBUFFER, tmp);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, it->second.tex, 0);
        fbo = tmp;
    } else {
        drawWaiting();
    }
    bool ok = readFramebuffer(fbo, screenW_, screenH_, width, height, rgba);
    if (tmp) glDeleteFramebuffers(1, &tmp);
    return ok;
}

bool Renderer::readTarget(uint32_t target, int width, int height, std::vector<uint8_t>& rgba) {
    if (width <= 0 || height <= 0) return false;
    drawWaiting();
    if (std::any_of(putOff_.targets.begin(), putOff_.targets.end(), [&](const auto& t) { return t.id == target; })) settleTargets();
    auto it = targets_.find(target);
    if (it == targets_.end() || !it->second.fbo || it->second.w <= 0 || it->second.h <= 0) return false;
    return readFramebuffer(it->second.fbo, it->second.w, it->second.h, width, height, rgba);
}

bool Renderer::readFramebuffer(GLuint fbo, int screenW, int screenH, int width, int height, std::vector<uint8_t>& rgba) {
    std::vector<uint8_t> full(static_cast<size_t>(screenW) * static_cast<size_t>(screenH) * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, screenW, screenH, GL_RGBA, GL_UNSIGNED_BYTE, full.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // The device's stretch copy (linear: Fitted), at pixel centres. The read rows begin at the top
    // of the picture: the back buffer, the captures and the targets keep row 0 at the top (as D3D's
    // textures do, so the saved pictures are the PC's way up).
    rgba.assign(static_cast<size_t>(width) * static_cast<size_t>(height) * 4, 0);
    for (int y = 0; y < height; ++y) {
        float fy = std::clamp((static_cast<float>(y) + 0.5f) * static_cast<float>(screenH) / static_cast<float>(height) - 0.5f,
                              0.0f, static_cast<float>(screenH - 1));
        int y0 = static_cast<int>(fy), y1 = std::min(y0 + 1, screenH - 1);
        float ty = fy - static_cast<float>(y0);
        for (int x = 0; x < width; ++x) {
            float fx = std::clamp((static_cast<float>(x) + 0.5f) * static_cast<float>(screenW) / static_cast<float>(width) - 0.5f,
                                  0.0f, static_cast<float>(screenW - 1));
            int x0 = static_cast<int>(fx), x1 = std::min(x0 + 1, screenW - 1);
            float tx = fx - static_cast<float>(x0);
            for (int c = 0; c < 4; ++c) {
                auto at = [&](int xx, int yy) {
                    return static_cast<float>(full[(static_cast<size_t>(yy) * static_cast<size_t>(screenW) + static_cast<size_t>(xx)) * 4 +
                                                   static_cast<size_t>(c)]);
                };
                float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * tx;
                float bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * tx;
                rgba[(static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4 + static_cast<size_t>(c)] =
                    static_cast<uint8_t>(std::clamp(top + (bottom - top) * ty + 0.5f, 0.0f, 255.0f));
            }
        }
    }
    return true;
}

void Renderer::draw(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets) {
    // (Smooth motion's in-between pass runs this with display_ set: no last frame or saved picture put
    // in, no count, no idle release; it draws into the display buffer and into the display copies of
    // the targets in redraw_ and of the live captures.)
    // (A frame that waited, drawn now, was counted when take() took it.)
    const bool settling = settling_;
    if (!display_ && !late_ && !settling) {
        leaveWaiting(items, targets);
        waiting_.items.clear();  // (its pictures are not held on to while no frame waits)
        waiting_.targets.clear();
        ++draws_;
        showDisplay_ = false;
    }
    if (!display_ && !settling) {
        ++counts_.frames;
        settleTargets(items, targets);
    }
    ++pass_;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    ++modelFrame_;
    if (!display_ && !settling) captureScreens(items);
    glUseProgram(prog_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glActiveTexture(GL_TEXTURE0);
    filterAhead(items, targets);
    std::map<uint32_t, const diesel::RenderTarget*> byId;
    for (const auto& t : targets) {
        if (t.width <= 0 || t.height <= 0) continue;
        byId[t.id] = &t;
        targetTexture(t);
    }
    std::map<uint32_t, std::vector<const diesel::DrawItem*>> lists;
    for (const auto& d : items) lists[d.target].push_back(&d);
    const std::vector<uint32_t> order = diesel::targetOrder(items, targets);
    static const std::vector<const diesel::DrawItem*> kNone;
    // (A delayed target may be a mask's: what it masks is drawn in its turn.)
    const bool anyDelayed = std::any_of(targets.begin(), targets.end(), [](const auto& t) { return t.delayed; });
    shadowsReady_.clear();
    // The targets nothing visible shows are left for later (settling: that is now).
    std::set<uint32_t> unseen;
    if (!anyDelayed && !settling) {
        if (display_) {
            const std::set<uint32_t> seen = seenTargets(items, targets);
            for (uint32_t id : redraw_) {
                if (!seen.count(id)) unseen.insert(id);
            }
        } else {
            unseen = putOff(items, targets);
        }
    }
    auto drawTarget = [&](uint32_t id) {
        if (display_ && !redraw_.count(id)) return;  // read as the frame left it
        if (unseen.count(id)) return;
        const diesel::RenderTarget& t = *byId[id];
        if (!t.draw && !t.clear && !t.copyFrom) return;  // it stays as it is
        TargetTexture& tt = targets_[id];
        {
            auto it = lists.find(id);
            if (madeAlready(tt, t, it != lists.end() ? it->second : kNone)) return;
        }
        ++counts_.targets;
        if (auto it = lists.find(id); t.draw && it != lists.end() && !anyDelayed) shadowsAhead(it->second, tt.w, tt.h);
        bindTarget(tt.fbo, tt.w, tt.h);
        if (t.clear || (t.draw && t.reset)) {
            glClearColor(t.clearColor[0], t.clearColor[1], t.clearColor[2], t.clearColor[3]);
            glClear(GL_COLOR_BUFFER_BIT);
            tt.ink = t.clearColor[3] == 0.0f ? Part{} : Part{0, 0, tt.w, tt.h};
        }
        if (t.copyFrom) {
            tt.ink = {0, 0, tt.w, tt.h};
            auto src = targets_.find(t.copyFrom);
            if (src != targets_.end() && src->second.fbo) {
                glBindFramebuffer(GL_READ_FRAMEBUFFER, src->second.fbo);
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, tt.fbo);
                glBlitFramebuffer(0, 0, src->second.w, src->second.h, 0, 0, tt.w, tt.h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
                bindTarget(tt.fbo, tt.w, tt.h);
            }
        }
        if (t.draw) {
            auto it = lists.find(id);
            const auto& list = it != lists.end() ? it->second : kNone;
            for (const auto* d : list) addInk(tt, *d);
            drawList(list);
        }
    };
    for (uint32_t id : order) {
        if (!byId[id]->delayed) drawTarget(id);
    }
    if (settling) lists.erase(0);
    if (auto it = lists.find(0); it != lists.end() && !anyDelayed) shadowsAhead(it->second, screenW_, screenH_);
    if (!settling) {
        bindTarget(backFbo_, screenW_, screenH_);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    // The screen's pass (0x47ed90, the screen's level): before a capture is drawn it takes the screen
    // as drawn so far; before the item showing a delayed target the target is drawn.
    auto screen = lists.find(0);
    std::vector<const diesel::DrawItem*> chunk;
    std::set<uint32_t> drawnLate;
    auto flush = [&]() {
        if (!chunk.empty()) drawList(chunk);
        chunk.clear();
    };
    // (A capture that no item's mask lets through is not taken for a picture between two frames.)
    auto shows = [&](uint32_t id) {
        return std::any_of(screen->second.begin(), screen->second.end(), [&](const auto* x) {
            if (x->kind != diesel::DrawItem::Kind::Screen || x->screen != id || !anyAlpha(*x)) return false;
            const Part p = maskedPart(*x);
            return p[2] > p[0] && p[3] > p[1];
        });
    };
    for (const auto* d : screen != lists.end() ? screen->second : kNone) {
        if (d->kind == diesel::DrawItem::Kind::Target && byId.count(d->renderTarget) && byId[d->renderTarget]->delayed &&
            drawnLate.insert(d->renderTarget).second) {
            flush();
            drawTarget(d->renderTarget);
            bindTarget(backFbo_, screenW_, screenH_);
        }
        if (d->kind == diesel::DrawItem::Kind::Screen && d->capture && d->screen &&
            (!display_ || (retake_.count(d->screen) && shows(d->screen)))) {
            flush();
            captureNow(*d, backFbo_);
        }
        chunk.push_back(d);
    }
    flush();
    if (auto depth = depthBuffers_.find(backFbo_); depth != depthBuffers_.end() && depth->second.cleared == modelFrame_) {
        const GLenum attachment = GL_DEPTH_ATTACHMENT;  // the next frame clears it: nothing to store
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &attachment);
    }
    glBindSampler(0, 0);
    glBindSampler(1, 0);
    glBindSampler(2, 0);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (display_ || late_ || settling) return;
    if (movies_) movies_->endFrame();
    if (draws_ % 60 == 0) releaseIdle();
}

// What shading's passes have to draw for a part of its picture: every texel that a later one of them can
// read, one or two more for the linear sampling and the sums' rounding.
Renderer::ShadeParts Renderer::shadeParts(int w, int h, const diesel::TextureFilter& f, const Part& out) {
    // (The blurs' taps: eight steps to either side, a step the power in texels.)
    const int reach = static_cast<int>(std::ceil(std::clamp(8.0f * f.shadingPower, 0.0f, 8192.0f))) + 2;
    auto grow = [](const Part& p, int x, int y, int pw, int ph) {
        return Part{std::max(p[0] - x, 0), std::max(p[1] - y, 0), std::min(p[2] + x, pw), std::min(p[3] + y, ph)};
    };
    // A part of a picture fw x fh as the texels of one tw x th that lie under it.
    auto scaled = [&](const Part& p, int fw, int fh, int tw, int th) {
        const double sx = static_cast<double>(tw) / fw, sy = static_cast<double>(th) / fh;
        const Part q{static_cast<int>(std::floor(p[0] * sx)), static_cast<int>(std::floor(p[1] * sy)),
                     static_cast<int>(std::ceil(p[2] * sx)), static_cast<int>(std::ceil(p[3] * sy))};
        return grow(q, 2, 2, tw, th);
    };
    auto join = [](const Part& a, const Part& b) {
        return Part{std::min(a[0], b[0]), std::min(a[1], b[1]), std::max(a[2], b[2]), std::max(a[3], b[3])};
    };
    ShadeParts r;
    r.out = out;
    r.across = grow(out, 0, reach, w, h);
    r.source = grow(r.across, reach, 0, w, h);
    int cw[4], ch[4];
    for (int k = 0; k < 4; ++k) cw[k] = std::max(1, w >> (k + 1)), ch[k] = std::max(1, h >> (k + 1));
    for (int k = 3; k >= 0; --k) {
        const auto i = static_cast<size_t>(k);
        r.level[i] = scaled(out, w, h, cw[k], ch[k]);
        r.levelAcross[i] = grow(r.level[i], 0, reach, cw[k], ch[k]);
        r.levelDown[i] = grow(r.levelAcross[i], reach, 0, cw[k], ch[k]);
        // (The next smaller copy is made of this one.)
        if (k < 3) r.levelDown[i] = join(r.levelDown[i], scaled(r.levelDown[i + 1], cw[k + 1], ch[k + 1], cw[k], ch[k]));
    }
    r.source = join(r.source, scaled(r.levelDown[0], cw[0], ch[0], w, h));
    return r;
}

// Whether the target holds just what would be drawn in it now: the same plain items as when it was last
// drawn, from the same pictures of other targets, from the same clear colour. If not, what it is about
// to hold is noted.
bool Renderer::madeAlready(TargetTexture& tt, const diesel::RenderTarget& t, const std::vector<const diesel::DrawItem*>& list) {
    auto& m = tt.made;
    if (!drawnAfresh(t) || !std::all_of(list.begin(), list.end(), [](const auto* d) { return plainItem(*d); })) {
        m.reset();
        tt.serial = ++serials_;
        return false;
    }
    std::vector<uint64_t> reads;
    auto read = [&](uint32_t id) {
        auto it = targets_.find(id);
        reads.push_back(it != targets_.end() ? it->second.serial : 0);
        return id != t.id;
    };
    bool can = true;
    for (const auto* d : list) {
        if (d->kind == diesel::DrawItem::Kind::Target) can = read(d->renderTarget) && can;
        if (d->mask) can = read(d->mask) && can;
        if (d->displacementMap) can = read(d->displacementMap) && can;
    }
    if (m && can && m->clearColor == t.clearColor && m->reads == reads && m->items.size() == list.size() &&
        std::equal(list.begin(), list.end(), m->items.begin(), [](const auto* a, const auto& b) { return sameDrawing(*a, b); })) {
        for (const auto* d : list) usePictures(*d);
        return true;
    }
    tt.serial = ++serials_;
    if (!can) {
        m.reset();
        return false;
    }
    if (!m) m.emplace();
    m->clearColor = t.clearColor;
    m->reads = std::move(reads);
    m->items.resize(list.size());
    for (size_t i = 0; i < list.size(); ++i) m->items[i] = *list[i];
    return false;
}

// An item that is not drawn: its pictures are loaded, and stay in use, as if it were.
void Renderer::usePictures(const diesel::DrawItem& d) {
    if (d.kind == diesel::DrawItem::Kind::Texture) itemTexture(d);
    if (!d.transitionRule.empty()) texture(d.transitionRule);
    if (d.dither && !d.ditherTexture.empty()) texture(d.ditherTexture);
}

// A frame's targets that nothing visible shows, and that need nothing but files and each other, are put
// off: a later frame mostly draws them anew. What the frame would have drawn in them is kept, for when
// something comes to want the picture (settleTargets, readTarget, a picture between two frames).
std::set<uint32_t> Renderer::putOff(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets) {
    using Kind = diesel::DrawItem::Kind;
    std::set<uint32_t> off;
    if (targets.empty()) return off;
    const std::set<uint32_t> seen = seenTargets(items, targets);
    for (const auto& t : targets) {
        if (drawnAfresh(t) && !seen.count(t.id)) off.insert(t.id);
    }
    if (off.empty() || !targetsInOrder(items, targets)) return {};
    for (const auto& d : items) {
        // (Text and shadows would come to other places in the atlas later, a capture or a movie would be another.)
        if (d.target && !plainItem(d)) off.erase(d.target);
    }
    // One that a target still drawn reads is drawn too, and one that reads such a target.
    std::vector<std::pair<uint32_t, uint32_t>> reads;
    for (const auto& t : targets) {
        if (t.copyFrom) reads.emplace_back(t.id, t.copyFrom);
    }
    for (const auto& d : items) {
        if (!d.target) continue;
        if (d.kind == Kind::Target) reads.emplace_back(d.target, d.renderTarget);
        if (d.mask) reads.emplace_back(d.target, d.mask);
        if (d.displacementMap) reads.emplace_back(d.target, d.displacementMap);
    }
    for (bool more = true; more;) {
        more = false;
        for (const auto& [reader, read] : reads) {
            if (off.count(reader) != off.count(read)) more = off.erase(reader) + off.erase(read) > 0 || more;
        }
    }
    for (const auto& t : targets) {
        if (off.count(t.id)) putOff_.targets.push_back(t);
    }
    for (const auto& d : items) {
        if (!off.count(d.target)) continue;
        putOff_.items.push_back(d);
        usePictures(d);
    }
    return off;
}

void Renderer::settleTargets() {
    if (putOff_.targets.empty()) return;
    Waiting w;
    w.items.swap(putOff_.items);
    w.targets.swap(putOff_.targets);
    settling_ = true;
    draw(w.items, w.targets);
    settling_ = false;
}

void Renderer::settleTargets(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets) {
    if (putOff_.targets.empty()) return;
    const bool again = std::all_of(putOff_.targets.begin(), putOff_.targets.end(), [&](const auto& p) {
        auto t = std::find_if(targets.begin(), targets.end(), [&](const auto& x) { return x.id == p.id; });
        return t != targets.end() && drawnAfresh(*t);
    });
    if (!again || !targetsInOrder(items, targets)) {
        settleTargets();
        return;
    }
    // (All drawn anew: what was put off is never wanted.)
    putOff_.items.clear();
    putOff_.targets.clear();
}

// Shading (CTextureFilter 0x1002b110): the picture and four copies of it, each half the size of the
// one before (2 x 2 means), are blurred across and then down (CPostEffectDX11 0x10027150: the eight
// weights exp(−0.02 (2i + 1)²) over both sides, the step the power over that copy's size); the
// full-size blur then moves towards each copy by its weight. A copy counts when its weight, from
// the level's spread and factor (SHADE_LEVEL 0, 2, 4: 3 and 0.05625, 5 and 0.15625, 10 and 0.625),
// the density x 256 and the power, is at least 1 / 255 of its range. The result goes on as the
// filtered picture (`next` the buffer the next pass draws into).
GLuint Renderer::shade(GLuint src, int w, int h, const diesel::TextureFilter& f, FilterBuffers& b, int& next,
                       const Surface* out, const Part& part) {
    const ShadeParts parts = shadeParts(w, h, f, part);
    if (!b.shadeA[0].tex) {
        for (int k = 0; k < 4; ++k) {
            makeSurface(b.shadeA[k], std::max(1, w >> (k + 1)), std::max(1, h >> (k + 1)));
            makeSurface(b.shadeB[k], std::max(1, w >> (k + 1)), std::max(1, h >> (k + 1)));
        }
    }
    if (!out) {
        if (!b.shadeFull.tex) makeSurface(b.shadeFull, w, h);
        out = &b.shadeFull;
    }
    for (Surface& p : b.pass) {
        if (!p.tex) makeSurface(p, w, h);
    }
    // The copies' weights.
    float spread = 0.0f, factor = 1.0f;
    if (f.shadingLevel == 0) spread = 3.0f, factor = 0.0562499985f;
    else if (f.shadingLevel == 2) spread = 5.0f, factor = 0.15625f;
    else if (f.shadingLevel == 4) spread = 10.0f, factor = 0.625f;
    const float s2 = spread * spread;
    const float t = factor * f.shadingDensity * f.shadingPower * s2;
    const float range[4] = {s2 * 4.0f, s2 * 16.0f, s2 * 64.0f, s2 * 256.0f};
    const float scale[4] = {3.0f * 0.25f, 15.0f * 0.0625f, 63.0f * 0.015625f, 255.0f * 0.00390625f};
    float weight[4];
    bool on[4];
    for (int k = 0; k < 4; ++k) {
        float r = std::min(t, range[k]) / range[k];
        on[k] = 0.00392156886f <= r * scale[k];  // false for a 0 range (NaN)
        weight[k] = on[k] ? r : 0.0f;
    }
    // The kernel (the parameters' constructor, 0x1002abf0).
    float kernel[8], sum = 0.0f;
    for (int i = 0; i < 8; ++i) {
        float x = static_cast<float>(i) + static_cast<float>(i) + 1.0f;
        kernel[i] = std::exp(x * x * -0.0199999996f);
        sum += kernel[i];
    }
    for (float& k : kernel) k *= 1.0f / (sum + sum);

    // Each buffer is covered in its part, or cleared there where the pass drops pixels.
    auto bindTo = [](const Surface& s, bool clear, const Part& p) {
        glBindFramebuffer(GL_FRAMEBUFFER, s.fbo);
        glViewport(0, 0, s.w, s.h);
        discardColor();
        glScissor(p[0], p[1], p[2] - p[0], p[3] - p[1]);
        glEnable(GL_SCISSOR_TEST);
        if (!clear) return;
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    };
    glBindVertexArray(filterVao_);
    glActiveTexture(GL_TEXTURE0);
    auto draw = [] { glDrawArrays(GL_TRIANGLES, 0, 3); };
    // The copies: the first from the picture, each next from the one before.
    glUseProgram(progDown_);
    const GLint texel = location(progDown_, "uTexel");
    for (int k = 0; k < 4; ++k) {
        if (!on[k]) continue;
        GLuint from = k == 0 ? src : b.shadeA[k - 1].tex;
        int fw = k == 0 ? w : b.shadeA[k - 1].w, fh = k == 0 ? h : b.shadeA[k - 1].h;
        bindTo(b.shadeA[k], true, parts.levelDown[static_cast<size_t>(k)]);
        glBindTexture(GL_TEXTURE_2D, from);
        glBindSampler(0, samplerNearest_);
        glUniform2f(texel, 1.0f / static_cast<float>(fw), 1.0f / static_cast<float>(fh));
        draw();
    }
    // The blurs: across, then down.
    glUseProgram(progGauss_);
    glUniform1fv(location(progGauss_, "uWeight"), 8, kernel);
    const GLint step = location(progGauss_, "uStep");
    auto blur = [&](GLuint from, const Surface& to, bool down, const Part& p) {
        bindTo(to, false, p);
        glBindTexture(GL_TEXTURE_2D, from);
        glBindSampler(0, samplerLinear_);
        if (down) glUniform2f(step, 0.0f, f.shadingPower / static_cast<float>(to.h));
        else glUniform2f(step, f.shadingPower / static_cast<float>(to.w), 0.0f);
        draw();
    };
    const Surface& across = b.pass[next];
    blur(src, across, false, parts.across);
    next ^= 1;
    for (int k = 3; k >= 0; --k) {
        if (on[k]) blur(b.shadeA[k].tex, b.shadeB[k], false, parts.levelAcross[static_cast<size_t>(k)]);
    }
    const Surface& full = b.pass[next];
    blur(across.tex, full, true, parts.out);
    next ^= 1;
    for (int k = 3; k >= 0; --k) {
        if (on[k]) blur(b.shadeB[k].tex, b.shadeA[k], true, parts.level[static_cast<size_t>(k)]);
    }
    // The commit into the cleared full-size buffer.
    glUseProgram(progCommit_);
    bindTo(*out, true, parts.out);
    for (int k = 0; k < 4; ++k) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE2 + k));
        glBindTexture(GL_TEXTURE_2D, b.shadeA[k].tex);
        glBindSampler(static_cast<GLuint>(2 + k), samplerLinear_);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, full.tex);
    glBindSampler(0, samplerNearest_);
    glUniform4f(location(progCommit_, "uWeights"), weight[0], weight[1], weight[2], weight[3]);
    draw();
    for (int k = 0; k < 4; ++k) glBindSampler(static_cast<GLuint>(2 + k), 0);
    return out->tex;
}

GLint Renderer::location(GLuint program, const char* name) {
    auto& known = locations_[program];
    auto it = known.find(std::string_view(name));
    if (it == known.end()) it = known.emplace(name, glGetUniformLocation(program, name)).first;
    return it->second;
}

void Renderer::makeSurface(Surface& s, int w, int h) {
    s.w = w, s.h = h;
    glGenTextures(1, &s.tex);
    glBindTexture(GL_TEXTURE_2D, s.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &s.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s.tex, 0);
}

void Renderer::dropSurface(Surface& s) {
    if (s.fbo) glDeleteFramebuffers(1, &s.fbo);
    if (s.tex) glDeleteTextures(1, &s.tex);
    s = {};
}

size_t Renderer::FilterBuffers::bytes() const {
    size_t n = pass[0].bytes() + pass[1].bytes() + shadeFull.bytes();
    for (int k = 0; k < 4; ++k) n += shadeA[k].bytes() + shadeB[k].bytes();
    return n;
}

void Renderer::dropBuffers(FilterBuffers& b) {
    dropSurface(b.pass[0]), dropSurface(b.pass[1]), dropSurface(b.shadeFull);
    for (int k = 0; k < 4; ++k) dropSurface(b.shadeA[k]), dropSurface(b.shadeB[k]);
}

bool Renderer::offTarget(const diesel::DrawItem& d, int w, int h) {
    bool left = true, right = true, above = true, below = true;
    for (const auto& c : d.quad.corner) {
        if (!(c[2] > 0.0f)) return false;  // a corner behind the eye: the quad is not between its corners
        left = left && c[0] <= 0.0f, right = right && c[0] >= static_cast<float>(w);
        above = above && c[1] <= 0.0f, below = below && c[1] >= static_cast<float>(h);
    }
    return left || right || above || below;
}

Renderer::Part Renderer::shownPart(const diesel::DrawItem& d, int w, int h, const Part& seen) {
    const Part all{0, 0, w, h};
    if (d.mesh || d.partUv || d.displacementMap || d.uvOffsetX != 0.0f || d.uvOffsetY != 0.0f) return all;
    const auto& c = d.quad.corner;
    // A parallelogram that is not turned in depth: the place in it goes evenly with the place on the target.
    const double ax = c[1][0] - c[0][0], ay = c[1][1] - c[0][1], bx = c[2][0] - c[0][0], by = c[2][1] - c[0][1];
    const double det = ax * by - ay * bx;
    if (!(c[0][2] > 0.0f) || c[1][2] != c[0][2] || c[2][2] != c[0][2] || c[3][2] != c[0][2] || !(std::fabs(det) > 1.0) ||
        !(std::fabs(c[1][0] + bx - c[3][0]) < 0.01) || !(std::fabs(c[1][1] + by - c[3][1]) < 0.01)) {
        return all;
    }
    double s0 = 1.0, t0 = 1.0, s1 = 0.0, t1 = 0.0;
    for (int k = 0; k < 4; ++k) {
        const double x = seen[k & 1 ? 2 : 0] - c[0][0], y = seen[k & 2 ? 3 : 1] - c[0][1];
        const double s = (x * by - y * bx) / det, t = (y * ax - x * ay) / det;
        s0 = std::min(s0, s), s1 = std::max(s1, s);
        t0 = std::min(t0, t), t1 = std::max(t1, t);
    }
    // (Linear sampling takes the texel next to it; one more for the sums' rounding and the 0.01 above.)
    auto texels = [](double from, double to, int at, int size, int most, int& lo, int& hi) {
        const double a = at + std::clamp(from, 0.0, 1.0) * size, b = at + std::clamp(to, 0.0, 1.0) * size;
        lo = static_cast<int>(std::clamp(std::floor(std::min(a, b)) - 3.0, 0.0, static_cast<double>(most)));
        hi = static_cast<int>(std::clamp(std::ceil(std::max(a, b)) + 3.0, 0.0, static_cast<double>(most)));
    };
    Part p{};
    texels(s0, s1, d.srcX, d.srcW, w, p[0], p[2]);
    texels(t0, t1, d.srcY, d.srcH, h, p[1], p[3]);
    return p[2] > p[0] && p[3] > p[1] ? p : all;
}

// (An item's pixels lie within its quad, a pixel more for the rounding of its corners.)
void Renderer::addInk(TargetTexture& t, const diesel::DrawItem& d) {
    using Kind = diesel::DrawItem::Kind;
    if (!anyAlpha(d) && d.kind != Kind::Shadow && d.kind != Kind::Particles && d.kind != Kind::Model) return;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    bool all = d.mesh || d.kind == Kind::Shadow || d.kind == Kind::Particles || d.kind == Kind::Model;
    for (const auto& c : d.quad.corner) {
        all = all || !(c[2] > 0.0f);
        x0 = std::min(x0, c[0]), y0 = std::min(y0, c[1]);
        x1 = std::max(x1, c[0]), y1 = std::max(y1, c[1]);
    }
    if (all || !(x1 - x0 < 1e6f) || !(y1 - y0 < 1e6f)) {
        t.ink = {0, 0, t.w, t.h};
        return;
    }
    auto within = [](float v, int most) { return static_cast<int>(std::clamp(v, 0.0f, static_cast<float>(most))); };
    const Part p{within(std::floor(x0) - 1.0f, t.w), within(std::floor(y0) - 1.0f, t.h), within(std::ceil(x1) + 1.0f, t.w),
                 within(std::ceil(y1) + 1.0f, t.h)};
    if (p[2] <= p[0] || p[3] <= p[1]) return;
    if (t.ink[2] <= t.ink[0]) t.ink = p;
    t.ink = {std::min(t.ink[0], p[0]), std::min(t.ink[1], p[1]), std::max(t.ink[2], p[2]), std::max(t.ink[3], p[3])};
}

Renderer::Part Renderer::maskedPart(const diesel::DrawItem& d) const {
    const Part all{0, 0, currentW_, currentH_};
    if (!d.mask || d.maskInverse || d.dither || d.blendMode < 0 || d.blendMode > 3) return all;
    auto it = targets_.find(d.mask);
    if (it == targets_.end() || it->second.w <= 0 || it->second.h <= 0) return all;
    const TargetTexture& m = it->second;
    if (m.ink[2] <= m.ink[0] || m.ink[3] <= m.ink[1]) return {0, 0, 0, 0};
    // (Sampled linearly at the pixel's place: a texel round it, and a pixel for the sums' rounding.)
    auto put = [](int from, int to, int size, int most, int& lo, int& hi) {
        const double scale = static_cast<double>(most) / size;
        lo = std::clamp(static_cast<int>(std::floor((from - 1) * scale)) - 1, 0, most);
        hi = std::clamp(static_cast<int>(std::ceil((to + 1) * scale)) + 1, 0, most);
    };
    Part p{};
    put(m.ink[0], m.ink[2], m.w, currentW_, p[0], p[2]);
    put(m.ink[1], m.ink[3], m.h, currentH_, p[1], p[3]);
    return p;
}

void Renderer::filterAhead(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets) {
    size_t bytes = 0;
    for (const auto& d : items) {
        if (d.kind != diesel::DrawItem::Kind::Texture || !d.filter.any() || !anyAlpha(d)) continue;
        int w = screenW_, h = screenH_;
        if (d.target) {
            auto t = std::find_if(targets.begin(), targets.end(), [&](const auto& x) { return x.id == d.target; });
            if (t == targets.end() || !t->draw) continue;
            w = t->width, h = t->height;
        }
        if (!d.mesh && offTarget(d, w, h)) continue;
        Texture* t = itemTexture(d);
        if (!t || t->w <= 0 || t->h <= 0) continue;
        bytes += static_cast<size_t>(t->w) * static_cast<size_t>(t->h) * 4;
        if (bytes > kFilteredBytes) break;  // more than is kept: the others when their turn comes
        currentFbo_ = 0, currentW_ = currentH_ = 0;  // no pass has begun
        applyFilter(t->tex, t->w, t->h, d.filter, true, shownPart(d, t->w, t->h, {0, 0, w, h}));
    }
}

// The material's filter chain (0x1002c440) on a texture: each active filter in its order draws the
// picture so far into the next of two buffers the texture's size, with the constants
// CPostEffectDX11 works out (ripple 0x10028240, raster 0x100283d0, radial blur 0x10028d00,
// directional blur 0x10029050, lens 0x100285d0); the last buffer is what the sprite draws. The
// exe filters again only when a parameter changes; so does Nyanroid while it keeps the result.
GLuint Renderer::applyFilter(GLuint src, int w, int h, const diesel::TextureFilter& given, bool fixed, Part part) {
    if (w <= 0 || h <= 0 || !given.any()) return src;
    const diesel::TextureFilter f = runningFilters(given);
    if (fixed) {
        auto kept = std::find_if(filtered_.begin(), filtered_.end(),
                                 [&](const Filtered& r) { return r.src == src && sameFilters(r.filter, f); });
        // (A result that shows more of the picture than before, as one that moves does, is made whole.)
        if (kept != filtered_.end() && (kept->part[0] > part[0] || kept->part[1] > part[1] || kept->part[2] < part[2] ||
                                        kept->part[3] < part[3])) {
            part = {0, 0, w, h};
            kept->src = 0;
        } else if (kept != filtered_.end()) {
            kept->pass = pass_;
            kept->lastUsed = draws_;
            std::rotate(kept, kept + 1, filtered_.end());
            return filtered_.back().out.tex;
        }
    }
    flushQuads();
    ++counts_.filtered;
    // The result's texture: the longest unused one of this size that the picture being drawn has not
    // used (a filter in motion takes the one its last picture had), else a new one, within the bound.
    Filtered result;
    auto old = std::find_if(filtered_.begin(), filtered_.end(),
                            [&](const Filtered& r) { return r.pass != pass_ && r.out.w == w && r.out.h == h; });
    if (old != filtered_.end()) {
        result = *old;
        filtered_.erase(old);
    } else {
        size_t bytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
        for (const auto& r : filtered_) bytes += r.out.bytes();
        while (bytes > kFilteredBytes && !filtered_.empty()) {
            bytes -= filtered_.front().out.bytes();
            dropSurface(filtered_.front().out);
            filtered_.erase(filtered_.begin());
        }
        makeSurface(result.out, w, h);
    }
    result.src = fixed ? src : 0;
    result.filter = f;
    result.part = part;
    result.pass = pass_;
    result.lastUsed = draws_;
    FilterBuffers& b = filterBuffers_[{w, h}];
    b.lastUsed = draws_;
    for (;;) {
        size_t bytes = 0;
        auto oldest = filterBuffers_.end();
        for (auto it = filterBuffers_.begin(); it != filterBuffers_.end(); ++it) {
            bytes += it->second.bytes();
            if (&it->second != &b && (oldest == filterBuffers_.end() || it->second.lastUsed < oldest->second.lastUsed)) oldest = it;
        }
        if (bytes <= kFilterBufferBytes || oldest == filterBuffers_.end()) break;
        dropBuffers(oldest->second);
        filterBuffers_.erase(oldest);
    }
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const float fw = static_cast<float>(w), fh = static_cast<float>(h);
    const float invH = 1.0f / fh;
    constexpr float kTwoPi = 6.28318548f;            // 0x1019f674
    constexpr float kFrequency = 0.0490873866f;      // 0x1019f560 (pi / 64)
    constexpr float kPower = 128.0f;                 // 0x1019f6cc
    glDisable(GL_BLEND);
    glBindVertexArray(filterVao_);
    glViewport(0, 0, w, h);
    GLuint picture = src;
    int next = 0, left = filterCount(f);  // the last pass draws the result
    // What each pass has to draw, by the passes still to come after it: the last one the part shown, one
    // before it what the next reads of its picture (the colour filters the same texels, shading those its
    // blurs reach; the others may read any).
    const Part all{0, 0, w, h};
    std::array<Part, 16> parts;
    parts.fill(all);
    parts[0] = part;
    {
        int after = 0;
        const int colours = f.negaposiOn() + f.monochromeOn() + f.sepiaOn() + f.colorLevelOn() + f.hsvOn();
        if (!f.lens()) {
            for (; after < colours; ++after) parts[static_cast<size_t>(after) + 1] = parts[static_cast<size_t>(after)];
            if (f.shading()) parts[static_cast<size_t>(after) + 1] = shadeParts(w, h, f, parts[static_cast<size_t>(after)]).source;
        }
    }
    auto scissor = [](const Part& p) {
        glScissor(p[0], p[1], p[2] - p[0], p[3] - p[1]);
        glEnable(GL_SCISSOR_TEST);
    };
    auto pass = [&](GLuint prog, bool displaces = false) {
        if (left > 1 && !b.pass[next].tex) makeSurface(b.pass[next], w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, left > 1 ? b.pass[next].fbo : result.out.fbo);
        discardColor();
        scissor(parts[static_cast<size_t>(left - 1)]);
        glUseProgram(prog);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, picture);
        glBindSampler(0, displaces && f.wrap ? samplerRepeat_ : samplerLinear_);
        if (displaces) glUniform1i(location(prog, "uBorder"), f.wrap ? 0 : 1);
    };
    auto done = [&] {
        glDrawArrays(GL_TRIANGLES, 0, 3);
        picture = left > 1 ? b.pass[next].tex : result.out.tex;
        next ^= 1;
        --left;
    };
    auto u = [this](GLuint p, const char* n) { return location(p, n); };
    if (f.ripple()) {
        pass(progRipple_, true);
        glUniform2f(u(progRipple_, "uAspect"), fw * invH, 1.0f);
        glUniform1f(u(progRipple_, "uPhase"), f.ripplePhase * kTwoPi);
        glUniform1f(u(progRipple_, "uFrequency"), f.rippleFrequency * kFrequency * fh);
        glUniform1f(u(progRipple_, "uPower"), f.ripplePower * 0.1f * invH * kPower);  // x 0.1: 0x1002c050
        glUniform2f(u(progRipple_, "uCenter"), f.rippleCenter[0] / fw, f.rippleCenter[1] / fh);
        done();
    }
    if (f.raster()) {
        pass(progRaster_, true);
        // (1, 0, 0) and (0, 1, 0) turned by the rotation (Mware's Vector3D::RotationZ, degrees).
        float a = f.rasterRotate * 0.0174532924f;
        float c = std::cos(a), sn = std::sin(a);
        glUniform2f(u(progRaster_, "uAspect"), fw * invH, 1.0f);
        glUniform1f(u(progRaster_, "uPhase"), f.rasterPhase * kTwoPi);
        glUniform1f(u(progRaster_, "uFrequency"), f.rasterFrequency * kFrequency * fh);
        glUniform1f(u(progRaster_, "uPower"), invH * f.rasterPower * kPower);
        glUniform4f(u(progRaster_, "uDir"), c, sn, -sn, c);
        done();
    }
    if (f.radial()) {
        pass(progBlur_);
        glUniform1i(u(progBlur_, "uRadial"), 1);
        glUniform2f(u(progBlur_, "uCenter"), f.radialCenter[0] / fw, f.radialCenter[1] / fh);
        glUniform1f(u(progBlur_, "uPower"), f.radialPower);
        glUniform2f(u(progBlur_, "uInvTexSize"), 1.0f / fw, invH);
        done();
    }
    if (f.directionalBlur()) {
        pass(progBlur_);
        glUniform1i(u(progBlur_, "uRadial"), 0);
        glUniform2f(u(progBlur_, "uStep"), f.directional[0] / fw * f.directionalPower,
                    f.directional[1] * invH * f.directionalPower);
        done();
    }
    if (f.shading()) {
        picture = shade(picture, w, h, f, b, next, left > 1 ? nullptr : &result.out, parts[static_cast<size_t>(left - 1)]);
        --left;
        glBindVertexArray(filterVao_);
        glViewport(0, 0, w, h);
    }
    auto color = [&](int kind, float a, float b, float c, float d) {
        pass(progColor_);
        glBindSampler(0, samplerNearest_);  // the post effect's point sampler (CPostEffectDX11 +0x588)
        glUniform1i(u(progColor_, "uKind"), kind);
        glUniform4f(u(progColor_, "uParam"), a, b, c, d);
        done();
    };
    if (f.negaposiOn()) color(0, f.negaposi, 0.0f, 0.0f, 0.0f);
    if (f.monochromeOn()) color(1, f.monochrome[0], f.monochrome[1], f.monochrome[2], 0.0f);
    if (f.sepiaOn()) color(2, f.sepia, 0.0f, 0.0f, 0.0f);
    // The colour level's power within 0.1 .. 10 (0x10028e40).
    if (f.colorLevelOn()) color(3, f.colorLevel[0], f.colorLevel[1], std::clamp(f.colorLevel[2], 0.1f, 10.0f), 0.0f);
    if (f.hsvOn()) color(4, f.hsv[0], f.hsv[1], f.hsv[2], f.hsv[3]);
    if (f.lens()) {
        pass(progLens_);
        glUniform2f(u(progLens_, "uAspect"), fw * invH, 1.0f);
        glUniform1f(u(progLens_, "uDistance"), f.lensDistance);
        glUniform1f(u(progLens_, "uRadius"), f.lensRadius * invH);
        glUniform2f(u(progLens_, "uCenter"), f.lensCenter[0] / fw, f.lensCenter[1] / fh);
        done();
    }
    // Back to the frame's state.
    glDisable(GL_SCISSOR_TEST);
    glBindVertexArray(vao_);
    glUseProgram(prog_);
    glBindFramebuffer(GL_FRAMEBUFFER, currentFbo_);
    glViewport(0, 0, currentW_, currentH_);
    glEnable(GL_BLEND);
    filtered_.push_back(std::move(result));
    return picture;
}

// A particle system's frame (CParticle3D's draw, 0x1000d1a0): two triangles a particle, in the
// pipeline state its batch was given (0x47ab20): blend mode 0 opaque; 1 and 6 .. 20 alpha; 2 add;
// 3 subtract (reverse); 4 multiply (dst x colour); 5 screen. A particle of alpha 0 is skipped (its
// indices are all 0 there). The frame's program and buffers are put back afterwards.
void Renderer::drawParticles(const diesel::DrawItem& d) {
    const diesel::ParticleBatch& b = *d.particles;
    Texture* t = texture(b.texture);
    if (!t || t->w <= 0 || t->h <= 0) return;
    std::vector<diesel::ParticleVertex> tri;
    tri.reserve(b.vertices.size() / 4 * 6);
    for (size_t i = 0; i + 3 < b.vertices.size(); i += 4) {
        if (!(b.vertices[i].color[3] > 0.0f)) continue;
        for (size_t k : {0u, 1u, 2u, 2u, 1u, 3u}) tri.push_back(b.vertices[i + k]);
    }
    if (tri.empty()) return;
    glUseProgram(progParticle_);
    glBindVertexArray(particleVao_);
    glBindBuffer(GL_ARRAY_BUFFER, particleVbo_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, t->tex);
    glBindSampler(0, samplerLinear_);
    int mode = b.blendMode;
    uParticleCalc_.set(b.colorMode == 1 ? 1 : (b.colorMode == 2 ? 2 : 0));
    uParticleGroup_.set(mode == 4 ? 1 : (mode == 5 ? 2 : 0));
    // Dither: the system's (each CParticle3D's +0xac, its constants 0x1000d1a0 sets as the sprites').
    std::array<float, 4> ditherSize{};
    const GLuint pattern = ditherPattern(d, ditherSize);
    bindDither(pattern, ditherSize, particleDither_);
    // The particles' modes as the sprites' blend states (alpha only into a render target, added).
    const bool intoTarget = currentFbo_ != backFbo_;
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, intoTarget ? GL_TRUE : GL_FALSE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    switch (mode) {
    case 0: glDisable(GL_BLEND); break;
    case 2: glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE); break;
    case 3:
        glBlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT, GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE);
        break;
    case 4: glBlendFuncSeparate(GL_DST_COLOR, GL_ZERO, GL_ONE, GL_ONE); break;
    case 5: glBlendFuncSeparate(GL_ONE_MINUS_DST_COLOR, GL_ONE, GL_ONE, GL_ONE); break;
    default: glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE); break;
    }
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(tri.size() * sizeof(diesel::ParticleVertex)), tri.data(),
                 GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(tri.size()));
    glBlendEquation(GL_FUNC_ADD);
    glUseProgram(prog_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
}

std::vector<float> Renderer::modelVertices(const diesel::ModelMesh& m, const diesel::ModelMeshDraw* morph) {
    const auto& positions = morph && morph->positions ? *morph->positions : m.positions;
    const auto& normals = morph && morph->normals ? *morph->normals : m.normals;
    std::vector<float> v;
    v.reserve(m.positions.size() * 8);
    for (size_t i = 0; i < m.positions.size(); ++i) {
        const auto& p = i < positions.size() ? positions[i] : m.positions[i];
        std::array<float, 3> n = i < normals.size() ? normals[i] : std::array<float, 3>{0.0f, 1.0f, 0.0f};
        std::array<float, 2> uv = i < m.uvs.size() ? m.uvs[i] : std::array<float, 2>{0.0f, 0.0f};
        v.insert(v.end(), {p[0], p[1], p[2], n[0], n[1], n[2], uv[0], uv[1]});
    }
    return v;
}

Renderer::MeshBuffers* Renderer::meshBuffers(const std::shared_ptr<const diesel::ModelFile>& file, uint32_t mesh) {
    if (!file || mesh >= file->meshes.size()) return nullptr;
    auto [it, fresh] = meshBuffers_.try_emplace({file.get(), mesh});
    MeshBuffers& b = it->second;
    b.lastUsed = draws_;
    if (!fresh) return &b;
    b.file = file;
    const diesel::ModelMesh& m = file->meshes[mesh];
    std::vector<float> v = modelVertices(m, nullptr);
    glGenVertexArrays(1, &b.vao);
    glGenBuffers(1, &b.vbo);
    glGenBuffers(1, &b.ibo);
    glBindVertexArray(b.vao);
    glBindBuffer(GL_ARRAY_BUFFER, b.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(float)), v.data(), GL_STATIC_DRAW);
    const GLsizei stride = 8 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(6 * sizeof(float)));
    b.extraVbo = uploadModelExtras(m);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, b.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(m.indices.size() * sizeof(uint32_t)), m.indices.data(),
                 GL_STATIC_DRAW);
    glBindVertexArray(0);
    return &b;
}

void Renderer::drawModel(const diesel::DrawItem& d) {
    const diesel::ModelBatch& b = *d.model;
    // The target's depth buffer (fitted: Mware clears the scene's depth once a frame; here at the
    // target's first model of the frame).
    DepthBuffer& db = depthBuffers_[currentFbo_];
    if (!db.rb || db.w != currentW_ || db.h != currentH_) {
        if (!db.rb) glGenRenderbuffers(1, &db.rb);
        glBindRenderbuffer(GL_RENDERBUFFER, db.rb);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, currentW_, currentH_);
        db.w = currentW_, db.h = currentH_;
        db.cleared = 0;
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, db.rb);
    }
    if (db.cleared != modelFrame_) {
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, db.rb);
        glDepthMask(GL_TRUE);
        glClear(GL_DEPTH_BUFFER_BIT);
        db.cleared = modelFrame_;
    }
    glUseProgram(progModel_);
    auto loc = [&](const char* n) { return location(progModel_, n); };
    setModelScene(b);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glActiveTexture(GL_TEXTURE0);
    for (const auto& md : b.meshes) {
        MeshBuffers* mb = meshBuffers(md.file, md.mesh);
        if (!mb) continue;
        // A morphed draw (Mware's morph blend, done by the core) puts its vertices in the mesh's
        // buffer; the next unmorphed draw of the mesh puts the file's back.
        const bool morph = md.positions || md.normals;
        if (morph || mb->morphed) {
            std::vector<float> v = modelVertices(md.file->meshes[md.mesh], morph ? &md : nullptr);
            glBindBuffer(GL_ARRAY_BUFFER, mb->vbo);
            glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(v.size() * sizeof(float)), v.data());
            mb->morphed = morph;
        }
        glBindVertexArray(mb->vao);
        glUniformMatrix4fv(loc("uWorld"), 1, GL_FALSE, md.world.data());
        for (const auto& s : md.subsets) {
            setModelSubset(s, b);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(s.indexCount), GL_UNSIGNED_INT,
                           reinterpret_cast<void*>(static_cast<uintptr_t>(s.firstIndex) * sizeof(uint32_t)));
        }
    }
    glBlendEquation(GL_FUNC_ADD);
    glDepthMask(GL_TRUE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(prog_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
}

Renderer::Texture* Renderer::itemTexture(const diesel::DrawItem& d) {
    return d.picture ? pictureTexture(d.picture) : texture(d.texture, d.subresource ? &d.subRect : nullptr);
}

void Renderer::glyphUv(const GlyphSlot& slot, float uv[4]) {
    const float n = static_cast<float>(kAtlasSize);
    uv[0] = static_cast<float>(slot.x) / n, uv[1] = static_cast<float>(slot.y) / n;
    uv[2] = static_cast<float>(slot.x + slot.glyph->pitch) / n, uv[3] = static_cast<float>(slot.y + slot.glyph->rows) / n;
}

// How many of the list's first items something opaque after them hides whole. (Only among those that
// leave nothing behind but their pixels: a glyph takes a place in the atlas, a model a depth.)
size_t Renderer::covered(const std::vector<const diesel::DrawItem*>& list) {
    using Kind = diesel::DrawItem::Kind;
    size_t n = 0;
    for (size_t i = 0; i < list.size(); ++i) {
        const diesel::DrawItem& d = *list[i];
        if (!plainItem(d) && d.kind != Kind::Screen) break;
        bool opaque = d.kind == Kind::Color;
        if (d.kind == Kind::Texture && coversAll(d, currentW_, currentH_, true)) {
            const Texture* t = itemTexture(d);
            opaque = t && t->opaque;
        }
        if (coversAll(d, currentW_, currentH_, opaque)) n = i;
    }
    return n;
}

void Renderer::drawList(const std::vector<const diesel::DrawItem*>& list) {
    const size_t hidden = covered(list);
    for (size_t i = 0; i < hidden; ++i) usePictures(*list[i]);
    for (size_t i = hidden; i < list.size(); ++i) {
        const diesel::DrawItem& d = *list[i];
        bool textured = false, glyph = false;
        float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
        SpriteState s;
        GLuint srcTex = 0;
        int srcW = 0, srcH = 0;
        const bool drawsItself = d.kind == diesel::DrawItem::Kind::Shadow || d.kind == diesel::DrawItem::Kind::Particles ||
                                 d.kind == diesel::DrawItem::Kind::Model;
        if (drawsItself) flushQuads();
        if (d.kind == diesel::DrawItem::Kind::Shadow) {
            if (d.shadow) drawShadow(d);
            continue;
        }
        if (d.kind == diesel::DrawItem::Kind::Particles) {
            if (d.particles) drawParticles(d);
            continue;
        }
        if (d.kind == diesel::DrawItem::Kind::Model) {
            if (d.model) drawModel(d);
            continue;
        }
        if (d.kind == diesel::DrawItem::Kind::Glyph && d.glyph && d.filter.any()) {
            // A batch with texture filters (sweet pool's text colour filters): the glyph's filtered
            // picture drawn as a texture, its colour times the vertex colour.
            float uv[4];
            if (!anyAlpha(d) || offTarget(d, currentW_, currentH_)) continue;
            s.tex = filteredGlyph(d, uv);
            if (!s.tex) continue;
            u0 = uv[0], v0 = uv[1], u1 = uv[2], v1 = uv[3];
            textured = true;
        } else if (d.kind == diesel::DrawItem::Kind::Glyph) {
            if (!d.glyph) continue;
            const GlyphSlot* slot = glyphSlot(d.glyph);
            if (!slot) continue;
            s.tex = atlas_;
            float uv[4];
            glyphUv(*slot, uv);
            u0 = uv[0], v0 = uv[1], u1 = uv[2], v1 = uv[3];
            glyph = true;
        } else if (d.kind == diesel::DrawItem::Kind::Texture) {
            Texture* t = itemTexture(d);
            if (!t || t->w <= 0 || t->h <= 0) continue;
            srcTex = t->tex, srcW = t->w, srcH = t->h;
            u0 = static_cast<float>(d.srcX) / static_cast<float>(t->w);
            v0 = static_cast<float>(d.srcY) / static_cast<float>(t->h);
            u1 = static_cast<float>(d.srcX + d.srcW) / static_cast<float>(t->w);
            v1 = static_cast<float>(d.srcY + d.srcH) / static_cast<float>(t->h);
            textured = true;
        } else if (d.kind == diesel::DrawItem::Kind::Movie) {
            MovieTexture* t = movieTexture(d);
            if (!t) continue;
            srcTex = t->tex, srcW = t->w, srcH = t->h;
            u0 = static_cast<float>(d.srcX) / static_cast<float>(t->w);
            v0 = static_cast<float>(d.srcY) / static_cast<float>(t->h);
            u1 = static_cast<float>(d.srcX + d.srcW) / static_cast<float>(t->w);
            v1 = static_cast<float>(d.srcY + d.srcH) / static_cast<float>(t->h);
            textured = true;
        } else if (d.kind == diesel::DrawItem::Kind::Target) {
            auto it = targets_.find(d.renderTarget);
            if (it == targets_.end() || it->second.w <= 0) continue;
            srcTex = it->second.tex, srcW = it->second.w, srcH = it->second.h;
            u0 = static_cast<float>(d.srcX) / static_cast<float>(it->second.w);
            v0 = static_cast<float>(d.srcY) / static_cast<float>(it->second.h);
            u1 = static_cast<float>(d.srcX + d.srcW) / static_cast<float>(it->second.w);
            v1 = static_cast<float>(d.srcY + d.srcH) / static_cast<float>(it->second.h);
            textured = true;
        } else if (d.kind == diesel::DrawItem::Kind::Screen) {
            auto it = screens_.find(d.screen);
            if (it == screens_.end() || !it->second.taken) continue;
            srcTex = it->second.tex, srcW = screenW_, srcH = screenH_;
            u0 = static_cast<float>(d.srcX) / static_cast<float>(screenW_);
            v0 = static_cast<float>(d.srcY) / static_cast<float>(screenH_);
            u1 = static_cast<float>(d.srcX + d.srcW) / static_cast<float>(screenW_);
            v1 = static_cast<float>(d.srcY + d.srcH) / static_cast<float>(screenH_);
            textured = true;
        } else if (d.kind != diesel::DrawItem::Kind::Color) {
            continue;
        }
        // Nothing at alpha 0, whatever the blend (Fitted: Phantom's lip sync keeps a BLEND_MODE_DISABLE
        // colour sprite, stimg_lip_N_trans, at alpha 0 over each mouth; drawn, it would cut a hole in
        // every face that is not speaking).
        if (!anyAlpha(d)) continue;
        const bool meshed = textured && d.mesh;
        if (!meshed && offTarget(d, currentW_, currentH_)) continue;
        // (Where its mask is clear the shader drops every pixel of it.)
        const Part seen = textured && srcTex ? maskedPart(d) : Part{0, 0, currentW_, currentH_};
        if (seen[2] <= seen[0] || seen[3] <= seen[1]) continue;
        if (srcTex) {
            s.tex = srcTex;
            // (A file's or memory picture stays what it is; the others' pictures change under their names.)
            if (d.filter.any()) {
                s.tex = applyFilter(srcTex, srcW, srcH, d.filter, d.kind == diesel::DrawItem::Kind::Texture,
                                    shownPart(d, srcW, srcH, seen));
            }
        }
        s.textured = textured;
        s.glyph = glyph;
        s.sampler = d.filtering ? samplerLinear_ : samplerNearest_;
        // The texture's sampler (CSprite2D's texture bind, Mware 0x10023100, also over a filtered
        // copy): wrapping while the UV offset (+0xa0 / +0xa4) or the pair at +0x154 is non-zero
        // (+0x108 linear / +0x100 point), else clamped (+0x104 / +0xfc); linear by the filtering
        // (+0x14c). A displacement map binds the linear / clamp one after it (0x10021fad).
        if (textured && (d.uvOffsetX != 0.0f || d.uvOffsetY != 0.0f)) {
            s.sampler = d.filtering ? samplerRepeat_ : samplerRepeatNearest_;
        }
        static std::vector<Vertex> meshVerts;  // a mesh's (reused: the renderer draws on one thread)
        if (meshed) {
            const int alphaMode = d.blendMode == 8 ? 2 : d.blendMode;
            meshVertices(*d.mesh, static_cast<float>(currentW_), static_cast<float>(currentH_), d.uvOffsetX, d.uvOffsetY,
                         alphaMode >= 1 && alphaMode <= 3, meshVerts);
            if (meshVerts.empty()) continue;
        }
        Vertex v[4];
        float us[4] = {u0, u1, u0, u1}, vs[4] = {v0, v0, v1, v1};
        if (d.partUv) {
            for (size_t i = 0; i < 4; ++i) {
                us[i] = (u1 - u0) * d.uv[i][0] + u0;
                vs[i] = (v1 - v0) * d.uv[i][1] + v0;
            }
        }
        // vsSprite adds g_Offset.zw, the sprite's UV offset, to every texture coordinate: CSprite +0x5f4,
        // handed over by each vertex build (0x456400 -> the Mware sprite's slot +0xcc -> CSprite2D
        // 0x10022940: +0xa0, read into the constants by 0x10021930). The texture then wraps (above).
        if (textured) {
            for (size_t i = 0; i < 4; ++i) {
                us[i] += d.uvOffsetX;
                vs[i] += d.uvOffsetY;
            }
        }
        for (size_t i = 0; i < 4; ++i) {
            const auto& q = d.quad.corner[i];
            const auto& c = d.color[i];
            v[i] = {q[0], q[1], q[2], us[i], vs[i], c[0], c[1], c[2], c[3]};
        }
        itemState(d, s, textured || glyph);
        // Mware's CSprite2D (0x10022180) draws linear dodge (8) as add (2).
        s.mode = d.blendMode == 8 ? 2 : d.blendMode;
        // A mode that reads the picture so far needs all of it drawn, and is then drawn itself before
        // the next copy.
        const bool reads = readsTarget(s.mode);
        if (reads) {
            flushQuads();
            copyDestination(d);
        }
        if (meshed) {
            flushQuads();
            applyState(s);
            const GLint first = stream(meshVerts.data(), meshVerts.size());
            glDrawArrays(GL_TRIANGLES, first, static_cast<GLsizei>(meshVerts.size()));
        } else if (d.kind == diesel::DrawItem::Kind::Screen && seen != Part{0, 0, currentW_, currentH_}) {
            flushQuads();
            glScissor(seen[0], seen[1], seen[2] - seen[0], seen[3] - seen[1]);
            glEnable(GL_SCISSOR_TEST);
            addQuad(s, v);
            flushQuads();
            glDisable(GL_SCISSOR_TEST);
        } else {
            addQuad(s, v);
            if (reads) flushQuads();
        }
    }
    flushQuads();
}

std::array<float, 4> Renderer::viewport(int width, int height) const {
    float fw = static_cast<float>(width), fh = static_cast<float>(height);
    float aspect = static_cast<float>(screenW_) / static_cast<float>(screenH_);
    float w = fw, h = fh;
    if (fh <= 0.0f || fw <= 0.0f) return {0, 0, 0, 0};
    if (fw / fh > aspect) w = fh * aspect;
    else h = fw / aspect;
    return {(fw - w) * 0.5f, (fh - h) * 0.5f, w, h};
}

void Renderer::present(int width, int height, GLuint target) {
    if (!showDisplay_) drawWaiting();
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, width, height);
    glDisable(GL_BLEND);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (width <= 0 || height <= 0) return;
    auto vp = viewport(width, height);
    float w = vp[2] / static_cast<float>(width), h = vp[3] / static_cast<float>(height);
    // Back buffer row 0 is the top of the picture: the top of the screen.
    Vertex v[4] = {};
    const float xs[4] = {-w, w, -w, w}, ys[4] = {h, h, -h, -h}, us[4] = {0, 1, 0, 1}, vs[4] = {0, 0, 1, 1};
    for (int i = 0; i < 4; ++i) v[i].x = xs[i], v[i].y = ys[i], v[i].w = 1, v[i].u = us[i], v[i].v = vs[i];
    glUseProgram(progPresent_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, showDisplay_ ? displayTex_ : backTex_);
    glBindSampler(0, samplerLinear_);
    drawQuads(v, 1);
    glBindSampler(0, 0);
    glBindVertexArray(0);
}

// ---- Smooth motion (presentation only) ------------------------------------------------------

void Renderer::tick() {
    ++draws_;
    if (movies_) movies_->endFrame();
    if (draws_ % 60 == 0) releaseIdle();
}

// ---- A frame drawn only when needed ----

namespace {

// Whether the frame takes that capture before anything in it can show the one before.
bool takesFirst(const std::vector<diesel::DrawItem>& items, uint32_t screen) {
    bool taken = false;
    for (const auto& d : items) {
        if (d.kind != diesel::DrawItem::Kind::Screen || d.screen != screen) continue;
        if (d.target != 0) return false;  // (a target is drawn before the screen, or in its midst)
        if (d.capture) taken = true;
        else if (!taken) return false;
    }
    return taken;
}

}  // namespace

bool Renderer::canWait(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets) const {
    for (const auto& d : items) {
        if (d.takeLastFrame) return false;
        if (d.kind != diesel::DrawItem::Kind::Screen || !d.screen || d.capture) continue;
        if (d.screenPicture) {  // one from a save, put in by captureScreens
            // (And not when the frame before has yet to take over that capture: its picture would stay in.)
            if (waiting_.on && takes(waiting_.items, d.screen)) return false;
            auto it = screens_.find(d.screen);
            if (it == screens_.end() || it->second.picture != d.screenPicture.get()) return false;
        }
    }
    for (const auto& t : targets) {
        // (Drawn afresh and not cleared by a request: what drawBetween draws again. The others it shows
        // as the frame drew them.)
        const bool untouched = !t.draw && !t.clear && !t.copyFrom;
        if (!untouched && (t.clear || !drawnAfresh(t))) return false;
    }
    return targetsInOrder(items, targets);
}

void Renderer::take(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets) {
    if (!canWait(items, targets)) {
        draw(items, targets);
        return;
    }
    leaveWaiting(items, targets);
    settleTargets(items, targets);
    ++draws_;
    showDisplay_ = false;
    // The pictures it shows from earlier frames stay in use, and its targets are there, as draw() has them.
    for (const auto& d : items) {
        if (d.kind == diesel::DrawItem::Kind::Screen && d.screen) screenTexture(d);
    }
    for (const auto& t : targets) {
        if (t.width > 0 && t.height > 0) targetTexture(t);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    waiting_.on = true;
    waiting_.items = items;  // (into the last one's memory)
    waiting_.targets = targets;
    if (movies_) movies_->endFrame();
    if (draws_ % 60 == 0) releaseIdle();
}

void Renderer::drawWaiting() {
    if (!waiting_.on) return;
    waiting_.on = false;
    late_ = true;
    draw(waiting_.items, waiting_.targets);
    late_ = false;
}

void Renderer::leaveWaiting(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets) {
    if (!waiting_.on) return;
    bool needed = std::any_of(items.begin(), items.end(), [](const auto& d) { return d.takeLastFrame; });
    // A target it would have drawn keeps that picture unless the new frame draws it afresh, before reading it.
    for (const auto& w : waiting_.targets) {
        if (needed) break;
        if (!w.draw) continue;
        auto t = std::find_if(targets.begin(), targets.end(), [&](const auto& x) { return x.id == w.id; });
        needed = t == targets.end() || !drawnAfresh(*t);
    }
    // A capture it would have taken is kept too, unless the new frame takes that one before showing it.
    for (const auto& d : waiting_.items) {
        if (needed) break;
        needed = d.kind == diesel::DrawItem::Kind::Screen && d.capture && d.screen && d.target == 0 && !takesFirst(items, d.screen);
    }
    if (needed || !targetsInOrder(items, targets)) drawWaiting();
    waiting_.on = false;
}

void Renderer::drawBetween(const std::vector<diesel::DrawItem>& from, const std::vector<diesel::RenderTarget>& targets,
                           const std::vector<diesel::DrawItem>& to, float f) {
    std::vector<bool> moved;
    const std::vector<diesel::DrawItem> mixed = diesel::mixItems(from, to, std::clamp(f, 0.0f, 1.0f), moved);
    if (std::find(moved.begin(), moved.end(), true) == moved.end()) {
        showDrawn();  // the frame's own picture
        return;
    }
    retake_ = diesel::capturesToRetake(mixed);
    // A capture of the frame's that this picture cannot take again, but shows, is the frame's own.
    if (waiting_.on && std::any_of(mixed.begin(), mixed.end(), [&](const auto& d) {
            return d.kind == diesel::DrawItem::Kind::Screen && d.screen && anyAlpha(d) && !retake_.count(d.screen) &&
                   takes(waiting_.items, d.screen);
        })) {
        drawWaiting();
    }
    // (While the frame itself is not drawn, a target in which nothing moved has no picture to show either.)
    redraw_ = waiting_.on ? diesel::redrawableTargets(mixed, targets) : diesel::targetsToRedraw(mixed, targets, moved);
    if (waiting_.on && std::any_of(targets.begin(), targets.end(), [&](const auto& t) { return t.draw && !redraw_.count(t.id); })) {
        drawWaiting();
        redraw_ = diesel::targetsToRedraw(mixed, targets, moved);
    }
    if (!putOff_.targets.empty()) {
        const std::set<uint32_t> seen = seenTargets(mixed, targets);
        if (std::any_of(putOff_.targets.begin(), putOff_.targets.end(),
                        [&](const auto& t) { return seen.count(t.id) && !redraw_.count(t.id); })) {
            settleTargets();
        }
    }
    std::set<uint32_t> screens;
    for (const auto& d : mixed) {
        if (d.kind == diesel::DrawItem::Kind::Screen && d.screen) screens.insert(d.screen);
    }
    // The copies of targets and captures that are gone are let go.
    std::set<uint32_t> ids;
    for (const auto& t : targets) ids.insert(t.id);
    for (auto it = displayTargets_.begin(); it != displayTargets_.end();) {
        if (ids.count(it->first)) {
            ++it;
            continue;
        }
        if (it->second.tex) glDeleteTextures(1, &it->second.tex);
        if (it->second.fbo) glDeleteFramebuffers(1, &it->second.fbo);
        it = displayTargets_.erase(it);
    }
    for (auto it = displayScreens_.begin(); it != displayScreens_.end();) {
        if (screens.count(it->first)) {
            ++it;
            continue;
        }
        if (it->second.tex) glDeleteTextures(1, &it->second.tex);
        it = displayScreens_.erase(it);
    }
    if (!displayTex_) {
        glGenTextures(1, &displayTex_);
        glBindTexture(GL_TEXTURE_2D, displayTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, screenW_, screenH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &displayFbo_);
        glBindFramebuffer(GL_FRAMEBUFFER, displayFbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, displayTex_, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    auto swapCopies = [&]() {
        for (uint32_t id : redraw_) std::swap(targets_[id], displayTargets_[id]);
        for (uint32_t id : retake_) std::swap(screens_[id], displayScreens_[id]);
        std::swap(backTex_, displayTex_);
        std::swap(backFbo_, displayFbo_);
    };
    swapCopies();
    display_ = true;
    draw(mixed, targets);
    display_ = false;
    swapCopies();
    showDisplay_ = true;
}

}  // namespace nyan::render::dieselr
