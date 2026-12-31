// The choices of LITBUS_WIN32.exe (task::cSelectWin). Addresses without a name are LITBUS_WIN32.exe's. tasks/early_select_win.hpp.

#include "nyan/luca/tasks/early_select_win.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kLanguages = 2;
constexpr int kFadeFrames = 20;
constexpr int kGlowRest = -15;       // degrees below 0: so many frames before a bar begins to glow
constexpr int kGlowStep = 6;
constexpr double kHoverFrames = 45.0;
constexpr int kLamps = 130;
constexpr float kSkipSpeed = 5.0f;
constexpr double kAutoChoosesAfter = 15000.0;  // ms

constexpr int kCursorSound = 3, kDecideSound = 4, kOpenSound = 2, kRefusedSound = 5;  // of the system's sounds

constexpr int kBarPicture = 0xfa54, kLampPicture = 0xfa32, kSignPicture = 0xfa33;

constexpr uint64_t kNoCursorKeys = 0x100000009408;  // held, they keep the cursor where it is
constexpr uint64_t kTakingKeys = 0x100000009458;    // held, nothing is taken

constexpr int32_t kVarAutoChooses = 24002;
constexpr int32_t kVarNothingBack = 26006;

// 0x484550.
bool taskRuns(const Task& task) { return task.startedWithParents() && (!task.usesPhases || task.phase() == Task::Phase::Run); }

bool ended(const Fader<int>& fader) {
    return (fader.state == Fader<int>::Rising && fader.delay != 0.0f) || fader.state == Fader<int>::Off;
}

}  // namespace

// ---- making the rows ------------------------------------------------------------------------------------------------

void EarlySelectWin::init() {
    constexpr std::array<int, kLanguages> kSizes = {32, 28};
    if (const std::optional<int> id = engine_.files->find(FileKind::Images, "PARTS/EXTFONT01")) icons_.open(*id);
    for (size_t language = 0; language < texts_.size(); ++language) {
        Text& text = texts_[language];
        text.create(784, early_select::kRows, 1600, 0);
        text.paletteColours = palette_.data();
        text.baseSize = kSizes[language];
        text.lineSpacing = 36;
        text.language = static_cast<int>(language);
        TextIcons& icons = text.icons[0];  // 0x47cd50
        icons.loaded = icons_.stateNow() != -1;
        icons.picture = icons_.textures[0].texture();
        icons.width = icons.height = 18;
        icons.first = 0;
        icons.outlined = 1;
        icons.count = icons.loaded ? static_cast<int16_t>(icons_.canvasWidth() / icons.width) : int16_t{0};
    }
    row_.open(kBarPicture, false);
    // (Two more objects with the upper and the lower half of this picture are made here; nothing draws them.)
}

bool EarlySelectWin::clearItems() {
    rows_ = pieces_ = 0;
    for (Text& text : texts_) text.clear();
    answers_.fill(-1);
    rowOf_.fill(-1);
    return true;
}

bool EarlySelectWin::setup(int32_t variable, int32_t number, int32_t firstText, const std::array<std::u16string, kMostLanguages>& texts) {
    end();
    clearItems();
    bySelect_ = true;
    Script& script = engine_.script();
    for (size_t language = 0; language < texts_.size(); ++language) {
        Text& text = texts_[language];
        text.kinsoku = 0;
        // The conditions of each language count, and those of the last one stay.
        const early_select::Pieces pieces =
            early_select::split(texts[language], [&](std::u16string_view condition) { return script.context().evaluate(condition); });
        rows_ = static_cast<int>(pieces.shown.size());
        pieces_ = pieces.all;
        for (size_t row = 0; row < pieces.shown.size(); ++row) {
            const early_select::Piece& piece = pieces.shown[row];
            text.setText(piece.text, 0);
            usable_[row] = piece.usable;
            answers_[row] = piece.place;
            if (piece.place < early_select::kRows) rowOf_[static_cast<size_t>(piece.place)] = static_cast<int>(row);
        }
        text.lineSpacing = 72 - text.baseSize;
    }
    variable_ = variable;
    number_ = number;
    firstText_ = firstText;
    open();
    timeWhole_ = timeLeft_ = 0;
    return true;
}

