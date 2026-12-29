#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"

namespace nyan::cs2 {

struct PsbValue;

// An E-mote model (`.psz`, M2's animated character format): a texture atlas of parts and a tree
// of layers per motion. Layers carry keyframes (position, angle, opacity, Bezier mesh, image);
// motions nest (a layer can show another object's motion), and variables (head_LR,
// face_eye_open, fade_a ...) pick the time of the layers and motions tied to them.
//
// What is modelled, all read from the files (no engine code was read): keyframe types (2 holds,
// 3 tweens linearly to the next key, 0 leaves the layer without content of its own while its
// children still draw), variable-driven time (value - rangeBegin, scaled by division), accumulated
// z for depth (higher is in front; the motion's priority list breaks ties), and 4x4 Bezier meshes
// that bend the layer's own image and, with meshTransform, its children.
class EmoteModel {
public:
    struct Icon {
        float left = 0, top = 0, width = 0, height = 0, originX = 0, originY = 0;
    };
    // The grid each image is drawn over: kGrid x kGrid cells, so kPoints points, row by row. Their
    // coordinates are kept in arrays of kStride floats (whole vectors; the last kStride - kPoints
    // are padding).
    static constexpr int kGrid = 8, kPoints = (kGrid + 1) * (kGrid + 1), kStride = 84;

    // One image to draw: the icon's rectangle as a grid of points in model space.
    struct Draw {
        const Icon* icon = nullptr;
        float opacity = 1;  // 0..1
        float z = 0;
        // The layer's blend mode (`bm` & 0xF, emotedriver.dll's table at 0x1008bc98, set at
        // 0x10061770): 0 normal; 3 multiply (dest x source premultiplied by its alpha, plus dest x
        // (1 - alpha)), the only other one Amakano 2 uses.
        int blend = 0;
        int label = 0;      // the layer's (EmoteModel::label)
        uint32_t slot = 0;  // its points: Pose::x / y from slot x kStride
        // Its stencils in Pose::stencils, outermost first.
        uint32_t stencilAt = 0, stencilCount = 0;
    };
    // Stencils (type-12 layers above an image, outermost first; emotedriver.dll 0x10005930 with
    // the stencil back end 0x10062cb0 / 0x10062f70 / 0x100633b0): before drawing, each one's
    // mask layers (stencilCompositeMaskLayerList, by label; all their images in the pose) are
    // drawn into the stencil where it equals the stencils so far, pixels of alpha over 64/255
    // raising it by one; the image then shows where all of them did. Mode is stencilType & 3
    // (1 adds a mask; 2, a cut-out, and masks without bit 4 are not used by Amakano 2).
    struct Stencil {
        int mode = 1;
        uint32_t maskAt = 0, maskCount = 0;  // the mask images: draws named by Pose::masks from maskAt
    };
    // A pose as evaluate() leaves it, back to front. Kept and handed in again, it needs no new
    // memory, and the same model with the same values needs no work.
    struct Pose {
        std::vector<Draw> draws;
        std::vector<Stencil> stencils;
        std::vector<uint32_t> masks;
        std::vector<float> xs, ys;  // kStride per slot
        const float* x(const Draw& d) const { return xs.data() + static_cast<size_t>(d.slot) * kStride; }
        const float* y(const Draw& d) const { return ys.data() + static_cast<size_t>(d.slot) * kStride; }

    private:
        friend class EmoteModel;
        const EmoteModel* model = nullptr;  // the pose's inputs: the model, its time and variables
        float time = 0;
        std::vector<float> vars, next;
        struct Item {
            int rank;
            uint32_t from, to;
        };
        std::vector<Item> items;
        std::vector<const std::vector<int>*> maskLabels;  // per stencil, while evaluating
        std::vector<Draw> sorted;
        std::vector<uint32_t> place;
    };

    static std::optional<EmoteModel> load(ByteSpan psz, uint32_t key);

    // The pose at `time` (frames of the base motion) with the given variables.
    void evaluate(const std::map<std::string, float>& vars, float time, Pose& pose) const;
    // The same from the pose's inputs: the values of the variables the motions read, by name (0 without
    // one). `input`: a variable's place among them, -1 if no motion reads it.
    void inputs(const std::map<std::string, float>& vars, std::vector<float>& out) const;
    void evaluate(const std::vector<float>& inputs, float time, Pose& pose) const;
    bool evaluated(const std::vector<float>& inputs, float time, const Pose& pose) const {
        return pose.model == this && pose.time == time && pose.vars == inputs;
    }
    const std::vector<std::string>& inputNames() const { return params_; }
    int input(const std::string& name) const;

