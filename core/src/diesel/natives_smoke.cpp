// SQSmoke: smoke ribbons drawn from a picture (slow_damage_en.exe only: its own registration
// callback 0x401ad0 registers the class at 0x40b7f0; constructor 0x40b3a0, object 0xcbc bytes,
// vtable 0x5fccd8; update 0x40d3e0, matrix 0x40c670, draw 0x40db10). A task object with the
// sprites' kind of fade, move, scale, rotate, colour and frequency tweens, a transition and a list of
// layers (0x4b0 bytes each, +0xcb0): each layer a set of parameter tweens and random-walk ranges.
//
// Nyanroid keeps the state the natives set and read as the exe does and steps the tweens; the
// ribbons themselves (the layers' random walks 0x40d3e0, the node simulation 0x40cbc0 and the draw
// 0x40db10 through the primitive renderer at +0xc4) are not made or drawn (left, written down).

#include <array>
#include <map>
#include <string>
#include <vector>

#include "natives.hpp"
#include "nyan/diesel/tween.hpp"

namespace nyan::diesel {

namespace {

// A layer parameter's random walk (0x40f4e0 reads it; 0x40d3e0 re-targets the tween at its end to a
// random value in [min, max] over a random time in [min_time, max_time] along `tempo`, while
// max - min is above a small epsilon and max_time - min_time above 16). Defaults from addLayer.
struct NoiseRange {
    float min = 0.0f, max = 0.0f;
    uint32_t minTime = 3000, maxTime = 5000;
    int32_t tempo = 0x11;
    Tween value{1, 1.0f};
};

// One layer (addLayer 0x4100f0): the scalar parameters' tweens by key, the noises, the colour.
struct SmokeLayer {
    float baseUv = 0.0f;             // +0x4a4 "base_uv"
    std::map<std::string, Tween> p;  // the scalar keys below
    std::map<std::string, NoiseRange> noise;
    Tween color{3, 1.0f, 1.0f, 1.0f};  // +0x350 (a Vector4D tween; w stays 1)
    int32_t alphaTempo = 1;            // +0x39c "alpha_tempo"
    int32_t tailAlphaTempo = 2;        // +0x44c "tail_alpha_tempo"
};

// The scalar keys and their defaults, as addLayer reads them (and setLayerParameter tweens them,
// 0x40f5f0: width +0x1cc, wave_x +0x1f8, wave_y +0x224, break_y +0x250, spread_x +0x27c, amp_y
// +0x2a8, speed_y +0x2d4, tickness +0x300, length +0x388, tail_length +0x438, phase_shift +0x3e0,
// fade +0x40c, wind +0x490).
const std::pair<const char*, float> kScalars[] = {
    {"width", 400.0f},   {"wave_x", 1.5f},      {"wave_y", 2.5f},       {"break_y", 0.5f},  {"spread_x", 0.09f},
    {"amp_y", 45.0f},    {"speed_y", 3.0f},     {"tickness", 3.0f},     {"length", 1024.0f}, {"tail_length", 16.0f},
    {"phase_shift", 0.0f}, {"fade", 1.0f},      {"wind", 0.0f},
};
// The noise keys and their default ranges (min, max): width_noise +0x8, width_phase_noise +0xc8,
// break_y_noise +0x48, amp_y_noise +0x88, phase_noise +0x108, wind_noise +0x148.
const std::tuple<const char*, float, float> kNoises[] = {
    {"width_noise", 0.9f, 1.1f}, {"width_phase_noise", 0.0f, 0.3f}, {"break_y_noise", 0.9f, 1.1f},
    {"amp_y_noise", 0.9f, 1.1f}, {"phase_noise", 0.0f, 0.3f},       {"wind_noise", 0.9f, 1.1f},
};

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
    int32_t transitionChanged = 0;          // +0xc68: handed to the renderer at the next draw
    std::string transitionFile;             // +0xc6c
    bool made = false;                      // +0xc4: the renderer create made
    float pictureWidth = 0, pictureHeight = 0;  // +0xc8c / +0xc90
    int32_t blendMode = 0;
    std::string mask, displacement, cameraName;  // +0xc94 / +0xc98 / +0xc9c
    float cameraDepth = 0, cameraFov = 0;
    std::vector<SmokeLayer> layers;         // +0xcb0

