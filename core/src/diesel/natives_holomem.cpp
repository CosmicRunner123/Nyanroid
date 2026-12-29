// SQHoloMem: Tokyo Necro's save / load cube menu (TokyoNecro_en.exe, natives registered by
// 0x51fb10; the class's vtable 0x5b0660). The object (0x650 bytes, constructor 0x51ff70) keeps a
// Mware camera of its own (+0x370, the core's +0x2c slot +0x90: Mware::CCamera, vtable 0x10177a84),
// the camera's move (+0x398, now +0x3b0) and rotate (+0x3e4, now +0x3fc) tweens, the light's rotate
// (+0x434, now +0x458) and move (+0x480, now +0x4a4) tweens, and the cube grid (Diesel::CMemoryGrid,
// vtable 0x5b07bc, 0xd0 bytes, constructor 0x525ac0, at +0x37c) with its cubes (0x11c8 bytes each,
// constructor 0x52dee0) and the menu shown on a cube (0x198 bytes, constructor 0x52b710, the grid's
// +0x20).
//
// Each frame the task's update (vtable +0x24, 0x5224f0) sets the camera and the light, then the
// grid's update (0x529100) picks the cube under the pointer, runs each cube (0x530060) and the menu
// (0x52d200); the draw (vtable +0x40, 0x522890) sets the camera again, culls the cubes (0x529990)
// and draws them (0x529bc0, each cube's part 0x530e10, then the menu 0x52dae0). Here the draw is a
// list of the screen's items: the cube edges as lines, the thumbnails and the menu as textured
// quads, projected through the grid's orthographic camera.
//
// Names of the pictures are read out of the exe (ExeInfo::asciiAt) at the addresses its code pushes.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <memory>

#include "natives.hpp"
#include "nyan/diesel/image.hpp"
#include "nyan/diesel/random.hpp"
#include "nyan/diesel/sprite_geometry.hpp"

namespace nyan::diesel {

namespace {

using V3 = std::array<float, 3>;
constexpr float kDegToRad = 0.0174532924f;  // Mware's (DAT_1017baec)

SQInteger pushInt(HSQUIRRELVM v, SQInteger i) {
    sq_pushinteger(v, i);
    return 1;
}
int32_t argI(HSQUIRRELVM v, SQInteger idx) { return static_cast<int32_t>(argInt(v, idx)); }
V3 argV3(HSQUIRRELVM v, SQInteger idx) { return {argFloat(v, idx), argFloat(v, idx + 1), argFloat(v, idx + 2)}; }
// The curve as these natives pass it on: `curve < 0x3d ? curve : 0`.
int32_t holoCurve(int32_t c) { return static_cast<uint32_t>(c) < 0x3d ? c : 0; }
// A tween set at once (time 0: FUN_00423b30 / 0x423940 with a zero time).
void jump(Tween& t, const V3& v) { t.set(v, v, 0, 0); }

V3 add(const V3& a, const V3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3 sub(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 mulv(const V3& a, const V3& b) { return {a[0] * b[0], a[1] * b[1], a[2] * b[2]}; }
V3 scale(const V3& a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float lengthSq(const V3& a) { return a[0] * a[0] + a[1] * a[1] + a[2] * a[2]; }
V3 normalize(const V3& a) {
    float l = std::sqrt(lengthSq(a));
    return l > 0.0f ? scale(a, 1.0f / l) : a;
}
float clamp01(float f) { return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f; }

// Vector3D::TransformCoord (divides by w), Transform (w = 1, no divide) and TransformNormal-like use
// of a matrix whose translation the exe zeroed first.
V3 transformCoord(const Mat4& m, const V3& p) {
    auto r = m.apply(p[0], p[1], p[2], 1.0f);
    return {r[0] / r[3], r[1] / r[3], r[2] / r[3]};
}
V3 transform(const Mat4& m, const V3& p) {
    auto r = m.apply(p[0], p[1], p[2], 1.0f);
    return {r[0], r[1], r[2]};
}

// Matrix4x4::Inverse (D3DXMatrixInverse; by cofactors here: the last bits may differ).
Mat4 inverse(const Mat4& a) {
    const auto& m = a.m;
    std::array<float, 16> inv{};
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] +
             m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] -
             m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] +
             m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] -
              m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] -
             m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] +
             m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] -
             m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] +
              m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] +
             m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] -
             m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] +
              m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] -
              m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] -
             m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] +
             m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] -
              m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] +
              m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    Mat4 r;
    if (det == 0.0f) return r;  // D3DXMatrixInverse answers null and leaves the output (fitted: identity)
    for (size_t i = 0; i < 16; ++i) r.m[i] = inv[i] / det;
    return r;
}

// Quaternion::RotationXYZ(x, y, z) (Mware 0x10086730): D3DXQuaternionRotationYawPitchRoll(y, x, z)
// in degrees; as a matrix (Matrix4x4(Quaternion)) the same as RotationZXY (0x10085b30).
Mat4 rotationXYZ(const V3& r) { return Mat4::rotationZXY(r[0] * kDegToRad, r[1] * kDegToRad, r[2] * kDegToRad); }

// Vector3D::RotationAxis(degrees, axis) (Mware 0x10001c10): the vector through
// D3DXMatrixRotationAxis(axis normalised, degrees x DAT_1017baec), row vector, no translation.
V3 rotateAboutAxis(const V3& v, float degrees, const V3& axis) {
    V3 a = normalize(axis);
    float rad = degrees * kDegToRad, sn = std::sin(rad), cs = std::cos(rad), d = 1.0f - cs;
    float m11 = d * a[0] * a[0] + cs, m21 = d * a[0] * a[1] - sn * a[2], m31 = d * a[0] * a[2] + sn * a[1];
    float m12 = d * a[1] * a[0] + sn * a[2], m22 = d * a[1] * a[1] + cs, m32 = d * a[1] * a[2] - sn * a[0];
    float m13 = d * a[2] * a[0] - sn * a[1], m23 = d * a[2] * a[1] + sn * a[0], m33 = d * a[2] * a[2] + cs;
    return {v[0] * m11 + v[1] * m21 + v[2] * m31, v[0] * m12 + v[1] * m22 + v[2] * m32,
            v[0] * m13 + v[1] * m23 + v[2] * m33};
}

// The exe's HSV to colour bytes (0x52dd70): hue x 6 (DAT_005b2d74) split into its sextant and
// fraction; a saturation at or below 0 (DAT_005b2c8c) is grey; each channel (int)(x x 255), read
// back / 255 where the exe makes a Vector3D of the bytes.
V3 hsvBytes(float hue, float sat, float val) {
    float r = val, g = val, b = val;
    if (sat > 0.0f) {
        float h6 = hue * 6.0f;
        int i = static_cast<int>(h6);
        float f = h6 - static_cast<float>(i);
        switch (i) {
        case 1: r = val * (1.0f - sat * f), b = val * (1.0f - sat); break;
        case 2: r = val * (1.0f - sat), b = val * (1.0f - (1.0f - f) * sat); break;
        case 3: r = val * (1.0f - sat), g = val * (1.0f - sat * f); break;
        case 4: r = val * (1.0f - (1.0f - f) * sat), g = val * (1.0f - sat); break;
        case 5: g = val * (1.0f - sat), b = val * (1.0f - sat * f); break;
        default: g = val * (1.0f - (1.0f - f) * sat), b = val * (1.0f - sat); break;
        }
    }
    auto byte = [](float x) { return static_cast<float>(static_cast<uint8_t>(static_cast<int>(x * 255.0f))) / 255.0f; };
    return {byte(r), byte(g), byte(b)};
}
// FUN_004290e0: a + (b - a) x (elapsed / total).
V3 lerpBy(const V3& a, const V3& b, float total, float elapsed) { return add(a, scale(sub(b, a), elapsed / total)); }
// The float-to-integer of the tween times (0x586c00, truncating).
int32_t ftol(float f) { return static_cast<int32_t>(f); }
// A one-component set as 0x423940 does it: its from (+0xc) stays what was given even with a zero
// time (Tween::set makes it the end then).
void setKeepFrom(Tween& t, float from, float to, int32_t timeMs, int32_t curve) {
    t.set({from, 0.0f, 0.0f}, {to, 0.0f, 0.0f}, timeMs, curve);
    t.src[0] = from;
}

// The viewport matrix the exe builds for its picks (0x521140, 0x529100, 0x52d200, 0x5285f0): x by
// half the screen's width, y by minus half its height, moved by half of each.
Mat4 viewport(float w, float h) {
    Mat4 m;
    m.at(0, 0) = static_cast<float>(static_cast<int>(w) / 2);
    m.at(1, 1) = static_cast<float>(-(static_cast<int>(h) / 2));
    m.at(3, 0) = static_cast<float>(static_cast<int>(w) / 2);
    m.at(3, 1) = static_cast<float>(static_cast<int>(h) / 2);
    return m;
}

// Mware::Collision::Line_BoxAABB (0x100937e0): the segment against the box by separating axes, in
// the doubled sizes the function keeps (the box's extent, the segment's direction and the doubled
// distance of their middles), with its epsilon (DAT_1017bac0, 1e-6) on the cross axes.
bool lineBox(const V3& p0, const V3& p1, const V3& bmin, const V3& bmax) {
    constexpr float kEps = 9.99999997e-07f;
    V3 e = sub(bmax, bmin), d = sub(p1, p0), m = sub(add(p0, p1), add(bmin, bmax));
    float adx = std::fabs(d[0]), ady = std::fabs(d[1]), adz = std::fabs(d[2]);
    if (std::fabs(m[0]) > e[0] + adx) return false;
    if (std::fabs(m[1]) > e[1] + ady) return false;
    if (std::fabs(m[2]) > e[2] + adz) return false;
    adx += kEps, ady += kEps, adz += kEps;
    if (std::fabs(m[1] * d[2] - m[2] * d[1]) > e[1] * adz + e[2] * ady) return false;
    if (std::fabs(m[2] * d[0] - m[0] * d[2]) > e[0] * adz + e[2] * adx) return false;
    if (std::fabs(m[0] * d[1] - m[1] * d[0]) > e[0] * ady + e[1] * adx) return false;
    return true;
}
// Mware::Collision::BoxAABB_BoxAABB (0x10093780).
bool boxBox(const V3& amin, const V3& amax, const V3& bmin, const V3& bmax) {
    for (int i = 0; i < 3; ++i) {
        if (!(bmin[i] <= amax[i] && amin[i] <= bmax[i])) return false;
    }
    return true;
}

