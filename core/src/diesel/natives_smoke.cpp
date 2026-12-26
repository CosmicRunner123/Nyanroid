// SQSmoke: smoke ribbons drawn from a picture (slow_damage_en.exe only: its own registration
// callback 0x401ad0 registers the class at 0x40b7f0; constructor 0x40b3a0, object 0xcbc bytes,
// vtable 0x5fccd8; update 0x40d3e0, matrix 0x40c670, draw 0x40db10 and 0x40ebf0). A task object with
// the sprites' kind of fade, move, scale, rotate, colour and frequency tweens, a transition and a
// list of layers (0x4b0 bytes each, +0xcb0): each layer a set of parameter tweens and random walks
// that bend a ribbon of nodes (core/src/diesel/smoke.cpp). The ribbons are the quads of a Mware
// sprite (+0xc4) textured with the picture, drawn with its blend mode, mask, surface, displacement
// map and transition: here one textured mesh item.

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "natives.hpp"
#include "nyan/diesel/camera.hpp"
#include "nyan/diesel/smoke.hpp"
#include "nyan/diesel/tween.hpp"

namespace nyan::diesel {

namespace {

// The scalar keys (addLayer and setLayerParameter, 0x4100f0 / 0x40f5f0) and their tweens.
const std::pair<const char*, Tween SmokeLayer::*> kScalars[] = {
    {"width", &SmokeLayer::width},
    {"wave_x", &SmokeLayer::waveX},
    {"wave_y", &SmokeLayer::waveY},
    {"break_y", &SmokeLayer::breakY},
    {"spread_x", &SmokeLayer::spreadX},
    {"amp_y", &SmokeLayer::ampY},
    {"speed_y", &SmokeLayer::speedY},
    {"tickness", &SmokeLayer::tickness},
    {"length", &SmokeLayer::length},
    {"tail_length", &SmokeLayer::tailLength},
    {"phase_shift", &SmokeLayer::phaseShift},
    {"fade", &SmokeLayer::fade},
    {"wind", &SmokeLayer::wind},
};
// The noise keys (each a sub-table: 0x40f4e0).
const std::pair<const char*, SmokeLayer::Noise> kNoises[] = {
    {"width_noise", SmokeLayer::WidthNoise}, {"width_phase_noise", SmokeLayer::WidthPhaseNoise},
    {"break_y_noise", SmokeLayer::BreakYNoise}, {"amp_y_noise", SmokeLayer::AmpYNoise},
    {"phase_noise", SmokeLayer::PhaseNoise}, {"wind_noise", SmokeLayer::WindNoise},
};

constexpr float kDegrees = 0.0174532924f;

struct SmokeObject final : NativeObject, FrameTask, Drawable {
    ScriptHost::Impl* host;
    float timeScale = 1.0f;                 // +0xc0
    Tween move{3, 0.0f, 0.0f, 0.0f};        // +0xaa0 (now +0xac4)
    Tween fade{1, 0.0f};                    // +0xaec (now +0xb00): src and dst 0 (0x40b3a0)
    Tween scale{3, 1.0f, 1.0f, 1.0f};       // +0xb18 (now +0xb3c)
    Tween rotate{3, 0.0f, 0.0f, 0.0f};      // +0xb64 (now +0xb88): degrees
    Tween color{3, 1.0f, 1.0f, 1.0f};       // +0xbb0 (now +0xbdc; a Vector4D tween, w 1)
    Tween transition{1, 0.0f};              // +0xc0c (now +0xc20)
    Tween frequency{1, 0.0f};               // +0xc38 (now +0xc4c): src and dst 0 (0x40b3a0)
    float transitionParam = 0.0f;           // +0xc64
    int32_t transitionChanged = 0;          // +0xc68: handed to the sprite at the next draw
    std::string transitionFile;             // +0xc6c
    std::string rule;                       // the sprite's rule picture (the file, if it loads)
    // What the sprite last got (CSprite2D 0x10022730: the threshold clamped to 0 .. 1 and the
    // softness; the draw hands them over while +0xc68 is set).
    float ruleNow = 0.0f, ruleRate = 0.0f;
    // The Mware sprite (+0xc4, a CSprite2D_Export create makes for the picture): its blend mode (1
    // from create), and the UV offset (0, 1e-5) create gives it, which makes its sampler wrap.
    bool made = false;
    std::string picture;
    int pictureW = 0, pictureH = 0;         // +0xc8c / +0xc90 (floats there)
    int32_t blendMode = 1;
    std::shared_ptr<const DisplacementMap> displacement;  // +0xc98
    std::shared_ptr<const CameraView> camera;             // +0xc9c
    std::array<float, 3> cameraScale{1.0f, 1.0f, 1.0f};   // +0xca0
    float cameraDepth = 0.0f;                             // +0xcac
    SmokeSystem sys;                        // the nodes +0xc8, +0xd4, the CRandom +0xd8, the layers +0xcb0

