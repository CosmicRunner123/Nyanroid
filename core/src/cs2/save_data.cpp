#include "nyan/cs2/save_data.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>

namespace nyan::cs2 {
namespace {

constexpr uint32_t kSaveMagic = 0x5653594E;    // "NYSV"
constexpr uint32_t kGlobalMagic = 0x4C47594E;  // "NYGL"
constexpr uint32_t kVersion = 46;  // 2: read-message flags; 3: looping SE; 4: plane sizes; 5: image filters;
                                   // 6: plane shapes, image blur;
                                   // 7: motion keyframes (quake/spline);
                                   // 8: delay, plane vram/bmode/raster/afterimages;
                                   // 9: six motion parameters, depth (`pri`), image tone;
                                   // 10: tween easing (amove), image base
                                   // 11: image modes as engine codes, with the applied conversions
                                   // 12: plane x/y rotation
                                   // 13: plane videos
                                   // 14: CG gallery (global data)
                                   // 15: novel-mode speakers per message
                                   // 16: fselect choice screen
                                   // 17: E-mote banks (a sixth image layer, image model and variables)
                                   // 18: particle layers (`particle3`)
                                   // 19: image mask channel and flips / turns
                                   // 20: E-mote bank touch switches, model scale and scale offset, body digits
                                   // 21: E-mote m2fspeed / m2prmscale values, m2iner pauses
                                   // 22: the speaker's own name line (name table key)
                                   // 23: E-mote attribute points (`m2att`)
                                   // 24: E-mote variables re-sent every frame
                                   // 25: E-mote bank rotation
                                   // 26: glossary state (global data)
                                   // 27: slot tones kept through clears (the slot records)
                                   // 28: text sizes in pixels (`\f<n>`, `\f+<n>`), span alignment
                                   // 29: sound channels' `vol` levels
                                   // 30: `drawdef` / `wipedef` defaults
                                   // 31: text config values (`font`, global data)
                                   // 32: message text word groups
                                   // 33: raster fades
                                   // 34: text spans' bold / italic (`\t`)
                                   // 35: an image's pending `mode` (sscript's record bit 64) in place
                                   //     of the mode last drawn
                                   // 36: `autoface`
                                   // 37: script particle layers (`particle` / `particle2`)
                                   // 38: `voiceoff`'s muted voice entries
                                   // 39: engine motion groups (motions, image tweens, plane values);
                                   //     `fesds` slots 0 and 1 (their records); whether a choice
                                   //     has been picked (global data)
                                   // 40: the playing loops' sound positions and start delays
                                   // 41: afterimages' dz
                                   // 42: the older sscripts' SE / voice records still named
                                   // 43: the window's first style "default" (before: the old built-in name)
                                    // 44: planes' z
                                    // 45: an image slot's default plane (`def`)
                                    // 46: an E-mote bank's effects switch and named course
// The global data's own number, so that a change to the saves alone does not lock an older build out of it. (Builds
// before it had one wrote 44 over the same contents: read as 43. The next change is 45.)
constexpr uint32_t kGlobalVersion = 43, kGlobalReads = 44;

class Writer {
public:
    explicit Writer(uint64_t frame = 0) : frame_(frame) {}
    Bytes& bytes() { return out_; }

    void u8(uint8_t v) { out_.push_back(v); }
    void u32(uint32_t v) {
        uint8_t b[4];
        writeLE32(b, v);
        out_.insert(out_.end(), b, b + 4);
    }
    void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }
    void u64(uint64_t v) {
        u32(static_cast<uint32_t>(v));
        u32(static_cast<uint32_t>(v >> 32));
    }
    void i64(int64_t v) { u64(static_cast<uint64_t>(v)); }
    void f32(float v) {
        uint32_t u;
        std::memcpy(&u, &v, 4);
        u32(u);
    }
    void str(const std::string& s) {
        u32(static_cast<uint32_t>(s.size()));
        out_.insert(out_.end(), s.begin(), s.end());
    }
    void blob(const Bytes& b) {
        u32(static_cast<uint32_t>(b.size()));
        out_.insert(out_.end(), b.begin(), b.end());
    }
    // Absolute frame numbers are stored relative to the save frame.
    void time(uint64_t t) { i64(static_cast<int64_t>(t) - static_cast<int64_t>(frame_)); }