// The pictures the grid and its menu load (strings in TokyoNecro_en.exe's .rdata at the addresses
// the constructors 0x525ac0 / 0x52b710 push); "" for another exe.
struct HoloNames {
    std::string voidPicture;  // 0x5b079c (0x525ac0: the grid's +0x2c quads' texture)
    // The menu (0x52b710): the background (+0xc), the lock sign (+0x10) and the four items' roll-over,
    // click and locked-out pictures (+0x14 .. +0x4c, three each: save, load, delete, lock, unlock).
    std::string menuBg, menuUnlockNo;
    std::array<std::array<std::string, 3>, 5> menuItem;

    static HoloNames read(const ScriptHost::Impl& h) {
        HoloNames n;
        if (h.exe != NativeExe::TokyoNecro) return n;
        const ExeInfo& x = h.game.exe;
        n.voidPicture = x.asciiAt(0x5b079c);
        n.menuBg = x.asciiAt(0x5b07e0);
        n.menuUnlockNo = x.asciiAt(0x5b09e4);
        static const uint32_t kItems[5][3] = {{0x5b0804, 0x5b082c, 0x5b0854},
                                              {0x5b087c, 0x5b08a4, 0x5b08cc},
                                              {0x5b08f4, 0x5b091c, 0x5b0944},
                                              {0x5b096c, 0x5b0994, 0x5b09bc},
                                              {0x5b0a10, 0x5b0a3c, 0x5b0a68}};
        for (int i = 0; i < 5; ++i) {
            for (int k = 0; k < 3; ++k) n.menuItem[i][k] = x.asciiAt(kItems[i][k]);
        }
        return n;
    }
};

// A cube (0x52dee0). Tweens are named by the address of their value now; 3-component tweens keep
// it at +0x24 of themselves, 1-component ones at +0x14.
struct HoloCube {
    int32_t index[3]{};                    // +0x1130: the grid index (addCube, moveCube)
    Tween rotation{3, 0.0f, 0.0f, 0.0f};   // +0xcc4 (rotateCube; degrees)
    Tween position{3, 0.0f, 0.0f, 0.0f};   // +0xd10 (addCube / moveCube: the index x 143)
    Tween color{3, 0.0f, 0.0f, 0.0f};      // +0xd5c (addCube's 0xff404040; focusFace)
    Tween lineColor{3, 1.0f, 1.0f, 1.0f};  // +0xda8: multiplies the edges
    Tween thumbRotate{3, 0.0f, 0.0f, 0.0f};  // +0xdf4 (rotateThumb, every cube)
    Tween thumbColor{3, 1.0f, 1.0f, 1.0f};   // +0xe40 (setThumbColor): multiplies the thumbnail
    Tween scale{1, 1.0f};                  // +0xc88 (scaleCube)
    Tween push{1, 0.0f};                   // +0xe7c: the thumbnail's step forward under the pointer
    Tween hoverColor{3, 1.0f, 1.0f, 1.0f};   // +0xeb8: the edges' shade under the pointer
    float size = 0.0f;                     // +0x113c (addCube: 130)
    int32_t page = 0;                      // +0x1144
    int32_t clickable = 0;                 // +0x1148
    int32_t visible = 0;                   // +0x1140 (the cull, 0x529990)
    int32_t hover = 0, hoverWas = 0;       // +0x114c, +0x1150
    int32_t locked = 0;                    // setCubeLock's argument (+0xc60, 0x52f910)
    int32_t open = 0;                      // +0x14 (setCubeOpen 0x531ff0): the open shape replaces the edges
    // setCubeRainbow (0x52ffc0): on (+0x1154), the hue (+0x1158: 0 -> 1 over 5000 ms, curve 0, as the
    // constructor 0x52dee0 sets it; restarted when it ends), and the mix of the rainbow into the
    // hover shade (+0x1184: 1 none, 0 all; it swings between its ends while on).
    int32_t rainbow = 0;
    Tween hue{1, 0.0f};
    Tween rainbowMix{1, 0.0f};
    // The electric currents' flashes on this cube (+0xee0, added by 0x52f790): each a colour from
    // white to the current's and back (the second time kept at +8), and their product (+0xee8).
    struct Flash {
        Tween color{3, 1.0f, 1.0f, 1.0f};
        float back = 0.0f;
    };
    std::vector<Flash> flashes;
    V3 flash{1.0f, 1.0f, 1.0f};
    // changeThumbStart's tiles (+0x20 while they exist): the time left after changeThumbEnd (+0x1d8).
    bool tiles = false;
    float changeLeft = 0.0f;
    V3 boxMin{}, boxMax{};                 // +0x11b0 / +0x11bc (0x530060's end)
    std::string thumb;                     // addCube's picture (0x52ed00)
    std::string nextThumb;                 // +0x1dc: changeThumbStart's picture, loaded by End
    float changeTime = 0.0f;               // +0x1d4 / +0x1d8: changeThumbStart's time
    int32_t changing = 0;                  // +0x1d0
    float thumbW = 0.0f, thumbH = 0.0f;    // +0x1118 / +0x111c: its quad's size
    std::shared_ptr<const Image> picture;  // null: the picture did not load (*cube == 0)
};

// The menu (0x52b710): shown on a cube (showMenu 0x527440), its hovered item (+0x114: 1 save, 3
// load, 5 delete, 7 lock; +1 while held; 9 .. 12 clicked), the held-outside flag (+0x118), the
// items' enables (+0x184 .. +0x190), the lock sign (+0x194), shown (+0x170) and disabled (+0x174).
struct HoloMenu {
    int32_t shown = 0, disabled = 0;
    int32_t item = 0, heldOutside = 0;
    int32_t enable[4]{};
    int32_t locked = 0;
    float size = 130.0f;          // +0x16c (the grid gives 130: 0x525ac0)
    V3 position{}, rotation{};    // +0xec, +0xa0: the cube's when shown
};

struct HoloMemObject final : NativeObject, FrameTask, Drawable {
    ScriptHost::Impl* host;
    HoloNames names;
    int32_t lock = 0, disused = 0, hidable = 0;  // task flags (0x504790, 0x5047a0, 0x5047e0)
    Tween cameraMove{3, 0.0f, 0.0f, 0.0f}, cameraRotate{3, 0.0f, 0.0f, 0.0f};
    Tween lightMove{3, 0.0f, 0.0f, 0.0f}, lightRotate{3, 0.0f, 0.0f, 0.0f};
    V3 lightPosition{0.0f, 0.0f, -800.0f};  // +0x428 (the grid's +0x78)
    // The camera (+0x370): the view and projection of its last update (vtable +0x28, 0x1006da10).
    Mat4 camView, camProj;
    float camWidth = 0.0f, camHeight = 0.0f;  // the orthographic size (+0x1c8 / +0x1cc)
    bool ready = false;              // init made the grid (+0x37c)
    std::vector<int32_t> freeIds;    // grid +0x5c
    std::vector<int32_t> usedIds;    // grid +0x64, in the order handed out
    std::map<int32_t, HoloCube> cubes;
    int32_t page = 0;                // grid +0x74 (focusFace)
    int32_t menuClickId = -1;        // grid +0x88
    int32_t menuCube = -1;           // grid +0x8c (showMenu; hideMenu -1)
    Mat4 gridView;                   // grid +0x90 (rotateCamera / moveCamera: 0x5288d0)
    HoloMenu menu;
    int32_t mode = 0, stop = 0;      // +0x64c, +0x648
    // setCubeOpen's shape (0x531ff0): the exe keeps one for all the cubes in its data (the 14
    // vertices at 0x5e0118 for the size of the cube last opened, the five hinge axes 0x5e02d8 ..
    // and the five flaps 0x5e0314 ..) and its two angle tweens (0x5da3f0, 0x5da41c: 0 -> 90
    // degrees), which every open cube's frame steps.
    std::array<V3, 14> openShape{};
    std::array<V3, 5> openAxis{}, openFlap{};
    Tween openA{1, 0.0f}, openB{1, 0.0f};
    // addElectricCurrent's currents (the grid's +0x6c list; 0x532760, 0x532970, 0x532b30): a life
    // (1 -> 0), a place hopping from grid index to grid index, the direction of the next hop.
    struct Current {
        Tween life{1, 0.0f};
        Tween place{3, 0.0f, 0.0f, 0.0f};
        V3 dir{}, base{};
        V3 color{1.0f, 1.0f, 1.0f};
        float hop = 0.0f, back = 0.0f;
        MwareRandom random;
    };
    std::vector<Current> currents;
    std::map<std::string, std::shared_ptr<const Image>> pictures;

    HoloMemObject(ScriptHost::Impl* h, std::string n) : host(h), names(HoloNames::read(*h)) {
        taskName = std::move(n);
        created = h->clock.milliTime;
        h->addTask(this);
        h->addDrawable(this, 0, created);
    }
    ~HoloMemObject() override {
        host->removeTask(this);
        host->removeDrawable(this);
    }
    Drawable* drawable() override { return this; }
    HoloCube* cube(int32_t id) {
        auto it = cubes.find(id);
        return it == cubes.end() ? nullptr : &it->second;
    }
    bool used(int32_t id) const { return std::find(usedIds.begin(), usedIds.end(), id) != usedIds.end(); }

    // A picture by its path (the menu's and the void picture kept; a thumbnail read each time it is
    // loaded, as a save rewrites its file).
    std::shared_ptr<const Image> picture(const std::string& path, bool keep = true) {
        if (path.empty()) return nullptr;
        auto it = pictures.find(path);
        if (keep && it != pictures.end()) return it->second;
        std::shared_ptr<const Image> p;
        if (auto bytes = host->readAnyFile(path)) {
            try {
                p = std::make_shared<const Image>(decodeImage(*bytes));
            } catch (const std::exception&) {
            }
        }
        if (keep) pictures[path] = p;
        return p;
    }