void EarlySelectWin::select(int32_t answer) {
    cursor_ = 0;
    if (answer >= 0 && answer < early_select::kRows && rowOf_[static_cast<size_t>(answer)] >= 0) cursor_ = rowOf_[static_cast<size_t>(answer)];
}

// When the time is over the answer is one behind all the others.
void EarlySelectWin::limitTime(int frames) {
    answers_[static_cast<size_t>(rows_)] = pieces_;
    timeLeft_ = timeWhole_ = frames;
}

bool EarlySelectWin::open() {
    start();
    switchOff();
    alpha_.put(255);
    alpha_.rise(restoring() ? 0 : kFadeFrames);
    if (rows_ <= cursor_) cursor_ = 0;
    return true;
}

void EarlySelectWin::onStart() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    alpha_.skips = false;
    alpha_.put(255);
    alpha_.rise(restoring() ? 0 : kFadeFrames);
    glow_ = left_ = finger_ = 0;
    drawn_ = false;
    script.marks.runMode = RunMarks::kNone;
    script.marks.skipping = false;
    script.marks.rewindMode = 0;
    input.keys.use(input.keys.of(Action::RewindSwitch));
    input.pointers.use(0);
    boxes_ = {};
    asked_ = 0;
    holdsJumpEnd = false;
}

void EarlySelectWin::onEnd() {
    clearItems();
    takesInput = false;
    engine_.tasks->findActive();
    switchOff();
    variable_ = 0;
    engine_.script().lastNumber = engine_.script().lastScript = -1;
}

bool EarlySelectWin::notChoosing() { return left_ != 0 || SelectWin::notChoosing(); }

// ---- questions ------------------------------------------------------------------------------------------------------

bool EarlySelectWin::usable(int row) {
    Text& text = texts_[static_cast<size_t>(engine_.language) % texts_.size()];
    if (row < 0 || row >= text.lineCount) return false;
    const TextLine& line = text.line(row);
    const TextGlyph* glyphs = text.glyphs(line);
    return glyphs && line.glyphs > 0 && (glyphs[0].marks & TextGlyph::kPalette) != 0;
}

bool EarlySelectWin::answerRead() { return mainTextRead(engine_.script().context(), firstText_ + answer()); }

int EarlySelectWin::rowUnder(const std::array<Box, early_select::kRows>& boxes, Point point, int preferred) const {
    const float x = std::clamp(point.x, 0.0f, static_cast<float>(engine_.width - 1));
    const float y = std::clamp(point.y, 0.0f, static_cast<float>(engine_.height - 1));
    int last = -1;
    for (int i = 0; i < rows_; ++i) {
        const Box& box = boxes[static_cast<size_t>(i)];
        if (x < box.x || box.x + box.w <= x || y < box.y || box.y + box.h <= y) continue;
        if (preferred < 0 || i == preferred) return i;
        last = i;
    }
    return last;
}

int EarlySelectWin::fingerOver(const std::array<Box, early_select::kRows>& boxes, int preferred) const {
    const Pointer& finger = engine_.input->pointers[0];
    if (finger.used) return -1;
    const bool flicks = finger.earlyFlick.x != 0.0f || finger.earlyFlick.y != 0.0f;
    return rowUnder(boxes, flicks ? finger.quickPlace : finger.position, preferred);
}

void EarlySelectWin::noteAnswer() {
    Script& script = engine_.script();
    script.context().choice.item = answer();
    script.setVariable(variable_, engine_.style->firstChoiceNumber + answer());
}

void EarlySelectWin::putMouse() {
    if (cursor_ < 0 || cursor_ >= early_select::kRows || !engine_.input->pointers.isMouse) return;
    const Box& box = boxes_[static_cast<size_t>(cursor_)];
    engine_.input->moveCursor({static_cast<float>(static_cast<int>(box.w * 0.5f + box.x)), static_cast<float>(static_cast<int>(box.h * 0.5f + box.y))});
}

void EarlySelectWin::moveTo(int cursor) {
    cursor_ = cursor;
    glow_ = kGlowRest;
    noteAnswer();
    engine_.script().readAheadAnew();
    engine_.input->hideCursor();
}

// ---- drawing --------------------------------------------------------------------------------------------------------

