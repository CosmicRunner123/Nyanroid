// The message window of LITBUS_WIN32.exe (task::cMessageWin): its beginning and end, a text that is taken over, and the drawing. The
// task's own frame and the player's input are in early_message_win_main.cpp. Addresses without a name are LITBUS_WIN32.exe's.
// tasks/early_message_win.hpp.

#include "nyan/luca/tasks/early_message_win.hpp"

#include <algorithm>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kLanguages = 2;

constexpr int32_t kVarGoesOnAlone = 26001;    // a message ends by itself, two seconds after its text
constexpr int32_t kVarNoSigns = 26002;
constexpr int32_t kVarWholeText = 26003;
constexpr int32_t kVarNoSaving = 26005;
constexpr int32_t kVarAutoSignAside = 26009;
constexpr int32_t kVarPageMode = 28002;
constexpr int32_t kVarOneTextColour = 28004;
constexpr int32_t kVarOpenFrames = 28006;     // the window opens in so many frames; 0 = 20

// Parts::indicator()'s rows.
enum Sign : int { kSkipSign = 0, kRewindSign = 1, kAutoSign = 2, kJumpSign = 3 };

// 0x462880.
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

// 0x484550.
bool scriptRuns(const Script& script) {
    return script.startedWithParents() && (!script.usesPhases || script.phase() == Task::Phase::Run);
}

}  // namespace

// The fields that this exe doesn't have keep MessageWin's values, and nothing here reads them.
EarlyMessageWin::EarlyMessageWin(Engine& engine) : MessageWin(engine) {}

// Slot 9, 0x4aa190.
void EarlyMessageWin::init() {
    const EarlyWindowRules& r = face().rules();
    for (int language = 0; language < kLanguages; ++language) {
        const size_t l = static_cast<size_t>(language);
        Text& text = texts[language];
        text.create(r.textSize[0] * 30, 20, r.keptPerLine * r.keptLines, 0);
        text.lineSpacing = r.lineSpacing[0];
        text.height = text.fullHeight = (r.lineSpacing[0] + r.textSize[0]) * r.textLines;
        text.paletteColours = palette.data();
        text.language = language;
        TextLayout::resetLine(names[l]);
        names[l].height = static_cast<int16_t>(r.textSize[0]);
    }
    boxLines = 20;
    pageMode = 0;
    state = kNone;
    nameShown = 0;
    value2120 = value211c = 0x10;
    held = 0;
    letters = 0;
    value2110 = 0;
    textOnShow = false;
    placeTouchAreas();
    for (int place = 0; place < 2; ++place) {
        TouchAreas::Area area;
        area.id = place;
        area.box = [this, place] { return areaBoxes[static_cast<size_t>(place)]; };
        areas.add(std::move(area));
    }
    makeLook();
    engine_.script().marks.mayBeSaved = !startsScript && !engine_.tasks->anyTask(TaskRule::NoSaving) &&
                                        engine_.script().variable(kVarNoSaving) == 0;
}

// Above the window, and the window.
void EarlyMessageWin::placeTouchAreas() {
    const float top = static_cast<float>(face().windowTop());
    areaBoxes[0] = {0.0f, 0.0f, static_cast<float>(engine_.width), top};
    areaBoxes[1] = {0.0f, top, static_cast<float>(engine_.width), static_cast<float>(engine_.height) - top};
}

void EarlyMessageWin::onStart() { applyTextOptions(); }

// ---- the texts ------------------------------------------------------------------------------------------------------

void EarlyMessageWin::forgetReveals() {
    for (TextReveal& reveal : reveals) reveal.forget();
}

bool EarlyMessageWin::showAll(bool) {
    bool more = false;
    for (TextReveal& reveal : reveals) more |= reveal.finish(true);
    return more;
}

// 0x4ae980.
void EarlyMessageWin::takeTextsAway() {
    forgetReveals();
    for (int language = 0; language < kLanguages; ++language) texts[language].clear();
    if (facesGo) face().faceAway();
    facesGo = false;
    letters = 0;
    blockTexts = {};
}

void EarlyMessageWin::textsOff() {
    takeTextsAway();
    for (int language = 0; language < kLanguages; ++language) {
        TextLine& name = names[static_cast<size_t>(language)];
        TextLayout::resetLine(name);
        name.height = static_cast<int16_t>(face().rules().textSize[0]);
    }
    face().faceAway();
}