    // The camera as the update (0x5224f0, up (0, 1, 0)) and the draw (0x522890, up turned too) set
    // it: the eye 1000 behind the target (the move tween) along the rotation (RotationXYZ), LookAt,
    // and init's projection (Ortho of the screen's size, 1 .. 8000).
    void setCamera(bool turnUp) {
        Mat4 r = rotationXYZ(cameraRotate.now);
        V3 eye = add(transformCoord(r, {0.0f, 0.0f, -1000.0f}), cameraMove.now);
        V3 up = turnUp ? transformCoord(r, {0.0f, 1.0f, 0.0f}) : V3{0.0f, 1.0f, 0.0f};
        camView = Mat4::lookAtLH(eye, cameraMove.now, up);
    }
    // The light (0x5224f0 / 0x522890): its move tween plus (0, 0, -800) turned by its rotation.
    void setLight() { lightPosition = add(transformCoord(rotationXYZ(lightRotate.now), {0.0f, 0.0f, -800.0f}), lightMove.now); }
    Mat4 viewProjection() const { return camView * camProj; }
    // A point of the screen (game pixels) to the near (z 0) or far (z 1) plane (0x521140): through
    // the viewport's inverse, then the camera's inverse view-projection (+0x3c: +0x144).
    V3 unproject(float x, float y, float z) const {
        V3 p = transform(inverse(viewport(static_cast<float>(host->screenWidth()), static_cast<float>(host->screenHeight()))), {x, y, z});
        return transform(inverse(viewProjection()), p);
    }

    // The pick (0x528ab0): the box of every visible cube on the page joined, each visible cube's box
    // that touches it and that the segment crosses, the nearest to the near point by its position;
    // its id if it is clickable, on the page and not in the grid's +0x40 set (nothing adds to that
    // set in the code read: fitted, empty), else -1.
    int32_t pick(const V3& p0, const V3& p1) {
        const float big = 3.4028235e38f;
        V3 jmin{big, big, big}, jmax{-big, -big, -big};
        for (int32_t id : usedIds) {
            const HoloCube& c = cubes[id];
            if (!c.visible || c.page != page) continue;
            for (int i = 0; i < 3; ++i) {
                if (c.boxMin[i] <= jmin[i]) jmin[i] = c.boxMin[i];
                if (jmax[i] <= c.boxMax[i]) jmax[i] = c.boxMax[i];
            }
        }
        int32_t best = -1;
        float bestD = 3.40282347e+38f;  // DAT_005b2e00
        for (int32_t id : usedIds) {
            const HoloCube& c = cubes[id];
            if (!c.visible) continue;
            if (!boxBox(c.boxMin, c.boxMax, jmin, jmax) || !lineBox(p0, p1, c.boxMin, c.boxMax)) continue;
            float d = lengthSq(sub(c.position.now, p0));
            if (d < bestD) best = id, bestD = d;
        }
        if (best < 0) return -1;
        const HoloCube& c = cubes[best];
        if (!c.clickable || c.page != page) return -1;
        return best;
    }
    V3 pointerNear() const { return unproject(static_cast<float>(host->input.mouse.x()), static_cast<float>(host->input.mouse.y()), 0.0f); }
    V3 pointerFar() const { return unproject(static_cast<float>(host->input.mouse.x()), static_cast<float>(host->input.mouse.y()), 1.0f); }

    // A cube's frame (0x530060): its tweens; the flashes (each tween stepped, one that has reached
    // its colour sent back to white over its kept time, curve 1, one back at white dropped; the
    // product of their colours, normalised less (1, 1, 1) normalised plus (1, 1, 1), each within
    // 0 .. 1); while the tiles live the cube is hovered and, after changeThumbEnd, the time left runs
    // down by the frame's milliseconds (0x40bfd0 x 16.67) until the tiles go; the rainbow's hue
    // (restarted when it ends) and mix (swung back between its ends when it ends); the hover's own
    // tweens when it changed (the thumbnail 0.15 forward over 100 ms and the edges to half over 100
    // ms; back to 0 and 1 over 200 ms; curve 2); an open cube steps the open shape's angles; its box:
    // the position +- size x scale / 2.
    void stepCube(ScriptHost::Impl& h, HoloCube& c) {
        for (Tween* t : {&c.rotation, &c.position, &c.color, &c.lineColor, &c.thumbRotate, &c.thumbColor, &c.scale,
                         &c.push, &c.hoverColor})
            t->step(h.clock);
        if (!c.flashes.empty()) {
            c.flash = {1.0f, 1.0f, 1.0f};
            for (size_t i = 0; i < c.flashes.size();) {
                HoloCube::Flash& f = c.flashes[i];
                f.color.step(h.clock);
                if (!f.color.active) {
                    if (f.color.nowNoPower == V3{1.0f, 1.0f, 1.0f}) {
                        c.flashes.erase(c.flashes.begin() + static_cast<std::ptrdiff_t>(i));
                        continue;
                    }
                    f.color.set(f.color.nowNoPower, {1.0f, 1.0f, 1.0f}, ftol(f.back), 1);
                }
                c.flash = mulv(c.flash, f.color.now);
                ++i;
            }
            V3 v = c.flash;
            if (std::sqrt(lengthSq(v)) == 0.0f) v = {1.0f, 1.0f, 1.0f};
            V3 k = add(sub(normalize(v), normalize(V3{1.0f, 1.0f, 1.0f})), V3{1.0f, 1.0f, 1.0f});
            c.flash = {clamp01(k[0]), clamp01(k[1]), clamp01(k[2])};
        }
        if (c.tiles) {
            c.hover = 1;
            c.changeLeft -= h.clock.frameSpeed * 16.66666603f;
            if (c.changeLeft < 0.0f) c.changeLeft = 0.0f;
            if (c.changeLeft == 0.0f && c.changing == 0) c.tiles = false;
        }
        if (c.rainbow != 0 || c.rainbowMix.active != 0) {
            if (!c.hue.step(h.clock)) c.hue.setTimer(0.0f);
            if (!c.rainbowMix.step(h.clock))
                setKeepFrom(c.rainbowMix, c.rainbowMix.dst[0], c.rainbowMix.src[0], ftol(c.rainbowMix.actionTime),
                            c.rainbowMix.tempo);
        }
        if (c.hoverWas != c.hover) {
            if (c.hover == 0) {
                c.push.moveTo({0.0f, 0.0f, 0.0f}, 200, 2);
                c.hoverColor.moveTo({1.0f, 1.0f, 1.0f}, 200, 2);
            } else {
                c.push.moveTo({0.15f, 0.0f, 0.0f}, 100, 2);
                c.hoverColor.moveTo({0.5f, 0.5f, 0.5f}, 100, 2);
            }
        }
        if (c.open) {
            openB.step(h.clock);
            openA.step(h.clock);
        }
        float half = c.size * c.scale.now[0] * 0.5f;
        const V3& p = c.position.now;
        c.boxMin = {p[0] - half, p[1] - half, p[2] - half};
        c.boxMax = {p[0] + half, p[1] + half, p[2] + half};
        c.hoverWas = c.hover;
        c.hover = 0;
    }

