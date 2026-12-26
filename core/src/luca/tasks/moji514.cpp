#include "nyan/luca/tasks/moji514.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kSheet = 0x61bb;
constexpr int kPieces = 8;
constexpr int kFade = 60;  // frames

// By language. In the exe each piece stands where it lies in the picture, and the last one has no size.
struct Piece {
    int x, y, width, height;
};
constexpr Piece kPlaces[3][kPieces] = {
    {{720, 260, 510, 50}, {480, 40, 520, 110}, {60, 230, 360, 50}, {950, 415, 250, 50},
     {190, 95, 250, 50}, {765, 550, 270, 50}, {255, 605, 135, 50}, {0, 0, 0, 0}},
    {{520, 260, 710, 110}, {480, 40, 720, 110}, {60, 230, 460, 110}, {650, 415, 550, 50},
     {190, 95, 250, 50}, {765, 550, 370, 50}, {255, 605, 135, 50}, {0, 0, 0, 0}},
    {{720, 260, 510, 50}, {480, 40, 520, 110}, {60, 230, 360, 50}, {950, 415, 250, 50},
     {190, 95, 250, 50}, {765, 550, 370, 50}, {255, 605, 135, 50}, {0, 0, 0, 0}},
};

}  // namespace

Moji514::Moji514(Engine& engine) : MojiPieces(engine, kSheet, kPieces, kFade) {
    rule(TaskRule::OldPictureMoves) = false;  // the only one of the pieces' tasks whose constructor leaves +0xdae alone
}

MojiPieces::Place Moji514::place(int index) const {
    const Piece& p = kPlaces[static_cast<size_t>(engine_.language)][index];
    return {p.x, p.y, p.x, p.y, p.width, p.height};
}

void Moji514::startFromScript(ScriptVm& script) {
    Context& context = *script.asContext();
    const int number = context.operands().i16();
    context.operands().i16();
    if (number == 0) {
        leave();
    } else if (engine_.script().hasFocus()) {
        showPiece(number);
    } else {
        context.repeat();
    }
}

}  // namespace nyan::luca