    // Where along each input the pose changes at once instead of going on: a layer's key with another
    // image, motion or blend mode, one where it comes or goes, a held key's end, another drawing order.
    // By input, then for each layer (or motion, its orders) that has such places, the values, sorted.
    using Swaps = std::vector<std::vector<std::vector<float>>>;
    Swaps swaps() const;
    // The most of them in one layer that a change of the input from `a` to `b` passes.
    static int swapsPassed(const std::vector<std::vector<float>>& layers, float a, float b);
    // Whether the input `k` going on from its value in `from` to `to` takes a point of an image off the
    // straight way between its places at the two, by more than `distance` (model units), just before or after
    // one of these changes of picture. The other inputs stay; `poses` is room to work in.
    bool straysAtSwaps(const std::vector<float>& from, size_t k, float to, const std::vector<std::vector<float>>& layers,
                       float distance, std::array<Pose, 3>& poses) const;
    const std::string& label(int id) const { return labels_[static_cast<size_t>(id)]; }

    int textureWidth() const { return texW_; }
    int textureHeight() const { return texH_; }
    const Bytes& rgba() const { return rgba_; }  // texW x texH, straight alpha

    // metadata/variableList: every variable the model knows.
    const std::vector<std::string>& variables() const { return variables_; }

    // metadata/timelineControl: named variable animations (see EmotePlayer for how they play).
    // Keys as the DLL keeps them: time, end (a type-0 frame), value and easing; an end key keeps
    // the previous key's value and easing.
    struct Timeline {
        struct Key {
            float time = 0;
            bool end = false;
            float value = 0, easing = 0;
        };
        float loopBegin = -1, loopEnd = -1, lastTime = -1, maxTime = 0;
        std::vector<std::pair<std::string, std::vector<Key>>> tracks;
        std::vector<std::string> variables;  // every variableList label, keys or not (tracks: those with keys)
    };
    const Timeline* timeline(const std::string& label) const;
    // metadata/instantVariableList (read at emotedriver 0x10014240): variables whose tracks a
    // difference timeline still sets outright (the loader, 0x1001e6b0, marks them, track +0x18).
    bool instantVariable(const std::string& name) const { return instant_.count(name) != 0; }

    // metadata/eyeControl: blinking moves `variable` between beginFrame and endFrame over
    // `frames`, every intervalMin..intervalMax frames, when enabled.
    struct Blink {
        std::string variable;
        int beginFrame = 0, endFrame = 0;
        float frames = 16, intervalMin = 30, intervalMax = 180;
        bool enabled = false;
    };
    const std::optional<Blink>& blink() const { return blink_; }
    // metadata/mouthControl talkLabel: the variable lip sync opens (face_talk, 0..5 in Amakano 2).
    const std::string& talkVariable() const { return talk_; }

    // metadata/bustControl: a spring that follows `layer` and sets varLR / varUD (EmotePlayer runs
    // it). Settings and the editor's saved state: anchor op, particle p, velocity pv, rest offset.
    struct Bust {
        std::string layer, varLR, varUD;
        float gravity = 0, spring = 0, friction = 0, scaleX = 1, scaleY = 1, ofs = 0;
        std::array<float, 3> op{}, p{}, pv{};
    };
    // metadata/hairControl and partsControl: a two-link pendulum hanging from `layer`, setting
    // varLR (tip), varLRM (middle) and varUD. bp: the links' rest points; p / pv their saved
    // positions and velocities.
    struct Pend {
        std::string layer, varLR, varLRM, varUD;
        float gravity = 0, frictionX = 0, frictionY = 0, bRate = 0, vBound = 0;
        int udEft = 0;
        float length[2] = {0, 0}, scaleX[2] = {1, 1}, scaleY[2] = {1, 1};
        float bendSpd = 0, bendVol = 0, ofs = 0, bendR = 0, bendS = 0;
        std::array<float, 3> op{};
        std::array<float, 3> bp[2]{}, p[2]{}, pv[2]{};
    };
    // metadata/clampControl: a pair of variables limited together before the pose uses them
    // (EmotePlayer::values). Type 0 maps the square of min..max onto a disc, type 1 pulls points
    // outside the circle back onto it.
    struct Clamp {
        int type = 0;
        float min = 0, max = 0;
        std::string varLR, varUD;
    };
    const std::vector<Clamp>& clamps() const { return clamps_; }
    // metadata/selectorControl (EPSelectorControl, loader 0x1001a390): a variable that picks one of
    // its options; the chosen option's variable goes to onValue, every other one to offValue
    // (Nekopara's `arm_type` over `fade_a`.. `fade_e`, the arm poses).
    struct Selector {
        std::string label;
        struct Option {
            std::string variable;
            float offValue = 1, onValue = 0;
        };
        std::vector<Option> options;
    };
    const std::vector<Selector>& selectors() const { return selectors_; }
    const std::vector<Bust>& busts() const { return busts_; }
    const std::vector<Pend>& hairs() const { return hairs_; }
    const std::vector<Pend>& parts() const { return parts_; }