    // The currents' frame in the grid's update (0x529100): each one's life and place stepped, one
    // whose life reached 0 dropped.
    void stepCurrents(ScriptHost::Impl& h) {
        for (size_t i = 0; i < currents.size();) {
            currents[i].life.step(h.clock);
            currents[i].place.step(h.clock);
            if (currents[i].life.now[0] == 0.0f) {
                currents.erase(currents.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            ++i;
        }
    }
    // Before a cube's frame (0x529100): each current at rest within 1 of the cube's grid index on
    // every axis flashes it (0x52f790): white towards white + (its colour - white) x its life, over
    // twice its hop time, curve 2, back over its back time.
    void flashCube(HoloCube& c) {
        for (const Current& k : currents) {
            if (k.place.active) continue;
            const V3& at = k.place.now;
            if (std::fabs(at[0] - static_cast<float>(c.index[0])) < 1.0f &&
                std::fabs(at[1] - static_cast<float>(c.index[1])) < 1.0f &&
                std::fabs(at[2] - static_cast<float>(c.index[2])) < 1.0f) {
                HoloCube::Flash f;
                f.color.set({1.0f, 1.0f, 1.0f}, lerpBy({1.0f, 1.0f, 1.0f}, k.color, 1.0f, k.life.now[0]), ftol(k.hop + k.hop), 2);
                f.back = k.back;
                c.flashes.push_back(std::move(f));
            }
        }
    }
    // After the cubes (0x532b30): a current at rest hops on: from where it is to where it was going
    // plus its direction over its hop time (curve 0); the next direction drawn from its random
    // numbers axis by axis (a base direction above 0: 0 .. 1; 0: -1 .. 1; below 0: -1 .. 0), the base
    // itself if all three are 0.
    void hopCurrents() {
        for (Current& k : currents) {
            if (k.place.active) continue;
            k.place.set(k.place.nowNoPower, add(k.place.dst, k.dir), ftol(k.hop), 0);
            for (size_t i = 0; i < 3; ++i) {
                float b = k.base[i];
                k.dir[i] = static_cast<float>(k.random.nextInt((0.0f < b) - 1, 0.0f <= b));
            }
            if (lengthSq(k.dir) == 0.0f) k.dir = k.base;
        }
    }

    // The menu's frame (0x52d200): the pointer's segment against the menu's plane (the cube's
    // position, (0, 0, -size / 2 - 0.01) turned by its rotation), the point in the menu's space; the
    // quarter it falls in names an enabled item (x < 0, y > 0: save; x > 0, y > 0: load; x < 0,
    // y < 0: delete; x >= 0, y <= 0: lock), within +-size / 2. Held (mouse 2 / 3, Enter 1 / 2) over
    // the item it was hovering: that item's held state; held elsewhere: ignored until released. On a
    // release (mouse 1, Enter 3) not ignored, a hovered item is clicked (9 .. 12).
    void stepMenu(ScriptHost::Impl& h) {
        if (!menu.shown) return;
        Mat4 r = rotationXYZ(menu.rotation);
        V3 off = transformCoord(r, {0.0f, 0.0f, menu.size * -0.5f - 0.00999999978f});
        Mat4 world = Mat4::scaling(1.0f, 1.0f, 1.0f) * r * Mat4::translation(off[0] + menu.position[0], off[1] + menu.position[1], off[2] + menu.position[2]);
        V3 p0 = pointerNear(), p1 = pointerFar();
        V3 o = add(menu.position, off), n = normalize(off);
        V3 d = sub(p1, p0);
        float denom = d[0] * n[0] + d[1] * n[1] + d[2] * n[2];
        const int32_t was = menu.item;
        if (denom != 0.0f) {  // Collision::Line_Plane (fitted: the infinite line)
            float t = ((o[0] - p0[0]) * n[0] + (o[1] - p0[1]) * n[1] + (o[2] - p0[2]) * n[2]) / denom;
            V3 q = transformCoord(inverse(world), add(p0, scale(d, t)));
            float x = q[0], y = q[1], lo = menu.size * -0.5f, hi = menu.size * 0.5f;
            if (x <= lo || hi <= x || y <= lo || hi <= y) menu.item = 0;
            else if (menu.enable[2] && x < 0.0f && y < 0.0f) menu.item = 5;
            else if (menu.enable[3] && !(x < 0.0f) && !(y > 0.0f)) menu.item = 7;
            else if (menu.enable[0] && x < 0.0f && y > 0.0f) menu.item = 1;
            else if (menu.enable[1] && x > 0.0f && y > 0.0f) menu.item = 3;
            else menu.item = 0;
        }
        const int mouse = h.input.mouse.buttonState(Mouse::Left);
        const int enter = h.input.keyboard.state(0x1c), padEnter = h.input.keyboard.state(0x9c);
        const bool held = mouse == 3 || mouse == 2 || enter == 1 || enter == 2 || padEnter == 1 || padEnter == 2;
        const bool released = mouse == 1 || enter == 3 || padEnter == 3;
        if (menu.heldOutside == 0) {
            if (menu.disabled) {
                menu.item = 0;
                return;
            }
            if (menu.item == 1 || menu.item == 3 || menu.item == 5 || menu.item == 7) h.cursor = 7;
            if (held) {
                if (was == 0) menu.heldOutside = 1;
                else if (menu.item == 5 && (was == 5 || was == 6)) menu.item = 6;
                else if (menu.item == 7 && (was == 7 || was == 8)) menu.item = 8;
                else if (menu.item == 1 && (was == 1 || was == 2)) menu.item = 2;
                else if (menu.item == 3 && (was == 3 || was == 4)) menu.item = 4;
                else menu.heldOutside = 1;
            }
        }
        if (menu.disabled) {
            menu.item = 0;
            return;
        }
        if (released) {
            if (menu.heldOutside == 0) {
                if (menu.item == 5) menu.item = 11;
                if (menu.item == 7) menu.item = 12;
                if (menu.item == 1) menu.item = 9;
                if (menu.item == 3) menu.item = 10;
            }
            menu.heldOutside = 0;
        }
    }

    // The task's update (0x5224f0): only while not stopped (+0x648) and with the grid made (+0x37c),
    // the camera and light tweens stepped, the camera and the light set (their dirty flags +0x424 /
    // +0x4cc are set by init and never cleared: every frame), then the grid's update (0x529100): in
    // mode 0 the cube under the pointer, the menu's cube and the grid's +0x40 set are hovered; every
    // cube's frame; in mode 0 the menu's frame, a click on an item handing its number (0 .. 3) to
    // getMenuClickID. Around the cubes' frames the electric currents step, flash the cubes they
    // rest on and hop on.
    void update(ScriptHost::Impl& h) override {
        if (stop != 0 || !ready) return;
        for (Tween* t : {&cameraMove, &cameraRotate, &lightMove, &lightRotate}) t->step(h.clock);
        setCamera(false);
        setLight();
        if (mode == 0) {
            int32_t hit = pick(pointerNear(), pointerFar());
            if (hit >= 0 && used(hit)) cubes[hit].hover = 1;
            if (menuCube >= 0 && used(menuCube)) cubes[menuCube].hover = 1;
        }
        stepCurrents(h);
        for (int32_t id : usedIds) {
            flashCube(cubes[id]);
            stepCube(h, cubes[id]);
        }
        hopCurrents();
        if (mode == 0) {
            stepMenu(h);
            if (menu.item > 8) menuClickId = menu.item - 9;
        }
    }

    // The cull (0x529990): in mode 0 a cube farther than 900 from the light is hidden; then its
    // centre in view space, give or take sqrt((size x scale)^2 / 4), must overlap the orthographic
    // view (+-width / 2, +-height / 2).
    void cull() {
        for (int32_t id : usedIds) {
            HoloCube& c = cubes[id];
            if (mode == 0 && lengthSq(sub(c.position.now, lightPosition)) > 810000.0f) {
                c.visible = 0;
                continue;
            }
            float s = c.size * c.scale.now[0];
            float r = std::sqrt(s * s * 0.25f);
            V3 v = transform(camView, c.position.now);
            c.visible = !(camWidth * 0.5f < v[0] - r || v[0] + r < camWidth * -0.5f || camHeight * 0.5f < v[1] - r ||
                          v[1] + r < camHeight * -0.5f);
        }
    }

    void emit(ScriptHost::Impl& h, std::vector<DrawItem>& out) override;
};

NativeObject* makeHoloMem(HSQUIRRELVM v) { return new HoloMemObject(&host(v), argString(v, 2)); }

// The light's brightness at a distance (0x530e10): 4 exp(-d^2 / 250000), within 0 .. 1.
float brightness(float distSq) { return clamp01(static_cast<float>(std::exp(static_cast<double>(distSq / -250000.0f))) * 4.0f); }

// A screen point of a world point through the view-projection and the viewport (game pixels).
std::array<float, 3> toPixels(const Mat4& vp, const V3& p, float w, float h) {
    V3 c = transformCoord(vp, p);
    return {(c[0] + 1.0f) * 0.5f * w, (1.0f - c[1]) * 0.5f * h, c[2]};
}

// An edge as the draw list draws lines (SQLine's): a quad a pixel wide with each end's colour.
void edgeItem(std::vector<DrawItem>& out, const std::array<float, 3>& a, const std::array<float, 3>& b,
              const std::array<float, 4>& ca, const std::array<float, 4>& cb, uint64_t smoothId) {
    float dx = b[0] - a[0], dy = b[1] - a[1];
    float len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 0.0f)) return;
    float nx = -dy / len * 0.5f, ny = dx / len * 0.5f;
    DrawItem d;
    d.kind = DrawItem::Kind::Color;
    d.quad.corner = {{{a[0] + nx, a[1] + ny, 0.0f}, {b[0] + nx, b[1] + ny, 0.0f}, {a[0] - nx, a[1] - ny, 0.0f}, {b[0] - nx, b[1] - ny, 0.0f}}};
    d.color = {ca, cb, ca, cb};
    d.blendMode = 2;  // fitted: the grid's line buffer's blend (+0x24) was not read; add, as the thumbnails'
    d.smoothId = smoothId;
    out.push_back(std::move(d));
}

// A picture on a quad: corners top-left, top-right, bottom-left, bottom-right on the screen.
void pictureItem(std::vector<DrawItem>& out, const std::string& path, const std::shared_ptr<const Image>& pic,
                 const std::array<std::array<float, 3>, 4>& corners, const std::array<float, 4>& color, int32_t blend,
                 uint64_t smoothId) {
    if (!pic) return;
    DrawItem d;
    d.kind = DrawItem::Kind::Texture;
    d.texture = path;
    d.picture = pic;
    d.textureWidth = pic->width, d.textureHeight = pic->height;
    d.srcW = pic->width, d.srcH = pic->height;
    d.quad.corner = {{{corners[0][0], corners[0][1], 0.0f}, {corners[1][0], corners[1][1], 0.0f},
                      {corners[2][0], corners[2][1], 0.0f}, {corners[3][0], corners[3][1], 0.0f}}};
    d.color = {color, color, color, color};
    d.blendMode = blend;
    d.filtering = true;
    d.smoothId = smoothId;
    out.push_back(std::move(d));
}

// The edges' corner order (0x52e890: bit 0 x, bit 1 y, bit 2 z; -size / 2 or +size / 2) and the
// line list's pairs (0x529bc0, eight vertices a cube).
constexpr int kEdges[12][2] = {{0, 1}, {0, 2}, {2, 3}, {3, 1}, {4, 5}, {4, 6}, {6, 7}, {7, 5}, {2, 6}, {0, 4}, {3, 7}, {1, 5}};

