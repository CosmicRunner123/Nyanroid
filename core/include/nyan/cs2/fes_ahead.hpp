#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include "nyan/cs2/fes_runtime.hpp"
#include "nyan/cs2/particle.hpp"

namespace nyan::cs2 {

// Smooth motion for what the FE scripts draw (menus, titles, the message window ...), on displays faster than the
// game. The engine draws whole frames only, so all of it is ours (fitted), and no picture shows anything but what lies
// between two frames that follow each other:
//
// - A copy of each script runs the next update a frame early (FesInstance::lookAhead). It can reach nothing outside
//   itself, and where it would have to it stops, and the script's picture waits for its frame.
// - Each piece of the frame's picture is looked for in the copy's. It goes there in a straight line, corners and
//   opacity, only if its own motions would take it to that very place (so nothing a statement moves, a drag say, is
//   taken for a motion), and only if they take it there without a jump: a loop's way back, a motion of one frame.
//   An opacity that jumps waits alone: the piece keeps its place among its neighbours.
//   What changes its picture, its text or its colour, comes or goes waits for its frame too.
//
// What is not foreseen is input between the two frames: the scripts are then looked at anew. What was on its way and
// is as it was goes on (FesWay::keep), and does not step back to its frame.

// The engine as the copies see it: what only answers passes, anything else stops them.
class DryHost final : public FesInstance::Host {
public:
    explicit DryHost(FesInstance::Host& host) : host_(host) {}
    void execKcs(const std::string&) override { stop(); }
    void endKcs(const std::string&) override { stop(); }
    int32_t kcsExitCode(const std::string& name) override { return host_.kcsExitCode(name); }
    void retTitle() override { stop(); }
    void changeCursor(const std::string&) override { stop(); }
    void baseImage(std::vector<FesQuad>) override { stop(); }
    SaveStore* saveStore() override { return host_.saveStore(); }  // (its statements that write stop the copy)
    int32_t saveObject() override { return host_.saveObject(); }
    bool dataSave(int32_t, int32_t) override { return stop(); }
    bool request(int64_t, int32_t, int32_t) override { return stop(); }
    bool request(FesInstance&, int64_t, int32_t, int32_t) override { return stop(); }
    std::optional<int32_t> exVar(const std::string& name) override { return host_.exVar(name); }
    const std::vector<ScenePlayer::LogEntry>* backlog() override { return host_.backlog(); }
    void configSet(const std::string&) override { stop(); }
    bool cgEntrySeen(const std::string& entry) override { return host_.cgEntrySeen(entry); }
    bool systemVoiceNamed(int32_t c) override { return host_.systemVoiceNamed(c); }
    bool pointer(float& x, float& y) override {
        if (!moved_) return host_.pointer(x, y);
        x = x_, y = y_;
        return true;
    }
    void movePointer(float x, float y) { moved_ = true, x_ = x, y_ = y; }  // for the copies alone
    void warpPointer(float, float) override { stop(); }
    Dictionary* dictionary() override { stop(); return nullptr; }
    bool bgmPlaying(int32_t channel) override { return host_.bgmPlaying(channel); }
    bool forceSkipHeld() override { return host_.forceSkipHeld(); }
    bool soundPlaying(int kind, int32_t channel) override { return host_.soundPlaying(kind, channel); }
    std::optional<int32_t> soundConf(const std::string& field, const std::string& name, const std::vector<int32_t>& ids) override {
        return host_.soundConf(field, name, ids);
    }
    bool setSoundConf(const std::string&, const std::string&, const std::vector<int32_t>&, int32_t, bool) override { return stop(); }
    std::optional<int32_t> pickSystemVoice(const std::vector<std::vector<int32_t>>&) override { stop(); return std::nullopt; }
    bool resetSoundConf(const std::string&, const std::vector<int32_t>&, bool) override { return stop(); }
    std::optional<float> textWipeLength(const FesQuad& q) override { return host_.textWipeLength(q); }
    std::optional<int32_t> textLineCount(const FesQuad&) override { stop(); return std::nullopt; }
    std::optional<std::pair<float, float>> textDrawArea(const FesQuad&) override { stop(); return std::nullopt; }
    std::vector<std::string> fontList(int32_t) override { stop(); return {}; }
    void addFont(const std::string&) override { stop(); }
    std::string defaultFont() override { return host_.defaultFont(); }
    std::string configFont() override { return host_.configFontNow(); }
    void setConfigFont(const std::string&) override { stop(); }
    std::string textId(const std::string& text) override { return host_.textId(text); }
    float framesPerGlyph(int32_t speed) override { return host_.framesPerGlyph(speed); }
    std::array<int32_t, 2> screenSize() const override { return host_.screenSize(); }

private:
    static bool stop() { throw FesInstance::Unforeseen{}; }
    FesInstance::Host& host_;
    bool moved_ = false;
    float x_ = 0, y_ = 0;
};

// What a script shows on the way from a frame to the next.
class FesWay {
public:
    // The script at the frame, before any copy has run. Until `meet` all of it waits.
    FesWay(const FesInstance& script, uint64_t frame);
    // Its copy after the next update. `particles`: the copies of the plugins' globals (ParticleEffect::foresee).
    void meet(const FesInstance& next, ParticleEffect::GlobalsAhead& particles);
    // All of it is drawn at this opacity now, at that one then (the message window's). After `meet`.
    void fade(float now, float next);
    // The script was changed since `before`, a way from the same frame, was made, by an input or in what is told of its
    // next update: each piece that would wait now, but was on its way, goes on if it is where it was, on the same
    // motions, and its copy (if one met) does not have it elsewhere. After `fade`.
    void keep(const FesWay& before);
    // The list at that part of the way (0 .. 1), back to front as FesInstance::draw's.
    std::vector<FesQuad> at(float part) const;
    bool moves() const { return moves_; }  // some of it that is seen is not where it was

private:
    // A quad's other end; `goes` false: it waits.
    struct End {
        bool goes = false, there = false;  // (there: the copy has it where its motions lead)
        float x[4] = {}, y[4] = {}, alpha = 0;
        float clipX = 0, clipY = 0, clipW = 0, clipH = 0, maskX = 0, maskY = 0, maskW = 0, maskH = 0;
        bool runs = false;  // FesQuad::part
    };
    struct Layer {
        size_t at;  // its place in now_
        const FesInstance* script;
        const FesInstance::Object* object;
        const ParticleAhead* way;
    };

    uint64_t frame_;
    std::vector<FesQuad> now_, own_;  // the frame's; a frame on by the motions alone
    std::vector<End> ends_;
    std::vector<Layer> layers_;
    float fade_ = 1, fadeNext_ = 1;
    bool moves_ = false, met_ = false;
};

// All the scripts' ways from one frame (Game::foreseeMenus).
struct MenusAhead {
    uint64_t frame = UINT64_MAX;
    std::unordered_map<const FesInstance*, FesWay> ways;  // those that have one; the others' pictures wait
    bool moves = false;   // something of them that is seen is not where it was
    bool window = false;  // the message window, its opacity and a text coming in behind a wipe go on
    // The next update may use the frame's own picture: a wipe of a screen may start from it; a screen may end or
    // start something else (it was not told ahead).
    bool mayWipe = true, wholeNeeded = true;
};

}  // namespace nyan::cs2