// 0x4ae8d0 with 0x4aea60 in it.
void EarlyMessageWin::resetLines(int language) {
    if (language < 0) {
        textsOff();
        return;
    }
    forgetReveals();
    texts[language].clear();
    if (language == 0) {
        if (facesGo) face().faceAway();
        facesGo = false;
        letters = 0;
        blockTexts = {};
    }
    TextLine& name = names[static_cast<size_t>(language)];
    TextLayout::resetLine(name);
    name.height = static_cast<int16_t>(face().rules().textSize[0]);
    if (language == 0) face().faceAway();
}

// 0x4aeeb0: the numbers the block had when its last text was laid out.
void EarlyMessageWin::markRead() {
    Script& script = engine_.script();
    Context& context = script.context();
    if (textOnShow) {
        for (const int32_t number : blockNumbers)
            if (number >= 0) context.machine().readFlags.mark(context.scriptNumber(), number);
    }
    blockNumbers.fill(-1);
    script.lastNumber = -1;
    script.lastScript = -1;
}

// 0x4ae810.
void EarlyMessageWin::show(const std::array<std::u16string, kMostLanguages>& given) {
    toShow = given;
    prepareText();
    held = 1;
    value20bc = value20c0 = 0;
    state = kNew;
    textOnShow = true;
}

void EarlyMessageWin::showRemark(const std::array<std::u16string, kMostLanguages>& given) {
    toShow = given;
    prepareText();
    held = 0;
    value20bc = value20c0 = 0;
    state = kWhole;
    textOnShow = true;
    voice = 0;
}

// 0x4ae270.
void EarlyMessageWin::prepareText() {
    Script& script = engine_.script();
    notLaidOut = facesGo = false;
    if (script.jumping()) return;
    if (!startedWithParents()) {
        for (int language = 0; language < kLanguages; ++language) texts[language].clear();
    }
    start();
    if (!textReady()) {
        window.alpha.look(engine_.motion, engine_.motionRules);
        if (window.alpha.busy()) window.alpha.finish();
        window.visible = false;
    }
    boxLines = face().rules().textLines;
    if (!onShow(window) || window.fades()) {
        int frames = script.variable(kVarOpenFrames);
        if (frames == 0) frames = face().rules().openFrames;
        if (script.mayShorten() || script.restoringOrLoaded()) frames = 0;
        window.show(frames);
        window.color.fill(0xffffffff);
        script.setVariable(kVarOpenFrames, 0);
    }
    holdsScript = 0;
    endsIn = 0;
    autoLeft = 0.0;
    autoFor = -1;
    value2120 = value211c = 0x10;
    pageMode = script.variable(kVarPageMode);
    for (int language = 0; language < kLanguages; ++language) texts[language].fullScreen = pageMode != 0;
    if (script.marks.windowBusy < 0) {
        script.marks.windowBusy = 0;
        autoSince = engine_.clock->counter();
    }
}

// 0x4ae460.
bool EarlyMessageWin::close(int frames, bool withText) {
    Script& script = engine_.script();
    if (textOnShow && marks.cont) markBlockRead();
    face().fadeFace(frames);

    window.alpha.look(engine_.motion, engine_.motionRules);
    const bool going = window.alpha.keep == 0 && window.alpha.state == Fader<int>::Falling;
    // (+0x1375, set while a picture is taken for a menu, lets a window that is going count, too: MessageWin::value2131.)
    if (onShow(window) && startedWithParents() && phase() == Phase::Run && (!going || value2131)) {
        if (!script.mayShorten() && !script.restoringOrLoaded()) {
            if (frames >= 1) {
                window.fadeOut(frames);
                if (withText) window.alpha.keep = 1;
            } else {
                window.visible = false;
            }
        } else {
            window.visible = false;
            if (pageMode == 0) {
                for (int language = 0; language < kLanguages; ++language) texts[language].clear();
            }
        }
        forgetReveals();
        if (pageMode == 0) {
            if (!withText) holdsScript = 1;
            textOnShow = false;
        } else if (frames == 0) {
            textOnShow = false;
        }
    }
    held = 0;
    if (frames == 0) {
        const auto away = [&](Image& image) {
            image.alpha.look(engine_.motion, engine_.motionRules);
            if (image.alpha.keep != 0 || image.alpha.state != Fader<int>::Falling || !image.visible) return;
            if (image.leavesAtEnd) image.drop();
            else image.hide();
        };
        away(face().face());
        away(window);
        away(namePlate);
    }
    return true;
}