// The draw (0x522890): the camera (up turned) and the light set, the cull, then each cube in the
// used list (0x529bc0 -> 0x530e10) and the menu (0x52dae0).
void HoloMemObject::emit(ScriptHost::Impl& h, std::vector<DrawItem>& out) {
    if (!ready || erase != 0) return;
    // Smooth motion's preview: the view, the light and the cull are the frame's, which the natives read.
    struct Kept {
        HoloMemObject* o = nullptr;
        Mat4 view;
        V3 light{};
        std::vector<int32_t> visible;
        ~Kept() {
            if (!o) return;
            o->camView = view, o->lightPosition = light;
            for (size_t i = 0; i < visible.size(); ++i) o->cubes[o->usedIds[i]].visible = visible[i];
        }
    } kept;
    if (h.previewing) {
        kept.o = this, kept.view = camView, kept.light = lightPosition;
        for (int32_t id : usedIds) kept.visible.push_back(cubes[id].visible);
    }
    setCamera(true);
    setLight();
    cull();
    const float sw = static_cast<float>(h.screenWidth()), sh = static_cast<float>(h.screenHeight());
    const Mat4 vp = viewProjection();
    for (int32_t id : usedIds) {
        HoloCube& c = cubes[id];
        if (!c.visible) continue;
        const size_t first = out.size();
        const float s = c.scale.now[0];
        // The cube's matrix (+0x3c3): Scaling(scale) x RotationXYZ(rotation) x Translation(position).
        Mat4 rot = rotationXYZ(c.rotation.now);
        Mat4 world = Mat4::scaling(s, s, s) * rot * Mat4::translation(c.position.now[0], c.position.now[1], c.position.now[2]);
        // The edges: in mode 1 (the draw passes setMode's +0x64c) every corner is black (0x530e10
        // writes RGB 0, the alpha kept); else each corner's colour is the cube's colour times the
        // light's brightness at it (in the cube's own space), the edge shade (+0xda8), the flashes'
        // product (+0xee8) and the hover shade (+0xeb8), or with the rainbow on or still mixing out
        // the rainbow's colour for that corner (the hue + 0.1 x the corner's number, wrapped to 0 .. 1
        // (fmod), at saturation 0.85 and value 0.8) mixed towards the hover shade by the mix
        // (+0x1198); within 0 .. 1; the alpha is the colour's (0xff). An open cube (+0x14) has the
        // open shape instead (0x530e10: the grid's eight vertices emptied, its own line list).
        if (c.open == 0) {
            V3 light = transformCoord(inverse(world), lightPosition);
            const float hs = c.size * 0.5f;
            std::array<std::array<float, 3>, 8> px{};
            std::array<std::array<float, 4>, 8> col{};
            for (int i = 0; i < 8; ++i) {
                V3 corner{(i & 1) ? hs : -hs, (i & 2) ? hs : -hs, (i & 4) ? hs : -hs};
                px[static_cast<size_t>(i)] = toPixels(vp, transform(world, corner), sw, sh);
                if (mode == 1) {
                    col[static_cast<size_t>(i)] = {0.0f, 0.0f, 0.0f, 1.0f};
                    continue;
                }
                float b = brightness(lengthSq(sub(light, corner)));
                V3 k = mulv(mulv(scale(c.color.now, b), c.lineColor.now), c.flash);
                if (c.rainbow == 0 && c.rainbowMix.active == 0) {
                    k = mulv(k, c.hoverColor.now);
                } else {
                    V3 rgb = hsvBytes(std::fmod(static_cast<float>(i) * 0.1f + c.hue.now[0], 1.0f), 0.85f, 0.8f);
                    k = mulv(k, lerpBy(rgb, c.hoverColor.now, 1.0f, c.rainbowMix.now[0]));
                }
                col[static_cast<size_t>(i)] = {clamp01(k[0]), clamp01(k[1]), clamp01(k[2]), 1.0f};
            }
            for (const auto& e : kEdges) edgeItem(out, px[e[0]], px[e[1]], col[e[0]], col[e[1]], smoothId);
        } else {
            // The open shape (0x530e10's +0x14 branch): the 14 vertices copied, each flap (the
            // vertex less its hinge's corner) turned about its hinge axis by the second angle
            // (0x5da430) -- the last, on the second flap's far edge, by both (0x5da404 + 0x5da430) --
            // and set off from its hinge; white lines (0x531ff0 makes every vertex 0xffffffff) in the
            // order its index list gives, through the cube's matrix (+0x3c3 on its +0x10 node). Fitted:
            // the lines go where the cube's edges would in the draw order, with the edges' blend.
            std::array<V3, 14> w = openShape;
            const float a = openA.now[0], b = openB.now[0];
            V3 r = rotateAboutAxis(openFlap[0], b, openAxis[0]);
            w[0] = add(w[3], r), w[1] = add(w[4], r);
            r = rotateAboutAxis(openFlap[1], b, openAxis[1]);
            w[2] = add(w[3], r), w[6] = add(w[7], r);
            r = rotateAboutAxis(openFlap[2], b, openAxis[2]);
            w[10] = add(w[7], r), w[11] = add(w[8], r);
            r = rotateAboutAxis(openFlap[3], b, openAxis[3]);
            w[5] = add(w[4], r), w[9] = add(w[8], r);
            r = rotateAboutAxis(openFlap[4], a + b, openAxis[4]);
            w[12] = add(w[10], r), w[13] = add(w[11], r);
            static const int kOpenLines[19][2] = {{0, 1}, {0, 3},  {1, 4},  {2, 3},   {3, 4},   {4, 5},   {2, 6},
                                                  {3, 7}, {4, 8},  {5, 9},  {6, 7},   {7, 8},   {8, 9},   {7, 10},
                                                  {8, 11}, {10, 11}, {10, 12}, {11, 13}, {12, 13}};
            const std::array<float, 4> white{1.0f, 1.0f, 1.0f, 1.0f};
            for (const auto& e : kOpenLines)
                edgeItem(out, toPixels(vp, transform(world, w[static_cast<size_t>(e[0])]), sw, sh),
                         toPixels(vp, transform(world, w[static_cast<size_t>(e[1])]), sw, sh), white, white, smoothId);
        }
        // The thumbnail (0x530e10, matrix +0x3d3): Scaling(scale / 2) x RotationXYZ(thumbnail's +
        // cube's rotation) x Translation(position + (0, 0, -(push + 0.25) x size x scale) turned); its
        // quad +-w / 2, +-h / 2 (0x52ed00). The picture is drawn into its render target times the
        // colour (+0x3e3: the cube's colour x the thumbnail colour x the light's brightness at the
        // position), alpha 1. Without a picture only a cube on a page below 0 has a quad: the grid's
        // void picture in that colour (0x529bc0's +0x2c buffer).
        V3 r = add(c.thumbRotate.now, c.rotation.now);
        Mat4 trot = rotationXYZ(r);
        V3 fwd = transformCoord(trot, scale(V3{0.0f, 0.0f, -((c.push.now[0] + 0.25f) * c.size)}, s));
        Mat4 tw = Mat4::scaling(s * 0.5f, s * 0.5f, s * 0.5f) * trot *
                  Mat4::translation(fwd[0] + c.position.now[0], fwd[1] + c.position.now[1], fwd[2] + c.position.now[2]);
        float b = brightness(lengthSq(sub(lightPosition, c.position.now)));
        V3 k = scale(mulv(c.color.now, c.thumbColor.now), b);
        std::array<float, 4> tc{clamp01(k[0]), clamp01(k[1]), clamp01(k[2]), 1.0f};
        const float w2 = c.thumbW * 0.5f, h2 = c.thumbH * 0.5f;
        std::array<std::array<float, 3>, 4> q{toPixels(vp, transform(tw, {-w2, h2, 0.0f}), sw, sh),
                                              toPixels(vp, transform(tw, {w2, h2, 0.0f}), sw, sh),
                                              toPixels(vp, transform(tw, {-w2, -h2, 0.0f}), sw, sh),
                                              toPixels(vp, transform(tw, {w2, -h2, 0.0f}), sw, sh)};
        // Fitted: the thumbnail's 3D sprite blend (+0x1c(2)) taken as BLEND_MODE 2, add.
        if (c.picture) pictureItem(out, c.thumb, c.picture, q, tc, 2, smoothId);
        else if (c.page < 0) pictureItem(out, names.voidPicture, picture(names.voidPicture), q, tc, 2, smoothId);
        // Smooth motion's names: the cube and which of its lines or its picture (a line that ends on
        // itself is left out, and the names after it pair with nothing that looks the same or with a
        // line of the same cube for that one frame).
        for (size_t i = first; i < out.size(); ++i) out[i].smoothPart = (static_cast<uint32_t>(id) + 1) << 6 | static_cast<uint32_t>(i - first);
    }
    // The menu (0x52dae0, the pictures as 0x52dc10 draws them into its 256 x 256 target): the
    // background, the lock sign when the cube is locked, then each item's roll-over (alpha 1 while
    // hovered), click (while held or clicked) and locked-out (while the item is disabled) pictures,
    // the lock item's or the unlock item's by the lock sign. The target's pictures sit at (0, 0),
    // (130, 0), (0, 130), (130, 130) (0xd8 moves). Fitted: the target is shown on a quad 128 wide
    // (+0x5f: size - 2) on the menu's plane, add blend as the thumbnails.
    if (menu.shown) {
        Mat4 r = rotationXYZ(menu.rotation);
        V3 off = transformCoord(r, {0.0f, 0.0f, menu.size * -0.5f - 0.00999999978f});
        Mat4 world = r * Mat4::translation(off[0] + menu.position[0], off[1] + menu.position[1], off[2] + menu.position[2]);
        const float quad = menu.size - 2.0f, unit = quad / 256.0f;
        auto layer = [&](const std::string& path, float x0, float y0) {
            auto pic = picture(path);
            if (!pic) return;
            float l = -quad * 0.5f + x0 * unit, t = quad * 0.5f - y0 * unit;
            float rr = l + static_cast<float>(pic->width) * unit, bb = t - static_cast<float>(pic->height) * unit;
            std::array<std::array<float, 3>, 4> q{toPixels(vp, transform(world, {l, t, 0.0f}), sw, sh),
                                                  toPixels(vp, transform(world, {rr, t, 0.0f}), sw, sh),
                                                  toPixels(vp, transform(world, {l, bb, 0.0f}), sw, sh),
                                                  toPixels(vp, transform(world, {rr, bb, 0.0f}), sw, sh)};
            pictureItem(out, path, pic, q, {1.0f, 1.0f, 1.0f, 1.0f}, 2, smoothId);
        };
        static const float kAt[5][2] = {{0.0f, 0.0f}, {130.0f, 0.0f}, {0.0f, 130.0f}, {130.0f, 130.0f}, {130.0f, 130.0f}};
        layer(names.menuBg, 0.0f, 0.0f);
        if (menu.locked) layer(names.menuUnlockNo, 130.0f, 130.0f);
        const int32_t it = menu.item;
        auto state = [&](int group, int k) {
            static const int kRoll[5] = {1, 3, 5, 7, 7}, kHeld[5] = {2, 4, 6, 8, 8}, kClick[5] = {9, 10, 11, 12, 12};
            static const int kEnable[5] = {0, 1, 2, 3, 3};
            if (k == 0) return it == kRoll[group];
            if (k == 1) return it == kHeld[group] || it == kClick[group];
            return menu.enable[kEnable[group]] == 0;
        };
        for (int k = 0; k < 3; ++k) {
            for (int g = 0; g < 4; ++g) {
                int group = g == 3 && menu.locked ? 4 : g;
                if (state(group, k)) layer(names.menuItem[group][k], kAt[group][0], kAt[group][1]);
            }
        }
    }
}