// The time runs while everything else is done.
void EarlySelectWin::afterFibers() {
    if (lamps_.stateNow() == -1) {
        lamps_.open(kLampPicture, false);
        sign_.open(kSignPicture, false);
        sign_.setPlace(Image::kMiddle, (height - 224) / 2 - 47);
    }
    if (left_ != 0 || timeLeft_ <= 0 || --timeLeft_ != 0) return;
    cursor_ = rows_;
    asked_ = 1;
    noteAnswer();
    if (engine_.script().jumpState < 1) engine_.scriptSounds().playEffect({.id = kTimeSounds[1]});
    holdsScript = -1;
}

void EarlySelectWin::drawForCapture(DrawStep step) {
    capturing_ = true;
    draw(step);
    capturing_ = false;
}

void EarlySelectWin::draw(DrawStep step) {
    if (step != DrawStep::Message || !drawn_ || engine_.images->framesStandStill) return;
    if (engine_.screen().evScrollStarted()) {
        glow_ = kGlowRest;
        return;
    }
    if (const Task* settings = capturing_ ? nullptr : engine_.findTask("task::ConfigWin"); settings && taskRuns(*settings)) return;
    alpha_.stepsWhenAsked = false;
    alpha_.stepsWhenRead = false;
    if (alpha_.step(engine_.motion, engine_.motionRules, engine_.script().fromSave || engine_.script().restoringOrLoaded() ? 1 : 0) == 0) return;
    if (alpha_.busy()) glow_ = kGlowRest;
    const int alpha = alpha_.value();
    if (drawUnder) drawUnder(alpha);
    if (bySelect_) {
        const bool closes = usesPhases && phase() == Phase::Close;
        if (!closes) {
            for (int i = rows_ - 1; i >= 0; --i)
                if (left_ == 0 || i != cursor_) drawRow(i, alpha);
        }
        if (closes || left_ != 0) drawRow(cursor_, alpha);
    }
    drawTimeSign(alpha);
    if (drawOver) drawOver(alpha);
}

void EarlySelectWin::drawBar(int column, int top, int end, int height, int x, int y, int width, int alpha, uint32_t colour) {
    ImageRef bar(engine_);
    bar.refer(row_);
    bar.color.fill(0xff000000 | colour);
    const auto piece = [&](int from, int w, int toX, int toWidth) {
        bar.setSource(static_cast<float>(from), static_cast<float>(top), static_cast<float>(w), static_cast<float>(height));
        bar.setSize(toWidth, height);
        bar.setPlace(toX, y);
        bar.drawPlain(alpha);
    };
    piece(column, end, x - end, end);
    piece(column + end, std::min(width, 64), x, width);
    piece(column + end + 64, end, x + width, end);
}

