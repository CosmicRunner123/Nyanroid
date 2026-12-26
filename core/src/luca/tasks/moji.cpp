#include "nyan/luca/tasks/moji.hpp"

#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

MojiPieces::MojiPieces(Engine& engine, int sheet, int pieces, int fadeFrames)
    : Task(*engine.tasks), engine_(engine), list_(engine), pieces_(static_cast<size_t>(pieces)), sheet_(sheet), fadeFrames_(fadeFrames) {
    rule(TaskRule::OldPictureMoves) = true;  // +0xdae
}

void MojiPieces::listFiles(FileList& files) { files.add(FileKind::Images, sheet_); }

Image& MojiPieces::piece(int number) {
    // The exe looks past its pieces then.
    if (number < 1 || number > static_cast<int>(pieces_.size())) fail("Luca System: a piece of lettering that isn't there");
    Image* image = pieces_[static_cast<size_t>(number - 1)].get();
    if (!image) fail("Luca System: a piece of lettering that isn't open");
    return *image;
}

void MojiPieces::placeAll() {
    for (int i = 0; i < static_cast<int>(pieces_.size()); ++i) {
        const Place at = place(i);
        piece(i + 1).setPart(static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.u), static_cast<float>(at.v),
                             at.width, at.height);
    }
}

bool MojiPieces::hurried() const {
    const Input& input = *engine_.input;
    return input.keys.isPressed(bit(Key::Decide)) || input.pointers.tapped(0) || engine_.script().mayShorten();
}

void MojiPieces::finishFades() {
    for (int i = 1; i <= static_cast<int>(pieces_.size()); ++i) {
        Fader<int>& alpha = piece(i).alpha;
        alpha.look(engine_.motion, engine_.motionRules);
        alpha.finish();
    }
}

void MojiPieces::leave() {
    number_ = -1;
    if (!engine_.script().jumping()) afterWipe = 1;
}

void MojiPieces::showPiece(int number) {
    // (Started, but MAIN has not run yet: the exe would use the pictures of the last time.)
    if (startedWithParents() && number_ > 0 && pieces_[0]) {
        for (int i = 1; i <= static_cast<int>(pieces_.size()); ++i) {
            if (number_ != i && number != i) piece(i).fadeOut(0);
        }
        const int frames = engine_.script().mayShorten() ? 0 : fadeFrames_;
        piece(number_).fadeOut(frames);
        piece(number).show(frames);
    }
    number_ = number;
    if (engine_.script().jumping()) return;
    rebuilt_ = false;
    start();
}

void MojiPieces::main() {
    for (auto& picture : pieces_) picture = moji::openPicture(list_, sheet_);
    placeAll();
    piece(number_).show(rebuilt_ ? 0 : fadeFrames_);
    since_ = engine_.clock->now();
    while (number_ > 0 && piece(number_).fades()) {
        if (hurriesOpening() && hurried()) finishFades();
        placeAll();
        Fiber::yield();
    }
    moji::endSkipping(engine_);
    for (;;) {
        if (hurried()) finishFades();
        placeAll();
        Fiber::yield();
    }
}

void MojiPieces::draw(DrawStep step) {
    if (step == DrawStep::Scene) list_.draw();
}

void MojiPieces::writeState(Bytes& out) { moji::putShort(out, number_); }

void MojiPieces::readState(ByteReader& in) { number_ = moji::savedShort(in); }

bool MojiPieces::rebuild() {
    const bool wasClosed = moji::reopen(engine_, *this, number_ >= 1);
    if (number_ >= 1) rebuilt_ = true;
    return wasClosed;
}

void MojiPieces::onStateRestored() { rebuild(); }

void MojiPieces::onBackToTitle() {
    end();
    number_ = -1;
}

}  // namespace nyan::luca