    void tween(const Tween& t) {
        i32(t.from);
        i32(t.to);
        time(t.start);
        u32(t.frames);
        u8(t.ease);
    }
    void motions(const std::vector<Motion>& ms) {
        u32(static_cast<uint32_t>(ms.size()));
        for (const auto& m : ms) {
            u8(static_cast<uint8_t>(m.kind));
            u8(m.loop);
            time(m.start);
            u32(m.period);
            for (float a : m.a) f32(a);
            u32(static_cast<uint32_t>(m.keys.size()));
            for (const auto& k : m.keys) {
                for (float v : k) f32(v);
            }
            u8(m.group);
            u8(m.marked ? 1 : 0);
        }
    }
    void image(const StageImage& img) {
        str(img.spec);
        u32(static_cast<uint32_t>(img.parts.size()));
        for (const auto& p : img.parts) str(p);
        u8(img.solid);
        u32(img.solidColor);
        i32(img.solidWidth);
        i32(img.solidHeight);
        tween(img.x);
        tween(img.y);
        tween(img.alpha);
        u8(img.visible);
        i32(img.plane);
        tween(img.scaleX);
        tween(img.scaleY);
        motions(img.motions);
        u8(img.filter);
        str(img.filterApplied);
        u8(img.filterPending);
        i32(img.blurX);
        i32(img.blurY);
        i32(img.delay);
        f32(img.depth);
        for (int16_t v : img.tone) i32(v);
        for (int16_t v : img.toneLoaded) i32(v);
        i32(img.baseX);
        i32(img.baseY);
        str(img.emote);
        u32(static_cast<uint32_t>(img.emoteVars.size()));
        for (const auto& [k, v] : img.emoteVars) {
            str(k);
            f32(v);
        }
        i32(img.emoteX);
        i32(img.emoteY);
        u8(img.maskChannel);
        u8(img.turn);
        u8(img.touchable ? 1 : 0);
        i32(img.touchTable);
        f32(img.emoteScale);
        f32(img.emoteScaleOffX);
        f32(img.emoteScaleOffY);
        str(img.emoteBodyDif);
        str(img.emoteBody);
        f32(img.emoteSpeedAll);
        f32(img.emoteScaleAll);
        for (const auto* m : {&img.emoteSpeedVars, &img.emoteScaleVars}) {
            u32(static_cast<uint32_t>(m->size()));
            for (const auto& [k, v] : *m) {
                str(k);
                f32(v);
            }
        }
        u32(static_cast<uint32_t>(img.emoteInerPaused.size()));
        for (const auto& k : img.emoteInerPaused) str(k);
        u32(static_cast<uint32_t>(img.emoteAttributes.size()));
        for (const auto& [k, v] : img.emoteAttributes) {
            i32(k);
            for (int32_t c : v) i32(c);
        }
        u32(static_cast<uint32_t>(img.emotePinned.size()));
        for (const auto& k : img.emotePinned) str(k);
        f32(img.rotation);
        for (uint8_t g : {img.posGroup, img.alphaGroup, img.scaleGroup}) u8(g);
        i32(img.planeDef);
        u8(img.emoteEffects ? 1 : 0);
        str(img.emoteCourse);
    }
    void plane(const Plane& p) {
        tween(p.x);
        tween(p.y);
        i32(p.baseX);
        i32(p.baseY);
        tween(p.alpha);
        u8(p.visible);
        f32(p.rotation);
        f32(p.scaleX);
        f32(p.scaleY);
        u8(p.fill);
        u32(p.fillColor);
        i32(p.fillWidth);
        i32(p.fillHeight);
        motions(p.motions);
        i32(p.width);
        i32(p.height);
        str(p.shape);
        i32(p.delay);
        u8(p.hasVram);
        i32(p.vramX);
        i32(p.vramY);
        u8(p.blendMode);
        u8(p.raster);
        i32(p.wave.dir);
        f32(p.wave.amplitude);
        f32(p.wave.cycle);
        f32(p.wave.speed);
        time(p.wave.start);
        for (float v : {p.wave.fromAmplitude, p.wave.fromCycle, p.wave.fromSpeed}) f32(v);
        time(p.wave.fadeStart);
        u32(p.wave.fadeFrames);
        const AfterImage& a = p.after;
        for (int32_t v : {a.count, a.interval, a.mode, a.priority, a.alpha}) i32(v);
        for (float v : {a.dx, a.dy, a.scaleX, a.scaleY}) f32(v);
        time(a.start);
        f32(p.depth);
        u32(p.color);
        f32(p.rotX);
        f32(p.rotY);
        str(p.video);
        i32(p.videoPlays);
        u64(p.videoStart);
        for (const auto& v : p.valueMotions) {
            u8(v.set ? 1 : 0);
            u8(v.group);
            time(v.until);
            u8(v.timed ? 1 : 0);
        }
        f32(p.after.dz);
        tween(p.z);
    }
    void text(const MessageText& t) {
        u32(static_cast<uint32_t>(t.spans.size()));
        for (const auto& s : t.spans) {
            str(s.text);
            u8(static_cast<uint8_t>(s.size));
            u32(s.color);
            i32(s.px);
            i32(s.dpx);
            u8(s.align);
            i32(s.group);
            u8(static_cast<uint8_t>((s.bold ? 1 : 0) | (s.italic ? 2 : 0) | (s.ruby ? 4 : 0) | std::min<int>(s.codes, 31) << 3));  // 4: ruby, 8-128: the control codes before it (no version: older saves have none)
        }
        u8(t.continues);
    }
    void stage(const Stage& s) {
        for (const auto& layer : s.layers) {
            u32(static_cast<uint32_t>(layer.size()));
            for (const auto& [i, img] : layer) {
                i32(i);
                image(img);
            }
        }
        u32(static_cast<uint32_t>(s.planes.size()));
        for (const auto& [i, p] : s.planes) {
            i32(i);
            plane(p);
        }
        const auto& w = s.window;
        u8(w.visible);
        tween(w.alpha);
        str(w.style);
        u8(w.novel);
        u8(w.textVisible);
        str(w.name);
        str(w.speaker);
        text(w.text);
        u64(w.revealed);
        u32(static_cast<uint32_t>(w.novelLines.size()));
        for (const auto& l : w.novelLines) {
            u64(l.at);
            str(l.name);
        }
        u32(static_cast<uint32_t>(s.choices.size()));
        for (const auto& c : s.choices) {
            str(c.target);
            str(c.prompt);
        }
        str(s.choiceScript);
        u32(static_cast<uint32_t>(s.particles.size()));
        for (const auto& [i, p] : s.particles) {
            i32(i);
            str(p.plugin);
            str(p.texture);
            i32(p.count);
            f32(p.depth);
            i32(p.plane);
            for (float v : p.f) f32(v);
            tween(p.alpha);
            time(p.start);
            u8(p.script ? 1 : 0);
        }
        u32(static_cast<uint32_t>(s.slotTones.size()));
        for (const auto& [key, t] : s.slotTones) {
            i32(key.first);
            i32(key.second);
            for (int16_t v : t) i32(v);
        }
    }
    void vars(const VarStore& v) {
        u32(static_cast<uint32_t>(v.ints().size()));
        for (const auto& [i, x] : v.ints()) {
            i32(i);
            i32(x);
        }
        u32(static_cast<uint32_t>(v.strs().size()));
        for (const auto& [i, s] : v.strs()) {
            i32(i);
            str(s);
        }
    }
    void resume(const ScenePlayer::Resume& r) {
        str(r.scene);
        u64(r.pc);
        u8(static_cast<uint8_t>(r.state));
        str(r.title);
        u32(static_cast<uint32_t>(r.bgm.size()));
        for (const auto& [ch, name] : r.bgm) {
            i32(ch);
            str(name);
        }
        u32(static_cast<uint32_t>(r.se.size()));
        for (const auto& [ch, name] : r.se) {
            i32(ch);
            str(name);
        }
        for (const auto* m : {&r.bgmVolume, &r.seVolume}) {
            u32(static_cast<uint32_t>(m->size()));
            for (const auto& [ch, v] : *m) {
                i32(ch);
                i32(v);
            }
        }
        u32(static_cast<uint32_t>(r.channelVolume.size()));
        for (const auto& [key, v] : r.channelVolume) {
            i32(key.first);
            i32(key.second);
            i32(v);
        }
        for (int32_t v : r.transitionDefaults) i32(v);
        u8(r.autoFace ? 1 : 0);
        u32(static_cast<uint32_t>(r.voiceMuted));
        u32(static_cast<uint32_t>(r.voiceMuted >> 32));
        u32(static_cast<uint32_t>(r.displaySlots.size()));
        for (const auto& [slot, d] : r.displaySlots) {
            i32(slot);
            str(d.script);
            i32(d.a);
            i32(d.b);
            for (int32_t v : d.numbers) i32(v);
        }
        u32(static_cast<uint32_t>(r.soundPosition.size()));
        for (const auto& [key, v] : r.soundPosition) {
            i32(key.first);
            i32(key.second);
            for (float f : v) f32(f);
        }
        u32(static_cast<uint32_t>(r.soundDelay.size()));
        for (const auto& [key, v] : r.soundDelay) {
            i32(key.first);
            i32(key.second);
            i32(v);
        }
        u32(static_cast<uint32_t>(r.onceSounds.size()));
        for (const auto& [key, name] : r.onceSounds) {
            i32(key.first);
            i32(key.second);
            str(name);
        }
        vars(r.vars);
        stage(r.pending);
        stage(r.shown);
    }

private:
    Bytes out_;
    uint64_t frame_;
};

class Reader {
public:
    Reader(const Bytes& data, uint64_t frame) : r_(data, "save data"), frame_(frame) {}
    uint32_t version_ = kVersion;
    ByteReader& raw() { return r_; }