    SmokeObject(ScriptHost::Impl* h, std::string n) : host(h) {
        taskName = std::move(n);
        created = h->clock.milliTime;
        // CRandom's constructor seeds from timeGetTime() (Fitted: the host's seed plus the milli
        // time, as the sprites' generators).
        sys.random.seed(h->randomSeed + static_cast<int32_t>(h->clock.milliTime));
        h->addTask(this);
        h->addDrawable(this, 0, created);
    }
    ~SmokeObject() override {
        host->removeTask(this);
        host->removeDrawable(this);
    }
    Drawable* drawable() override { return this; }

    std::vector<Tween*> ownTweens() { return {&move, &fade, &scale, &rotate, &color, &transition, &frequency}; }

    // The update (0x40d3e0): the step (frame speed x 16.67 ms x the time scale x the frequency,
    // within 0 .. the frame's limit, taken first), no nodes used, the move, fade, scale, rotate,
    // transition (marking it changed), frequency and colour tweens, then the layers.
    void update(ScriptHost::Impl& h) override {
        float dt = h.clock.frameSpeed * 16.666666f * timeScale * frequency.now[0];
        if (0.0f > dt) dt = 0.0f;
        else dt = std::min(dt, std::max(h.clock.maxFrameTime, 0.0f));
        sys.used = 0;
        move.step(h.clock);
        fade.step(h.clock);
        scale.step(h.clock);
        rotate.step(h.clock);
        if (transition.step(h.clock)) transitionChanged = 1;
        frequency.step(h.clock);
        color.step(h.clock);
        sys.pictureHeight = static_cast<float>(pictureH);
        sys.update(h.clock, dt, color.now, h.smokeWindCounter);
    }

