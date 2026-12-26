#pragma once

// Smooth motion (presentation only; nothing the engine does reads it): the picture shown between two
// engine frames, made from the frame's draw list and the host's preview of the next one
// (ScriptHost::previewItems). Both are states the engine really has, so everything that can go in a
// straight line from one to the other does; what stays as the frame drew it is what a line would draw
// wrongly (mixItem). Pure functions of the lists: the renderer draws their result, nyan-cli counts it.

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <unordered_map>
#include <vector>

#include "nyan/diesel/draw_item.hpp"

namespace nyan::diesel {

// What became of an item between the frames.
enum class Between {
    Moved,     // on its way to the next state
    Still,     // the next state is the same: nothing to move
    Unpaired,  // nothing of its name in the next state (or more than one)
    Cut,       // a tween no longer than a frame (DrawItem::kHoldCut): a cut stays one
    Script,    // the script moves it, unsteadily (DrawItem::kHoldScript)
    Look,      // another picture, part, blend or filter set: nothing lies between
    Bends,     // a turn or flip a straight line would draw as a collapse (bendsTooMuch)
};

// The preview lays out what the engine does by itself; what a script does each frame (a thing it
// places anew, or a wire it stretches after a moving end) is not in it, and a half-foreseen motion can
// even point the wrong way. This looks at what the script added to the last two frames' previews: the
// same twice, it is expected a third time and added; twice but not the same, the item stays as the
// frame drew it. A 3D scene's camera is looked at the same way: one the script places anew each frame
// (behind a running model) would else stand still while the model runs on, away from it.
class ScriptMotion {
public:
    // `drawn`: a frame as drawn; `next`: its preview as laid out, corrected here. Called once a frame.
    void correct(const std::vector<DrawItem>& drawn, std::vector<DrawItem>& next);
    void clear() { last_.clear(), cameras_.clear(); }

private:
    struct Seen {
        std::array<std::array<float, 3>, 4> foreseen{}, added{};  // the corners laid out; what the script added
        bool once = true;  // the name came once
        bool expected = false, unsteady = false;  // `added` went into the preview; the item was held
    };
    std::map<std::pair<uint64_t, uint32_t>, Seen> last_;
    struct Camera {
        std::array<float, 16> foreseen{}, added{};  // the view x projection
        std::array<float, 3> foreseenEye{}, addedEye{};
        bool moved = false;  // the script had moved it, by `added`
    };
    std::map<uint32_t, Camera> cameras_;  // by the target the scene is drawn on
    void correctCameras(const std::vector<DrawItem>& drawn, std::vector<DrawItem>& next);
};

// The items of a list by DrawItem::smoothId / smoothPart; a name that comes twice pairs with nothing.
class BetweenIndex {
public:
    explicit BetweenIndex(const std::vector<DrawItem>& list);
    const DrawItem* find(const DrawItem& d) const;

private:
    struct Key {
        uint64_t id;
        uint32_t part;
        bool operator==(const Key& o) const { return id == o.id && part == o.part; }
    };
    struct Hash {
        size_t operator()(const Key& k) const { return std::hash<uint64_t>()(k.id * 0x9e3779b97f4a7c15ull ^ k.part); }
    };
    std::unordered_map<Key, const DrawItem*, Hash> items_;
};

// `a` moved `f` (0 .. 1) of the way to `b` (null: unpaired) into `out`, written only for Moved. A
// text's shadow moves glyph by glyph, a particle system particle by particle (ParticleBatch::ids), a
// model mesh by mesh with the scene's camera and lights.
Between mixItem(const DrawItem& a, const DrawItem* b, float f, DrawItem& out);

// Every item of `from`, in its order, moved where it may; `moved[i]`: whether item i was.
std::vector<DrawItem> mixItems(const std::vector<DrawItem>& from, const std::vector<DrawItem>& to, float f,
                               std::vector<bool>& moved);

// The order a frame's render targets and masks are drawn in: a target before whatever shows it, is
// masked or displaced by it or copies it (the task's draw, 0x4861b0); a loop is cut where it closes.
std::vector<uint32_t> targetOrder(const std::vector<DrawItem>& items, const std::vector<RenderTarget>& targets);

// The targets the picture between draws again (into display copies): those the frame made from
// scratch (cleared, or another's picture copied over them) out of what is still there to be read, in
// which something moved. The others are shown as the frame left them: one that keeps its picture, or
// that read itself or a target or capture made after it, was made from a picture that is gone.
std::set<uint32_t> targetsToRedraw(const std::vector<DrawItem>& items, const std::vector<RenderTarget>& targets,
                                   const std::vector<bool>& moved);
// The same whether or not anything moved in them (nyan-cli's counts).
std::set<uint32_t> redrawableTargets(const std::vector<DrawItem>& items, const std::vector<RenderTarget>& targets);

// The live captures the picture between takes again (into display copies): those the screen's pass takes
// and then shows. Several objects can show one capture by its name: where one shows it in a target, or
// before the pass takes it, the picture it showed is not this pass's, and all are shown the frame's.
std::set<uint32_t> capturesToRetake(const std::vector<DrawItem>& items);

}  // namespace nyan::diesel