void EarlySelectWin::drawRow(int index, int alpha) {
    if (index < 0 || rows_ <= cursor_) return;
    const auto place = static_cast<size_t>(index);
    const size_t language = static_cast<size_t>(engine_.language) % texts_.size();
    Text& text = texts_[language];
    const Task* game = engine_.findTask("task::Gm");
    early_select::StairsFor what;
    what.screenWidth = width, what.screenHeight = height;
    what.rows = rows_, what.pieces = pieces_;
    what.widest = texts_[0].widest, what.size = texts_[0].baseSize, what.textWidth = text.widest;
    what.overGame = game && game->startedWithParents();
    what.widens = sign_.stateNow() == -1;
    what.atBottom = engine_.options->choicePlace == 1 && timeWhole_ == 0;
    const early_select::Stairs stairs = early_select::stairs(what);
    const early_select::Row row = early_select::row(
        stairs, index, {cursor_, left_, alpha_.state == Fader<int>::Rising, alpha_.edgeElapsed, alpha});

    boxes_[place] = {static_cast<float>(row.x), static_cast<float>(row.y), static_cast<float>(stairs.width + 64), 80.0f};
    Box& large = largeBoxes_[place];
    large = {static_cast<float>(std::max(row.x - 20, 0)), static_cast<float>(std::max(row.y - 20, 0)), static_cast<float>(stairs.width + 40), 120.0f};
    if (static_cast<float>(width) < large.x + large.w) large.w = static_cast<float>(width) - large.x;
    if (static_cast<float>(height) < large.y + large.h) large.h = static_cast<float>(height) - large.y;

    const auto bar = [&](int x, int barAlpha, uint32_t colour) { drawBar(2, 1, 32, 64, x, row.y, stairs.width, barAlpha, colour); };
    const auto lit = [&](int x, int barAlpha, uint32_t colour) { drawBar(0x86, 1, 32, 64, x, row.y, stairs.width, barAlpha, colour); };
    const bool can = usable(index);
    const uint32_t colour = can ? 0xdcdcdc : 0x303030;
    bar(row.x, row.alpha, colour);

    // ---- the mouse
    Input& input = *engine_.input;
    const bool isMouse = input.pointers.isMouse;
    const bool page = engine_.messageLog().startedWithParents() || engine_.systemMenu().startedWithParents(),
               question = engine_.dialog().startedWithParents();
    const double now = engine_.clock->counter();
    if (asked_ < 1) {
        const Options& options = *engine_.options;
        const bool looks = !page && !question && !engine_.dialog3().startedWithParents() &&
                           isMouse && !(options.snapPointer != 0 && mouseWaits_ != 0);
        const int under = looks ? rowUnder(boxes_, {input.mouse.x, input.mouse.y}, -1) : -1;
        if (under < 0) {
            if (hovered_ >= 0) hovered_ = -1;
        } else {
            if (under == index) {
                if (hovered_ != under) glow_ = kGlowRest;
                hovered_ = under;
            }
            hoverUntil_ = now + kHoverFrames;
        }
    } else if (index == cursor_) {
        lit(row.x, 0x4b, colour);
    }
    if (hovered_ == -1 && input.mouse.moved && !input.mouse.ignorePosition && hasFocus()) {
        hovered_ = -2;
        hoverUntil_ = now + kHoverFrames;
        glow_ = 33;
    }
    if ((hovered_ == -2 && !isMouse) || now - hoverUntil_ >= 0.0) hovered_ = -1;
    if (page) glow_ = 180;
    else if (question) glow_ = kGlowRest;

    // ---- the one under the cursor, and the one under the mouse
    const auto glow = [&] { return static_cast<int>(std::cos(static_cast<double>(static_cast<float>(glow_) * std::numbers::pi_v<float> / 180.0f)) * 127.0 + 128.0); };
    if (alpha != 0 && index == cursor_ && menusOff_ == 0 && taskRuns(engine_.screen())) {
        int strength = left_ != 0 || glow_ < 0 ? row.alpha : glow();
        if (isMouse && ((hovered_ >= 0 && left_ == 0) || hovered_ == -2)) strength = row.alpha * 73 / 100;
        lit(stairs.x + cursor_ * 20, strength, 0xffffff);
    }
    if (isMouse && !input.mouse.cursorHidden() && index == hovered_ && left_ == 0)
        drawBar(0x108, 0, 34, 66, row.x, row.y - 1, stairs.width, glow_ < 0 ? row.alpha : glow(), index == cursor_ ? 0x96ffff : 0xffdc78);

    // ---- its text
    if (index >= text.lineCount) return;
    TextLine& line = text.line(index);
    palette_[0] = 0xffa0a0a0;
    palette_[1] = 0xffffffff;
    // (LITBUS_WIN32.exe 0x60a9d2: 0x472970 asks whether a started task wants one colour for all.)
    const bool oneColour = engine_.options->readTexts == 1 || engine_.tasks->anyTask(TaskRule::OneTextColour);
    palette_[2] = oneColour ? 0xffffffff : engine_.style->readColor(engine_.options->readColour);
    line.style = Text::kOutline;
    line.styleColour = 0xff000000;
    line.ownShadow = -1;
    line.x = static_cast<int16_t>((stairs.width - line.width) / 2 + row.x);
    line.top = static_cast<float>((60 - text.lineHeight(line)) / 2 + row.y);
    line.y = 0;
    const int textAlpha = can ? row.alpha : row.alpha / 2;
    if (line.placed && line.width != 0 && line.glyphs != 0 && textAlpha != 0) text.drawLine(line, textAlpha, true);
}

void EarlySelectWin::drawTimeSign(int alpha) {
    if (timeWhole_ == 0) return;
    if (timeLeft_ > 0 && asked_ == 0 && (timeLeft_ & 3) == 0 && hasFocus() && engine_.script().jumpState < 1)
        engine_.scriptSounds().playEffect({.id = kTimeSounds[0]});
    sign_.drawPlain(alpha);
    lamps_.smooth = 0;
    const int x = static_cast<int>(sign_.placeX(false)) + 193, y = static_cast<int>(sign_.placeY(false)) + 6;
    for (const early_select::Lamp& lamp : early_select::lamps((timeWhole_ - timeLeft_) * kLamps / timeWhole_)) {
        lamps_.setSource(static_cast<float>(lamp.column * 16), 0.0f, 16.0f, 12.0f);
        lamps_.setPlace(x + lamp.x, y + lamp.y);
        lamps_.drawPlain(std::min(alpha, 0xff));
    }
}