// Slot 20, 0x4ae0c0.
void EarlyMessageWin::onEnd() {
    const auto away = [](Image& image) {
        if (!image.visible) return;
        if (image.leavesAtEnd) image.drop();
        else image.hide();
    };
    away(face().face());
    away(window);
    away(namePlate);
    pageMode = 0;
    state = kNone;
    forgetReveals();
    nameShown = 0;
    textsOff();
    boxLines = 0;
    value20bc = 0;
    endsIn = 0;
    notLaidOut = false;
    textOnShow = facesGo = false;
    messageFace = 0;
    held = 0;
    marks = MessageMarks{};
    marks.wait = marks.finish = true;
    marks.cont = false;
}

// Slot 44, 0x4aee80.
bool EarlyMessageWin::rebuild() {
    face().stopMotions();
    state = kNone;
    textOnShow = false;
    return false;
}

void EarlyMessageWin::onBackToTitle() {
    markRead();
    end();
}

// Slot 16, 0x4ae1e0: a jump the player has agreed to begins, and nothing of the text stays.
void EarlyMessageWin::afterScene() {
    if (engine_.tasks->anyTask(TaskRule::Selection) || !quiet) return;
    Screen& screen = engine_.screen();
    if ((screen.opening() && !screen.takenOver()) || textOnShow) return;
    engine_.script().startJump(1);
    takeTextsAway();
    for (int language = 0; language < kLanguages; ++language) {
        TextLine& name = names[static_cast<size_t>(language)];
        TextLayout::resetLine(name);
        name.height = static_cast<int16_t>(face().rules().textSize[0]);
    }
    nameShown = 0;
    quiet = false;
    window.visible = false;
}

// ---- the drawing ----------------------------------------------------------------------------------------------------

// Slot 15.
void EarlyMessageWin::drawForCapture(DrawStep step) {
    if (step == DrawStep::Scene || (step == DrawStep::Message && value2110 == 0)) draw(step);
}

// It has closed: whatever it held goes.
void EarlyMessageWin::endClosing() {
    if (holdsScript != 1 || onShow(window)) return;
    window.visible = false;
    held = 0;
    nameShown = 0;
    textsOff();
    boxLines = 0;
    value20bc = 0;
    endsIn = 0;
    notLaidOut = false;
    holdsScript = 0;
}

void EarlyMessageWin::drawFaces() { fail("Luca System: LITBUS_WIN32.exe draws no window without its face"); }

// Slot 14, 0x4ad4d0: the window at the step of the messages, the signs at the menus'.
void EarlyMessageWin::draw(DrawStep step) {
    if (step == DrawStep::Message) drawText();
    else if (step == DrawStep::Menu) drawTopSigns();
}

void EarlyMessageWin::drawText() {
    Script& script = engine_.script();
    Screen& screen = engine_.screen();
    const Options& options = *engine_.options;
    EarlyMessageLook& look = face();
    if (engine_.images->framesStandStill) {
        endClosing();
        return;
    }
    if (value2131 && !onShow(window) && !screen.opening() && pageMode != 0) pageMode = 0;

    const auto stepReveals = [this] {
        for (TextReveal& reveal : reveals)
            if (reveal.hasText()) reveal.step(engine_.clock->units());
    };
    const auto window_ = [&] {
        if (script.jumping() || quiet) {
            // It stands below the screen and only goes on.
            window.setPlace(look.windowX, engine_.height);
            window.color.fill(static_cast<uint32_t>(std::min(options.windowTransparency, 0xff)) << 24 | 0xffffff);
            window.draw(0xff);
            stepReveals();
            return;
        }
        if (!onShow(window)) {
            if (!engine_.messageLog().startedWithParents() && !engine_.saveLoad().startedWithParents() &&
                !engine_.clearSave().startedWithParents() && scriptRuns(script) && script.context().started)
                look.drawSwipeSign();
            signSince = engine_.clock->counter();
            return;
        }
        // It shakes with the scenario, too, when that has a list of shakes.
        const ShakeList& list = screen.layer(1).shakeList;
        const int shakeX = list.active ? static_cast<int>(list.x) : 0, shakeY = list.active ? static_cast<int>(list.y) : 0;
        const int alpha = look.drawWindow(shakeX, shakeY);
        look.drawSwipeSign();
        const int textX = look.textX() + shakeX, textY = look.textY() + shakeY;

        palette[1] = palette[2] = look.rules().textColour;
        if (options.readTexts == 0 && script.variable(kVarOneTextColour) == 0 && !engine_.tasks->anyTask(TaskRule::OneTextColour))
            palette[2] = engine_.style->readColor(options.readColour);

        const int language = static_cast<int>(engine_.language);
        if (alpha != 0) {
            if (pageMode == 0) look.drawFace(alpha, textX);
            window.alpha.look(engine_.motion, engine_.motionRules);
            int textAlpha = window.alpha.state == Fader<int>::Falling ? early_window::fadingTextAlpha(alpha) : alpha;
            if (reveals[0].hasText()) {
                if (reveals[0].speed() == 0 && script.variable(kVarWholeText) != 0) textAlpha = 0xff;
                if (state > kLaidOut && textReady() && !(script.mayShorten() && optionsSkip()) && !script.restoringOrLoaded() &&
                    !engine_.tasks->windowMinimised)
                    stepReveals();
                if (engine_.selectWin().startedWithParents() && !engine_.selectWin().bySelect()) {
                    forgetReveals();  // a choice the script didn't ask for has the text's place (0x4aea60 for text -1: exe)
                } else {
                    Text& text = texts[language];
                    text.x = textX;
                    text.y = textY;
                    if (onShow(window)) text.draw(textAlpha);
                }
            }
            if (textAlpha != 0 && onShow(window)) look.drawName(textX, textY, textAlpha);
        }

        const bool auto_ = script.marks.autoMode != 0 && engine_.logVoice().readingTime() != 0;
        if (auto_ || script.marks.rewindMode != 0 || swipeSignDrawn || script.variable(kVarGoesOnAlone) != 0) return;
        if (script.hasFocus() && textOnShow && marks.wait && typed() && !script.restoringOrLoaded() && !engine_.tasks->windowMinimised &&
            !script.jumping() && !script.jumpedBack && question == kNoQuestion && state > kLaidOut) {
            look.drawSign(alpha, marks.finish);
        } else {
            signSince = engine_.clock->counter();
        }
    };
    if (!engine_.images->lookingAtCg) {
        const bool stood = !script.jumping() && !quiet;
        window_();
        if (stood && value2120 < value211c) ++value2120;
    }

    if (nameShown == 3) {
        // The picture behind it is there: the speaker goes.
        if (face().rules().nameLeavesWithPicture) textsOff();
        nameShown = 0;
    }
    endClosing();
}