    // Where the anchor layers (type 1) the physics above hang from (anchorLayers, the layers named by
    // the busts, hairs and parts) are in the pose for `vars`, in model space; none: not in the pose.
    // `out` gets one per anchor layer.
    const std::vector<std::string>& anchorLayers() const { return anchors_; }
    void anchorPositions(const std::map<std::string, float>& vars, std::vector<std::optional<std::array<float, 2>>>& out) const;

private:
    struct Frame {
        uint8_t type = 0;
        bool content = false;
        bool hasCoord = false, hasAngle = false, hasOpa = false;
        bool hasRect = false;
        int mesh = -1;    // in meshes_; -1: none
        int icon = -1;    // in icons_
        int motion = -1;  // in motions_: the motion `src` / `icon` name, if there is one
        int bm = 0;
        float x = 0, y = 0, z = 0, angle = 0, opa = 255, timeOffset = 0;
        // The layer's rectangle: the icon's, or the one a blank layer's icon name gives.
        float rw = 0, rh = 0, rox = 0, roy = 0;
    };
    struct Layer {
        int label = 0;
        int type = 0;
        int parameterize = -1;
        bool meshTransform = false;
        // inheritMask (layer +0x20, loader 0x10035ac0): bit 0x2000000 takes the bending of the mesh
        // layers above; without it they only move the layer (its origin's displacement), as for
        // the arm groups named `..._親変形無視` ("ignore the parent's deformation"). -1: absent.
        int inheritMask = -1;
        // meshSyncChildMask: bit 8 lets this mesh layer bend its children (0x1003f530: +0x2c0).
        int meshSyncChildMask = 8;
        int stencilType = 0;
        int anchor = -1;            // in anchors_
        bool holdsAnchor = false;   // itself or something under it is an anchor layer
        std::vector<int> stencilMasks;  // labels
        std::vector<float> times;   // each frame's
        std::vector<Frame> frames;
        std::vector<int> children;
    };
    struct Param {
        int var = 0;  // in params_
        float begin = 0, end = 0, division = 0;
    };
    struct Motion {
        std::vector<Layer> layers;
        std::vector<int> roots;
        int parameterize = -1;
        std::vector<Param> params;
        // The priority lists that order something, from their times on: each layer's place, front to
        // back; -1 if not listed.
        std::vector<std::pair<float, std::vector<int>>> priority;
    };
    struct Step;
    struct Walk;
    struct Loader;

    void addLayers(Loader& ld, Motion& m, const PsbValue& list, std::vector<int>& out);

    int texW_ = 0, texH_ = 0;
    Bytes rgba_;
    std::vector<Icon> icons_;
    std::vector<std::array<float, 32>> meshes_;  // the first: the undeformed rectangle
    std::vector<Motion> motions_;
    int base_ = -1;                     // the base motion
    std::vector<std::string> labels_;
    std::vector<std::string> params_;   // the variables the motions read, sorted
    std::vector<std::string> anchors_;
    std::vector<std::string> variables_;
    std::map<std::string, Timeline> timelines_;
    std::set<std::string> instant_;
    std::optional<Blink> blink_;
    std::string talk_;
    std::vector<Clamp> clamps_;
    std::vector<Selector> selectors_;
    std::vector<Bust> busts_;
    std::vector<Pend> hairs_, parts_;
};

}  // namespace nyan::cs2
