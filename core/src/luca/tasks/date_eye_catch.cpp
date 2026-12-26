#include "nyan/luca/tasks/date_eye_catch.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

// Every address here is CARTAGRA.exe's.
namespace {
constexpr int kGroundPicture = 25043;
constexpr int kDayPictures = 25048;      // one for each day, a sheet of 16 cells
constexpr int kEnglishPictures = 25072;  // the same under it, smaller
constexpr int kFourthPicture = 25360;    // waited for, never shown here
constexpr int kVarMonth = 6066, kVarDay = 6067;
constexpr int kGroundFrames = 120, kDayFrames = 60;
constexpr double kRestFrames = 120.0;  // 0x1405182b8
constexpr int kSceneFrames = 120;
constexpr int kLastCell = 15, kCellMs = 49;  // 0x14017eef0: from the last cell to the first, once
}  // namespace

DateEyeCatch::DateEyeCatch(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    rule(TaskRule::Selection) = true;      // +0xd17
    rule(TaskRule::NoPictureLook) = true;  // +0xd2b
}

void DateEyeCatch::filesOfDay(FileList& files, int month, int day) {
    lines_.read(engine_);
    const int line = lines_.lineOf(month, day);
    if (line < 0) return;
    for (const int picture : {kGroundPicture, kDayPictures + line, kEnglishPictures + line, kFourthPicture}) files.add(FileKind::Images, picture);
}

void DateEyeCatch::listFiles(FileList& files) {
    filesOfDay(files, engine_.script().variable(kVarMonth), engine_.script().variable(kVarDay));
}

void DateEyeCatch::startFromScript(ScriptVm& script) {
    if (engine_.motion.replay >= 1 || engine_.motion.quiet) return;
    start();
    rule(TaskRule::StillMoves) = true;
    script.running = script.notAtEnd = false;
    start();  // twice, as in the exe
}

// A look ahead: the day as the script says it there.
void DateEyeCatch::scriptCommand(ScriptVm& script) {
    if (engine_.motion.replay >= 1 || engine_.motion.quiet) return;
    FileList files;
    filesOfDay(files, script.variables.read(kVarMonth), script.variables.read(kVarDay));
    files.complete(tasks().host().files());
    for (const FileList::Entry& e : files.entries()) tasks().host().files().queue(e.kind, e.id);
}

void DateEyeCatch::draw(DrawStep step) {
    if (step == DrawStep::Scene) list_.draw();
}

// While the script's task or the message window has the input.
bool DateEyeCatch::goesOn() {
    Script& script = engine_.script();
    if (!script.hasFocus() && !engine_.messageWin().hasFocus()) return false;
    const Input& input = *engine_.input;
    if (input.keys.isPressed(Action::NextWholeMessage)) script.setRunMode(RunMarks::kNextWhole);
    return script.mayShorten() || input.keys.isPressed(Action::GoOn) || input.pointers.tapped();
}

void DateEyeCatch::main() {
    Script& script = engine_.script();
    lines_.read(engine_);
    const int line = lines_.lineOf(script.variable(kVarMonth), script.variable(kVarDay));
    if (line < 0) {
        script.goOn();
        return;
    }
    const auto opened = [this](int id) {
        Image* const image = list_.open(id);
        return image ? list_.track(*image) : PicturePointer<Image>();
    };
    ground_ = opened(kGroundPicture);
    day_ = opened(kDayPictures + line);
    english_ = opened(kEnglishPictures + line);

    if (ground_) ground_->show(kGroundFrames);
    while (ground_ && ground_->fades()) {
        if (goesOn()) {
            ground_->alpha.finish();
            break;
        }
        Fiber::yield();
    }

    if (day_) {
        day_->setCells(800, 142, kLastCell, 0, kCellMs, false);
        day_->setPlace(560, 422);
        day_->show(kDayFrames);
    }
    if (english_) {
        english_->setCells(440, 72, kLastCell, 0, kCellMs, false);
        english_->setPlace(724, 574);
        english_->show(kDayFrames);
    }
    while (day_ && day_->hasPicture() && day_->visible && !day_->cells.loop && day_->cells.first != day_->cells.last) {
        if (goesOn()) {
            for (const auto& picture : {day_, english_}) {
                if (!picture) continue;
                picture->alpha.finish();
                picture->endCells();
            }
            break;
        }
        Fiber::yield();
    }

    script.setRunMode(RunMarks::kNone);
    script.marks.finishText = 0;
    const double since = engine_.motion.time;
    while (engine_.motion.time - since < kRestFrames && !goesOn()) Fiber::yield();

    // What the script has put into the scene meanwhile comes in place of this.
    Screen& screen = engine_.screen();
    screen.forgetOldPicture();
    screen.keepOldPicture(true, false);
    screen.showPicture(screen.coveringPicture(), kSceneFrames);
    script.goOn();
}

}  // namespace nyan::luca