    SmokeObject(ScriptHost::Impl* h, std::string n) : host(h) {
        taskName = std::move(n);
        created = h->clock.milliTime;
        h->addTask(this);
        h->addDrawable(this, 0, created);
    }
    ~SmokeObject() override {
        host->removeTask(this);
        host->removeDrawable(this);
    }
    Drawable* drawable() override { return this; }

    std::vector<Tween*> ownTweens() { return {&move, &fade, &scale, &rotate, &color, &transition, &frequency}; }

    // The update (0x40d3e0): the move, fade, scale, rotate, transition (marking it changed),
    // frequency and colour tweens, then each layer's.
    void update(ScriptHost::Impl& h) override {
        move.step(h.clock);
        fade.step(h.clock);
        scale.step(h.clock);
        rotate.step(h.clock);
        if (transition.step(h.clock)) transitionChanged = 1;
        frequency.step(h.clock);
        color.step(h.clock);
        for (SmokeLayer& l : layers) {
            for (auto& [k, t] : l.p) t.step(h.clock);
            for (auto& [k, n] : l.noise) n.value.step(h.clock);
            l.color.step(h.clock);
        }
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
bool readNoise(HSQUIRRELVM v, SQInteger table, const char* key, NoiseRange& n) {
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

// create(file): int (0x40c460): the renderer made again for the picture (its size kept); -1 if it
// cannot be made. Nyanroid: -1 when the picture does not load (fitted: the renderer's failure).
SQInteger create(HSQUIRRELVM v) {
    SMOKE_SELF
    auto& h = host(v);
    std::string file = argString(v, 2);
    int w = 0, ht = 0;
    o->made = h.textureSize(file, w, ht);
    if (!o->made) {
        h.note(h.missing, file);
        return pushInt(v, -1);
    }
    o->pictureWidth = static_cast<float>(w), o->pictureHeight = static_cast<float>(ht);
    return pushInt(v, 0);
}
SQInteger link(HSQUIRRELVM) { return 0; }  // 0x403db0: returns at once

// setTimeScale(s) (0x4110a0): the object's (+0xc0) and every tween's, the layers' too.
SQInteger setTimeScale(HSQUIRRELVM v) {
    SMOKE_SELF
    float s = argFloat(v, 2);
    o->timeScale = s;
    for (Tween* t : o->ownTweens()) t->timeScale = s;
    for (SmokeLayer& l : o->layers) {
        for (auto& [k, t] : l.p) t.timeScale = s;
        for (auto& [k, n] : l.noise) n.value.timeScale = s;
        l.color.timeScale = s;
    }
    return 0;
}

// addLayer(table) (0x4100f0): a layer with the defaults, then the table's keys; nothing if the
// argument is not a table.
SQInteger addLayer(HSQUIRRELVM v) {
    SMOKE_SELF
    if (sq_gettype(v, 2) != OT_TABLE) return 0;
    SmokeLayer l;
    tableFloat(v, 2, "base_uv", l.baseUv);
    for (auto [k, d] : kScalars) {
        float x = d;
        tableFloat(v, 2, k, x);
        l.p[k] = Tween(1, x);
        l.p[k].timeScale = o->timeScale;
    }
    for (auto [k, mn, mx] : kNoises) {
        NoiseRange n;
        n.min = mn, n.max = mx;
        readNoise(v, 2, k, n);
        l.noise[k] = n;
    }
    std::array<float, 3> c{1.0f, 1.0f, 1.0f};
    sq_pushstring(v, "color", -1);
    if (SQ_SUCCEEDED(sq_get(v, 2))) {
        SQInteger t = sq_gettop(v);
        for (SQInteger i = 0; i < 3; ++i) {
            sq_pushinteger(v, i);
            if (SQ_SUCCEEDED(sq_get(v, t))) {
                SQFloat f = 0;
                if (SQ_SUCCEEDED(sq_getfloat(v, -1, &f))) c[static_cast<size_t>(i)] = f;
                sq_pop(v, 1);
            }
        }
        sq_pop(v, 1);
    }
    l.color = Tween(3, c[0], c[1], c[2]);
    tableInt(v, 2, "alpha_tempo", l.alphaTempo);
    tableInt(v, 2, "tail_alpha_tempo", l.tailAlphaTempo);
    o->layers.push_back(std::move(l));
    return 0;
}

// setLayerParameter(index, table, time, tempo) (0x40f5f0): for a layer that exists and a table, each
// scalar key there tweened from where it is to the value; each noise key read again (its value left
// where it is); the colour tweened.
SQInteger setLayerParameter(HSQUIRRELVM v) {
    SMOKE_SELF
    uint32_t index = static_cast<uint32_t>(argI(v, 2));
    if (sq_gettype(v, 3) != OT_TABLE || index >= o->layers.size()) return 0;
    int32_t time = argI(v, 4), tempo = argI(v, 5);
    SmokeLayer& l = o->layers[index];
    for (auto [k, d] : kScalars) {
        float x = 0;
        if (tableFloat(v, 3, k, x)) l.p[k].moveTo(one(x), time, tempo);
    }
    for (auto [k, mn, mx] : kNoises) readNoise(v, 3, k, l.noise[k]);
    std::array<float, 3> c{1.0f, 1.0f, 1.0f};
    sq_pushstring(v, "color", -1);
    if (SQ_SUCCEEDED(sq_get(v, 3))) {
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
        if (all) l.color.moveTo(c, time, tempo);
        sq_pop(v, 1);
    }
    return 0;
}

// setSurface / setMask / setDisplacementMap(name) (0x410ac0 / 0x410bc0 / 0x410d00): the target drawn
// on, as the sprites'; the mask's and the map's names are kept for the renderer.
SQInteger setSurface(HSQUIRRELVM v) {
    SMOKE_SELF
    setDrawableSurface(host(v), *o, argString(v, 2));
    return 0;
}
SQInteger setMask(HSQUIRRELVM v) {
    SMOKE_SELF
    o->mask = argString(v, 2);
    return 0;
}
SQInteger setDisplacementMap(HSQUIRRELVM v) {
    SMOKE_SELF
    o->displacement = argString(v, 2);
    return 0;
}
// setCamera(name, depth, fov) (0x410e30): kept for the draw.
SQInteger setCamera(HSQUIRRELVM v) {
    SMOKE_SELF
    o->cameraName = argString(v, 2);
    o->cameraDepth = argFloat(v, 3);
    o->cameraFov = argFloat(v, 4);
    return 0;
}
// setBlendMode(mode) (0x411070): handed to the renderer when it is made.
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
// parameter (+0xc64) and the file (+0xc6c) kept, marked changed.
SQInteger transitionSet(HSQUIRRELVM v) {
    SMOKE_SELF
    float src = argFloat(v, 2), dst = argFloat(v, 3);
    o->transitionParam = argFloat(v, 4);
    o->transitionFile = argString(v, 5);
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

// The task object's flags (vtable +0x80 .. +0x94, shared stubs 0x432a4c ff.).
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
// serialize / deserialize(file) (vtable +0x88 / +0x8c: 0x413250 / 0x4136d0): the exe writes the
// ribbons' nodes, which Nyanroid does not make; the framework makes the smoke again and replays its
// last calls before it reads the record, so Nyanroid writes and reads nothing and reports success
// for a made smoke (fitted).
SQInteger serialize(HSQUIRRELVM v) {
    SMOKE_SELF
    return pushInt(v, o->made ? 1 : 0);
}
SQInteger deserialize(HSQUIRRELVM v) {
    SMOKE_SELF
    return pushInt(v, o->made ? 1 : 0);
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
