// SQModelCharacter's face natives and the morph natives SQModel and SQModelCharacter share
// (TokyoNecro_en.exe: the SQModelCharacter object 0x496f60 holds a Diesel::CModelCharacter at
// +0x49c, vtable 0x5af5b4, whose face is a CModelFace at +0x230). The state is model_character.hpp's;
// the morphs are model_morph.cpp's.

#include <algorithm>
#include <cstring>

#include "model_character.hpp"
#include "natives.hpp"
#include "natives_table.hpp"
#include "nyan/diesel/random.hpp"

namespace nyan::diesel {

namespace {

constexpr float kFrameMs = 16.666666f;  // 0x5b2d90

// A face by name as std::map's operator[] (0x5017a0) finds it: made (empty) if missing.
FaceDef& faceNamed(ModelFace& f, const std::string& name) { return f.faces[name]; }

// 0x4ff130 / 0x4ff1c0: the eye / mouth mesh's slot from a morph (CSceneModel +0xf0).
void eyeSlot(ModelCharacter& c, uint32_t slot, const std::string& morph) {
    if (c.setSlot(c.face->eyeMesh, slot, morph) >= 0 && slot < 2) c.face->eyeSlots[slot] = morph;
}
void mouthSlot(ModelCharacter& c, uint32_t slot, const std::string& morph) {
    if (c.setSlot(c.face->mouthMesh, slot, morph) >= 0 && slot < 2) c.face->mouthSlots[slot] = morph;
}

// setFace's change (0x4ff3c0): slot 1 of the eyes and the mouth to the new face's open eyes and
// closed mouth; the change runs at the face's speed (at once for 0); the queue's time from 0.
void changeFace(ModelCharacter& c, const std::string& name) {
    ModelFace& f = *c.face;
    FaceDef& d = faceNamed(f, name);
    eyeSlot(c, 1, d.eyeA);
    mouthSlot(c, 1, d.mouthA);
    f.changing = 1;
    f.mouth = 0.0f;
    f.mouthChange = 0.0f;
    f.eyeChange = 0.0f;
    f.changeSpeed = d.speed;
    if (d.speed == 0.0f) f.eyeChange = f.mouthChange = 1.0f;
    f.queueTime = 0.0f;
    f.current = name;
}

// 0x4ff330: the queued face whose time has come; a "LOOP" entry after it sends the queue back to
// its start.
void stepQueue(ModelCharacter& c) {
    ModelFace& f = *c.face;
    if (f.queueIndex >= f.queueCount) return;
    size_t i = static_cast<size_t>(f.queueIndex);
    if (i >= f.queueMs.size() || static_cast<float>(f.queueMs[i]) > f.queueTime) return;
    changeFace(c, f.queueNames[i]);
    ++f.queueIndex;
    size_t n = static_cast<size_t>(f.queueIndex);
    if (n < f.queueNames.size() && f.queueNames[n] == "LOOP") f.queueIndex = 0;
}

// 0x4ff710: the mouth follows the voice's level (unless a face is changing). The mouth's blend is
// first put back to 0; at or below 0.22 the mouth rests closed; above, the mouth's top is the level
// (0.75 above 1) and the mouth moves by frame speed x speed x top x time scale, turning back and
// starting again from the top whenever it reaches the top or falls below 0.
void followVoice(ModelCharacter& c, const FrameClock& clock, float level) {
    ModelFace& f = *c.face;
    if (f.changing) return;
    c.setBlend(f.mouthMesh, 0, 1, 0.0f);
    if (level <= 0.22f) {
        f.mouth = 0.0f;
        f.lipSpeed = 0.05f;
        f.lipTop = 1.0f;
        return;
    }
    f.lipTop = level <= 1.0f ? level : 0.75f;
    float top = f.lipTop;
    f.mouth = clock.frameSpeed * f.lipSpeed * top * c.timeScale + f.mouth;
    if (top <= f.mouth || f.mouth < 0.0f) {
        if (top <= 0.0f) top = 0.0f;
        f.lipSpeed = -f.lipSpeed;
        f.mouth = top;
    }
}

// 0x4ff4d0: blinking. The eyes' blend back to 0; at rest, once the clock is the wait past the
// blink's start (times min(time scale, 1)), a blink starts; while blinking the weight moves by the
// time scale x the blink speed (no frame speed), turning at 1 and ending at 0 with a new start and
// a new wait (a CRandom seeded with the clock, GetInt(0, 19) of the waits); within 0 .. 1.
void blink(ModelCharacter& c, const FrameClock& clock) {
    ModelFace& f = *c.face;
    c.setBlend(f.eyeMesh, 0, 1, 0.0f);
    if (!f.blinking) {
        uint32_t now = clock.milliTime;
        int32_t since = static_cast<int32_t>(now - f.blinkStart);
        float scale = std::min(c.timeScale, 1.0f);
        auto asUnsigned = [](int32_t v) { return static_cast<float>(static_cast<double>(v) + (v < 0 ? 4294967296.0 : 0.0)); };
        if (asUnsigned(f.blinkWait) <= asUnsigned(since) * scale) {
            f.blinking = 1;
            f.blink = 0.0f;
            if (f.blinkSpeed < 0.0f) f.blinkSpeed = -f.blinkSpeed;
        }
        return;
    }
    float speed = f.blinkSpeed;
    f.blink = c.timeScale * speed + f.blink;
    if (f.blink < 1.0f) {
        if (f.blink <= 0.0f) {
            f.blinkSpeed = -speed;
            f.blinkStart = clock.milliTime;
            MwareRandom r(static_cast<int32_t>(f.blinkStart));
            f.blinkWait = f.waits[static_cast<size_t>(r.nextInt(0, 19))];
            f.blinking = 0;
        }
    } else {
        f.blinkSpeed = -speed;
    }
    f.blink = std::clamp(f.blink, 0.0f, 1.0f);
}

// 0x4ff910: blinking, or while a face changes, the eyes' and the mouth's change weights up by time
// scale x change speed x frame speed (to 1); an eye change at 1 puts the new face's open eyes in
// slot 0 and its closed eyes in slot 1, a mouth change its closed mouth in slot 0 and its open mouth
// in slot 1; both done, the change is over.
void blinkOrChange(ModelCharacter& c, const FrameClock& clock) {
    ModelFace& f = *c.face;
    if (!f.changing) {
        blink(c, clock);
        return;
    }
    f.eyeChange = std::min(c.timeScale * f.changeSpeed * clock.frameSpeed + f.eyeChange, 1.0f);
    f.mouthChange = std::min(c.timeScale * f.changeSpeed * clock.frameSpeed + f.mouthChange, 1.0f);
    if (1.0f <= f.eyeChange) {
        eyeSlot(c, 0, faceNamed(f, f.current).eyeA);
        eyeSlot(c, 1, faceNamed(f, f.current).eyeB);
    }
    if (1.0f <= f.mouthChange) {
        mouthSlot(c, 0, faceNamed(f, f.current).mouthA);
        mouthSlot(c, 1, faceNamed(f, f.current).mouthB);
    }
    if (1.0f <= f.eyeChange && 1.0f <= f.mouthChange) {
        f.changing = 0;
        f.mouthChange = 0.0f;
        f.eyeChange = 0.0f;
    }
}

// The voice's level (CSound +0x70 playing, +0x74 paused, +0x90 the level: Mware's player +0x60).
float voiceLevel(ScriptHost::Impl& h, ModelCharacter& c) {
    if (!c.voice) return 0.0f;
    if (std::find(h.soundRecords.begin(), h.soundRecords.end(), c.voice) == h.soundRecords.end()) {
        // The SQSound was deleted: its CSound, which the character still holds, plays no more.
        c.voice = nullptr;
        return 0.0f;
    }
    return c.voice->voiceLevel();
}

}  // namespace

// SQModelCharacter's update (0x497140): the lip timeline, then CModelCharacter's (0x4f5330): the
// queued faces' time (frame speed x 16.666666 x time scale, within the frame's step limit) while
// any wait; the next queued face unless one is changing; the mouth from the voice; blinking or the
// change; the overrides +0x240 / +0x248 (which no native sets); then CModel's step (the model's own
// update, after this).
void ModelCharacter::update(ScriptHost::Impl& h) {
    if (!character) return;
    const FrameClock& clock = h.clock;
    // The lip timeline: the time on by the clock's seconds since the last frame; the key i with
    // t_i <= time <= t_i+1 (from the last one found) sets the mouth weight; past the last key, the
    // last key's weight is set and the timeline ends.
    if (!lipKeys.empty()) {
        float now = static_cast<float>(clock.milliTime) * 0.001f;
        lipElapsed = (now - lipLast) + lipElapsed;
        const int32_t last = static_cast<int32_t>(lipKeys.size()) - 1;
        int32_t i = lipIndex;
        bool found = false;
        for (; i != last; ++i) {
            const auto& k = lipKeys[static_cast<size_t>(i)];
            if (k.first <= lipElapsed && lipElapsed <= lipKeys[static_cast<size_t>(i) + 1].first) {
                mouseWeight = k.second;
                lipIndex = i;
                found = true;
                break;
            }
        }
        if (!found) {
            if (i >= 0 && i <= last) mouseWeight = lipKeys[static_cast<size_t>(i)].second;
            lipKeys.clear();
        }
        lipLast = now;
    }
    if (!face) return;
    ModelFace& f = *face;
    if (f.queueIndex < f.queueCount) {
        float dt = clock.frameSpeed * kFrameMs * timeScale;
        float step = 0.0f;
        if (dt >= 0.0f) {
            step = clock.maxFrameTime;
            if (step <= 0.0f) step = 0.0f;
            if (dt <= step) step = dt;
        }
        f.queueTime += step;
    }
    if (!f.changing) stepQueue(*this);
    followVoice(*this, clock, voiceLevel(h, *this));
    blinkOrChange(*this, clock);
    // 0x4ff830 / 0x4ff8a0: the mouth / eye weight as given (within 0 .. 1), unless changing.
    if (mouthOverride && !f.changing) {
        f.mouth = std::clamp(mouseWeight, 0.0f, 1.0f);
        setBlend(f.mouthMesh, 0, 1, f.mouth);
    }
    if (eyeOverride && !f.changing) {
        f.eyeChange = std::clamp(eyeWeight, 0.0f, 1.0f);
        setBlend(f.eyeMesh, 0, 1, f.eyeChange);
    }
}

namespace {

SQInteger pushInt(HSQUIRRELVM v, SQInteger i) {
    sq_pushinteger(v, i);
    return 1;
}
SQInteger pushFloat(HSQUIRRELVM v, float f) {
    sq_pushfloat(v, f);
    return 1;
}
SQInteger pushString(HSQUIRRELVM v, const std::string& s) {
    sq_pushstring(v, s.c_str(), static_cast<SQInteger>(s.size()));
    return 1;
}
int32_t argI(HSQUIRRELVM v, SQInteger idx) { return static_cast<int32_t>(argInt(v, idx)); }

#define CHARA_SELF                                \
    ModelCharacter* c = modelCharacterOf(v);      \
    if (!c) return sq_throwerror(v, "SQModel: not an instance");
// The face natives reach the face through the character (+0x49c -> +0x230); before a model is
// loaded there is none (the PC's would crash).
#define FACE_SELF  \
    CHARA_SELF     \
    if (!c->face) return 0;

// initFace(eyeMesh, mouthMesh) (0x497950 -> +0x14c, 0x4f4a60).
SQInteger initFace(HSQUIRRELVM v) {
    FACE_SELF
    c->face->eyeMesh = argString(v, 2);
    c->face->mouthMesh = argString(v, 3);
    return 0;
}
// makeFace(name, eyeOpen, eyeClosed, mouthOpen, mouthClosed) (0x497a50 -> +0x150, 0x4f4aa0 ->
// 0x4ff240): the face kept (or replaced) with the change speed 0.15.
SQInteger makeFace(HSQUIRRELVM v) {
    FACE_SELF
    FaceDef d;
    d.eyeA = argString(v, 3);
    d.eyeB = argString(v, 4);
    d.mouthB = argString(v, 5);
    d.mouthA = argString(v, 6);
    c->face->faces[argString(v, 2)] = d;
    return 0;
}
// setChangeFaceSpeed(name, ms) (0x4978b0 -> +0x154, 0x4f4c50): a known face's speed 16.666666 / ms
// (ms read as unsigned; 0 for 0).
SQInteger setChangeFaceSpeed(HSQUIRRELVM v) {
    FACE_SELF
    auto it = c->face->faces.find(argString(v, 2));
    if (it == c->face->faces.end()) return 0;
    int32_t ms = argI(v, 3);
    float f = static_cast<float>(static_cast<double>(ms) + (ms < 0 ? 4294967296.0 : 0.0));
    it->second.speed = ms == 0 ? 0.0f : kFrameMs / f;
    return 0;
}
// setFace(name) (0x497c90 -> +0x158, 0x4f4cc0): the queue emptied, then the change.
SQInteger setFace(HSQUIRRELVM v) {
    FACE_SELF
    ModelFace& f = *c->face;
    f.queueNames.clear();
    f.queueMs.clear();
    f.queueIndex = 0;
    f.queueCount = 0;
    changeFace(*c, argString(v, 2));
    return 0;
}
// addFace(name, ms) (0x497d30 -> +0x15c, 0x4f4d20): queued, to come ms after the last change.
SQInteger addFace(HSQUIRRELVM v) {
    FACE_SELF
    ModelFace& f = *c->face;
    f.queueNames.push_back(argString(v, 2));
    f.queueMs.push_back(argI(v, 3));
    ++f.queueCount;
    return 0;
}
// faceLookAt(x, y, z) (0x497f10 -> +0x180, 0x40ec50): an empty function in this exe.
SQInteger faceLookAt(HSQUIRRELVM v) {
    CHARA_SELF
    return 0;
}
// setFrameName_EyeL / EyeR / Head / SpineRoot(name) (0x497f50 ff. -> 0x4f5120 ff.): the frame names
// the focus actions turn (default "eye_L1", "eye_R1", "Bip01Head", "").
SQInteger setFrameNameEyeL(HSQUIRRELVM v) {
    CHARA_SELF
    c->frameEyeL = argString(v, 2);
    return 0;
}
SQInteger setFrameNameEyeR(HSQUIRRELVM v) {
    CHARA_SELF
    c->frameEyeR = argString(v, 2);
    return 0;
}
SQInteger setFrameNameHead(HSQUIRRELVM v) {
    CHARA_SELF
    c->frameHead = argString(v, 2);
    return 0;
}
SQInteger setFrameNameSpineRoot(HSQUIRRELVM v) {
    CHARA_SELF
    c->frameSpineRoot = argString(v, 2);
    return 0;
}
// setMouseWeight(w) (0x498330 -> +0x190): kept at +0x244; the update applies it only with +0x240
// set, which no native does.
SQInteger setMouseWeight(HSQUIRRELVM v) {
    CHARA_SELF
    c->mouseWeight = argFloat(v, 2);
    return 0;
}
// loadLipTimeline(file) (0x497420): [int n][n x {float seconds, float weight}], from the first key,
// timed from now (the clock x 0.001). Fitted: a file that does not load leaves no timeline.
SQInteger loadLipTimeline(HSQUIRRELVM v) {
    CHARA_SELF
    auto& h = host(v);
    c->lipKeys.clear();
    c->lipElapsed = 0.0f;
    c->lipIndex = 0;
    if (auto data = h.readFile(normalizeSlashes(argString(v, 2)))) {
        const Bytes& d = *data;
        if (d.size() >= 4) {
            int32_t n = 0;
            std::memcpy(&n, d.data(), 4);
            for (int32_t i = 0; i < n && 4 + static_cast<size_t>(i + 1) * 8 <= d.size(); ++i) {
                float t = 0.0f, w = 0.0f;
                std::memcpy(&t, d.data() + 4 + static_cast<size_t>(i) * 8, 4);
                std::memcpy(&w, d.data() + 8 + static_cast<size_t>(i) * 8, 4);
                c->lipKeys.emplace_back(t, w);
            }
        }
    }
    c->lipLast = static_cast<float>(h.clock.milliTime) * 0.001f;
    return 0;
}
// setVoice(name) (0x498350): the task object of the name (the task's +0x3c) gives its CSound (an
// SQSound's +0x2c), none for "" or no such object, which the character holds (+0x19c, 0x4f5070).
SQInteger setVoice(HSQUIRRELVM v) {
    CHARA_SELF
    auto& h = host(v);
    std::string name = argString(v, 2);
    c->voice = nullptr;
    if (name.empty()) return 0;
    if (FrameTask* t = h.findTask(name)) c->voice = dynamic_cast<ScriptHost::Impl::SoundRecord*>(t);
    return 0;
}

// --- Morphs ---
SQInteger loadMorph(HSQUIRRELVM v) {
    CHARA_SELF
    return pushInt(v, c->loadMorph(host(v), argString(v, 2), argString(v, 3)));
}
SQInteger loadMorphList(HSQUIRRELVM v) {
    CHARA_SELF
    return pushInt(v, c->loadMorphList(host(v), argString(v, 2)));
}
SQInteger eraseMorph(HSQUIRRELVM v) {
    CHARA_SELF
    return pushInt(v, c->resource ? c->eraseMorph(argString(v, 2), argString(v, 3)) : -1);
}
SQInteger clearMorph(HSQUIRRELVM v) {
    CHARA_SELF
    return pushInt(v, c->resource ? c->clearMorph(argString(v, 2)) : -1);
}
SQInteger setMorph(HSQUIRRELVM v) {
    CHARA_SELF
    return pushInt(v, c->setMorph(argString(v, 2), argString(v, 3), argString(v, 4)));
}
SQInteger setMorphWeight(HSQUIRRELVM v) {
    CHARA_SELF
    c->setMorphWeight(argString(v, 2), argFloat(v, 3), argI(v, 4), argI(v, 5));
    return 0;
}
// getMorphWeight(mesh) (0x498480 -> 0x490960 -> +0x130): the entry's weight now, 0 without one.
SQInteger getMorphWeight(HSQUIRRELVM v) {
    CHARA_SELF
    auto it = c->morphs.find(argString(v, 2));
    return pushFloat(v, it == c->morphs.end() ? 0.0f : it->second.weight.now[0]);
}
SQInteger getMorphNum(HSQUIRRELVM v) {
    CHARA_SELF
    return pushInt(v, c->morphCount(argString(v, 2)));
}
SQInteger getMorphName(HSQUIRRELVM v) {
    CHARA_SELF
    return pushString(v, c->morphName(argString(v, 2), argI(v, 3)));
}
// getActiveMorphName(mesh) (0x498580 -> 0x491000): {start, end} of the entry ("" without one).
SQInteger getActiveMorphName(HSQUIRRELVM v) {
    CHARA_SELF
    auto it = c->morphs.find(argString(v, 2));
    sq_newtable(v);
    const char* keys[2] = {"start", "end"};
    for (int i = 0; i < 2; ++i) {
        sq_pushstring(v, keys[i], -1);
        std::string s = it == c->morphs.end() ? "" : (i == 0 ? it->second.start : it->second.end);
        sq_pushstring(v, s.c_str(), static_cast<SQInteger>(s.size()));
        sq_newslot(v, -3, SQFalse);
    }
    return 1;
}
// getMorphTimer(mesh) (0x498730 -> 0x4ef390): the entry's tween timer, 0 without one.
SQInteger getMorphTimer(HSQUIRRELVM v) {
    CHARA_SELF
    auto it = c->morphs.find(argString(v, 2));
    return pushFloat(v, it == c->morphs.end() ? 0.0f : it->second.weight.timer);
}
// setMorphTimer(mesh, ms) (0x491760 -> 0x4ef440): the entry's timer within [0, its time], running
// again if it has a time, re-evaluated; marked to apply.
SQInteger setMorphTimer(HSQUIRRELVM v) {
    CHARA_SELF
    auto it = c->morphs.find(argString(v, 2));
    if (it == c->morphs.end()) return 0;
    it->second.weight.setTimer(argFloat(v, 3));
    it->second.dirty = true;
    return 0;
}

// --- Saves ---
// serialize / deserialize(file) (0x4964e9 / 0x496500: the object's vtable +0x74 / +0x78, 0x4917a0 /
// 0x491970; SQModelCharacter's 0x4989a0 / 0x4989c0 call the same): the model's record in the save
// file the scripts opened under that name (natives_vmstate.cpp); 1 or 0.
SQInteger serialize(HSQUIRRELVM v) {
    CHARA_SELF
    EngineState st;
    st.model = c;
    return pushInt(v, writeEngineRecord(host(v), argString(v, 2), EngineRecord::Model, st) ? 1 : 0);
}
SQInteger deserialize(HSQUIRRELVM v) {
    CHARA_SELF
    EngineState st;
    st.model = c;
    return pushInt(v, readEngineRecord(host(v), argString(v, 2), EngineRecord::Model, st) ? 1 : 0);
}

// --- Physics (Mware's Bullet world through CModel's physics objects, CModel +0x198) ---
// exportPhysicsSetting(frame, file) (0x4912d0 -> 0x4f2e10): the rigid bodies and joints on the
// resource model's frame of that name and below it (0x4f2b60: each frame's +0x54 body, its joints,
// then its children), written as "PHYS", a 0x20-byte block ("1.00" and zeros: 0x5af510), the body
// count and 0x178-byte records, the joint count and 0x28c-byte records; 0, -1 without the frame, -3
// if the file cannot be made. Bodies only come from importPhysicsSetting (Mware's model loader skips
// PHSX blocks, and no model of the game has one), and Nyanroid makes none (below), so the lists are
// empty: a 44-byte file. Fitted: without a model, -1 (the PC's would crash on the missing resource).
SQInteger exportPhysicsSetting(HSQUIRRELVM v) {
    CHARA_SELF
    auto& h = host(v);
    std::string frame = argString(v, 2), file = argString(v, 3);
    if (!c->resource) return pushInt(v, -1);
    bool found = false;
    for (const auto& f : c->resource->frames) found = found || f.name == frame;
    if (!found) return pushInt(v, -1);
    Bytes out;
    auto put = [&](const void* p, size_t n) { out.insert(out.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n); };
    put("PHYS", 4);
    uint8_t head[0x20] = {'1', '.', '0', '0'};
    put(head, sizeof head);
    uint32_t zero = 0;
    put(&zero, 4);  // the bodies
    put(&zero, 4);  // the joints
    return pushInt(v, h.saves->write(h.writablePath(normalizeSlashes(file)), out) ? 0 : -3);
}
// importPhysicsSetting(file, name, flag) (0x491300 / SQModelCharacter 0x498420 -> 0x4f30b0): -1
// without a resource model (+0x1a8), -3 if the file does not open, -2 unless it starts "PHYS"; else
// 0 (a file cut short after the magic too). Each body record whose frame the resource has becomes a
// rigid body of Mware's world on that frame (named by `name` when it is not "", made with `flag`),
// then the joints link them, and the scene model's +0x14 gets 1. Not done here: the bodies need
// Mware's Bullet world (btSoftRigidDynamicsWorld), which Nyanroid does not have, and the game ships
// no PHYS file (no script calls this), so nothing is made.
SQInteger importPhysicsSetting(HSQUIRRELVM v) {
    CHARA_SELF
    auto& h = host(v);
    if (!c->resource) return pushInt(v, -1);
    auto data = h.readAnyFile(normalizeSlashes(argString(v, 2)));
    if (!data) return pushInt(v, -3);
    if (data->size() < 4 || std::memcmp(data->data(), "PHYS", 4) != 0) return pushInt(v, -2);
    return pushInt(v, 0);
}
// erasePhysicsObject(name) (0x491360 -> 0x4f3a20): the physics objects of that name ("" every one)
// released from CModel's map: there are none (importPhysicsSetting above makes none).
SQInteger erasePhysicsObject(HSQUIRRELVM v) {
    CHARA_SELF
    return 0;
}
// enablePhysics(b) / physicsKinematic(b) (0x4913a0 / 0x4913d0; SQModelCharacter 0x497660 /
// 0x4976a0): with a model, to the scene model (+0x1c / +0x18).
SQInteger enablePhysics(HSQUIRRELVM v) {
    CHARA_SELF
    if (c->resource) c->physicsEnabled = argI(v, 2);
    return 0;
}
SQInteger physicsKinematic(HSQUIRRELVM v) {
    CHARA_SELF
    if (c->resource) c->physicsKinematic = argI(v, 2);
    return 0;
}
// resetPhysics (0x491400 -> CModel +0x144, 0x4eeff0): the scene model's +0x14(0) and +0x20, which
// put its physics objects back on their frames: none here.
SQInteger resetPhysics(HSQUIRRELVM v) {
    CHARA_SELF
    return 0;
}

// --- Collisions (Mware's CCollisionController, made with the resource model: 0x10032c20) ---
// checkHitCollisionLine(name, x1, y1, z1, x2, y2, z2) (0x490aa0 -> CSceneModel +0xa4, 0x1006f7c0 ->
// the controller's +0x40, 0x10049c90): the model's collision of that name (a sphere, a box, or both)
// against the line: 1 on a hit, 0 without one or without such a collision. The collisions are the
// model file's CLSN blocks; no model of the game has one (nyan-cli models: 0 collision blocks), so
// there is none to hit: 0. Fitted: a model with CLSN blocks (none in the game) is not read either.
SQInteger checkHitCollisionLine(HSQUIRRELVM v) {
    CHARA_SELF
    return pushInt(v, 0);
}
// checkHitCollisionPoint (0x43a590): the exe's shared `return 0`.
SQInteger checkHitCollisionPoint(HSQUIRRELVM v) { return pushInt(v, 0); }
// checkSortHitCollisionLine(from, a, b) (0x490b50; SQModelCharacter 0x4984a0 calls it): the names
// of the collisions the line a-b hits, nearest `from` first, into the object's 0x100-byte buffer
// (+0x398; the controller's +0x54, 0x1004a2b0), or null with no hit: with no collision (above),
// null.
SQInteger checkSortHitCollisionLine(HSQUIRRELVM v) {
    CHARA_SELF
    sq_pushnull(v);
    return 1;
}

const NativeImpl kCharacterNatives[] = {
    {"initFace", initFace},
    {"makeFace", makeFace},
    {"setChangeFaceSpeed", setChangeFaceSpeed},
    {"setFace", setFace},
    {"addFace", addFace},
    {"faceLookAt", faceLookAt},
    {"setFrameName_EyeL", setFrameNameEyeL},
    {"setFrameName_EyeR", setFrameNameEyeR},
    {"setFrameName_Head", setFrameNameHead},
    {"setFrameName_SpineRoot", setFrameNameSpineRoot},
    {"setMouseWeight", setMouseWeight},
    {"loadLipTimeline", loadLipTimeline},
    {"setVoice", setVoice},
    {"loadMorph", loadMorph},
    {"loadMorphList", loadMorphList},
    {"eraseMorph", eraseMorph},
    {"clearMorph", clearMorph},
    {"setMorph", setMorph},
    {"setMorphWeight", setMorphWeight},
    {"getMorphWeight", getMorphWeight},
    {"getMorphNum", getMorphNum},
    {"getMorphName", getMorphName},
    {"getActiveMorphName", getActiveMorphName},
    {"getMorphTimer", getMorphTimer},
    {"setMorphTimer", setMorphTimer},
    {"serialize", serialize},
    {"deserialize", deserialize},
    {"exportPhysicsSetting", exportPhysicsSetting},
    {"importPhysicsSetting", importPhysicsSetting},
    {"erasePhysicsObject", erasePhysicsObject},
    {"enablePhysics", enablePhysics},
    {"physicsKinematic", physicsKinematic},
    {"resetPhysics", resetPhysics},
    {"checkHitCollisionLine", checkHitCollisionLine},
    {"checkHitCollisionPoint", checkHitCollisionPoint},
    {"checkSortHitCollisionLine", checkSortHitCollisionLine},
};

}  // namespace

void addCharacterNatives(ClassNatives& c, const char* className) {
    const NativeName* listed = nullptr;
    for (const NativeClass* k = kNativeClasses; k->name[0] && !listed; ++k) {
        if (std::strcmp(k->name, className) == 0) listed = k->methods;
    }
    if (!listed) return;
    for (const NativeImpl& impl : kCharacterNatives) {
        bool in = false;
        for (const NativeName* n = listed; n->name[0] && !in; ++n) in = std::strcmp(impl.name, n->name) == 0;
        bool have = false;
        for (const auto& m : c.methods) have = have || std::strcmp(m.name, impl.name) == 0;
        if (in && !have) c.methods.push_back(impl);
    }
}

}  // namespace nyan::diesel