    uint8_t u8() { return r_.u8(); }
    uint32_t u32() { return r_.u32(); }
    int32_t i32() { return r_.i32(); }
    uint64_t u64() {
        uint64_t lo = r_.u32();
        return lo | (static_cast<uint64_t>(r_.u32()) << 32);
    }
    int64_t i64() { return static_cast<int64_t>(u64()); }
    float f32() {
        uint32_t u = r_.u32();
        float v;
        std::memcpy(&v, &u, 4);
        return v;
    }
    std::string str() {
        uint32_t n = r_.u32();
        auto s = r_.span(n);
        return std::string(reinterpret_cast<const char*>(s.data()), s.size());
    }
    Bytes blob() {
        uint32_t n = r_.u32();
        auto s = r_.span(n);
        return Bytes(s.begin(), s.end());
    }
    uint64_t time() {
        int64_t t = i64() + static_cast<int64_t>(frame_);
        return t < 0 ? 0 : static_cast<uint64_t>(t);
    }
    // Element counts are bounded by what is left, so corrupt files fail cleanly.
    uint32_t count() {
        uint32_t n = r_.u32();
        if (n > r_.remaining()) fail("Corrupt save data (bad count)");
        return n;
    }

    Tween tween() {
        Tween t;
        t.from = i32();
        t.to = i32();
        t.start = time();
        t.frames = u32();
        if (version_ >= 10) t.ease = u8();
        return t;
    }
    std::vector<Motion> motions() {
        std::vector<Motion> ms(count());
        for (auto& m : ms) {
            m.kind = static_cast<Motion::Kind>(u8());
            m.loop = u8() != 0;
            m.start = time();
            m.period = u32();
            for (size_t k = 0; k < (version_ >= 9 ? 6u : 4u); ++k) m.a[k] = f32();
            if (version_ >= 7) {
                m.keys.resize(count());
                for (auto& k : m.keys) {
                    for (float& v : k) v = f32();
                }
            }
            // Before 39 every motion came back in group 0: a running m2* one-shot then ended at the
            // next advance or skip, and the next image load no longer stopped it.
            if (version_ >= 39) {
                m.group = u8();
                m.marked = u8() != 0;
            }
        }
        return ms;
    }
    StageImage image() {
        StageImage img;
        img.spec = str();
        img.parts.resize(count());
        for (auto& p : img.parts) p = str();
        img.solid = u8() != 0;
        img.solidColor = u32();
        img.solidWidth = i32();
        img.solidHeight = i32();
        img.x = tween();
        img.y = tween();
        img.alpha = tween();
        img.visible = u8() != 0;
        img.plane = i32();
        img.scaleX = tween();
        img.scaleY = tween();
        img.motions = motions();
        if (version_ >= 5) img.filter = u8();
        if (version_ >= 11) {
            img.filterApplied = str();
            const uint8_t pending = u8();  // before 35: the mode last drawn, nothing pending
            img.filterPending = version_ >= 35 && pending != 0;
        } else if (img.filter) {
            // Before 11: 1 sepia, 2 mono, 3 negative, applied to the image as shown.
            static constexpr uint8_t kOld[4] = {0, 2, 1, 3};
            img.filter = kOld[std::min<uint8_t>(img.filter, 3)];
            img.filterApplied = std::string(1, static_cast<char>('0' + img.filter));
        }
        if (version_ >= 6) {
            img.blurX = static_cast<int16_t>(i32());
            img.blurY = static_cast<int16_t>(i32());
        }
        if (version_ >= 8) img.delay = i32();
        if (version_ >= 9) {
            img.depth = f32();
            for (int16_t& v : img.tone) v = static_cast<int16_t>(i32());
            for (int16_t& v : img.toneLoaded) v = static_cast<int16_t>(i32());
        }
        if (version_ >= 10) {
            img.baseX = i32();
            img.baseY = i32();
        }
        if (version_ >= 17) {
            img.emote = str();
            uint32_t n = count();
            for (uint32_t k = 0; k < n; ++k) {
                std::string name = str();
                img.emoteVars[name] = f32();
            }
            img.emoteX = i32();
            img.emoteY = i32();
        }
        if (version_ >= 19) {
            img.maskChannel = u8();
            img.turn = u8();
        }
        if (version_ >= 20) {
            img.touchable = u8() != 0;
            img.touchTable = i32();
            img.emoteScale = f32();
            img.emoteScaleOffX = f32();
            img.emoteScaleOffY = f32();
            img.emoteBodyDif = str();
            img.emoteBody = str();
        }
        if (version_ >= 21) {
            img.emoteSpeedAll = f32();
            img.emoteScaleAll = f32();
            for (auto* m : {&img.emoteSpeedVars, &img.emoteScaleVars}) {
                uint32_t n = count();
                for (uint32_t k = 0; k < n; ++k) {
                    std::string key = str();
                    (*m)[key] = f32();
                }
            }
            uint32_t n = count();
            for (uint32_t k = 0; k < n; ++k) img.emoteInerPaused.push_back(str());
        }
        if (version_ >= 23) {
            uint32_t n = count();
            for (uint32_t k = 0; k < n; ++k) {
                int32_t key = i32();
                auto& v = img.emoteAttributes[key];
                for (int32_t& c : v) c = i32();
            }
        }
        if (version_ >= 24) {
            uint32_t n = count();
            for (uint32_t k = 0; k < n; ++k) img.emotePinned.insert(str());
        }
        if (version_ >= 25) img.rotation = f32();
        if (version_ >= 39) {
            img.posGroup = u8();
            img.alphaGroup = u8();
            img.scaleGroup = u8();
        }
        if (version_ >= 45) img.planeDef = i32();
        if (version_ >= 46) {
            img.emoteEffects = u8() != 0;
            img.emoteCourse = str();
        }
        return img;
    }
    Plane plane() {
        Plane p;
        p.x = tween();
        p.y = tween();
        p.baseX = i32();
        p.baseY = i32();
        p.alpha = tween();
        p.visible = u8() != 0;
        p.rotation = f32();
        p.scaleX = f32();
        p.scaleY = f32();
        p.fill = u8() != 0;
        p.fillColor = u32();
        p.fillWidth = i32();
        p.fillHeight = i32();
        p.motions = motions();
        if (version_ >= 4) {
            p.width = i32();
            p.height = i32();
        }
        if (version_ >= 6) p.shape = str();
        if (version_ >= 8) {
            p.delay = i32();
            p.hasVram = u8() != 0;
            p.vramX = i32();
            p.vramY = i32();
            p.blendMode = u8();
            p.raster = u8() != 0;
            p.wave.dir = i32();
            p.wave.amplitude = f32();
            p.wave.cycle = f32();
            p.wave.speed = f32();
            p.wave.start = time();
            if (version_ >= 33) {
                for (float* v : {&p.wave.fromAmplitude, &p.wave.fromCycle, &p.wave.fromSpeed}) *v = f32();
                p.wave.fadeStart = time();
                p.wave.fadeFrames = u32();
            }
            AfterImage& a = p.after;
            for (int32_t* v : {&a.count, &a.interval, &a.mode, &a.priority, &a.alpha}) *v = i32();
            for (float* v : {&a.dx, &a.dy, &a.scaleX, &a.scaleY}) *v = f32();
            a.start = time();
        }
        if (version_ >= 9) p.depth = f32();
        if (version_ >= 10) p.color = u32();
        if (version_ >= 12) {
            p.rotX = f32();
            p.rotY = f32();
        }
        if (version_ >= 13) {
            p.video = str();
            p.videoPlays = i32();
            p.videoStart = u64();
        }
        if (version_ >= 39) {
            for (auto& v : p.valueMotions) {
                v.set = u8() != 0;
                v.group = u8();
                v.until = time();
                v.timed = u8() != 0;
            }
        }
        if (version_ >= 41) p.after.dz = f32();
        if (version_ >= 44) p.z = tween();
        return p;
    }
    MessageText text() {
        MessageText t;
        t.spans.resize(count());
        for (auto& s : t.spans) {
            s.text = str();
            s.size = static_cast<TextSize>(static_cast<int8_t>(u8()));
            s.color = u32();
            if (version_ >= 28) {
                s.px = static_cast<int16_t>(i32());
                s.dpx = static_cast<int16_t>(i32());
                s.align = u8();
            }
            if (version_ >= 32) {
                s.group = static_cast<int16_t>(i32());
                t.groups = std::max<int16_t>(t.groups, static_cast<int16_t>(s.group + 1));
            }
            if (version_ >= 34) {
                const uint8_t st = u8();
                s.bold = (st & 1) != 0, s.italic = (st & 2) != 0, s.ruby = (st & 4) != 0, s.codes = st >> 3;
            }
        }
        t.continues = u8() != 0;
        return t;
    }
    Stage stage() {
        Stage s;
        for (size_t l = 0; l < s.layers.size(); ++l) {
            if (version_ < 17 && l >= 5) break;  // the E-mote layer came with version 17
            auto& layer = s.layers[l];
            uint32_t n = count();
            for (uint32_t k = 0; k < n; ++k) {
                int32_t i = i32();
                layer[i] = image();
            }
        }
        uint32_t np = count();
        for (uint32_t k = 0; k < np; ++k) {
            int32_t i = i32();
            s.planes[i] = plane();
        }
        auto& w = s.window;
        w.visible = u8() != 0;
        w.alpha = tween();
        w.style = str();
        // Older saves started the window with the old built-in name below, for which the theme found
        // "default" when the game had no such style; a style is now taken as named. Where a game has
        // both, the two are the same window.
        if (version_ < 43 && w.style == "meswnd") w.style = "default";
        w.novel = u8() != 0;
        w.textVisible = u8() != 0;
        w.name = str();
        w.speaker = version_ >= 22 ? str() : w.name;
        w.text = text();
        w.revealed = static_cast<size_t>(u64());
        if (version_ >= 15) {
            w.novelLines.resize(count());
            std::vector<bool> centred;
            for (auto& l : w.novelLines) {
                l.at = static_cast<size_t>(u64());
                l.name = str();
                centred.push_back(version_ < 28 && u8() != 0);
            }
            // Before version 28 a centred novel message was a flag on its line: centre its spans.
            for (size_t k = 0; k < w.novelLines.size(); ++k) {
                if (!centred[k]) continue;
                size_t to = k + 1 < w.novelLines.size() ? w.novelLines[k + 1].at : w.text.spans.size();
                for (size_t j = w.novelLines[k].at; j < std::min(to, w.text.spans.size()); ++j) w.text.spans[j].align = 1;
            }
        }
        s.choices.resize(count());
        for (auto& c : s.choices) {
            c.target = str();
            c.prompt = str();
        }
        if (version_ >= 16) s.choiceScript = str();
        if (version_ >= 18) {
            uint32_t n = count();
            for (uint32_t k = 0; k < n; ++k) {
                int32_t i = i32();
                ParticleLayer& p = s.particles[i];
                p.plugin = str();
                p.texture = str();
                p.count = i32();
                p.depth = f32();
                p.plane = i32();
                for (float& v : p.f) v = f32();
                p.alpha = tween();
                p.start = time();
                if (version_ >= 37) p.script = u8() != 0;
            }
        }
        if (version_ >= 27) {
            uint32_t n = count();
            for (uint32_t k = 0; k < n; ++k) {
                int32_t l = i32(), i = i32();
                auto& t = s.slotTones[{l, i}];
                for (int16_t& v : t) v = static_cast<int16_t>(i32());
            }
        } else {
            // Before: each image kept its slot's tone, lost with a clear.
            for (size_t l = 0; l < s.layers.size(); ++l) {
                for (const auto& [i, img] : s.layers[l]) {
                    if (img.tone != std::array<int16_t, 3>{100, 100, 100}) s.slotTones[{static_cast<int32_t>(l), i}] = img.tone;
                }
            }
        }
        return s;
    }
    VarStore vars() {
        VarStore v;
        uint32_t n = count();
        for (uint32_t k = 0; k < n; ++k) {
            int32_t i = i32();
            v.set(i, i32());
        }
        uint32_t ns = count();
        for (uint32_t k = 0; k < ns; ++k) {
            int32_t i = i32();
            v.setStr(i, str());
        }
        return v;
    }
    ScenePlayer::Resume resume(uint32_t version) {
        ScenePlayer::Resume r;
        r.scene = str();
        r.pc = static_cast<size_t>(u64());
        r.state = static_cast<ScenePlayer::State>(u8());
        r.title = str();
        uint32_t nb = count();
        for (uint32_t k = 0; k < nb; ++k) {
            int32_t ch = i32();
            r.bgm[ch] = str();
        }
        if (version >= 3) {
            uint32_t ns = count();
            for (uint32_t k = 0; k < ns; ++k) {
                int32_t ch = i32();
                r.se[ch] = str();
            }
            for (auto* m : {&r.bgmVolume, &r.seVolume}) {
                uint32_t nv = count();
                for (uint32_t k = 0; k < nv; ++k) {
                    int32_t ch = i32();
                    (*m)[ch] = i32();
                }
            }
        }
        if (version >= 29) {
            uint32_t nc = count();
            for (uint32_t k = 0; k < nc; ++k) {
                int32_t kind = i32();
                int32_t ch = i32();
                r.channelVolume[{kind, ch}] = i32();
            }
        }
        if (version >= 30) {
            for (int32_t& v : r.transitionDefaults) v = i32();
        }
        if (version >= 36) r.autoFace = u8() != 0;
        if (version >= 38) {
            const uint64_t lo = u32();
            r.voiceMuted = lo | (uint64_t{u32()} << 32);
        }
        if (version >= 39) {
            // Older saves have none: a load leaves slots 0 and 1 empty, as sscript does for a = 0.
            uint32_t nd = count();
            for (uint32_t k = 0; k < nd; ++k) {
                const int32_t slot = i32();
                ScenePlayer::DisplaySlot d;
                d.script = str();
                d.a = i32();
                d.b = i32();
                for (int32_t& v : d.numbers) v = i32();
                r.displaySlots[slot] = std::move(d);
            }
        }
        if (version >= 40) {
            // Older saves have none: their loops come back centred and at once.
            uint32_t np = count();
            for (uint32_t k = 0; k < np; ++k) {
                const int32_t kind = i32();
                const int32_t ch = i32();
                auto& v = r.soundPosition[{kind, ch}];
                for (float& f : v) f = f32();
            }
            uint32_t nd = count();
            for (uint32_t k = 0; k < nd; ++k) {
                const int32_t kind = i32();
                const int32_t ch = i32();
                r.soundDelay[{kind, ch}] = i32();
            }
        }
        if (version >= 42) {
            uint32_t no = count();
            for (uint32_t k = 0; k < no; ++k) {
                const int32_t kind = i32();
                const int32_t ch = i32();
                r.onceSounds[{kind, ch}] = str();
            }
        }
        r.vars = vars();
        r.pending = stage();
        r.shown = stage();
        return r;
    }

private:
    ByteReader r_;
    uint64_t frame_;
};

}  // namespace