// The sign at the top: jumping, skipping, going back, or the auto mode. 0x4add24 on.
void EarlyMessageWin::drawTopSigns() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    TaskList& tasks = *engine_.tasks;
    if (engine_.messageLog().startedWithParents() || engine_.saveLoad().startedWithParents() ||
        engine_.clearSave().startedWithParents() || !scriptRuns(script) || !script.context().started)
        return;
    const auto sign = [&] {
        if (engine_.images->lookingAtCg || m.windowBusy != 0) return true;
        if (engine_.systemMenu().startedWithParents() || m.filmRuns) return false;
        if (script.variable(kVarNoSigns) != 0) return true;

        const float amount = std::clamp(engine_.input->pointers.swipeAmount(), -1.0f, 1.0f);
        const int direction = engine_.options->dragReversed;
        swipeSkips = swipeRewinds = false;
        if (m.swipe != 0 && (direction == 0 || direction == 1)) {
            const float forward = direction == 0 ? amount : -amount;
            swipeSkips = forward > 0.0f && optionsSkip();
            swipeRewinds = forward < 0.0f;
        }
        const auto draw = [&](Sign which, int right = 0) { engine_.parts->indicator(which, engine_.language, right, 0xff); };
        if (script.jumping()) {
            draw(kJumpSign);
            return true;
        }
        SelectWin& choice = engine_.selectWin();
        const Keys& keys = engine_.input->keys;
        if ((m.skipping || script.maySkipCommands() || swipeSkips) && !swipeRewinds &&
            !(choice.startedWithParents() && !choice.notChoosing()) && !tasks.anyTask(TaskRule::NoSkipping) &&
            question == kNoQuestion && !quiet && optionsSkip() && !script.jumpedBack) {
            if (script.startedWithParents()) draw(kSkipSign);
        } else if ((m.rewindMode != 0 || swipeRewinds || keys.isPressed(Action::RewindWhileHeld) ||
                    (keys.isHeld(Action::RewindWhileHeld) && script.rewindRequest != 0)) &&
                   script.mayGoBack() && !tasks.anyTask(TaskRule::NoRewinding) && (state == kNone || state > kNew) &&
                   !choice.startedWithParents() && question == kNoQuestion) {
            draw(kRewindSign);
        } else if (m.autoMode == 1 && engine_.logVoice().readingTime() != 0 && scriptRuns(script) && script.context().line > 0) {
            draw(kAutoSign, pageMode != 0 || script.variable(kVarAutoSignAside) != 0 ? 0x48 : 0);
        }
        return true;
    };
    if (sign() && m.windowBusy < 0) m.windowBusy = 0;
}

}  // namespace nyan::luca
