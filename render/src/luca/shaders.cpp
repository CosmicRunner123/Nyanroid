#include "shaders.hpp"

namespace nyan::luca {
namespace {

constexpr const char* kConstants = R"(#version 300 es
precision highp float;
precision highp int;
layout(std140) uniform Constants {
    vec4 g_wvp2d[4];
    vec4 g_wvp3d[4];
    vec4 g_mask_width;
    vec4 g_sepia_color;
    vec4 g_sepia_offset;
    vec4 g_sepia_gamma;
};
)";

// All vertex programs of the exe are this one with other inputs: position times a matrix, everything else handed on.
// Direct3D's clip space has z from 0 to w and y up. Targets keep their top row first (texture row 0), so y is turned here.
constexpr const char* kVertexMain = R"(
out vec2 uv0;
out vec2 uv1;
out vec4 col0;
out vec4 col1;
out vec4 col2;
void main() {
    vec4 p = vec4(position, 1.0);
    vec4 o = vec4(dot(p, MATRIX[0]), dot(p, MATRIX[1]), dot(p, MATRIX[2]), dot(p, MATRIX[3]));
    gl_Position = vec4(o.x, -o.y, o.z * 2.0 - o.w, o.w);
    uv0 = UV0;
    uv1 = UV1;
    col0 = color0;
    col1 = COLOR1;
    col2 = COLOR2;
}
)";

constexpr const char* kPixelHead = R"(
uniform highp sampler2D t0;
uniform highp sampler2D t1;
uniform highp sampler2D t2;
in vec2 uv0;
in vec2 uv1;
in vec4 col0;
in vec4 col1;
in vec4 col2;
out vec4 o0;

// "ld" from slot 2: a palette or a tone curve, 256 x 1. Outside of it everything is 0.
vec4 load(int i) { return i >= 0 && i < textureSize(t2, 0).x ? texelFetch(t2, ivec2(i, 0), 0) : vec4(0.0); }
)";

// The colour a palette picture means: its alpha is the index. LITBUS_WIN32.exe doesn't round the product; 8 bits / 255 * 255
// gives back the whole number in single precision for every one of them, but not every GPU divides that well, so half of the
// smallest step of a filtered value is added there.
std::string paletteIndex(DrawRules::Shaders shaders) {
    return shaders == DrawRules::Shaders::LittleBusters ? "\nint paletteIndex(float a) { return int(a * 255.0 + 0.001953125); }\n"
                                                        : "\nint paletteIndex(float a) { return int(roundEven(a * 255.0)); }\n";
}
std::string paletteFunctions(DrawRules::Shaders shaders) {
    return paletteIndex(shaders) + "vec4 paletteColor() { return load(paletteIndex(texture(t0, uv0).a)); }\n";
}

// Mixing with the second colour (col2, its alpha is the amount), then with the sepia colour (col1.a is the amount).
constexpr const char* kLevels = R"(
vec3 secondColor(vec3 c) { return (col2.rgb - c) * col2.a + c; }
float luma(vec3 c) { return c.b * 0.114 + (c.g * 0.587000012 + c.r * 0.298999995); }
vec3 sepiaMix(vec3 c) {
    vec3 s = luma(c) * g_sepia_color.rgb + g_sepia_offset.rgb;
    return (s - c) * col1.a + c;
}
// The same with a gamma curve, exp2(log2(s) * gamma). Below 0 there is no logarithm: the exe's result is "not a number"
// whatever the amount, which a target stores as 0.
vec3 sepiaMixGamma(vec3 c) {
    vec3 s = luma(c) * g_sepia_color.rgb + g_sepia_offset.rgb;
    vec3 power = exp2(log2(max(s, vec3(1.0e-37))) * g_sepia_gamma.rgb);
    power = mix(power, vec3(0.0), lessThanEqual(s, vec3(0.0)));
    return mix((power - c) * col1.a + c, vec3(0.0), lessThan(s, vec3(0.0)));
}
)";

// Saturation: col1.r is the amount, 0.5 leaves the colour as it is (0x80 / 255 is a little more than that).
constexpr const char* kSaturation = R"(
vec3 saturation(vec3 c) {
    float s = col1.x;
    vec3 own = (-s * 2.0 + 1.0) * vec3(0.308600008, 0.609399974, 0.0820000023) + (s + s);
    vec3 other = s * vec3(-0.617200017, -1.21879995, -0.164000005) + vec3(0.308600008, 0.609399974, 0.0820000023);
    return vec3(dot(c, vec3(own.x, other.y, other.z)), dot(c, vec3(other.x, own.y, other.z)), dot(c, vec3(other.x, other.y, own.z)));
}
)";

