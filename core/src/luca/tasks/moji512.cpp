#include "nyan/luca/tasks/moji512.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kSheet = 0x61be;
constexpr int kSheetLines = 18;
constexpr int kShortPage = 7;  // the page that begins with this line has more lines
}  // namespace

Moji512::Moji512(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    rule(TaskRule::OldPictureMoves) = true;
}

void Moji512::listFiles(FileList& files) { files.add(FileKind::Images, kSheet); }

void Moji512::startFromScript(ScriptVm& script) {
    Context& context = *script.asContext();
    Script& scenario = engine_.script();
    const int first = context.operands().i16();
    if (first >= 0) {
        const int last = context.operands().i16();
        if (first == 0) {
            if (!scenario.jumping()) afterWipe = 1;
            leaving_ = last_;
            last_ = -1;
            return;
        }
        if (!scenario.hasFocus()) {
            context.repeat();
            return;
        }
        first_ = first;
        last_ = last;
        context.running = false;
        if (scenario.jumping()) return;
        if (startedWithParents()) end();
        rebuilt_ = fromSave_ = false;
        start();
        return;
    }
    const int ms = context.operands().i16(5500);
    if (scenario.jumping() || !startedWithParents()) return;
    if (static_cast<double>(ms) <= engine_.clock->now() - since_) return;
    moji::takeGoOn(engine_);
    if (!scenario.mayShorten()) context.repeat();
}

// The tops are worked out once for a screen of 720 lines (0x14001df40): (720 - 378) / 2 and (720 - 567) / 2.
Moji512::Place Moji512::place(int firstLine) const {
    Place at;
    at.top = firstLine == kShortPage ? 76 : 171;
    at.width = static_cast<float>(static_cast<int>(sheet_->width));
    const int height = sheet_->canvasHeight() / kSheetLines;
    at.apart = static_cast<float>(height) + 10.0f;
    at.height = static_cast<float>(height);
    if (engine_.language == Language::English) {
        at.apart = 63.0f;
        at.height = 57.0f;
    }
    return at;
}

void Moji512::put(Image& image, const Place& at, int row, int line) {
    image.setPlaceMixed(0, static_cast<float>(row) * at.apart + static_cast<float>(at.top));
    image.setSource(0.0f, static_cast<float>(line - 1) * at.height, at.width, at.height);
}

void Moji512::putOlder(const Place& at, int newest, bool show) {
    // The newest one's place lies behind the others' in the exe, so a tenth line lands there; put() comes to it again afterwards.
    if (newest - first_ > kLines + 1) fail("Luca System: more lines of lettering than there is room for");  // the exe would crash
    for (int row = 0; row < newest - first_; ++row) {
        Image& image = row < kLines ? *older_[static_cast<size_t>(row)] : *newest_;
        put(image, at, row, first_ + row);
        if (show) image.show(0);
    }
}

void Moji512::main() {
    int shown = -1;
    sheet_ = moji::openPicture(list_, kSheet);
    for (auto& line : older_) line = list_.track<Image>(list_.add(*sheet_));
    newest_ = list_.track<Image>(list_.add(*sheet_));
    if (first_ != last_ && first_ != shown) putOlder(place(first_), last_, true);
    moji::waitForScript(engine_, fromSave_);

    for (bool begun = false;;) {
        do {
            if (begun) Fiber::yield();
            begun = true;
        } while (first_ == -1);
        const int last = last_ == -1 ? leaving_ : last_;
        Place at = place(first_);
        if (shown == last) {
            putOlder(at, last, false);
            put(*newest_, at, last - first_, last);
            continue;
        }
        since_ = engine_.clock->now();
        putOlder(at, last, true);
        put(*newest_, at, last - first_, last);
        newest_->show(240);
        for (bool fading = false; newest_->fades() && !engine_.script().mayShorten() && !rebuilt_;) {
            if (fading) Fiber::yield();
            fading = true;
            if (first_ == -1) continue;
            const int top = at.top;  // of the page it began with
            at = place(first_);
            at.top = top;
            putOlder(at, last, false);
            put(*newest_, at, last - first_, last);
        }
        newest_->alpha.look(engine_.motion, engine_.motionRules);
        newest_->alpha.finish();
        moji::endSkipping(engine_);
        shown = last;
    }
}

void Moji512::draw(DrawStep step) {
    if (step == DrawStep::Scene) list_.draw();
}

void Moji512::writeState(Bytes& out) {
    out.push_back(static_cast<uint8_t>(first_));
    out.push_back(static_cast<uint8_t>(last_));
}

void Moji512::readState(ByteReader& in) {
    const auto number = [&] { return in.remaining() < 1 ? -1 : static_cast<int>(static_cast<int8_t>(in.u8())); };
    first_ = number();
    last_ = number();
}

bool Moji512::rebuild() {
    moji::reopen(engine_, *this, last_ >= 1);
    if (last_ >= 1) {
        rebuilt_ = true;
        fromSave_ = engine_.script().fromSave;
    }
    return false;
}

void Moji512::onStateRestored() {
    rebuild();
    rebuilt_ = false;
}

void Moji512::onBackToTitle() {
    end();
    first_ = last_ = -1;
}

}  // namespace nyan::luca