#define HOLO_SELF                                \
    HoloMemObject* o = self<HoloMemObject>(v);   \
    if (!o) return sq_throwerror(v, "SQHoloMem: not an instance");

void pushXYZ(HSQUIRRELVM v, float x, float y, float z, bool ints) {
    sq_newtable(v);
    const char* k[3] = {"x", "y", "z"};
    float c[3] = {x, y, z};
    for (int i = 0; i < 3; ++i) {
        sq_pushstring(v, k[i], -1);
        if (ints) sq_pushinteger(v, static_cast<SQInteger>(c[i]));
        else sq_pushfloat(v, c[i]);
        sq_newslot(v, -3, SQFalse);
    }
}
// A table's "x" / "y" / "z" as the exe reads them (0x563760: an integer or a float, else 0).
float tableNumber(HSQUIRRELVM v, SQInteger t, const char* key) {
    float f = 0.0f;
    if (sq_gettype(v, t) != OT_TABLE) return f;
    sq_pushstring(v, key, -1);
    if (SQ_SUCCEEDED(sq_get(v, t < 0 ? t - 1 : t))) {
        SQFloat x = 0;
        if (sq_gettype(v, -1) == OT_INTEGER || sq_gettype(v, -1) == OT_FLOAT) {
            sq_getfloat(v, -1, &x);
            f = static_cast<float>(x);
        }
        sq_pop(v, 1);
    }
    return f;
}

// The task flags (thunks 0x51f918 ff. to the shared slots).
SQInteger holoSetPriority(HSQUIRRELVM v) {
    HOLO_SELF
    host(v).setDrawPriority(o, argI(v, 2));
    return 0;
}
SQInteger holoGetPriority(HSQUIRRELVM v) {
    HOLO_SELF
    return pushInt(v, host(v).drawPriority(o));
}
#define HOLO_FLAG(Set, Get, member)       \
    SQInteger Set(HSQUIRRELVM v) {        \
        HOLO_SELF                         \
        o->member = argI(v, 2);           \
        return 0;                         \
    }                                     \
    SQInteger Get(HSQUIRRELVM v) {        \
        HOLO_SELF                         \
        return pushInt(v, o->member);     \
    }
HOLO_FLAG(holoSetErase, holoGetErase, erase)
HOLO_FLAG(holoSetLock, holoGetLock, lock)
HOLO_FLAG(holoSetDisused, holoGetDisused, disused)
HOLO_FLAG(holoSetHidable, holoGetHidable, hidable)
#undef HOLO_FLAG