// A tone curve: every channel is its own index.
constexpr const char* kTone = R"(
vec3 toneCurve(vec3 c) {
    ivec3 i = ivec3(c * 255.0);
    return vec3(load(i.x).x, load(i.y).y, load(i.z).z);
}
)";

// The movies' colours: a texel holds Y, U, V. The black level and the scale differ (CARTAGRA.exe and SummerPocketsRB.exe; all others).
std::string yuvFunctions(DrawRules::Shaders shaders) {
    bool kanon = shaders != DrawRules::Shaders::Cartagra && shaders != DrawRules::Shaders::SummerPockets;
    std::string text = kanon ? "\nconst float kBlack = 0.0625;\nconst float kScale = 1.16439998;\n"
                             : "\nconst float kBlack = 0.064000003;\nconst float kScale = 1.1674;\n";
    return text + R"(
vec3 yuvColor(vec2 uv) {
    vec3 t = texture(t0, uv).xyz + vec3(-kBlack, -0.5, -0.5);
    return vec3(dot(vec2(kScale, 1.79270005), t.xz), dot(vec3(kScale, -0.213300005, -0.532899976), t), dot(vec2(kScale, 2.11240005), t.xy));
}
float yuvRed(vec2 uv) {
    vec4 t = texture(t0, uv);
    return dot(vec2(kScale, 1.79270005), t.xz + vec2(-kBlack, -0.5));
}
)";
}

// The wipe masks' threshold from the vertex alpha: g_mask_width is how steep the edge is.
// Kanon.exe and LOOPERS.exe have a fixed one. MASK is the channel of the rule picture that counts, REV_WIDTH how steep
// maskRev1 is, which looks at g_mask_width only in LOOPERS.exe.
std::string maskFunctions(DrawRules::Shaders shaders) {
    if (shaders == DrawRules::Shaders::Loopers)
        return "\n#define RULE t1\n#define MASK x\n#define REV_WIDTH(v) ((v) * g_mask_width.x)\n"
               "float threshold() { return col0.a * 1.5 + -0.5; }\n";
    const std::string channel = std::string(shaders == DrawRules::Shaders::LittleBusters ? "\n#define RULE t2" : "\n#define RULE t1") +
                                "\n#define MASK a\n#define REV_WIDTH(v) ((v) + (v))\n";
    if (shaders == DrawRules::Shaders::Kanon || shaders == DrawRules::Shaders::LittleBusters) return channel + "float threshold() { return col0.a * 1.5 + -0.5; }\n";
    return channel + "float threshold() {\n    float w = 1.0 / g_mask_width.x;\n    return (w + 1.0) * col0.a - w;\n}\n";
}

constexpr const char* kSmooth = R"(
float smoothEdge(float a) { return -cos(a * 3.14159012) * 0.5 + 0.5; }
)";

// lb_map3d_vs, LITBUS_WIN32.exe only: farther than 70 it gets darker, all black at 420.
constexpr const char* kMapVertex = R"(
layout(std140) uniform Light {
    vec4 wvp[4];
    vec4 world[4];
    vec4 light;
};
layout(location = 0) in vec3 position;
layout(location = 1) in vec2 texcoord0;
layout(location = 3) in vec4 color0;
layout(location = 6) in vec3 normal;
out vec2 uv0;
out vec2 uv1;
out vec4 col0;
out vec4 col1;
out vec4 col2;
void main() {
    vec4 p = vec4(position, 1.0);
    vec4 o = vec4(dot(p, wvp[0]), dot(p, wvp[1]), dot(p, wvp[2]), dot(p, wvp[3]));
    float fog = -(sqrt(dot(o.xyz, o.xyz)) + -70.0) * 0.00285714283 + 1.0;
    vec3 n = vec3(dot(normal, world[0].xyz), dot(normal, world[1].xyz), dot(normal, world[2].xyz));
    n = inversesqrt(dot(n, n)) * n;
    float lit = dot(n, light.xyz) * 0.400000006 + 0.600000024;
    gl_Position = vec4(o.x, -o.y, o.z * 2.0 - o.w, o.w);
    uv0 = texcoord0;
    uv1 = vec2(0.0);
    col0 = vec4(vec3(fog * lit), 1.0) * color0;
    col1 = col2 = vec4(0.0);
}
)";

std::string pixelMain(const char* body) { return std::string("\nvoid main() {\n") + body + "}\n"; }

}  // namespace