Bytes encodeSave(const SaveFile& save, uint64_t frame) {
    Writer w(frame);
    w.u32(kSaveMagic);
    w.u32(kVersion);
    w.i64(save.time);
    w.u32(static_cast<uint32_t>(save.strings.size()));
    for (const auto& [mask, s] : save.strings) {
        w.u32(mask);
        w.str(s);
    }
    w.i32(save.thumbWidth);
    w.i32(save.thumbHeight);
    w.blob(save.thumbnail);
    w.resume(save.resume);
    return std::move(w.bytes());
}

SaveFile decodeSave(const Bytes& data, uint64_t frame) {
    Reader r(data, frame);
    if (r.u32() != kSaveMagic) fail("Not a Nyanroid save");
    uint32_t version = r.u32();
    if (version > kVersion) fail("Save from a newer Nyanroid");
    r.version_ = version;
    SaveFile s;
    s.time = r.i64();
    uint32_t n = r.count();
    for (uint32_t k = 0; k < n; ++k) {
        uint32_t mask = r.u32();
        s.strings[mask] = r.str();
    }
    s.thumbWidth = r.i32();
    s.thumbHeight = r.i32();
    s.thumbnail = r.blob();
    if (s.thumbnail.size() != static_cast<size_t>(std::max(0, s.thumbWidth)) * std::max(0, s.thumbHeight) * 4) {
        s.thumbnail.clear();
        s.thumbWidth = s.thumbHeight = 0;
    }
    s.resume = r.resume(version);
    return s;
}