// init (0x522040): the camera's target at 0 (its eye (0, 0, -1000)), the tweens at 0, the light at
// (0, 0, -800), the camera's projection (Ortho, the screen's size, 1 .. 8000) and the grid made
// (0x525ac0: the 1024 ids, the menu 130 wide, the grid view an identity); answers 0.
SQInteger holoInit(HSQUIRRELVM v) {
    HOLO_SELF
    auto& h = host(v);
    for (Tween* t : {&o->cameraMove, &o->cameraRotate, &o->lightMove, &o->lightRotate}) jump(*t, {0.0f, 0.0f, 0.0f});
    o->camWidth = static_cast<float>(h.screenWidth());
    o->camHeight = static_cast<float>(h.screenHeight());
    o->camProj = Mat4::orthographicLH(o->camWidth, o->camHeight, 1.0f, 8000.0f);
    o->setCamera(false);
    o->setLight();
    o->cubes.clear();
    o->usedIds.clear();
    o->freeIds.clear();
    for (int32_t i = 0; i < 0x400; ++i) o->freeIds.push_back(i);
    o->page = 0;
    o->menuClickId = -1;
    o->menuCube = -1;
    o->gridView = Mat4{};
    o->menu = HoloMenu{};
    o->ready = true;
    return pushInt(v, 0);
}
// finalize (0x522440): the grid released; 0.
SQInteger holoFinalize(HSQUIRRELVM v) {
    HOLO_SELF
    o->cubes.clear();
    o->usedIds.clear();
    o->freeIds.clear();
    o->menu = HoloMenu{};
    o->ready = false;
    return pushInt(v, 0);
}
// rotateCamera / moveCamera (x, y, z, time, curve) (0x520340 / 0x520420): the tween, then the grid's
// view (+0x90, 0x5288d0) made from where the tweens are going: the eye (0, 0, -1000) turned by the
// rotation (RotationXYZ) from the target, up (0, 1, 0) turned, LookAt, times the camera's projection.
void gridViewFromTweens(HoloMemObject* o) {
    Mat4 r = rotationXYZ(o->cameraRotate.dst);
    V3 eye = add(transformCoord(r, {0.0f, 0.0f, -1000.0f}), o->cameraMove.dst);
    V3 up = transformCoord(r, {0.0f, 1.0f, 0.0f});
    o->gridView = Mat4::lookAtLH(eye, o->cameraMove.dst, up) * o->camProj;
}
SQInteger holoRotateCamera(HSQUIRRELVM v) {
    HOLO_SELF
    o->cameraRotate.moveTo(argV3(v, 2), argI(v, 5), holoCurve(argI(v, 6)));
    gridViewFromTweens(o);
    return 0;
}
SQInteger holoMoveCamera(HSQUIRRELVM v) {
    HOLO_SELF
    o->cameraMove.moveTo(argV3(v, 2), argI(v, 5), holoCurve(argI(v, 6)));
    gridViewFromTweens(o);
    return 0;
}
// rotateLight / moveLight (x, y, z, time, curve) (0x520500 / 0x5205b0): the tween.
SQInteger holoRotateLight(HSQUIRRELVM v) {
    HOLO_SELF
    o->lightRotate.moveTo(argV3(v, 2), argI(v, 5), holoCurve(argI(v, 6)));
    return 0;
}
SQInteger holoMoveLight(HSQUIRRELVM v) {
    HOLO_SELF
    o->lightMove.moveTo(argV3(v, 2), argI(v, 5), holoCurve(argI(v, 6)));
    return 0;
}
// focusFace(page, time, curve) (0x520660 -> 0x526d60): the grid's page; the cubes on it tween their
// colour to white, the others to 0.2509804 (curve < 0x3d, else 0).
SQInteger holoFocusFace(HSQUIRRELVM v) {
    HOLO_SELF
    o->page = argI(v, 2);
    int32_t time = argI(v, 3), curve = holoCurve(argI(v, 4));
    for (int32_t id : o->usedIds) {
        HoloCube& c = o->cubes[id];
        if (c.page == o->page) c.color.moveTo({1.0f, 1.0f, 1.0f}, time, curve);
        else c.color.moveTo({0.2509804f, 0.2509804f, 0.2509804f}, time, curve);
    }
    return 0;
}
// rotateThumb(x, y, z, time, curve) (0x5206b0 -> 0x526f00): every cube's thumbnail rotation.
SQInteger holoRotateThumb(HSQUIRRELVM v) {
    HOLO_SELF
    V3 r = argV3(v, 2);
    int32_t time = argI(v, 5), curve = holoCurve(argI(v, 6));
    for (int32_t id : o->usedIds) o->cubes[id].thumbRotate.moveTo(r, time, curve);
    return 0;
}
// setThumbColor(id, r, g, b, time, curve) (0x520770 -> 0x526f80): that cube's thumbnail colour.
SQInteger holoSetThumbColor(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    if (o->used(id)) o->cubes[id].thumbColor.moveTo(argV3(v, 3), argI(v, 6), holoCurve(argI(v, 7)));
    return 0;
}
// addCube(x, y, z, picture, width, height, page) (0x520910 -> 0x526a90): the next free id's cube
// (0x52dee0) at that grid index, size 130, colour 0xff404040 and the page (0x52e890), its thumbnail
// (0x52ed00: the picture on a width x height quad) and its position the index x 143 at once; answers
// the id. With no id free the exe answers what its register held (fitted: -1).
SQInteger holoAddCube(HSQUIRRELVM v) {
    HOLO_SELF
    if (o->freeIds.empty()) return pushInt(v, -1);
    int32_t id = o->freeIds.front();
    o->freeIds.erase(o->freeIds.begin());
    o->usedIds.push_back(id);
    HoloCube c;
    for (int i = 0; i < 3; ++i) c.index[i] = argI(v, 2 + i);
    c.size = 130.0f;
    c.page = argI(v, 8);
    setKeepFrom(c.hue, 0.0f, 1.0f, 5000, 0);  // 0x52dee0: +0x1158 0 -> 1 over 5000 ms
    setKeepFrom(c.rainbowMix, 0.0f, 0.0f, 0, 0);
    jump(c.color, {64.0f / 255.0f, 64.0f / 255.0f, 64.0f / 255.0f});
    c.thumb = argString(v, 5);
    c.thumbW = static_cast<float>(argI(v, 6));
    c.thumbH = static_cast<float>(argI(v, 7));
    c.picture = o->picture(c.thumb, false);
    jump(c.position, {c.index[0] * 143.0f, c.index[1] * 143.0f, c.index[2] * 143.0f});
    o->cubes[id] = std::move(c);
    return pushInt(v, id);
}
// deleteCube(id) (0x520980 -> 0x526ca0): a used id's cube freed, the id back at the free list's end.
SQInteger holoDeleteCube(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    auto it = std::find(o->usedIds.begin(), o->usedIds.end(), id);
    if (it == o->usedIds.end()) return 0;
    o->usedIds.erase(it);
    o->cubes.erase(id);
    o->freeIds.push_back(id);
    return 0;
}
// moveCube(id, x, y, z, time, curve) (0x5209a0 -> 0x527000): the position tween to the index x 143,
// the index kept.
SQInteger holoMoveCube(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    if (!o->used(id)) return 0;
    HoloCube& c = o->cubes[id];
    for (int i = 0; i < 3; ++i) c.index[i] = argI(v, 3 + i);
    c.position.moveTo({c.index[0] * 143.0f, c.index[1] * 143.0f, c.index[2] * 143.0f}, argI(v, 6), holoCurve(argI(v, 7)));
    return 0;
}
// scaleCube(id, scale, time, curve) (0x5209f0 -> 0x527160: the curve passed as given) /
// rotateCube(id, x, y, z, time, curve) (0x520a40 -> 0x527230): a negative id every cube.
SQInteger holoScaleCube(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    float s = argFloat(v, 3);
    for (int32_t k : o->usedIds) {
        if (id < 0 || k == id) o->cubes[k].scale.moveTo({s, 0.0f, 0.0f}, argI(v, 4), argI(v, 5));
    }
    return 0;
}
SQInteger holoRotateCube(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    for (int32_t k : o->usedIds) {
        if (id < 0 || k == id) o->cubes[k].rotation.moveTo(argV3(v, 3), argI(v, 6), holoCurve(argI(v, 7)));
    }
    return 0;
}
// getCubeIndex(id) (0x520b10): {x, y, z} the cube's grid index, null for no such cube.
SQInteger holoGetCubeIndex(HSQUIRRELVM v) {
    HOLO_SELF
    HoloCube* c = o->used(argI(v, 2)) ? o->cube(argI(v, 2)) : nullptr;
    if (!c) {
        sq_pushnull(v);
        return 1;
    }
    pushXYZ(v, static_cast<float>(c->index[0]), static_cast<float>(c->index[1]), static_cast<float>(c->index[2]), true);
    return 1;
}
// setCubeClickable(id, on) (0x520c60, +0x1148) / getCubeClickable(id) (0x520ca0: 0 for no cube).
SQInteger holoSetCubeClickable(HSQUIRRELVM v) {
    HOLO_SELF
    if (HoloCube* c = o->cube(argI(v, 2))) c->clickable = argI(v, 3);
    return 0;
}
SQInteger holoGetCubeClickable(HSQUIRRELVM v) {
    HOLO_SELF
    HoloCube* c = o->cube(argI(v, 2));
    return pushInt(v, c ? c->clickable : 0);
}
// setCubeLock(id, lock) (0x521ee0 -> 0x52f910, which loads the lock model) / eraseCubeLock(id)
// (0x521f20 -> 0x52fe60). Fitted: the lock model is not drawn; the flag is kept.
SQInteger holoSetCubeLock(HSQUIRRELVM v) {
    HOLO_SELF
    if (HoloCube* c = o->cube(argI(v, 2))) c->locked = argI(v, 3);
    return 0;
}
SQInteger holoEraseCubeLock(HSQUIRRELVM v) {
    HOLO_SELF
    if (HoloCube* c = o->cube(argI(v, 2))) c->locked = 0;
    return 0;
}
// getUsingCubeID (0x521ff0): an array of the used ids in the order handed out.
SQInteger holoGetUsingCubeID(HSQUIRRELVM v) {
    HOLO_SELF
    sq_newarray(v, 0);
    for (int32_t id : o->usedIds) {
        sq_pushinteger(v, id);
        sq_arrayappend(v, -2);
    }
    return 1;
}
// getCubePosition(id, corner) (0x521380 -> 0x5285f0): the point (0, 0, -65), a corner 0 .. 3 moved
// (-32.5, 32.5), (32.5, 32.5), (-32.5, -32.5), (32.5, -32.5), turned by the cube's rotation
// (RotationZXY), at the cube's position, through the grid's view (+0x90: where rotateCamera /
// moveCamera last sent the camera) and the viewport: screen pixels and depth. Null for no such cube.
SQInteger holoGetCubePosition(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    HoloCube* c = o->used(id) ? o->cube(id) : nullptr;
    if (!c) {
        sq_pushnull(v);
        return 1;
    }
    int32_t corner = argI(v, 3);
    V3 p{0.0f, 0.0f, -65.0f};
    static const float kCorner[4][2] = {{-32.5f, 32.5f}, {32.5f, 32.5f}, {-32.5f, -32.5f}, {32.5f, -32.5f}};
    if (corner >= 0 && corner < 4) p[0] += kCorner[corner][0], p[1] += kCorner[corner][1];
    p = add(c->position.now, transformCoord(rotationXYZ(c->rotation.now), p));
    p = transformCoord(o->gridView, p);
    p = transformCoord(viewport(static_cast<float>(host(v).screenWidth()), static_cast<float>(host(v).screenHeight())), p);
    pushXYZ(v, p[0], p[1], p[2], false);
    return 1;
}
// getScrollDir (0x521490): (0, 1, 0) through the viewport's inverse (as a point), then the camera's
// inverse view-projection without its translation; getFrontDir (0x521610): (0, 0, 1) through that,
// normalised. {x, y, z}.
Mat4 noTranslation(Mat4 m) {
    m.at(3, 0) = m.at(3, 1) = m.at(3, 2) = 0.0f;
    return m;
}
SQInteger holoGetScrollDir(HSQUIRRELVM v) {
    HOLO_SELF
    auto& h = host(v);
    Mat4 vpt;
    vpt.at(0, 0) = static_cast<float>(h.screenWidth() / 2);
    vpt.at(1, 1) = static_cast<float>(-(h.screenHeight() / 2));
    V3 d = transformCoord(inverse(vpt), {0.0f, 1.0f, 0.0f});
    d = transform(noTranslation(inverse(o->viewProjection())), d);
    pushXYZ(v, d[0], d[1], d[2], false);
    return 1;
}
SQInteger holoGetFrontDir(HSQUIRRELVM v) {
    HOLO_SELF
    V3 d = normalize(transform(noTranslation(inverse(o->viewProjection())), {0.0f, 0.0f, 1.0f}));
    pushXYZ(v, d[0], d[1], d[2], false);
    return 1;
}
// calcCameraDir(rotation, target) (0x521720): for a camera at that rotation looking at that target
// (the eye (0, 0, -1000) turned, up (0, 1, 0), LookAt), {scroll_dir: (0, 1, 0) through the viewport's
// inverse (the full viewport: 0x521720 sets only the scale, as getScrollDir) and the inverse of view x
// Ortho(screen, 1, 8000) without translation; front: (0, 0, 1) through the view's inverse without
// translation, normalised}.
SQInteger holoCalcCameraDir(HSQUIRRELVM v) {
    HOLO_SELF
    auto& h = host(v);
    V3 rot{tableNumber(v, 2, "x"), tableNumber(v, 2, "y"), tableNumber(v, 2, "z")};
    V3 at{tableNumber(v, 3, "x"), tableNumber(v, 3, "y"), tableNumber(v, 3, "z")};
    Mat4 r = rotationXYZ(rot);
    V3 eye = add(transformCoord(r, {0.0f, 0.0f, -1000.0f}), at);
    Mat4 view = Mat4::lookAtLH(eye, at, {0.0f, 1.0f, 0.0f});
    Mat4 proj = Mat4::orthographicLH(static_cast<float>(h.screenWidth()), static_cast<float>(h.screenHeight()), 1.0f, 8000.0f);
    V3 front = normalize(transform(noTranslation(inverse(view)), {0.0f, 0.0f, 1.0f}));
    Mat4 vpt;
    vpt.at(0, 0) = static_cast<float>(h.screenWidth() / 2);
    vpt.at(1, 1) = static_cast<float>(-(h.screenHeight() / 2));
    V3 scroll = transformCoord(inverse(vpt), {0.0f, 1.0f, 0.0f});
    scroll = transform(noTranslation(inverse(view * proj)), scroll);
    sq_newtable(v);
    sq_pushstring(v, "scroll_dir", -1);
    pushXYZ(v, scroll[0], scroll[1], scroll[2], false);
    sq_newslot(v, -3, SQFalse);
    sq_pushstring(v, "front", -1);
    pushXYZ(v, front[0], front[1], front[2], false);
    sq_newslot(v, -3, SQFalse);
    return 1;
}
// mouseHitCheck (0x521140 -> 0x528ab0): the pointer's segment from the near plane to the far plane
// (the viewport's and the camera's inverses) picked against the cubes; the id, or -1.
SQInteger holoMouseHitCheck(HSQUIRRELVM v) {
    HOLO_SELF
    if (!o->ready) return pushInt(v, -1);
    return pushInt(v, o->pick(o->pointerNear(), o->pointerFar()));
}
// setMode (0x521e00, +0x64c) / setStop (0x522be0, +0x648).
SQInteger holoSetMode(HSQUIRRELVM v) {
    HOLO_SELF
    o->mode = argI(v, 2);
    return 0;
}
SQInteger holoSetStop(HSQUIRRELVM v) {
    HOLO_SELF
    o->stop = argI(v, 2);
    return 0;
}
// showMenu(id, lock, save, load, delete, lock item) (0x521e10 -> 0x527440): on a used cube, the
// items' enables (0x52dcc0), the lock sign, shown, enabled, no item, at the cube's position and
// rotation at once, then the menu's frame (0x52d200) run at once; the grid's +0x8c the id.
SQInteger holoShowMenu(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    if (!o->ready || !o->used(id)) return 0;
    HoloCube& c = o->cubes[id];
    for (int i = 0; i < 4; ++i) o->menu.enable[i] = argI(v, 4 + i);
    o->menu.locked = argI(v, 3);
    o->menu.shown = 1;
    o->menu.disabled = 0;
    o->menu.item = 0;
    o->menu.position = c.position.now;
    o->menu.rotation = c.rotation.now;
    o->stepMenu(host(v));  // 0x527440 runs the menu's frame (0x52d200) at once
    o->menuCube = id;
    return 0;
}
// hideMenu (0x521e40): no item, not shown, the grid's +0x8c -1. enableMenu / disableMenu (0x521e70 /
// 0x521e90): the menu's +0x174. getMenuClickID (0x521eb0: the grid's +0x88) / clearMenuClickID
// (0x521ec0: -1).
SQInteger holoHideMenu(HSQUIRRELVM v) {
    HOLO_SELF
    o->menu.item = 0;
    o->menu.shown = 0;
    o->menuCube = -1;
    return 0;
}
SQInteger holoEnableMenu(HSQUIRRELVM v) {
    HOLO_SELF
    o->menu.disabled = 0;
    return 0;
}
SQInteger holoDisableMenu(HSQUIRRELVM v) {
    HOLO_SELF
    o->menu.disabled = 1;
    return 0;
}
SQInteger holoGetMenuClickID(HSQUIRRELVM v) {
    HOLO_SELF
    return pushInt(v, o->menuClickId);
}
SQInteger holoClearMenuClickID(HSQUIRRELVM v) {
    HOLO_SELF
    o->menuClickId = -1;
    return 0;
}
// changeThumbStart(id, picture, time, time2) (0x520840 -> 0x52f050): on a used cube, the picture
// kept (+0x1dc) for changeThumbEnd, the time (+0x1d4, +0x1d8), changing (+0x1d0); the exe also
// cuts the thumbnail into 6 x 8 tiles (render target +0x20, sprites +0x24 ..) that it turns over
// at random delays (CRandom +0x1f4 seeded from the clock) while changing. changeThumbEnd(id)
// (0x5208d0 -> 0x52f620): not changing; a kept picture becomes the thumbnail (0x52ed00, the same
// quad size) and is cleared, and the tiles' time left (+0x1d8) is the time again, run down by the
// cube's frames (0x530060), which keep the cube hovered until the tiles go. Not ported: the tiles'
// drawing (their sprites 0x41cb90 in the scene); the old thumbnail shows until End.
SQInteger holoChangeThumbStart(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    if (!o->used(id)) return 0;
    HoloCube& c = o->cubes[id];
    c.nextThumb = argString(v, 3);
    c.changeTime = static_cast<float>(static_cast<uint32_t>(argI(v, 4)));
    c.changeLeft = c.changeTime;
    c.changing = 1;
    c.tiles = true;
    return 0;
}
SQInteger holoChangeThumbEnd(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    if (!o->used(id)) return 0;
    HoloCube& c = o->cubes[id];
    c.changeLeft = c.changeTime;
    c.changing = 0;
    if (!c.nextThumb.empty()) {
        c.thumb = c.nextThumb;
        c.picture = o->picture(c.thumb, false);
        c.nextThumb.clear();
    }
    return 0;
}
// The numbers of a table's keys as the exe reads them (0x563760 then the type's test): an integer
// key's value as an integer (a float truncated, anything else 0) or as a float (an integer made a
// float, anything else 0).
int32_t tableInt(HSQUIRRELVM v, SQInteger t, const char* key) {
    int32_t r = 0;
    if (sq_gettype(v, t) != OT_TABLE) return r;
    sq_pushstring(v, key, -1);
    if (SQ_SUCCEEDED(sq_get(v, t < 0 ? t - 1 : t))) {
        if (sq_gettype(v, -1) == OT_FLOAT) {
            SQFloat f = 0;
            sq_getfloat(v, -1, &f);
            r = static_cast<int32_t>(static_cast<float>(f));
        } else if (sq_gettype(v, -1) == OT_INTEGER) {
            SQInteger i = 0;
            sq_getinteger(v, -1, &i);
            r = static_cast<int32_t>(i);
        }
        sq_pop(v, 1);
    }
    return r;
}
float unsignedArg(HSQUIRRELVM v, SQInteger idx) {
    uint32_t u = static_cast<uint32_t>(argI(v, idx));
    return static_cast<float>(static_cast<double>(u));
}

