#include "nyan/ig/smooth.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <unordered_map>

#include "nyan/ig/game.hpp"

namespace nyan::ig {

namespace {

// The copy's save folder: what the game's holds, and every write forgotten.
class ReadingStore final : public SaveStore {
public:
    explicit ReadingStore(std::shared_ptr<SaveStore> real) : real_(std::move(real)) {}
    std::optional<Bytes> read(const std::string& name) const override { return real_->read(name); }
    bool write(const std::string&, const Bytes&) override { return true; }
    bool exists(const std::string& name) const override { return real_->exists(name); }
    bool remove(const std::string&) override { return true; }

private:
    std::shared_ptr<SaveStore> real_;
};

bool sameSource(const LayerSource& a, const LayerSource& b) {
    return a.kind == b.kind && a.width == b.width && a.height == b.height && a.fill == b.fill && a.movie == b.movie &&
           a.capture == b.capture && a.text == b.text && a.pixels == b.pixels && a.path == b.path;
}

bool samePlace(const DrawOp& a, const DrawOp& b) {
    return a.dx == b.dx && a.dy == b.dy && a.dw == b.dw && a.dh == b.dh && a.sx == b.sx && a.sy == b.sy &&
           a.sw == b.sw && a.sh == b.sh;
}

// The largest steps of one frame that are motion where nothing but the thing's name says so (fitted, from every fade
// and slide of the four games: the fastest fade is a 500 ms half sine, about 29 a frame, the fastest slide the title
// menu's, 19 pixels; a hover's or a cut's step is 100 or more).
constexpr int kAlphaStep = 48, kPlaceStep = 32, kSizeStep = 16, kSourceStep = 12;

bool alphaMoves(const DrawOp& a, const DrawOp& b) { return std::abs(int{a.alpha} - int{b.alpha}) <= kAlphaStep; }

bool smallStep(const DrawOp& a, const DrawOp& b) {
    const auto near = [](int32_t x, int32_t y, int64_t most) { return std::abs(int64_t{x} - int64_t{y}) <= most; };
    return alphaMoves(a, b) && near(a.dx, b.dx, kPlaceStep) && near(a.dy, b.dy, kPlaceStep) &&
           near(a.dw, b.dw, kSizeStep) && near(a.dh, b.dh, kSizeStep) && near(a.sx, b.sx, kSourceStep) &&
           near(a.sy, b.sy, kSourceStep) && near(a.sw, b.sw, kSourceStep) && near(a.sh, b.sh, kSourceStep);
}

// A draw D3D9 would cull or whose corners pass 2^31 (renderer.cpp quad) is left to the frame's own path.
bool plain(const DrawOp& op) {
    const auto fine = [](int32_t at, int32_t size) { return size >= 0 && int64_t{at} + size <= INT32_MAX; };
    return fine(op.dx, op.dw) && fine(op.dy, op.dh) && fine(op.sx, op.sw) && fine(op.sy, op.sh) && op.sx >= 0 &&
           op.sy >= 0;
}

}  // namespace

uint64_t trackName(const std::string& path) { return std::hash<std::string>{}(path); }

Pose poseOf(const DrawOp& op) {
    if (op.track.pose) return *op.track.pose;
    const auto f = [](int32_t v) { return static_cast<float>(v); };
    return {f(op.dx), f(op.dy), f(op.dw), f(op.dh), f(op.sx), f(op.sy), f(op.sw), f(op.sh), static_cast<float>(op.alpha)};
}

Pose mix(const Pose& a, const Pose& b, float f) {
    const auto m = [f](float x, float y) { return x + (y - x) * f; };
    return {m(a.dx, b.dx), m(a.dy, b.dy), m(a.dw, b.dw), m(a.dh, b.dh), m(a.sx, b.sx),
            m(a.sy, b.sy), m(a.sw, b.sw), m(a.sh, b.sh), m(a.alpha, b.alpha)};
}

BetweenPlan planBetween(const Frame& now, const Frame& next) {
    BetweenPlan plan;
    // The frame a transition begins in is the picture the snapshot was taken of; the next one is another scene under that
    // snapshot, the fade's first step already taken. In between the snapshot goes from whole to there over that scene.
    if (now.captureSnapshot) {
        if (!next.transition) return plan;
        plan.begins = plan.transition = true;
        plan.transitionFrom = 256.0f;
        plan.transitionTo = next.transitionFine;
        plan.nextOps = next.ops;
        return plan;
    }
    // A transition that ended (or was cut short) in this frame keeps its last picture until the next frame.
    if (now.transition && !now.dropSnapshot && next.transition && now.transitionFine != next.transitionFine) {
        plan.transition = true;
        plan.transitionFrom = now.transitionFine;
        plan.transitionTo = next.transitionFine;
    }
    // The next frame's noted draws by key (one that comes twice tells nothing: null), the others in order.
    std::unordered_map<uint64_t, const DrawOp*> byKey;
    std::vector<const DrawOp*> rest;
    const auto note = [&](uint64_t key, const DrawOp* op) {
        const auto [it, fresh] = byKey.emplace(key, op);
        if (!fresh) it->second = nullptr;
    };
    for (const DrawOp& op : next.ops) {
        if (op.track.key == 0) {
            rest.push_back(&op);
            continue;
        }
        note(op.track.key, &op);
        if (op.track.from != 0) note(op.track.from, &op);
    }
    constexpr size_t kNone = SIZE_MAX;
    std::vector<size_t> nowOf(next.ops.size(), kNone);  // the draw of `now` each of the next frame's was found to be
    std::vector<char> found(now.ops.size(), 0);
    std::unordered_map<uint64_t, int> seen;
    for (const DrawOp& op : now.ops)
        if (op.track.key != 0) ++seen[op.track.key];
    for (size_t i = 0; i < now.ops.size(); ++i) {
        const DrawOp& op = now.ops[i];
        const DrawOp* to = nullptr;
        if (op.track.key != 0) {
            const auto it = byKey.find(op.track.onto != 0 ? op.track.onto : op.track.key);
            if (it == byKey.end() || !it->second || seen[op.track.key] != 1) continue;
            to = it->second;
            if (!sameSource(op.source, to->source)) continue;
            found[i] = 1;
            nowOf[static_cast<size_t>(to - next.ops.data())] = i;
            if (op.track.guarded && !smallStep(op, *to)) continue;
        } else {
            // The same picture at the same place: the first such draw no earlier one has taken.
            const auto it = std::find_if(rest.begin(), rest.end(), [&](const DrawOp* o) {
                return o && samePlace(op, *o) && sameSource(op.source, o->source);
            });
            if (it == rest.end()) continue;
            to = *it;
            *it = nullptr;
            found[i] = 1;
            nowOf[static_cast<size_t>(to - next.ops.data())] = i;
            if (!alphaMoves(op, *to)) continue;
        }
        if (!plain(op) || !plain(*to)) continue;
        BetweenPlan::Item item{i, poseOf(op), poseOf(*to)};
        // An alpha past its byte comes back from the other end: not a fade.
        if (std::abs(item.to.alpha - item.from.alpha) > 128) item.to.alpha = item.from.alpha;
        if (item.from == item.to) continue;
        plan.items.push_back(item);
    }
    // A run the script cut short goes on from where it was to where the script put it, and of two sprites of one picture
    // that take turns each takes up what the other had: the notes know neither. Such a draw no note found goes to the one
    // of its picture nobody else came from, if the step between them is small enough for motion.
    const auto loose = [](const DrawOp& op) { return op.track.key != 0 && !op.track.guarded && plain(op); };
    for (size_t i = 0; i < now.ops.size(); ++i) {
        const DrawOp& op = now.ops[i];
        if (found[i] || !loose(op) || seen[op.track.key] != 1) continue;
        size_t to = kNone;
        for (size_t j = 0; j < next.ops.size(); ++j) {
            if (nowOf[j] != kNone || !loose(next.ops[j]) || !sameSource(op.source, next.ops[j].source)) continue;
            if (!byKey.at(next.ops[j].track.key) || !smallStep(op, next.ops[j])) continue;
            to = j;
            break;
        }
        if (to == kNone) continue;
        found[i] = 1;
        nowOf[to] = i;
        const BetweenPlan::Item item{i, poseOf(op), poseOf(next.ops[to])};
        if (item.from != item.to) plan.items.push_back(item);
    }
    // A fade's first and last steps: a draw that comes at an alpha a single step reaches was not there before, and one
    // that goes at such an alpha is over by the next frame. (Not one the other frame draws too, as another motion.)
    const auto faint = [](const DrawOp& op) { return op.alpha > 0 && op.alpha <= kAlphaStep && plain(op); };
    for (size_t i = 0; i < now.ops.size(); ++i) {
        const DrawOp& op = now.ops[i];
        if (found[i] || !faint(op)) continue;
        if (std::any_of(next.ops.begin(), next.ops.end(), [&](const DrawOp& o) { return sameSource(op.source, o.source); }))
            continue;
        BetweenPlan::Item item{i, poseOf(op), poseOf(op)};
        item.to.alpha = 0;
        plan.items.push_back(item);
    }
    std::sort(plan.items.begin(), plan.items.end(), [](const auto& a, const auto& b) { return a.op < b.op; });
    size_t before = 0;  // just over the last draw under it that both frames have
    for (size_t j = 0; j < next.ops.size(); ++j) {
        const DrawOp& op = next.ops[j];
        if (nowOf[j] != kNone) {
            before = nowOf[j] + 1;
            continue;
        }
        // (Typed text is another picture each frame, but the same draw.)
        for (size_t i = before; i < now.ops.size(); ++i) {
            if (found[i] || now.ops[i].source.kind != op.source.kind || !samePlace(now.ops[i], op)) continue;
            found[i] = 1;
            before = i + 1;
            break;
        }
        if (faint(op) && std::none_of(now.ops.begin(), now.ops.end(),
                                      [&](const DrawOp& o) { return sameSource(op.source, o.source); }))
            plan.entering.push_back({before, op});
    }
    return plan;
}

// --- FramePreview ---

FramePreview::FramePreview() : snapshots_(64) {}
FramePreview::~FramePreview() = default;

const Frame* FramePreview::next(Game& game) {
    if (game.frozen() || game.crashed() || !game.running_) return nullptr;
    // The choice snapshots (64 backlogs of 256 lines) and, once a save menu was open, the save files' blocks (up to 20)
    // are most of a Game and nothing a draw reads: they stay out of the copy, set aside while it is made.
    using Blocks = std::array<Bytes, 10>;
    struct Aside {
        Game& game;
        std::vector<ChoiceSnapshot> snapshots;
        Blocks load, save;
        explicit Aside(Game& g) : game(g) { swap(); }
        ~Aside() { swap(); }
        void swap() {
            std::swap(game.choice.snapshots, snapshots);
            std::swap(game.globals.slotCache(true), load);
            std::swap(game.globals.slotCache(false), save);
        }
    };
    {
        if (copy_) snapshots_ = std::move(copy_->choice.snapshots);
        const Aside aside(game);
        if (copy_) *copy_ = game;
        else copy_.reset(new Game(game));
    }
    Game& c = *copy_;
    c.choice.snapshots = std::move(snapshots_);
    if (storeOf_ != game.saves_.get()) {
        storeOf_ = game.saves_.get();
        store_ = std::make_shared<ReadingStore>(game.saves_);
    }
    c.saves_ = store_;
    c.thumbnailSource_ = nullptr;
    c.pictureLoaded_ = nullptr;
    c.traceSink_ = nullptr;
    c.previewing_ = true;
    const size_t errors = c.diag_.errors.size();
    try {
        const TextLayer::Frozen frozen;
        c.previewFrame();
    } catch (const ProcessEnd&) {
        return nullptr;
    } catch (const FrameHang&) {
        return nullptr;
    }
    return c.diag_.errors.size() == errors ? &c.frame_ : nullptr;
}

}  // namespace nyan::ig