// ---- MAIN, 0x4c24d0 -------------------------------------------------------------------------------------------------

void EarlySelectWin::begin() {
    Script& script = engine_.script();
    MessageWin& window = engine_.messageWin();
    rule(TaskRule::Selection) = true;
    drawn_ = true;
    hovered_ = -1;
    asked_ = 0;
    takesInput = true;
    engine_.tasks->findActive();
    if (!bySelect_) {
        if (!window.startedWithParents()) {
            window.textsOff();
            window.prepareText();
        }
        window.textOnShow = false;
    } else if (script.context().shown.index == 0 && taskRuns(window)) {
        window.close(-1, false);
    }
    window.question = MessageWin::kNoQuestion;
    script.endRestore();
    if (script.jumpedBack) engine_.dialog().end();
    script.jumpedBack = false;
    fadeWaitingSign(engine_.app().waitingSign(), engine_.motionRules);

    keyColumns_ = 1, perColumn_ = rows_;
    if (rows_ > 8 && rows_ < 16 && rows_ % 8 < 5) keyColumns_ = 2, perColumn_ = rows_ / 2 + (rows_ & 1);
    // The colour of each text: it can't be chosen, it can be, it was chosen before.
    for (int row = 0; row < rows_; ++row) {
        const auto place = static_cast<size_t>(row);
        int entry = usable_[place] ? 1 : 0;
        if (entry != 0 && number_ >= 0 && mainTextRead(script.context(), firstText_ + answers_[place])) entry = 2;
        for (Text& text : texts_)
            if (row < text.lineCount) text.setLinePalette(row, entry);
    }
    if (number_ < 0) cursor_ = 0;
    while (!usable(cursor_) && cursor_ + 1 < rows_) ++cursor_;
    noteAnswer();
    engine_.script().readAheadAnew();
    mouseWaits_ = 1;
}

void EarlySelectWin::main() {
    begin();
    bool first = true;
    while (holdsScript >= 0) {
        if (!first) Fiber::yield();
        first = false;
        if (turn()) break;
    }
    leave();
}

// The mouse is put on the row under the cursor once the rows have come.
void EarlySelectWin::settleMouse() {
    if (mouseWaits_ == 1) {
        if (alpha_.moving(engine_) || boxes_[0].w == 0.0f || taskRuns(engine_.saveLoad())) return;
        if (engine_.options->snapPointer != 0) putMouse();
        mouseWaits_ = -1;
    } else if (mouseWaits_ == -1) {
        mouseWaits_ = 0;
    }
}

bool EarlySelectWin::turn() {
    Script& script = engine_.script();
    RunMarks& marks = script.marks;
    const Keys& keys = engine_.input->keys;
    settleMouse();
    engine_.messageWin().autoSince = engine_.clock->counter();
    if (!notChoosing()) {
        marks.finishText = 0;
        marks.runMode = RunMarks::kNone;
        marks.skipKeyHeld = false;
    }
    if (engine_.screen().evScrollStarted()) {
        if (keys.isPressed(Action::QuickSave) && !engine_.tasks->anyTask(TaskRule::NoMenus)) quickSave();
        return false;
    }
    if (!hasFocus() || !taskRuns(engine_.screen())) return false;

    bool tapped = false;
    tap(tapped);
    dragOverRows();
    if (finger_ != 2 && script.history.count > 0 && script.variable(kVarNothingBack) == 0 && swipesBack(true)) {
        goBackBySwipe();
        takesInput = false;
        engine_.tasks->findActive();
        return true;
    }
    bool again = false;
    if (hides()) {
        engine_.screen().evScroll().open(1);
    } else if (!moveByKeys(again)) {
        if (menusAndAnswer(tapped)) return true;
    }
    if (again) return false;
    autoOrBack();
    glow_ = glow_ < 0 ? glow_ + 1 : (glow_ + kGlowStep) % 360;
    return false;
}