std::string vertexShaderSource(VertexProgram program, bool is3D) {
    // fill_vs; texture2D_vs, texture3D_vs; texture2D_colorlevel_vs, texture3D_colorlevel_vs; texture2D_sepia_vs,
    // texture3D_sepia_vs; alphamask_vs, alphamask3d_vs; mask_vs
    std::string text = kConstants;
    if (program == VertexProgram::Map) return text + kMapVertex;
    text += "layout(location = 0) in vec3 position;\nlayout(location = 3) in vec4 color0;\n";
    bool uv0 = program != VertexProgram::Fill;
    bool uv1 = program == VertexProgram::AlphaMask || program == VertexProgram::Mask;
    bool color1 = program == VertexProgram::ColorLevel || program == VertexProgram::Sepia || program == VertexProgram::AlphaMask;
    bool color2 = program == VertexProgram::Sepia || program == VertexProgram::AlphaMask;
    text += uv0 ? "layout(location = 1) in vec2 texcoord0;\n#define UV0 texcoord0\n" : "#define UV0 vec2(0.0)\n";
    text += uv1 ? "layout(location = 2) in vec2 texcoord1;\n#define UV1 texcoord1\n" : "#define UV1 vec2(0.0)\n";
    text += color1 ? "layout(location = 4) in vec4 color1;\n#define COLOR1 color1\n" : "#define COLOR1 vec4(0.0)\n";
    text += color2 ? "layout(location = 5) in vec4 color2;\n#define COLOR2 color2\n" : "#define COLOR2 vec4(0.0)\n";
    text += is3D ? "#define MATRIX g_wvp3d\n" : "#define MATRIX g_wvp2d\n";
    return text + kVertexMain;
}