Bytes encodeGlobal(const GlobalData& g) {
    Writer w;
    w.u32(kGlobalMagic);
    w.u32(kGlobalVersion);
    w.u32(static_cast<uint32_t>(g.flags.size()));
    for (const auto& [i, v] : g.flags) {
        w.i32(i);
        w.i32(v);
    }
    w.u32(static_cast<uint32_t>(g.strings.size()));
    for (const auto& [i, s] : g.strings) {
        w.i32(i);
        w.str(s);
    }
    w.u32(static_cast<uint32_t>(g.config.size()));
    for (const auto& [k, v] : g.config) {
        w.str(k);
        w.i32(v);
    }
    w.u32(static_cast<uint32_t>(g.read.size()));
    for (const auto& [scene, bits] : g.read) {
        w.str(scene);
        w.blob(Bytes(bits.begin(), bits.end()));
    }
    w.u32(static_cast<uint32_t>(g.cgSeen.size()));
    for (const auto& s : g.cgSeen) w.str(s);
    w.u32(static_cast<uint32_t>(g.dictionary.size()));
    for (const auto& [k, d] : g.dictionary) {
        w.str(k);
        w.u32(d.appear);
        w.u32(d.updated);
        w.i32(d.fresh ? 1 : 0);
    }
    w.u32(static_cast<uint32_t>(g.configText.size()));
    for (const auto& [k, v] : g.configText) {
        w.str(k);
        w.str(v);
    }
    w.i32(g.choicePicked ? 1 : 0);
    return std::move(w.bytes());
}