// A finger that rests on a row takes the cursor along; a tap on a row, or near one, chooses it.
void EarlySelectWin::tap(bool& tapped) {
    const Pointers& pointers = engine_.input->pointers;
    if (pointers.steady() && fingerOver(boxes_, -1) >= 0 && finger_ == 0) finger_ = 1;
    if (!pointers.tapped()) return;
    int row = fingerOver(boxes_, -1);
    if (row < 0) row = fingerOver(largeBoxes_, cursor_);
    if (row < 0) return;
    tapped = true;
    cursor_ = row;
    noteAnswer();
    engine_.script().readAheadAnew();
}

void EarlySelectWin::dragOverRows() {
    const Pointers& pointers = engine_.input->pointers;
    if (finger_ == 0) return;
    if (!pointers.down() || pointers.isMouse) {
        finger_ = 0;
        return;
    }
    const Pointer& finger = pointers[0];
    if (finger_ == 1 && std::fabs(finger.drag.x) < std::fabs(finger.usedDragY ? 0.0f : finger.drag.y)) finger_ = 2;
    if (const int row = fingerOver(boxes_, -1); row >= 0) {
        if (pointers.steady() && cursor_ != row) playSound(kCursorSound);
        cursor_ = row;
        glow_ = kGlowRest;
    }
    noteAnswer();
    engine_.script().readAheadAnew();
}

// 0x4c3140 to 0x4c32a0.
bool EarlySelectWin::hides() const {
    const Input& input = *engine_.input;
    const Options& options = *engine_.options;
    if (input.keys.isPressed(Action::HideWindow) || input.keys.isPressed(Action::HideWindowStick) || input.keys.isPressed(Action::HideWindowStick2))
        return true;
    if (input.mouse.middle.clicked() || (options.rightClick == 1 && input.mouse.right.clicked())) return true;
    return options.twoFingers == 0 && (input.pointers.pressed(1) || (input.pointers.down(1) && input.pointers.pressed(0)));
}

// `again`: the turn is over (after a step to the left).
bool EarlySelectWin::moveByKeys(bool& again) {
    const Keys& keys = engine_.input->keys;
    if (keys.isHeld(kNoCursorKeys)) return false;
    int dx = 0, dy = 0;
    if (keys.isRepeated(bit(Key::Up))) dy = -1;
    else if (keys.isRepeated(bit(Key::Down))) dy = 1;
    else if (keyColumns_ > 1 && keys.isRepeated(bit(Key::Left))) dx = -1;
    else if (keyColumns_ > 1 && keys.isRepeated(bit(Key::Right))) dx = 1;
    else return false;
    playSound(kCursorSound);
    moveTo(early_select::moved(cursor_, rows_, keyColumns_, perColumn_, dx, dy));
    again = dx < 0;
    return true;
}

bool EarlySelectWin::menusAndAnswer(bool tapped) {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const Options& options = *engine_.options;
    TaskList& tasks = *engine_.tasks;
    const auto mouseBack = [&] {
        if (options.snapPointer != 0) putMouse();
    };
    if (keys.isPressed(Action::SystemMenu) || (finger_ == 0 && input.pointers.flicksUp()) || (options.rightClick == 0 && input.mouse.right.clicked())) {
        finger_ = 0;
        if (!engine_.systemMenu().startedWithParents() && !tasks.anyTask(TaskRule::NoMenus) && timeLeft_ == 0) {
            engine_.systemMenu().start();
            waitWhileOpen(engine_.systemMenu());
            mouseBack();
        }
        return false;
    }
    if ((keys.isPressedAlone(Action::Log) || (finger_ == 0 && input.pointers.flicksDown())) && !tasks.anyTask(TaskRule::NoLog) && menusOff_ == 0 &&
        timeLeft_ == 0) {
        asked_ = 0;
        input.pointers.use(0);
        if (engine_.messageLog().open(true)) playSound(kOpenSound);
        waitWhileOpen(engine_.messageLog());
        mouseBack();
        return false;
    }
    if (keys.isPressedAlone(Action::QuickLoad)) {
        if (!engine_.saveLoad().startedWithParents() && !tasks.anyTask(TaskRule::NoMenus)) engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
        return false;
    }
    if (engine_.languageIndicator().nextLanguage()) return false;

    const auto autoTakes = [&] {
        return script.marks.autoMode != 0 && script.variable(kVarAutoChooses) != 0 && !(script.sinceInput.elapsed(engine_.clock->now()) < kAutoChoosesAfter);
    };
    if (!keys.isHeld(kTakingKeys) &&
        (tapped || keys.isPressed(Action::GoOn) || keys.isPressed(Action::NextWholeMessage) ||
         (keys.isPressed(Action::SkipSwitch) && (options.skipAll == 1 || answerRead())) || autoTakes())) {
        if (cursor_ >= 0 && usable(cursor_)) return take();
        if (!keys.isPressed(Action::SkipSwitch)) playSound(kRefusedSound);
        return false;
    }
    jumpsAndSaving();
    return false;
}

