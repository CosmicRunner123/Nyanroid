#include "nyan/luca/tasks/moji415.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kSheet = 0x61b2;
constexpr int kPieces = 8;
constexpr int kFade = 90;    // frames
constexpr int kMiddle = -1;  // the last piece stands in the middle of the screen

constexpr MojiPieces::Place kPlaces[kPieces] = {
    {66, 133, 110, 70, 565, 65},   {795, 198, 795, 135, 310, 65}, {166, 263, 210, 200, 310, 65}, {790, 328, 790, 265, 310, 65},
    {136, 393, 180, 330, 385, 65}, {755, 458, 755, 395, 400, 65}, {196, 518, 240, 455, 235, 65}, {kMiddle, kMiddle, 465, 520, 348, 65}};
// The other two languages have the same places.
constexpr MojiPieces::Place kEnglishPlaces[kPieces] = {
    {-44, 133, 0, 70, 675, 65},  {795, 198, 795, 135, 310, 65}, {-44, 263, 0, 200, 610, 65},   {790, 328, 790, 265, 438, 65},
    {-24, 393, 0, 330, 685, 65}, {655, 458, 655, 395, 628, 65}, {196, 518, 240, 455, 235, 65}, {kMiddle, kMiddle, 465, 520, 348, 65}};

}  // namespace

Moji415::Moji415(Engine& engine) : MojiPieces(engine, kSheet, kPieces, kFade) {}

MojiPieces::Place Moji415::place(int index) const {
    Place at = engine_.language == Language::English ? kEnglishPlaces[index] : kPlaces[index];
    if (index == kPieces - 1) {
        at.x = (width - at.width) / 2;
        at.y = (height - at.height) / 2;
    }
    return at;
}

void Moji415::startFromScript(ScriptVm& script) {
    Context& context = *script.asContext();
    // Unlike the others it asks for the input before it looks at the operands: taking the piece away waits for it, too.
    if (!engine_.script().hasFocus()) {
        context.repeat();
        return;
    }
    const int number = context.operands().i16();
    context.operands().i16();
    if (number == 0) {
        leave();
        return;
    }
    showPiece(number);
}

}  // namespace nyan::luca
