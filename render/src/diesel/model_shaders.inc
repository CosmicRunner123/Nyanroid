// Tokyo Necro's models (included by renderer.cpp): Mware.dll's scene effect (RCDATA 106, D3DX
// fx_2_0) as GLSL. Lit subsets draw with Technique_FullsetShading_Substance (vsFullsetShading_-
// SubstanceArray[0], the pass's ps_3_0 and its preshader); the point lights are what
// Technique_FullsetShading_SceneDegree_Light (psFullsetShading_SceneDegree_LightArray[n]) adds into
// the light buffer the main pixel shader reads at its own pixel, done here in the same pixel.
// Morphing and skinning (the vertex shader's b0 / b1 branches) are done before the draw; the shadow
// map (g_ShadowEffect, b6) and the cube reflection map (b3) are not drawn.
const char* kModelVs = R"(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec4 aColor;
layout(location = 4) in vec3 aTangent;
layout(location = 5) in vec3 aBinormal;
uniform mat4 uWorld;
uniform mat4 uViewProj;
uniform vec3 uEye;
uniform vec3 uLight;            // g_vLight
uniform vec2 uUvOffset;         // g_DiffuseMap_TexcoordOffset (c210)
uniform vec2 uSpecUvOffset;     // g_SpecularMap_TexcoordOffset (c211)
uniform vec2 uNormalUvOffset;   // g_NormalMap_TexcoordOffset (c213)
uniform float uNormalEnabled;   // g_NormalMap_Enabled
out vec4 vColor;
out vec4 vUv;     // diffuse map xy, specular map zw
out vec2 vUvN;    // normal map
out vec3 vN;
out vec3 vV;
out vec3 vVt;     // the eye in tangent space
out vec3 vLt;     // g_vLight in tangent space
out vec3 vWorld;
out vec3 vT;
out vec3 vB;
vec3 nrm(vec3 v) { float l = dot(v, v); return l > 0.0 ? v * inversesqrt(l) : vec3(0.0); }
void main() {
    vec4 w = uWorld * vec4(aPos, 1.0);
    vec4 c = uViewProj * w;
    // D3D's clip space (z 0..w) to GL's; the back buffer's rows run from the top.
    gl_Position = vec4(c.x, -c.y, c.z * 2.0 - c.w, c.w);
    vColor = aColor;
    vUv = vec4(aUv + uUvOffset, aUv + uSpecUvOffset);
    vUvN = aUv + uNormalUvOffset;
    vec3 n = nrm(mat3(uWorld) * aNormal);
    vec3 v = nrm(uEye - w.xyz);
    vec3 t = nrm(mat3(uWorld) * aTangent);
    vec3 b = nrm(mat3(uWorld) * aBinormal);
    vN = n;
    vV = v;
    vVt = vec3(dot(v, t), dot(v, b), dot(v, n)) * uNormalEnabled;
    vLt = vec3(dot(uLight, t), dot(uLight, b), dot(uLight, n)) * uNormalEnabled;
    vWorld = w.xyz;
    vT = t * uNormalEnabled;
    vB = b * uNormalEnabled;
}
)";
const char* kModelFs = R"(#version 300 es
precision highp float;
in vec4 vColor;
in vec4 vUv;
in vec2 vUvN;
in vec3 vN;
in vec3 vV;
in vec3 vVt;
in vec3 vLt;
in vec3 vWorld;
in vec3 vT;
in vec3 vB;
uniform sampler2D uTex;        // Sampler_DiffuseMap
uniform sampler2D uMultiTex;   // Sampler_MultiDiffuseMap
uniform sampler2D uSpecTex;    // Sampler_SpecularMap
uniform sampler2D uNormalTex;  // Sampler_NormalMap
uniform sampler2D uSphereTex;  // Sampler_SphereReflectionMap
uniform sampler2D uToonTex;    // Sampler_ToonDiffuseMap
uniform bool uTextured;
uniform bool uLit;
uniform bool uMulti, uSpecMap, uNormalMap, uSphere, uToon;
uniform float uNormalEnabled;
uniform vec4 uDiffuse;         // g_DiffuseColor_Color
uniform vec3 uAmbient;         // g_AmbientColor_Color
uniform vec3 uEmissive;        // g_EmissiveColor_Color
uniform vec3 uSpecular;        // g_SpecularColor_Color
uniform float uDiffusion;      // g_SpecularColor_Diffusion
uniform float uSharpness;      // g_SpecularColor_Sharpness
uniform float uMultiPower;
uniform float uReflectionPower;
uniform bool uHemisphere;
uniform vec3 uHemisphereUp;
uniform float uHemispherePower;
uniform vec3 uSky, uGround;
uniform bool uRim;
uniform vec3 uRimColor;
uniform float uRimPower, uRimEffective;
uniform vec3 uLight;           // g_vLight
uniform vec3 uLightColor;      // g_LightColor
uniform int uPointCount;       // g_NumPointLight
uniform vec3 uPointPos[16];
uniform vec3 uPointColor[16];
uniform vec4 uPointShape[16];  // power, near / size, far / size^2, the spot's limit
uniform vec3 uSpotDir[16];
uniform bool uAlphaTest;
uniform float uAlphaRef;       // g_AlphaBoundary
uniform bool uFog;
uniform vec3 uFogColor;
uniform vec2 uFogRange;
uniform vec3 uEye;
out vec4 oColor;
// D3D9's pow: 1 for a zero exponent, 0 for a zero base.
float dpow(float b, float e) { return e == 0.0 ? 1.0 : (b <= 0.0 ? 0.0 : pow(b, e)); }
void main() {
    vec4 tex = uTextured ? texture(uTex, vUv.xy) : vec4(1.0);
    if (!uLit) {
        // Sprites and lines in 3D: the colour as it is.
        vec4 base = uDiffuse * tex;
        if (uAlphaTest && base.a < uAlphaRef) discard;
        vec3 rgb = base.rgb;
        if (uFog) {
            float f = clamp((uFogRange.y - length(vWorld - uEye)) / max(uFogRange.y - uFogRange.x, 1e-4), 0.0, 1.0);
            rgb = mix(uFogColor, rgb, f);
        }
        oColor = vec4(rgb, base.a);
        return;
    }
    float face = gl_FrontFacing ? 1.0 : -1.0;
    if (uAlphaTest && tex.a * uDiffuse.a * vColor.a - uAlphaRef < 0.0) discard;
    vec3 t = tex.rgb;
    if (uMulti) t = mix(t, texture(uMultiTex, vUv.xy).rgb, uMultiPower);
    vec4 col3 = uDiffuse * vColor;
    vec4 base = vec4(t, tex.a) * col3;
    vec3 nmap = uNormalMap ? texture(uNormalTex, vUvN).rgb * 2.0 - 1.0 : vec3(0.0);
    vec3 rgb = base.rgb;
    if (uSphere) {
        vec3 np = vec3(vN.xy, 1.0);
        vec3 r = vV - 2.0 * dot(vV, np) * np;
        float m = 2.0 * sqrt(r.x * r.x + r.y * r.y + (r.z + 1.0) * (r.z + 1.0));
        vec3 s = texture(uSphereTex, r.xy / m + 0.5).rgb;
        rgb = base.rgb + uReflectionPower * (s - t * col3.rgb);
    }
    float worldNdotL = max(dot(vN, uLight), 0.0);
    float ndotl = uNormalEnabled != 0.0 ? max(dot(nmap, vLt), 0.0) : worldNdotL;
    vec3 c;
    if (uToon) c = max(texture(uToonTex, vec2(ndotl, 0.5)).rgb, uAmbient) * rgb;
    else c = rgb * max(vec3(ndotl), uAmbient);
    float ndoth = uNormalEnabled != 0.0 ? max(dot(nmap, normalize(vLt + vVt)), 0.0)
                                        : max(dot(vN, normalize(uLight + vV)), 0.0);
    vec3 sm = uSpecMap ? texture(uSpecTex, vUv.zw).rgb : vec3(1.0);
    c += uSpecular * min(sm * (dpow(ndoth, uDiffusion) * (uSharpness + 1.0)), vec3(1.0));
    if (uHemisphere) c += ((dot(vN, uHemisphereUp) * 0.5 + 0.5) * (uSky - uGround) + uGround) * uHemispherePower;
    if (uRim) {
        float k = min(worldNdotL + uRimEffective, 1.0) * dpow(max(1.0 - dot(vV, vN), 0.0), uRimPower);
        c += uRimColor * clamp(face * k, 0.0, 1.0);
    }
    c *= uLightColor;
    if (uPointCount > 0) {
        // The light buffer: nothing where the light pass's own alpha test (the texture's alpha by
        // the vertex colour's) dropped the pixel.
        vec3 sum = vec3(0.0);
        if (!(uAlphaTest && tex.a * vColor.a - uAlphaRef < 0.0)) {
            for (int i = 0; i < 16; ++i) {
                if (i >= uPointCount) break;
                vec3 d = uPointPos[i] - vWorld;
                float dist = length(d);
                vec3 l = dist > 0.0 ? d / dist : vec3(0.0);
                float ndl = uNormalEnabled != 0.0 ? dot(vec3(dot(l, vT), dot(l, vB), dot(l, vN)), nmap) : dot(l, vN);
                vec4 sh = uPointShape[i];
                float att = sh.x / (1.0 + sh.y * dist + sh.z * dist * dist);
                vec3 lc = ndl >= 0.0 ? ndl * uPointColor[i] : vec3(0.0);
                if (dot(uSpotDir[i], l) - sh.w >= 0.0) sum += att * lc;
            }
        }
        // Fitted: the light buffer's format is not traced; it holds 0 .. 1 as an 8-bit target does.
        c += base.rgb * clamp(sum, 0.0, 1.0);
    }
    if (uFog) {
        float f = clamp((uFogRange.y - length(vWorld - uEye)) / (uFogRange.y - uFogRange.x), 0.0, 1.0);
        c = mix(uFogColor, c, f);
    }
    oColor = vec4(c + uEmissive, clamp(base.a, 0.0, 1.0));
}
)";