void EarlySelectWin::pushStates() {
    if (timeLeft_ >= 1) return;
    engine_.script().pushUndo();
    engine_.script().pushHistory();
}

// The row under the cursor is the answer: the others go to where it stands.
bool EarlySelectWin::take() {
    Script& script = engine_.script();
    MessageWin& window = engine_.messageWin();
    const Keys& keys = engine_.input->keys;
    if (keys.isPressed(Action::SkipSwitch)) script.marks.skipping = true;
    if (keys.isPressed(Action::GoOn)) engine_.input->hideCursor();
    if (keys.isPressed(Action::NextWholeMessage)) script.marks.runMode = RunMarks::kNextWhole;
    playSound(kDecideSound);
    asked_ = 1;
    left_ = 20;
    if (window.state != MessageWin::kNone) window.close(kFadeFrames, false);
    noteAnswer();
    pushStates();
    lookAhead();
    while (left_ > 0) {
        Fiber::yield();
        if (keys.isPressed(Action::NextWholeMessage)) script.marks.runMode = RunMarks::kNextWhole;
        takesInput = false;
        engine_.tasks->findActive();
        left_ -= script.mayShorten() ? 2 : 1;
    }
    left_ = 1;
    takesInput = false;
    engine_.tasks->findActive();
    return true;
}

void EarlySelectWin::askToJump(FixedText text, bool forward) {
    Dialog& dialog = engine_.dialog();
    Input& input = *engine_.input;
    dialog.shadeAtOnce(engine_.style->pageShade);
    dialog.reserved4234 = true;
    dialog.ask(Dialog::kQuestion, dialog.fixedText(text), -1, 0);
    if (input.keys.isPressedAlone(forward ? Action::JumpForward : Action::JumpBackward))
        for (int i = 0; i < Pointers::kCount; ++i) input.pointers.use(i);  // 0x4ff1b0(-1)
    const float side = static_cast<float>(width);
    dialog.slideX = (engine_.options->swipeReversed == 0) == forward ? -side : side;
    playSound(kOpenSound);
}

// "To the next choice", "to the last choice" and quick save.
void EarlySelectWin::jumpsAndSaving() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    MessageWin& window = engine_.messageWin();
    Dialog& dialog = engine_.dialog();
    const bool mayJump = script.marks.mayBeSaved != 0 && !engine_.tasks->anyTask(TaskRule::NoSaving);
    const bool reversed = engine_.options->swipeReversed == 1;
    const auto flicks = [&](bool right) { return (right ? input.pointers.flicksRight() : input.pointers.flicksLeft()) && window.areas.under(input.pointers) == 0; };
    const int goal = engine_.style->jumpsTo;
    const auto mouseBack = [&] {
        if (engine_.options->snapPointer != 0) putMouse();
    };
    if (mayJump && (flicks(!reversed) || keys.isPressedAlone(Action::JumpForward))) {
        if (number_ >= 0 && (!usable(cursor_) || !answerRead())) return;
        askToJump((goal & 2) == 0   ? FixedText::AskJumpToChoice
                  : (goal & 1) == 0 ? FixedText::AskJumpToChapter
                                    : FixedText::AskJumpToEither,
                  true);
        while (dialog.startedWithParents() && (dialog.answer < 0 || !dialog.leaving)) Fiber::yield();
        if (dialog.answer == 1) jumpForward();
        else mouseBack();
        return;
    }
    if (mayJump && script.undo.count > 0 && (flicks(reversed) || keys.isPressedAlone(Action::JumpBackward))) {
        askToJump((goal & 2) != 0 && script.undoIsScenarioStart() ? FixedText::AskBackToChapter : FixedText::AskBackToChoice, false);
        waitWhileOpen(dialog);
        if (dialog.answer != 1) mouseBack();
        else if (script.jumpBack()) endAndYield();
        return;
    }
    if (keys.isPressedAlone(Action::QuickSave) && !input.pointers.down() && !engine_.tasks->anyTask(TaskRule::NoMenus)) quickSave();
}

