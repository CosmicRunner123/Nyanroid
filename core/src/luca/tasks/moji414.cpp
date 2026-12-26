#include "nyan/luca/tasks/moji414.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kSheet = 0x61b5;
constexpr int kSheetLines = 18;
constexpr float kGap = 10.0f;             // between two lines
constexpr float kEnglishHeight = 57.0f;   // of a line, and from line to line
constexpr float kEnglishApart = 63.0f;
constexpr double kUncovers = 2500.0;      // ms

int savedByte(ByteReader& in) { return in.remaining() < 1 ? -1 : static_cast<int8_t>(in.u8()); }
}  // namespace

Moji414::Moji414(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine), since_(engine.clock->now()) {
    rule(TaskRule::OldPictureMoves) = true;  // +0xdae
}

void Moji414::listFiles(FileList& files) { files.add(FileKind::Images, kSheet); }

void Moji414::startFromScript(ScriptVm& script) {
    Context& context = *script.asContext();
    Script& scenario = engine_.script();
    const int first = context.operands().i16();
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
}

void Moji414::writeState(Bytes& out) {
    out.push_back(static_cast<uint8_t>(first_));
    out.push_back(static_cast<uint8_t>(last_));
}

void Moji414::readState(ByteReader& in) {
    first_ = savedByte(in);
    last_ = savedByte(in);
}

// It always says that it is done.
bool Moji414::rebuild() {
    moji::reopen(engine_, *this, last_ >= 1);
    if (last_ >= 1) {
        rebuilt_ = true;
        fromSave_ = engine_.script().fromSave;
    }
    return false;
}

void Moji414::onStateRestored() {
    rebuild();
    rebuilt_ = false;
}

void Moji414::onBackToTitle() {
    end();
    first_ = last_ = -1;
}

Moji414::Place Moji414::measure() {
    Place at{};
    // The pages of the sheet begin with these lines; how tall each is.
    int tall = 0;
    if (first_ == 1 || first_ == 7) tall = 378;
    if (first_ == 13) tall = 315;
    if (first_ == 18) tall = 53;
    at.top = tall == 0 ? 0.0f : static_cast<float>((height - tall) / 2);
    at.width = static_cast<float>(static_cast<int>(sheet_->width));
    const int line = sheet_->canvasHeight() / kSheetLines;
    at.height = static_cast<float>(line);
    at.apart = static_cast<float>(line) + kGap;
    if (engine_.language == Language::English) {
        at.height = kEnglishHeight;
        at.apart = kEnglishApart;
    }
    return at;
}

ImageRef& Moji414::older(int row) {
    // The exe writes past its pictures then.
    if (row < 0 || row >= kOlder) fail("Luca System: a page of lettering with too many lines");
    return *older_[static_cast<size_t>(row)];
}

void Moji414::put(ImageRef& image, const Place& at, int row, float shownHeight) {
    image.setPlaceMixed(0, static_cast<float>(row) * at.apart + at.top);
    image.setSource(0.0f, static_cast<float>(first_ - 1 + row) * at.height, at.width, shownHeight);
}

void Moji414::putOlder(const Place& at, int newest) {
    for (int row = 0; row < newest - first_; ++row) put(older(row), at, row, at.height);
}

void Moji414::putNewest(const Place& at, int newest, float shownHeight) { put(*newest_, at, newest - first_, shownHeight); }

void Moji414::main() {
    Script& script = engine_.script();
    sheet_ = moji::openPicture(list_, kSheet);
    for (auto& line : older_) line = list_.track(list_.add(*sheet_));
    newest_ = list_.track(list_.add(*sheet_));

    if (first_ != last_ && first_ != -1) {
        putOlder(measure(), last_);
        for (int row = 0; row < last_ - first_; ++row) older(row).show(0);
    }
    moji::waitForScript(engine_, fromSave_);

    int shown = -1;  // the newest line that is there in full
    for (bool begun = false;; begun = true) {
        if (begun) Fiber::yield();
        if (first_ == -1) continue;
        const int newest = last_ == -1 ? leaving_ : last_;
        const Place page = measure();
        if (shown != newest) {
            for (int row = 0; row < newest - first_; ++row) older(row).show(0);
            putOlder(page, newest);
            putNewest(page, newest, page.height);
            newest_->show(0);
            since_ = engine_.clock->now();
            bool again = false;
            while (engine_.clock->now() - since_ < kUncovers && !script.mayShorten() && !rebuilt_) {
                if (again) Fiber::yield();
                again = true;
                if (first_ == -1) continue;
                Place now = measure();
                now.top = page.top;  // (exe: the page stays where it was)
                putOlder(now, newest);
                putNewest(now, newest,
                          static_cast<float>((engine_.clock->now() - since_) * static_cast<double>(now.height) / kUncovers));
            }
            shown = newest;
            if (first_ == -1) continue;
        }
        Place now = measure();
        now.top = page.top;
        putOlder(now, newest);
        putNewest(now, newest, now.height);
    }
}

void Moji414::draw(DrawStep step) {
    if (step == DrawStep::Scene) list_.draw();
}

}  // namespace nyan::luca