GlobalData decodeGlobal(const Bytes& data) {
    Reader r(data, 0);
    if (r.u32() != kGlobalMagic) fail("Not Nyanroid global data");
    uint32_t version = r.u32();
    if (version > kGlobalReads) fail("Global data from a newer Nyanroid");
    GlobalData g;
    uint32_t n = r.count();
    for (uint32_t k = 0; k < n; ++k) {
        int32_t i = r.i32();
        g.flags[i] = r.i32();
    }
    uint32_t ns = r.count();
    for (uint32_t k = 0; k < ns; ++k) {
        int32_t i = r.i32();
        g.strings[i] = r.str();
    }
    uint32_t nc = r.count();
    for (uint32_t k = 0; k < nc; ++k) {
        std::string key = r.str();
        g.config[key] = r.i32();
    }
    if (version >= 2) {
        uint32_t nr = r.count();
        for (uint32_t k = 0; k < nr; ++k) {
            std::string scene = r.str();
            Bytes bits = r.blob();
            g.read[scene] = std::vector<uint8_t>(bits.begin(), bits.end());
        }
    }
    if (version >= 14) {
        uint32_t nc = r.count();
        for (uint32_t k = 0; k < nc; ++k) g.cgSeen.insert(r.str());
    }
    if (version >= 26) {
        uint32_t nd = r.count();
        for (uint32_t k = 0; k < nd; ++k) {
            std::string key = r.str();
            GlobalData::DictionaryState d;
            d.appear = r.u32();
            d.updated = r.u32();
            d.fresh = r.i32() != 0;
            g.dictionary[key] = d;
        }
    }
    if (version >= 31) {
        uint32_t nt = r.count();
        for (uint32_t k = 0; k < nt; ++k) {
            std::string key = r.str();
            g.configText[key] = r.str();
        }
    }
    if (version >= 39) g.choicePicked = r.i32() != 0;
    return g;
}