std::string pixelShaderSource(PixelProgram program, DrawRules::Shaders shaders) {
    std::string head = std::string(kConstants) + kPixelHead;
    switch (program) {
        // texture_N_noalpha_ps
        case PixelProgram::NoAlpha:
            return head + pixelMain("    o0 = vec4(texture(t0, uv0).rgb, 1.0) * col0;\n");
        // texture_N_ps
        case PixelProgram::Plain:
            return head + pixelMain("    o0 = texture(t0, uv0) * col0;\n");
        // texture_N_colorlevel_ps, texture_2_colorlevel_screen_ps
        case PixelProgram::ColorLevel:
            return head + pixelMain(R"(    vec4 t = texture(t0, uv0);
    vec3 d = -t.rgb * col0.rgb + col1.rgb;
    vec4 c = t * col0;
    o0 = vec4(d * col1.a + c.rgb, c.a);
)");
        // texture_0_, texture_1_, texture_3_colorlevel_screen_ps
        case PixelProgram::ColorLevelScreen:  // LOOPERS.exe: the same as without "screen"
            if (shaders == DrawRules::Shaders::Loopers) return pixelShaderSource(PixelProgram::ColorLevel, shaders);
            return head + pixelMain(R"(    vec4 t = texture(t0, uv0);
    vec3 d = -t.rgb * col0.rgb + col1.rgb;
    vec4 c = t * col0;
    o0 = vec4((d * col1.a + c.rgb) * c.a, c.a);
)");
        // mask1_ps (another threshold in Kanon.exe)
        case PixelProgram::Mask1:
            return head + maskFunctions(shaders) + pixelMain(R"(    float a = clamp((texture(t1, uv1).MASK - threshold()) * g_mask_width.x, 0.0, 1.0);
    o0 = vec4(texture(t0, uv0).rgb, a);
)");
        // mask2_ps (another threshold in Kanon.exe)
        case PixelProgram::Mask2:
            return head + maskFunctions(shaders) + kSmooth + pixelMain(R"(    float a = clamp((texture(t1, uv1).MASK - threshold()) * g_mask_width.x, 0.0, 1.0);
    o0 = vec4(texture(t0, uv0).rgb, smoothEdge(a));
)");
        // mask3_ps. LITBUS_WIN32.exe reads the rule picture from slot 2, where 0x4eb7a0 puts nothing: the picture is gone.
        case PixelProgram::Mask3:
            return head + maskFunctions(shaders) + pixelMain(R"(    float a = col0.a >= texture(RULE, uv1).MASK ? 0.0 : 1.0;
    o0 = vec4(texture(t0, uv0).rgb * col0.rgb, a);
)");
        // maskRev1_ps (another threshold in Kanon.exe). The steepness is 2 here whatever g_mask_width says, but in
        // LOOPERS.exe.
        case PixelProgram::MaskRev1:
            return head + maskFunctions(shaders) + pixelMain(R"(    float x = (1.0 - texture(t1, uv1).MASK) - threshold();
    o0 = vec4(texture(t0, uv0).rgb, clamp(REV_WIDTH(x), 0.0, 1.0));
)");
        // maskRev2_ps (another threshold in Kanon.exe)
        case PixelProgram::MaskRev2:
            return head + maskFunctions(shaders) + kSmooth + pixelMain(R"(    float x = (1.0 - texture(t1, uv1).MASK) - threshold();
    o0 = vec4(texture(t0, uv0).rgb, smoothEdge(clamp(x + x, 0.0, 1.0)));
)");
        // maskRev3_ps (slot 2 as well)
        case PixelProgram::MaskRev3:
            return head + maskFunctions(shaders) + pixelMain(R"(    float a = col0.a >= 1.0 - texture(RULE, uv1).MASK ? 0.0 : 1.0;
    o0 = vec4(texture(t0, uv0).rgb * col0.rgb, a);
)");
        // texture_N_alphamask_ps
        case PixelProgram::AlphaMask:
            // LITBUS_WIN32.exe's alphamask_ps, one for all samplers, takes neither colour nor alpha of the corners.
            if (shaders == DrawRules::Shaders::LittleBusters)
                return head + pixelMain("    vec4 t = texture(t0, uv0);\n    o0 = vec4(t.rgb, texture(t1, uv1).a * t.a);\n");
            return head + kLevels + pixelMain(R"(    vec4 t = texture(t0, uv0);
    vec3 c = sepiaMix(secondColor(t.rgb));
    o0 = vec4(c, t.a * texture(t1, uv1).a) * col0;
)");
        // texture_N_alphamask2_ps
        case PixelProgram::AlphaMask2:
            return head + kLevels + pixelMain(R"(    vec4 t = texture(t0, uv0);
    vec3 c = sepiaMix(secondColor(t.rgb));
    o0 = vec4(c, t.a * texture(t1, uv1).x) * col0;
)");
        // texture_N_alphamask_tone_ps
        case PixelProgram::AlphaMaskTone:
            return head + kLevels + kSaturation + kTone + pixelMain(R"(    vec4 t = texture(t0, uv0);
    vec3 c = sepiaMix(secondColor(toneCurve(saturation(t.rgb))));
    o0 = vec4(c, texture(t1, uv1).a * t.a) * col0;
)");
        // texture_0_, texture_2_, texture_3_alphamask0r_ps
        case PixelProgram::AlphaMask0r:
            return head + kLevels + pixelMain("    vec3 c = sepiaMix(secondColor(texture(t0, uv0).rgb));\n    o0 = vec4(c, texture(t1, uv1).x) * col0;\n");
        // texture_0_, texture_2_, texture_3_alphamask0a_ps
        case PixelProgram::AlphaMask0a:
            return head + kLevels + pixelMain("    vec3 c = sepiaMix(secondColor(texture(t0, uv0).rgb));\n    o0 = vec4(c, texture(t1, uv1).a) * col0;\n");
        // texture_1_alphamask0r_ps: from slot 2
        case PixelProgram::AlphaMask0rSlot2:
            return head + kLevels + pixelMain("    vec3 c = sepiaMix(secondColor(texture(t0, uv0).rgb));\n    o0 = vec4(c, texture(t2, uv1).x) * col0;\n");
        // texture_1_alphamask0a_ps: from slot 2
        case PixelProgram::AlphaMask0aSlot2:
            return head + kLevels + pixelMain("    vec3 c = sepiaMix(secondColor(texture(t0, uv0).rgb));\n    o0 = vec4(c, texture(t2, uv1).a) * col0;\n");
        // texture_N_yuv_ps (another black level and scale in Kanon.exe)
        case PixelProgram::Yuv:
            return head + yuvFunctions(shaders) + pixelMain("    o0 = vec4(yuvColor(uv0), 1.0) * col0;\n");
        // texture_N_tone_ps
        case PixelProgram::Tone:
            return head + kTone + pixelMain("    vec4 t = texture(t0, uv0);\n    o0 = vec4(toneCurve(t.rgb), t.a) * col0;\n");
        // texture_N_screen_ps
        case PixelProgram::Screen:
            return head + pixelMain("    vec4 c = texture(t0, uv0) * col0;\n    o0 = vec4(c.rgb * c.a, c.a);\n");
        // texture_N_sepia_ps
        case PixelProgram::Sepia:
            return head + kLevels + kSaturation + pixelMain(R"(    vec4 t = texture(t0, uv0);
    o0 = vec4(sepiaMixGamma(secondColor(saturation(t.rgb))), t.a) * col0;
)");
        // texture_N_sepia_screen_ps
        case PixelProgram::SepiaScreen:
            return head + kLevels + kSaturation + pixelMain(R"(    vec4 t = texture(t0, uv0);
    vec4 c = vec4(sepiaMixGamma(secondColor(saturation(t.rgb))), t.a) * col0;
    o0 = vec4(c.rgb * c.a, c.a);
)");
        // texture_N_tone_sepia_ps
        case PixelProgram::ToneSepia:
            return head + kLevels + kSaturation + kTone + pixelMain(R"(    vec4 t = texture(t0, uv0);
    o0 = vec4(sepiaMixGamma(secondColor(toneCurve(saturation(t.rgb)))), t.a) * col0;
)");
        // texture_N_tone_sepia_screen_ps
        case PixelProgram::ToneSepiaScreen:
            return head + kLevels + kSaturation + kTone + pixelMain(R"(    vec4 t = texture(t0, uv0);
    vec4 c = vec4(sepiaMixGamma(secondColor(toneCurve(saturation(t.rgb)))), t.a) * col0;
    o0 = vec4(c.rgb * c.a, c.a);
)");
        // texture_N_palette_noalpha_ps: it samples the palette, not the picture
        case PixelProgram::PaletteNoAlpha:
            return head + paletteIndex(shaders) + pixelMain("    vec4 p = load(paletteIndex(texture(t2, uv0).a));\n    o0 = vec4(p.rgb, 1.0) * col0;\n");
        // texture_N_palette_ps
        case PixelProgram::Palette:
            return head + paletteFunctions(shaders) + pixelMain("    o0 = paletteColor() * col0;\n");
        // texture_N_palette_colorlevel_ps
        case PixelProgram::PaletteColorLevel:
            return head + paletteFunctions(shaders) + pixelMain(R"(    vec4 t = paletteColor();
    vec3 d = -t.rgb * col0.rgb + col1.rgb;
    vec4 c = t * col0;
    o0 = vec4(d * col1.a + c.rgb, c.a);
)");
        // texture_N_palette_colorlevel_screen_ps
        case PixelProgram::PaletteColorLevelScreen:
            if (shaders == DrawRules::Shaders::Loopers) return pixelShaderSource(PixelProgram::PaletteColorLevel, shaders);
            return head + paletteFunctions(shaders) + pixelMain(R"(    vec4 t = paletteColor();
    vec3 d = -t.rgb * col0.rgb + col1.rgb;
    vec4 c = t * col0;
    o0 = vec4((d * col1.a + c.rgb) * c.a, c.a);
)");
        // texture_N_palette_screen_ps
        case PixelProgram::PaletteScreen:
            return head + paletteFunctions(shaders) + pixelMain("    vec4 c = paletteColor() * col0;\n    o0 = vec4(c.rgb * c.a, c.a);\n");
        // texture_N_palette_sepia_ps: no saturation here
        case PixelProgram::PaletteSepia:
            return head + paletteFunctions(shaders) + kLevels + pixelMain("    vec4 t = paletteColor();\n    o0 = vec4(sepiaMixGamma(secondColor(t.rgb)), t.a) * col0;\n");
        // fill_ps
        case PixelProgram::Fill:
            return head + pixelMain("    o0 = col0;\n");
        // fill_alphamask_ps
        case PixelProgram::FillAlphaMask:
            return head + pixelMain("    o0 = vec4(col0.rgb, texture(t0, uv0).a * col0.a);\n");
        // lb_map3d_ps
        case PixelProgram::Map:
            return head + pixelMain("    o0 = texture(t0, uv0) * col0;\n");
        // yuvtoalpha_ps: a movie with its alpha in the left half and its colours in the right one. CARTAGRA.exe takes the
        // alpha half's Y as it is; the two others turn it into a colour first.
        case PixelProgram::YuvToAlpha:
            return head + yuvFunctions(shaders) +
                   pixelMain(shaders == DrawRules::Shaders::Cartagra
                                 ? "    float a = texture(t0, uv0).x;\n    o0 = vec4(yuvColor(uv0 + vec2(0.5, 0.0)), a) * col0;\n"
                                 : "    float a = yuvRed(uv0);\n    o0 = vec4(yuvColor(uv0 + vec2(0.5, 0.0)), a) * col0;\n");
        // yuvtoalpha_v_ps: the same with the alpha in the upper half (one form in all three exes, but for the constants)
        case PixelProgram::YuvToAlphaV:
            return head + yuvFunctions(shaders) + pixelMain("    float a = yuvRed(uv0);\n    o0 = vec4(yuvColor(uv0 + vec2(0.0, 0.5)), a) * col0;\n");
    }
    return head + pixelMain("    o0 = vec4(0.0);\n");
}

}  // namespace nyan::luca
