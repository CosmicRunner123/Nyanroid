#include "nyan/luca/tasks/moji269.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kSheet = 0x61e5;
constexpr int kPieces = 3;
constexpr int kFade = 180;  // frames
constexpr MojiPieces::Place kPlaces[kPieces] = {{60, 40, 60, 40, 590, 120}, {835, 330, 815, 330, 355, 115}, {557, 600, 590, 600, 170, 65}};
}  // namespace

Moji269::Moji269(Engine& engine) : MojiPieces(engine, kSheet, kPieces, kFade) { since_ = engine.clock->now(); }

MojiPieces::Place Moji269::place(int index) const { return kPlaces[index]; }

void Moji269::startFromScript(ScriptVm& script) {
    Context& context = *script.asContext();
    Script& scenario = engine_.script();
    const int number = context.operands().i16();
    const int milliseconds = context.operands().i16();
    if (number == 0) {
        leave();
        return;
    }
    if (number > 0) {
        if (!scenario.hasFocus()) {
            context.repeat();
            return;
        }
        if (startedWithParents() && number_ > 0) {
            since_ = engine_.clock->now();
            moji::endSkipping(engine_);
        }
        showPiece(number);
        return;
    }

    if (scenario.jumping() || !startedWithParents()) return;
    if (static_cast<double>(milliseconds) <= engine_.clock->now() - since_) return;
    if (scenario.hasFocus() && hurried()) {
        // The first press ends a fade that runs, and the wait goes on.
        for (int i = 1; i <= kPieces && pieces_[0]; ++i) {
            Fader<int>& alpha = piece(i).alpha;
            alpha.look(engine_.motion, engine_.motionRules);
            if (!alpha.busy()) continue;
            alpha.finish();
            moji::endSkipping(engine_);
            context.repeat();
        }
    }
    if (!scenario.mayShorten()) context.repeat();
}

}  // namespace nyan::luca