namespace {
std::optional<Bytes> readFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return std::nullopt;
    return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
}  // namespace

SaveStore::SaveStore(std::filesystem::path dir) : dir_(std::move(dir)) {
    if (!dir_.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(dir_, ec);
    }
}

std::filesystem::path SaveStore::pathOf(int32_t slot) const {
    char name[32];
    std::snprintf(name, sizeof name, "save%04d.nsv", slot);
    return dir_ / name;
}

void SaveStore::writeFile(const std::filesystem::path& p, const Bytes& data) const {
    if (dir_.empty()) return;
    // Write next to the target and rename, so a crash never leaves half a save.
    auto tmp = p;
    tmp += ".tmp";
    std::error_code ec;
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (out) {
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        out.close();  // (the last of it may only be written now)
    }
    if (out) std::filesystem::rename(tmp, p, ec);
    if (out && !ec) return;
    if (log) log("could not write " + p.filename().string());
    std::filesystem::remove(tmp, ec);
}

SaveStore::Entry& SaveStore::entry(int32_t slot) {
    Entry& e = slots_[slot];
    if (!e.loaded) {
        e.loaded = true;
        if (!dir_.empty()) {
            if (auto data = readFile(pathOf(slot))) {
                try {
                    e.file = decodeSave(*data, 0);
                    e.raw = std::move(*data);
                } catch (const Error&) {
                    e.raw.reset();
                    e.unread = true;  // nothing to load, but not lost either (keepUnread)
                }
            }
        }
        e.version = ++versionCounter_;
    }
    return e;
}