// setCubeOpen(id, time, time2) (0x521330 -> 0x531ff0, on a used cube): the open shape made for
// this cube's size (the vertices +-size / 2, white; the hinge axes and flaps from them), the
// shape's angles from 0 to 90 over the two times (curve 0), the cube open (+0x14, for good).
SQInteger holoSetCubeOpen(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    if (!o->ready || !o->used(id)) return 0;
    HoloCube& c = o->cubes[id];
    const float h = c.size * 0.5f, l = -h;
    o->openShape = {{{l, h, l}, {h, h, l}, {l, h, l}, {l, h, h}, {h, h, h}, {h, h, l}, {l, l, l},
                     {l, l, h}, {h, l, h}, {h, l, l}, {l, l, l}, {h, l, l}, {l, h, l}, {h, h, l}}};
    const auto& w = o->openShape;
    o->openAxis = {sub(w[4], w[3]), sub(w[3], w[7]), sub(w[7], w[8]), sub(w[8], w[4]), sub(w[10], w[11])};
    o->openFlap = {sub(w[0], w[3]), sub(w[2], w[3]), sub(w[10], w[7]), sub(w[5], w[4]), sub(w[12], w[10])};
    setKeepFrom(o->openA, 0.0f, 90.0f, argI(v, 3), 0);
    setKeepFrom(o->openB, 0.0f, 90.0f, argI(v, 4), 0);
    c.open = 1;
    return 0;
}
// setCubeRainbow(id, on, speed, time) (0x521f60 -> 0x52ffc0, on a used cube; speed and time read
// unsigned): on (+0x1154); the hue's time the speed (0x437560: re-evaluated if running); the mix
// from 1 to 0 over half the time when on, else from where it is to 1 over the time (curve 0).
SQInteger holoSetCubeRainbow(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    if (!o->ready || !o->used(id)) return 0;
    HoloCube& c = o->cubes[id];
    float speed = unsignedArg(v, 4), time = unsignedArg(v, 5);
    c.rainbow = argI(v, 3);
    c.hue.actionTime = speed;
    c.hue.refresh();
    if (c.rainbow != 0) setKeepFrom(c.rainbowMix, 1.0f, 0.0f, ftol(time * 0.5f), 0);
    else setKeepFrom(c.rainbowMix, c.rainbowMix.nowNoPower[0], 1.0f, ftol(time), 0);
    return 0;
}
// The currents' seed: one more for every current made (0x532760: ++DAT_005ddf98, which nothing
// else touches, so a count over the whole run).
int32_t gCurrentSeeds = 0;
// addElectricCurrent(start, dir, -, color, hop, back, life) (0x520ce0 -> 0x527320): start and dir
// {x, y, z} integers, the third table read but unused, color {r, g, b} numbers, the times
// unsigned; a current (0x532760 / 0x532970) at the start at once, its direction and base the dir,
// its life from 1 to 0 over `life` (curve 0), its colour and times; its random numbers seeded by
// the count of currents made.
SQInteger holoAddElectricCurrent(HSQUIRRELVM v) {
    HOLO_SELF
    if (!o->ready) return 0;
    HoloMemObject::Current k;
    k.random.seed(++gCurrentSeeds);
    V3 start{static_cast<float>(tableInt(v, 2, "x")), static_cast<float>(tableInt(v, 2, "y")),
             static_cast<float>(tableInt(v, 2, "z"))};
    V3 dir{static_cast<float>(tableInt(v, 3, "x")), static_cast<float>(tableInt(v, 3, "y")),
           static_cast<float>(tableInt(v, 3, "z"))};
    jump(k.place, start);
    k.dir = k.base = dir;
    k.hop = unsignedArg(v, 6);
    k.back = unsignedArg(v, 7);
    setKeepFrom(k.life, 1.0f, 0.0f, ftol(unsignedArg(v, 8)), 0);
    k.color = {tableNumber(v, 5, "r"), tableNumber(v, 5, "g"), tableNumber(v, 5, "b")};
    o->currents.push_back(std::move(k));
    return 0;
}
// The cubes' effects not ported: setCubeShineIn / Out (0x520c00 -> 0x5275d0 / 0x520c30 ->
// 0x527de0: the grid's shine sets, three models each placed on the cube's faces and faded in or
// out, and the cube kept hovered while it shines). Not ported: the models are the scene's
// (natives_model.cpp); here they change nothing.
SQInteger holoNothing(HSQUIRRELVM v) {
    HOLO_SELF
    return 0;
}

}  // namespace

ClassNatives holoMemNatives() {
    ClassNatives c;
    c.make = makeHoloMem;
    c.methods = {{"setPriority", holoSetPriority},
                 {"setLock", holoSetLock},
                 {"getLock", holoGetLock},
                 {"setDisused", holoSetDisused},
                 {"getDisused", holoGetDisused},
                 {"setHidable", holoSetHidable},
                 {"getHidable", holoGetHidable},
                 {"getPriority", holoGetPriority},
                 {"setErase", holoSetErase},
                 {"getErase", holoGetErase},
                 {"init", holoInit},
                 {"finalize", holoFinalize},
                 {"rotateCamera", holoRotateCamera},
                 {"rotateLight", holoRotateLight},
                 {"moveCamera", holoMoveCamera},
                 {"moveLight", holoMoveLight},
                 {"focusFace", holoFocusFace},
                 {"rotateThumb", holoRotateThumb},
                 {"setThumbColor", holoSetThumbColor},
                 {"changeThumbStart", holoChangeThumbStart},
                 {"changeThumbEnd", holoChangeThumbEnd},
                 {"addCube", holoAddCube},
                 {"deleteCube", holoDeleteCube},
                 {"moveCube", holoMoveCube},
                 {"scaleCube", holoScaleCube},
                 {"rotateCube", holoRotateCube},
                 {"getCubeIndex", holoGetCubeIndex},
                 {"addElectricCurrent", holoAddElectricCurrent},
                 {"mouseHitCheck", holoMouseHitCheck},
                 {"setCubeClickable", holoSetCubeClickable},
                 {"getCubeClickable", holoGetCubeClickable},
                 {"getCubePosition", holoGetCubePosition},
                 {"showMenu", holoShowMenu},
                 {"hideMenu", holoHideMenu},
                 {"enableMenu", holoEnableMenu},
                 {"disableMenu", holoDisableMenu},
                 {"getMenuClickID", holoGetMenuClickID},
                 {"clearMenuClickID", holoClearMenuClickID},
                 {"setCubeLock", holoSetCubeLock},
                 {"eraseCubeLock", holoEraseCubeLock},
                 {"setCubeRainbow", holoSetCubeRainbow},
                 {"setCubeShineIn", holoNothing},
                 {"setCubeShineOut", holoNothing},
                 {"getUsingCubeID", holoGetUsingCubeID},
                 {"calcCameraDir", holoCalcCameraDir},
                 {"getScrollDir", holoGetScrollDir},
                 {"getFrontDir", holoGetFrontDir},
                 {"setCubeOpen", holoSetCubeOpen},
                 {"setMode", holoSetMode},
                 {"setStop", holoSetStop}};
    return c;
}

}  // namespace nyan::diesel
