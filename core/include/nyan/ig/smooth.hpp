#pragma once

// Smooth motion, Nyanroid's option (off unless the player turns it on): the game keeps running at its 55 frames a
// second, and a faster display shows, between two of its frames, the picture that far between them. The PC has nothing
// of the kind. Presentation only: the frames, the script, the sound and the saves are the same with it on or off.
//
// After a frame the next one is drawn ahead on a copy of the Game (FramePreview); the draws of the two that are one
// thing moving are found (planBetween), and the renderer mixes them. Whatever does not move continuously (a new
// picture, typed text, a sprite sheet's next cell, a jump) stays as the frame drew it until the next frame.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/ig/draw.hpp"

namespace nyan::ig {

class Game;
class SaveStore;
struct ChoiceSnapshot;

// Track::key's names (draw.hpp): what moves, then whatever tells one run of the motion from another.
enum class TrackedThing : uint64_t {
    Overlay = 1, FadeLayer, Background, CgLayer, Slot, SlotTween, Card, Particle, Roll, TitleSheet, TitleItem, GalleryPicture,
};
constexpr uint64_t trackMix(uint64_t h, uint64_t v) {
    h = (h ^ v) * 0x9e3779b97f4a7c15ull;
    return h ^ (h >> 31);
}
template <class... Rest>
constexpr uint64_t trackKey(TrackedThing thing, Rest... rest) {
    uint64_t h = trackMix(0x243f6a8885a308d3ull, static_cast<uint64_t>(thing));
    ((h = trackMix(h, static_cast<uint64_t>(rest))), ...);
    return h | 1;  // never 0, which is no note
}
// A picture's path as one of a key's parts.
uint64_t trackName(const std::string& path);

// The draw list the frame after `game`'s last one will have, as far as it is settled now: what the clock moves, at the
// next frame's time. The game is left as it was.
class FramePreview {
public:
    FramePreview();
    ~FramePreview();
    // Call it with the clock at the next frame's time (after FrameClock::tick). Null when there is nothing to foresee:
    // the frame is not finished, the game has ended, or drawing ahead met one of the game's faults (the real frame
    // will report it). The list is valid until the next call. `game` is const but for the moment of the copy.
    const Frame* next(Game& game);

private:
    std::unique_ptr<Game> copy_;
    std::shared_ptr<SaveStore> store_;        // the copy's: reads the game's, keeps no write
    const SaveStore* storeOf_ = nullptr;      // the store it reads
    std::vector<ChoiceSnapshot> snapshots_;   // the copy's stack, always empty slots (no draw reads it)
};

// The draws of `now` that are on their way to where `next` has them.
struct BetweenPlan {
    struct Item {
        size_t op = 0;  // in now.ops
        Pose from, to;
    };
    // A draw only `next` has, at so low an alpha that it is a fade's first step: it comes up from nothing.
    struct Entering {
        size_t before = 0;  // drawn before now.ops[before]
        DrawOp op;
    };
    std::vector<Item> items;  // in draw order
    std::vector<Entering> entering;  // in draw order
    // A transition begins between the two: the picture is `next`'s draws under the snapshot of `now`'s.
    bool begins = false;
    std::vector<DrawOp> nextOps;
    bool transition = false;  // the transition snapshot's alpha moves too (these two are clamped to 0..255 once mixed)
    float transitionFrom = 0, transitionTo = 0;
    bool moves() const { return transition || !items.empty() || !entering.empty(); }
};
BetweenPlan planBetween(const Frame& now, const Frame& next);

// `f` of the way from a to b.
Pose mix(const Pose& a, const Pose& b, float f);
Pose poseOf(const DrawOp& op);

}  // namespace nyan::ig