bool SaveStore::keepUnread(const std::filesystem::path& p) const {
    // A damaged file, or one a newer version wrote: put aside rather than written over.
    std::error_code ec;
    for (int n = 0; n < 1000; ++n) {
        auto aside = p;
        aside += n == 0 ? std::string(".unread") : ".unread" + std::to_string(n);
        if (std::filesystem::exists(aside, ec)) continue;
        std::filesystem::rename(p, aside, ec);
        if (!ec) return true;
        break;
    }
    if (!std::filesystem::exists(p, ec) && !ec) return true;  // (gone by now)
    if (log) log(p.filename().string() + " can't be read nor put aside: left as it is");
    return false;
}

SaveStore::Entry* SaveStore::replace(int32_t slot) {
    Entry& e = entry(slot);
    if (e.unread && !keepUnread(pathOf(slot))) return nullptr;
    e.unread = false;
    return &e;
}

bool SaveStore::unread(int32_t slot) {
    return slot >= 0 && entry(slot).unread;
}

bool SaveStore::exists(int32_t slot) {
    return slot >= 0 && entry(slot).file.has_value();
}

const SaveFile* SaveStore::get(int32_t slot) {
    if (slot < 0) return nullptr;
    Entry& e = entry(slot);
    return e.file ? &*e.file : nullptr;
}

std::optional<ScenePlayer::Resume> SaveStore::resume(int32_t slot, uint64_t frame) {
    if (slot < 0) return std::nullopt;
    Entry& e = entry(slot);
    if (!e.raw) return std::nullopt;
    try {
        return decodeSave(*e.raw, frame).resume;
    } catch (const Error&) {
        return std::nullopt;
    }
}

void SaveStore::put(int32_t slot, const SaveFile& save, uint64_t frame) {
    if (slot < 0) return;
    Bytes data = encodeSave(save, frame);
    Entry* e = replace(slot);
    if (!e) return;
    e->loaded = true;
    e->file = decodeSave(data, 0);
    e->raw = data;
    e->version = ++versionCounter_;
    writeFile(pathOf(slot), data);
}

void SaveStore::remove(int32_t slot) {
    if (slot < 0) return;
    Entry* e = replace(slot);
    if (!e) return;
    e->loaded = true;
    e->file.reset();
    e->raw.reset();
    e->version = ++versionCounter_;
    if (!dir_.empty()) {
        std::error_code ec;
        std::filesystem::remove(pathOf(slot), ec);
    }
}

void SaveStore::exchange(int32_t a, int32_t b) {
    if (a < 0 || b < 0 || a == b) return;
    if (!replace(a) || !replace(b)) return;
    Entry ea = entry(a), eb = entry(b);
    auto move = [&](int32_t slot, const Entry& from) {
        if (from.raw) {
            Entry& e = entry(slot);
            e = from;
            e.version = ++versionCounter_;
            writeFile(pathOf(slot), *from.raw);
        } else {
            remove(slot);
        }
    };
    move(a, eb);
    move(b, ea);
}

void SaveStore::copy(int32_t from, int32_t to) {
    if (from < 0 || to < 0 || from == to) return;
    Entry src = entry(from);
    if (!src.raw) return;
    Entry* e = replace(to);
    if (!e) return;
    *e = src;
    e->version = ++versionCounter_;
    writeFile(pathOf(to), *src.raw);
}

int32_t SaveStore::newest(int32_t from, int32_t to) {
    int32_t best = -1;
    int64_t bestTime = 0;
    for (int32_t s = from; s <= to; ++s) {
        const SaveFile* f = get(s);
        if (f && (best < 0 || f->time > bestTime)) {
            best = s;
            bestTime = f->time;
        }
    }
    return best;
}

void SaveStore::appendString(int32_t slot, uint32_t mask, const std::string& text) {
    Entry& e = entry(slot);
    if (!e.file || !e.raw) return;
    // Written again with the new string, from a frame no motion's start lies before (Reader::time stops at frame 0).
    constexpr uint64_t kFar = 1ull << 40;
    SaveFile f = decodeSave(*e.raw, kFar);
    f.strings[mask] = text;
    put(slot, f, kFar);
}

uint64_t SaveStore::version(int32_t slot) const {
    auto it = slots_.find(slot);
    return it == slots_.end() ? 0 : it->second.version;
}

std::optional<GlobalData> SaveStore::loadGlobal() {
    if (dir_.empty()) return std::nullopt;
    auto data = readFile(dir_ / "global.nsv");
    if (!data) return std::nullopt;
    try {
        return decodeGlobal(*data);
    } catch (const Error&) {
        globalUnread_ = !keepUnread(dir_ / "global.nsv");
        return std::nullopt;
    }
}

void SaveStore::saveGlobal(const GlobalData& g) {
    if (globalUnread_ && !keepUnread(dir_ / "global.nsv")) return;
    globalUnread_ = false;
    writeFile(dir_ / "global.nsv", encodeGlobal(g));
}

}  // namespace nyan::cs2