    // The matrix (vtable slot 6, 0x40c670), the build (slot 22, 0x40db10) and the draw (slot 21,
    // 0x40ebf0: the sprite at alpha 1 when the fade is above 0, not erased): the ribbons as one
    // textured mesh on the object's target.
    void emit(ScriptHost::Impl& h, std::vector<DrawItem>& out) override {
        if (!made || !(fade.now[0] > 0.0f)) return;
        float now = ruleNow, rate = ruleRate;
        if (transitionChanged) {
            now = std::clamp(transition.now[0], 0.0f, 1.0f);
            rate = transitionParam;
            if (!h.previewing) ruleNow = now, ruleRate = rate, transitionChanged = 0;
        }
        // The target's size (0x40dc8d: the smoke's vtable +0x50, 0x471c10, its surface (+0xb8; else
        // its parent's, +0xb4 vtable +0x98: none, link does nothing); that one's vtable +0x84,
        // 0x47fa10, its Mware render target (+0xc0), whose vtable +0x18 (CRenderTargetTexture
        // 0x1002f1a0: +0x70) gives the size; no surface or no texture: the screen's, app +0x11c /
        // +0x120): the layout's, the surface's size (a render target's own, a mask's that of what
        // it is on) or the screen's.
        const float w = static_cast<float>(h.layoutWidth), ht = static_cast<float>(h.layoutHeight);
        // 0x40c670: the scale, the negated angles, the move (y up; with a camera, scaled about the
        // target's centre), then the target's top-left at the origin. No parent (link does nothing).
        float mx = move.now[0], my = move.now[1];
        if (camera) {
            mx = mx * cameraScale[0] + (w - w * cameraScale[0]) * 0.5f;
            my = cameraScale[1] * my + (ht - cameraScale[1] * ht) * 0.5f;  // Fitted: the y term as x's
        }
        const Mat4 rot = Mat4::rotationZXY(-rotate.now[0] * kDegrees, -rotate.now[1] * kDegrees, -rotate.now[2] * kDegrees);
        Mat4 world = Mat4::scaling(scale.now[0], scale.now[1], scale.now[2]);
        world *= rot;
        world *= Mat4::translation(mx, -my, move.now[2]);
        world *= Mat4::translation(w * -0.5f, ht * 0.5f, 0.0f);
        // 0x40db10: y turned over, the camera's scale, the world, then the view: the camera's, else
        // the eye at z = -1000 and an orthographic view of the target (depth 0 .. 120000).
        SmokeView view;
        view.toClip = Mat4::scaling(1.0f, -1.0f, 1.0f);
        view.toClip *= Mat4::scaling(cameraScale[0], cameraScale[1], cameraScale[2]);
        view.toClip *= world;
        if (camera) {
            view.toClip *= Mat4::lookAtLH(camera->eye, camera->target, camera->up);
            if (camera->ortho) view.toClip *= Mat4::orthographicLH(w, ht, camera->nearZ, camera->farZ);
            else view.toClip *= Mat4::perspectiveFovLH(camera->fov * kDegrees, w / ht, camera->nearZ, camera->farZ);
            // The camera's direction (0x40e027: the Mware camera's vtable +0x24, Mware.dll 0x1002ec40 ->
            // Vector3D's operator- 0x100020f0): the eye (+0x190) less the target (+0x19c) as the view
            // was given them (slot +0x18 -> +0x1c, 0x1002eb60), not normalized: a free camera's target is
            // the eye plus its unit forward; a fixed look-at's is the point, its distance kept.
            view.viewDir = {camera->eye[0] - camera->target[0], camera->eye[1] - camera->target[1],
                            camera->eye[2] - camera->target[2]};
        } else {
            view.toClip *= Mat4::lookAtLH({0.0f, 0.0f, -1000.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
            view.toClip *= Mat4::orthographicLH(w, ht, 0.0f, 120000.0f);
        }
        view.rotation = rot;
        view.fade = fade.now[0];
        auto mesh = std::make_shared<std::vector<ParticleVertex>>();
        if (h.previewing) {
            // Smooth motion's preview: the build writes the nodes the next update reads, so it works
            // on a copy of those in use.
            SmokeSystem copy;
            copy.nodes.assign(sys.nodes.begin(), sys.nodes.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(sys.used, sys.nodes.size())));
            copy.used = sys.used;
            copy.layers = sys.layers;
            copy.pictureHeight = static_cast<float>(pictureH);
            copy.build(view, *mesh);
        } else {
            sys.pictureHeight = static_cast<float>(pictureH);
            sys.build(view, *mesh);
        }
        if (mesh->empty()) return;
        DrawItem d;
        d.kind = DrawItem::Kind::Texture;
        d.texture = picture;
        d.textureWidth = d.srcW = pictureW;
        d.textureHeight = d.srcH = pictureH;
        for (auto& c : d.color) c = {1.0f, 1.0f, 1.0f, 1.0f};  // the sprite's draw alpha; the mesh has its own
        // The quad: the mesh's bounds on the target (all of it if a vertex is behind the eye), for
        // the blends that read the target and for reports.
        float x0 = w, y0 = ht, x1 = 0.0f, y1 = 0.0f;
        for (const ParticleVertex& p : *mesh) {
            if (!(p.w > 0.0f)) {
                x0 = y0 = 0.0f, x1 = w, y1 = ht;
                break;
            }
            float px = (p.x / p.w + 1.0f) * 0.5f * w, py = (1.0f - p.y / p.w) * 0.5f * ht;
            x0 = std::min(x0, px), x1 = std::max(x1, px), y0 = std::min(y0, py), y1 = std::max(y1, py);
        }
        x0 = std::max(x0, 0.0f), y0 = std::max(y0, 0.0f), x1 = std::min(x1, w), y1 = std::min(y1, ht);
        d.quad.corner = {{{x0, y0, 1.0f}, {x1, y0, 1.0f}, {x0, y1, 1.0f}, {x1, y1, 1.0f}}};
        d.blendMode = blendMode;
        d.uvOffsetX = 0.0f, d.uvOffsetY = 1e-5f;
        if (!rule.empty()) {
            d.transitionRule = rule;
            d.transitionNow = now;
            d.transitionRate = rate;
        }
        if (displacement) {
            d.displacementMap = displacement->target;
            d.displacementScaleX = displacement->scaleX;
            d.displacementScaleY = displacement->scaleY;
        }
        d.smoothId = smoothId;  // a ribbon's nodes are the same ones from frame to frame, by their place in it
        d.mesh = std::move(mesh);
        out.push_back(std::move(d));
    }
};

NativeObject* make(HSQUIRRELVM v) { return new SmokeObject(&host(v), argString(v, 2)); }

#define SMOKE_SELF                                 \
    SmokeObject* o = self<SmokeObject>(v);         \
    if (!o) return sq_throwerror(v, "SQSmoke: not an instance");

SQInteger pushFloat(HSQUIRRELVM v, float f) {
    sq_pushfloat(v, f);
    return 1;
}
SQInteger pushInt(HSQUIRRELVM v, SQInteger i) {
    sq_pushinteger(v, i);
    return 1;
}
int32_t argI(HSQUIRRELVM v, SQInteger idx) { return static_cast<int32_t>(argInt(v, idx)); }

// A table's member as a float (0x40b640: an integer or a float) or an integer (0x40b6b0).
bool tableFloat(HSQUIRRELVM v, SQInteger table, const char* key, float& out) {
    sq_pushstring(v, key, -1);
    if (SQ_FAILED(sq_get(v, table))) return false;
    SQFloat f = 0;
    bool ok = SQ_SUCCEEDED(sq_getfloat(v, -1, &f));
    if (ok) out = f;
    sq_pop(v, 1);
    return ok;
}
bool tableInt(HSQUIRRELVM v, SQInteger table, const char* key, int32_t& out) {
    sq_pushstring(v, key, -1);
    if (SQ_FAILED(sq_get(v, table))) return false;
    SQInteger i = 0;
    bool ok = SQ_SUCCEEDED(sq_getinteger(v, -1, &i));
    if (ok) out = static_cast<int32_t>(i);
    sq_pop(v, 1);
    return ok;
}
// A noise key's sub-table (0x40f4e0): min, max, min_time, max_time (as unsigned, swapped if
// reversed), tempo; min and max swapped if reversed. False if the key is not there.
bool readNoise(HSQUIRRELVM v, SQInteger table, const char* key, SmokeNoise& n) {
    sq_pushstring(v, key, -1);
    if (SQ_FAILED(sq_get(v, table))) return false;
    SQInteger sub = sq_gettop(v);
    tableFloat(v, sub, "min", n.min);
    tableFloat(v, sub, "max", n.max);
    int32_t a = static_cast<int32_t>(n.minTime), b = static_cast<int32_t>(n.maxTime);
    tableInt(v, sub, "min_time", a);
    tableInt(v, sub, "max_time", b);
    n.minTime = static_cast<uint32_t>(a), n.maxTime = static_cast<uint32_t>(b);
    if (n.maxTime < n.minTime) std::swap(n.minTime, n.maxTime);
    tableInt(v, sub, "tempo", n.tempo);
    if (n.min > n.max) std::swap(n.min, n.max);
    sq_pop(v, 1);
    return true;
}
std::array<float, 3> one(float x) { return {x, 0.0f, 0.0f}; }

// create(file): int (0x40c460): the old sprite, mask, displacement map and camera released; the
// picture's size kept (+0xc8c / +0xc90); a sprite made for it (graphics +0x98, room for 0x1fffe
// vertices) with blend mode 1, filtering and the UV offset (0, 1e-5); the nodes made again (0x10000,
// none used). -1 if the sprite is not made (Nyanroid: the picture does not load).
SQInteger create(HSQUIRRELVM v) {
    SMOKE_SELF
    auto& h = host(v);
    std::string file = argString(v, 2);
    o->displacement.reset();
    o->mask = 0;
    o->camera.reset();
    o->rule.clear();
    int w = 0, ht = 0;
    o->made = h.textureSize(file, w, ht);
    if (!o->made) {
        h.note(h.missing, file);
        return pushInt(v, -1);
    }
    o->picture = file;
    o->pictureW = w, o->pictureH = ht;
    o->blendMode = 1;
    o->sys.reset();
    return pushInt(v, 0);
}
SQInteger link(HSQUIRRELVM) { return 0; }  // 0x403db0: returns at once

// setTimeScale(s) (0x4110a0): the object's (+0xc0) and every tween's, the layers' too.
SQInteger setTimeScale(HSQUIRRELVM v) {
    SMOKE_SELF
    float s = argFloat(v, 2);
    o->timeScale = s;
    for (Tween* t : o->ownTweens()) t->timeScale = s;
    for (SmokeLayer& l : o->sys.layers) {
        for (Tween* t : l.tweens()) t->timeScale = s;
    }
    return 0;
}

// The "color" member as three numbers (r, g, b); false if any is missing.
bool tableColor(HSQUIRRELVM v, SQInteger table, std::array<float, 3>& c) {
    sq_pushstring(v, "color", -1);
    if (SQ_FAILED(sq_get(v, table))) return false;
    SQInteger t = sq_gettop(v);
    bool all = true;
    for (SQInteger i = 0; i < 3 && all; ++i) {
        sq_pushinteger(v, i);
        all = SQ_SUCCEEDED(sq_get(v, t));
        if (all) {
            SQFloat f = 0;
            all = SQ_SUCCEEDED(sq_getfloat(v, -1, &f));
            c[static_cast<size_t>(i)] = f;
            sq_pop(v, 1);
        }
    }
    sq_pop(v, 1);
    return all;
}

// addLayer(table) (0x4100f0): a layer with the defaults, then the table's keys (each tween resting
// at its value; alpha_tempo and tail_alpha_tempo pick the curves); nothing if the argument is not a
// table.
SQInteger addLayer(HSQUIRRELVM v) {
    SMOKE_SELF
    if (sq_gettype(v, 2) != OT_TABLE) return 0;
    SmokeLayer l;
    tableFloat(v, 2, "base_uv", l.baseUv);
    for (auto [k, member] : kScalars) {
        float x = (l.*member).now[0];
        tableFloat(v, 2, k, x);
        l.*member = Tween(1, x);
    }
    for (auto [k, which] : kNoises) readNoise(v, 2, k, l.noise[static_cast<size_t>(which)]);
    std::array<float, 3> c{1.0f, 1.0f, 1.0f};
    tableColor(v, 2, c);
    l.color = Tween(3, c[0], c[1], c[2]);
    tableInt(v, 2, "alpha_tempo", l.alphaTempo);
    tableInt(v, 2, "tail_alpha_tempo", l.tailAlphaTempo);
    for (Tween* t : l.tweens()) t->timeScale = o->timeScale;
    o->sys.layers.push_back(std::move(l));
    return 0;
}

// setLayerParameter(index, table, time, tempo) (0x40f5f0): for a layer that exists and a table, each
// scalar key there tweened from where it is to the value; each noise key read again (its value left
// where it is); the colour tweened.
SQInteger setLayerParameter(HSQUIRRELVM v) {
    SMOKE_SELF
    uint32_t index = static_cast<uint32_t>(argI(v, 2));
    if (sq_gettype(v, 3) != OT_TABLE || index >= o->sys.layers.size()) return 0;
    int32_t time = argI(v, 4), tempo = argI(v, 5);
    SmokeLayer& l = o->sys.layers[index];
    for (auto [k, member] : kScalars) {
        float x = 0;
        if (tableFloat(v, 3, k, x)) (l.*member).moveTo(one(x), time, tempo);
    }
    for (auto [k, which] : kNoises) readNoise(v, 3, k, l.noise[static_cast<size_t>(which)]);
    std::array<float, 3> c{1.0f, 1.0f, 1.0f};
    if (tableColor(v, 3, c)) l.color.moveTo(c, time, tempo);
    return 0;
}

// setSurface(name) (0x410ac0): drawn into the named object's render target, as the sprites';
// setMask(name) (0x410bc0): the named mask's texture masks the sprite; setDisplacementMap(name)
// (0x410d00): the named map's (the task's +0xf8) handed to the sprite, none for any other name.
SQInteger setSurface(HSQUIRRELVM v) {
    SMOKE_SELF
    setDrawableSurface(host(v), *o, argString(v, 2));
    return 0;
}
SQInteger setMask(HSQUIRRELVM v) {
    SMOKE_SELF
    setDrawableMask(host(v), *o, argString(v, 2));
    return 0;
}
SQInteger setDisplacementMap(HSQUIRRELVM v) {
    SMOKE_SELF
    o->displacement.reset();
    std::string name = argString(v, 2);
    FrameTask* task = name.empty() ? nullptr : host(v).findTask(name);
    if (task) o->displacement = displacementMapOf(*task);
    return 0;
}

// The height of the target an object draws on (setCamera 0x410fff..0x41102d: the surface's vtable
// +0x84, its Mware render target, +0x18 its size, as the draw's 0x40dc8d): a render target's own, a
// mask's that of the target it is on (as the layout sizes it, 0x4a6ce0); none: the screen's.
int targetHeight(ScriptHost::Impl& h, uint32_t surface) {
    for (int hop = 0; surface && hop < 2; ++hop) {
        Drawable* found = nullptr;
        for (const auto& e : h.drawList) {
            if (e.object->targetId() == surface && (e.object->isMask() || e.object->image())) {
                found = e.object;
                break;
            }
        }
        if (!found) break;
        if (!found->isMask()) return found->image()->srcH;
        surface = found->surface;  // a mask: the size of what it is on
    }
    return h.screenHeight();
}

// setCamera(name, depth, fov) (0x410e30): the scale (+0xca0) back to 1, the named camera (its view,
// the task's +0xc0) kept; with a depth above 0 and a perspective camera, the scale that makes the
// target's height fill the view at that depth: 2 depth tan(fov / 2) / height (the fov the camera's
// unless given above 0).
SQInteger setCamera(HSQUIRRELVM v) {
    SMOKE_SELF
    auto& h = host(v);
    o->cameraScale = {1.0f, 1.0f, 1.0f};
    o->camera.reset();
    std::string name = argString(v, 2);
    if (name.empty()) return 0;
    if (!h.findTask(name)) return 0;
    o->camera = cameraView(h, name);
    o->cameraDepth = argFloat(v, 3);
    float fov = argFloat(v, 4);
    if (o->camera && o->cameraDepth > 0.0f && !o->camera->ortho) {
        float f = fov > 0.0f ? fov : o->camera->fov;
        float t = std::tan(f * 0.00872664619f);
        float s = (t * o->cameraDepth + t * o->cameraDepth) / static_cast<float>(targetHeight(h, o->surface));
        o->cameraScale = {s, s, s};
    }
    return 0;
}
// setBlendMode(mode) (0x411070): handed to the sprite when it is made.
SQInteger setBlendMode(HSQUIRRELVM v) {
    SMOKE_SELF
    if (o->made) o->blendMode = argI(v, 2);
    return 0;
}

// move(x, y, time, tempo) (0x40ec90: z kept from now) / move3D (0x40ed40), scale(x, y, ...)
// (0x40ee20: z kept), rotate(x, y, z, ...) (0x40eed0), fade (0x40edf0), setFrequency (0x40ef80),
// setColor(_, r, g, b, time, tempo) (0x40efb0: the first argument unused): tweens from where they are.
SQInteger move(HSQUIRRELVM v) {
    SMOKE_SELF
    o->move.moveTo({argFloat(v, 2), argFloat(v, 3), o->move.now[2]}, argI(v, 4), argI(v, 5));
    return 0;
}
SQInteger move3D(HSQUIRRELVM v) {
    SMOKE_SELF
    o->move.moveTo({argFloat(v, 2), argFloat(v, 3), argFloat(v, 4)}, argI(v, 5), argI(v, 6));
    return 0;
}
SQInteger scale(HSQUIRRELVM v) {
    SMOKE_SELF
    o->scale.moveTo({argFloat(v, 2), argFloat(v, 3), o->scale.now[2]}, argI(v, 4), argI(v, 5));
    return 0;
}
SQInteger rotate(HSQUIRRELVM v) {
    SMOKE_SELF
    o->rotate.moveTo({argFloat(v, 2), argFloat(v, 3), argFloat(v, 4)}, argI(v, 5), argI(v, 6));
    return 0;
}
SQInteger fade(HSQUIRRELVM v) {
    SMOKE_SELF
    o->fade.moveTo(one(argFloat(v, 2)), argI(v, 3), argI(v, 4));
    return 0;
}
SQInteger setFrequency(HSQUIRRELVM v) {
    SMOKE_SELF
    o->frequency.moveTo(one(argFloat(v, 2)), argI(v, 3), argI(v, 4));
    return 0;
}
SQInteger setColor(HSQUIRRELVM v) {
    SMOKE_SELF
    o->color.moveTo({argFloat(v, 3), argFloat(v, 4), argFloat(v, 5)}, argI(v, 6), argI(v, 7));
    return 0;
}
// transition(src, dst, param, file, time, tempo) (0x40f350): the transition tween set from src to
// dst (time read as signed and made a float; tempo above 160: 0; a zero time jumps to dst), the
// parameter (+0xc64) and the file (+0xc6c) kept, the rule picture loaded for the sprite (Nyanroid:
// the file if it loads, as the sprites'), marked changed.
SQInteger transitionSet(HSQUIRRELVM v) {
    SMOKE_SELF
    float src = argFloat(v, 2), dst = argFloat(v, 3);
    o->transitionParam = argFloat(v, 4);
    std::string file = argString(v, 5);
    if (file != o->transitionFile || o->rule.empty()) {
        int w = 0, ht = 0;
        o->rule = !file.empty() && host(v).textureSize(file, w, ht) ? file : std::string();
    }
    o->transitionFile = file;
    int32_t time = argI(v, 6), tempo = argI(v, 7);
    if (tempo > 0xa0) tempo = 0;
    Tween& t = o->transition;
    t.timer = 0.0f;
    t.src[0] = src, t.dst[0] = dst;
    t.nowNoPower[0] = src, t.now[0] = t.power * src;
    t.tempo = tempo;
    t.actionTime = static_cast<float>(time);
    if (t.actionTime == 0.0f) {
        t.active = 0;
        t.src[0] = t.nowNoPower[0] = dst;
        t.now[0] = t.power * dst;
    } else if (src != dst) {
        t.active = 1;
    }
    o->transitionChanged = 1;
    return 0;
}

// The getters (0x411210 ff.): vectors to SQMATH_RET (app +0x50 +0x11c; the fourth 0), scalars
// returned. getColor and getColorTimer take an int they do not use (dispatchers 0x430c50 / 0x430be0).
SQInteger getVector(HSQUIRRELVM v, Tween SmokeObject::*member) {
    SMOKE_SELF
    const Tween& t = o->*member;
    host(v).setResult(t.now[0], t.now[1], t.now[2], 0.0f);
    return 0;
}
SQInteger getMove(HSQUIRRELVM v) { return getVector(v, &SmokeObject::move); }
SQInteger getScale(HSQUIRRELVM v) { return getVector(v, &SmokeObject::scale); }
SQInteger getRotate(HSQUIRRELVM v) { return getVector(v, &SmokeObject::rotate); }
SQInteger getColor(HSQUIRRELVM v) { return getVector(v, &SmokeObject::color); }
SQInteger getFade(HSQUIRRELVM v) {
    SMOKE_SELF
    return pushFloat(v, o->fade.now[0]);
}
SQInteger getFrequency(HSQUIRRELVM v) {
    SMOKE_SELF
    return pushFloat(v, o->frequency.now[0]);
}
SQInteger getTransitionFilename(HSQUIRRELVM v) {
    SMOKE_SELF
    sq_pushstring(v, o->transitionFile.c_str(), -1);
    return 1;
}
SQInteger timerOf(HSQUIRRELVM v, Tween SmokeObject::*member) {
    SMOKE_SELF
    return pushFloat(v, (o->*member).timer);
}
SQInteger getFadeTimer(HSQUIRRELVM v) { return timerOf(v, &SmokeObject::fade); }
SQInteger getMoveTimer(HSQUIRRELVM v) { return timerOf(v, &SmokeObject::move); }
SQInteger getScaleTimer(HSQUIRRELVM v) { return timerOf(v, &SmokeObject::scale); }
SQInteger getRotateTimer(HSQUIRRELVM v) { return timerOf(v, &SmokeObject::rotate); }
SQInteger getTransitionTimer(HSQUIRRELVM v) { return timerOf(v, &SmokeObject::transition); }
SQInteger getFrequencyTimer(HSQUIRRELVM v) { return timerOf(v, &SmokeObject::frequency); }
SQInteger getColorTimer(HSQUIRRELVM v) { return timerOf(v, &SmokeObject::color); }
// The setXTimer natives (0x411400 ff.): the timer within [0, time], running if it has a time,
// re-evaluated; the transition's marks it changed (0x4115c0).
SQInteger setTimerOf(HSQUIRRELVM v, Tween SmokeObject::*member) {
    SMOKE_SELF
    (o->*member).setTimer(argFloat(v, 2));
    return 0;
}
SQInteger setFadeTimer(HSQUIRRELVM v) { return setTimerOf(v, &SmokeObject::fade); }
SQInteger setMoveTimer(HSQUIRRELVM v) { return setTimerOf(v, &SmokeObject::move); }
SQInteger setScaleTimer(HSQUIRRELVM v) { return setTimerOf(v, &SmokeObject::scale); }
SQInteger setRotateTimer(HSQUIRRELVM v) { return setTimerOf(v, &SmokeObject::rotate); }
SQInteger setFrequencyTimer(HSQUIRRELVM v) { return setTimerOf(v, &SmokeObject::frequency); }
// setColorTimer(_, time) (0x411710: dispatcher 0x4314d0 checks an int then a float; the int is
// unused, the time the second argument).
SQInteger setColorTimer(HSQUIRRELVM v) {
    SMOKE_SELF
    o->color.setTimer(argFloat(v, 3));
    return 0;
}
SQInteger setTransitionTimer(HSQUIRRELVM v) {
    SMOKE_SELF
    o->transition.setTimer(argFloat(v, 2));
    o->transitionChanged = 1;
    return 0;
}

// The task object's flags (vtable +0x80 .. +0x94, shared stubs 0x432a4c ff.; the erase flag +0xbc:
// 0x40b5f0 / 0x40b600).
SQInteger setPriority(HSQUIRRELVM v) {
    SMOKE_SELF
    host(v).setDrawPriority(o, argI(v, 2));
    return 0;
}
SQInteger getPriority(HSQUIRRELVM v) {
    SMOKE_SELF
    return pushInt(v, host(v).drawPriority(o));
}
SQInteger setErase(HSQUIRRELVM v) {
    SMOKE_SELF
    o->erase = argI(v, 2);
    return 0;
}
SQInteger getErase(HSQUIRRELVM v) {
    SMOKE_SELF
    return pushInt(v, o->erase);
}
// serialize / deserialize(file) (vtable +0x88 / +0x8c: 0x413250 / 0x4136d0): the nodes, the
// generator and the layers in the save file the scripts opened under that name (the record:
// natives_vmstate.cpp); 1 when it is written or read, 0 when it is not.
SQInteger serialize(HSQUIRRELVM v) {
    SMOKE_SELF
    EngineState st;
    st.smoke = &o->sys;
    return pushInt(v, writeEngineRecord(*o->host, argString(v, 2), EngineRecord::Smoke, st) ? 1 : 0);
}
SQInteger deserialize(HSQUIRRELVM v) {
    SMOKE_SELF
    EngineState st;
    st.smoke = &o->sys;
    return pushInt(v, readEngineRecord(*o->host, argString(v, 2), EngineRecord::Smoke, st) ? 1 : 0);
}

}  // namespace

ClassNatives smokeNatives() {
    ClassNatives c;
    c.make = make;
    c.methods = {{"setPriority", setPriority},
                 {"getPriority", getPriority},
                 {"setErase", setErase},
                 {"getErase", getErase},
                 {"create", create},
                 {"link", link},
                 {"setTimeScale", setTimeScale},
                 {"addLayer", addLayer},
                 {"setSurface", setSurface},
                 {"setMask", setMask},
                 {"setCamera", setCamera},
                 {"setDisplacementMap", setDisplacementMap},
                 {"move", move},
                 {"move3D", move3D},
                 {"fade", fade},
                 {"scale", scale},
                 {"rotate", rotate},
                 {"setColor", setColor},
                 {"setFrequency", setFrequency},
                 {"transition", transitionSet},
                 {"setLayerParameter", setLayerParameter},
                 {"setBlendMode", setBlendMode},
                 {"getMove", getMove},
                 {"getFade", getFade},
                 {"getScale", getScale},
                 {"getRotate", getRotate},
                 {"getColor", getColor},
                 {"getFrequency", getFrequency},
                 {"getTransitionFilename", getTransitionFilename},
                 {"getFadeTimer", getFadeTimer},
                 {"getMoveTimer", getMoveTimer},
                 {"getScaleTimer", getScaleTimer},
                 {"getRotateTimer", getRotateTimer},
                 {"getTransitionTimer", getTransitionTimer},
                 {"getFrequencyTimer", getFrequencyTimer},
                 {"getColorTimer", getColorTimer},
                 {"setFadeTimer", setFadeTimer},
                 {"setMoveTimer", setMoveTimer},
                 {"setScaleTimer", setScaleTimer},
                 {"setRotateTimer", setRotateTimer},
                 {"setTransitionTimer", setTransitionTimer},
                 {"setFrequencyTimer", setFrequencyTimer},
                 {"setColorTimer", setColorTimer},
                 {"serialize", serialize},
                 {"deserialize", deserialize}};
    return c;
}

}  // namespace nyan::diesel