// The jump begins behind the answer under the cursor.
void EarlySelectWin::jumpForward() {
    Script& script = engine_.script();
    MessageWin& window = engine_.messageWin();
    asked_ = 1;
    left_ = 18;
    do {
        Fiber::yield();
        left_ -= 2;
    } while (left_ > 0);
    left_ = 1;
    if (window.state != MessageWin::kNone) window.close(kFadeFrames, false);
    noteAnswer();
    pushStates();
    script.context().choice.id = -1;
    script.startJump(1);
    writeAnswer();
    glow_ = -1;
    lookAhead();
    takesInput = false;
    engine_.tasks->findActive();
    endAndYield();
}

// The auto mode's key, or one message back by a key or a finger beside the rows.
void EarlySelectWin::autoOrBack() {
    Script& script = engine_.script();
    RunMarks& marks = script.marks;
    Keys& keys = engine_.input->keys;
    if (keys.isPressedAlone(Action::AutoMode)) {
        if (marks.autoMode == 0) engine_.messageWin().autoSince = engine_.clock->counter();
        marks.autoMode = marks.autoMode == 0 ? 1 : 0;
        keys.use(keys.of(Action::AutoMode));
        return;
    }
    if (script.history.count <= 0 || script.variable(kVarNothingBack) != 0 || keys.isHeld(Action::SkipWhileHeld) ||
        engine_.tasks->anyTask(TaskRule::NoRewinding))
        return;
    if (keys.isPressed(Action::RewindWhileHeld) || keys.isPressed(Action::RewindOnce) || keys.isPressed(Action::RewindSwitch)) {
        if (keys.isPressed(Action::RewindSwitch)) {
            marks.rewindMode = 1;
            keys.use(keys.of(Action::RewindSwitch));
            script.mayReadHistoryAhead(true);
        }
        asked_ = 0;
        switchOff();
        script.mayReadHistoryAhead(marks.swipe == 0);
        script.goBack(false);
        endAndYield();
    }
    if (fingerOver(boxes_, -1) == -1 && swipesBack(false)) {
        goBackBySwipe();
        endAndYield();
    }
}

// The answer is written down and the script runs on. 0x4c4790 to 0x4c4900.
void EarlySelectWin::writeAnswer() {
    Script& script = engine_.script();
    noteAnswer();
    if (number_ >= 0 && answer() + 1 >= 0) engine_.systemData().choose(number_, answer());
    script.context().endBlock();
    script.context().choice.id = -1;
    engine_.messageWin().textsOff();
    script.goOn();
    variable_ = 0;
    if (number_ >= 0 && cursor_ >= 0 && cursor_ < rows_ && firstText_ + answer() >= 0)
        engine_.scriptMachine().readFlags.mark(script.context().scriptNumber(), firstText_ + answer());
}

void EarlySelectWin::leave() {
    Script& script = engine_.script();
    holdsJumpEnd = true;
    alpha_.fall(script.mayShorten() ? 0 : kFadeFrames, 0);
    rule(TaskRule::Selection) = false;
    while (engine_.messageWin().question != MessageWin::kNoQuestion) Fiber::yield();
    while (!ended(alpha_)) {
        if (script.mayShorten()) alpha_.speed = kSkipSpeed;
        if (engine_.input->keys.isPressed(Action::NextWholeMessage)) script.marks.runMode = RunMarks::kNextWhole;
        Fiber::yield();
    }
    switchOff();
    drawn_ = false;
    left_ = 0;
    if (variable_ > 0) {
        writeAnswer();
        // One more choice of its group is made.
        const int32_t place = script.context().choice.number;
        if (place >= 0 && static_cast<size_t>(place) < script.choiceGroupPlaces.size()) {
            const int group = static_cast<int8_t>(script.choiceGroupPlaces[static_cast<size_t>(place)]);
            if (group >= 0) ++script.context().choice.groupCounts[static_cast<size_t>(group)];
        }
    }
    for (Text& text : texts_) text.clear();
    lookAhead();
}

}  // namespace nyan::luca
