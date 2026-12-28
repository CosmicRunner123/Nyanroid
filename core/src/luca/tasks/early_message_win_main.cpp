// The message window of LITBUS_WIN32.exe: the frame of its own (slot 10, 0x4aa350) and the player's input (slot 17, 0x4a9050).
// Addresses without a name are LITBUS_WIN32.exe's. tasks/early_message_win.hpp; message_win*.cpp have the later games' same functions.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/early_message_win.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/stage.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kLanguages = 2;
constexpr int kKeywordSound = 7, kMenuSound = 2;
constexpr float kKeywordVolume = 512.0f / 255.0f;  // 0x200 where the other sounds have 0xff

constexpr int32_t kVarGoesOnAlone = 26001;  // a message ends by itself, two seconds after its text
constexpr int32_t kVarWholeText = 26003;
constexpr int32_t kVarNoSaving = 26005;
constexpr int32_t kVarNothingBack = 26006;
constexpr int32_t kVarRunsOn = 26008;       // at a message's end a run mode begins
constexpr int32_t kVarOwnSpeed = 28010;

constexpr double kRewindEvery = 12.0;   // frames a held key waits between two steps back
constexpr float kSwipeAtEnd = 0.6f;     // 0x7bf540
constexpr float kLongPress = 40.0f;
constexpr float kSwipeGoesOn = 10.0f;   // 0x7bfaf0, and -10 at 0x7bff80
constexpr double kAfterVoice = 12.0;    // frames of the auto mode's rest that follow the voice
constexpr int kAlone = 0x78;

constexpr int op(Op o) { return static_cast<int>(o); }

// 0x462880.
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

// 0x484550.
bool taskRuns(const Task& task) { return task.startedWithParents() && (!task.usesPhases || task.phase() == Task::Phase::Run); }

float larger(float a, float b) { return std::fabs(a) < std::fabs(b) ? b : a; }

// The text's height as 0x47c780 counts it: with the spacing the lines were laid out with, less the one that counts now.
int heightOf(const Text& text) {
    int lines = text.lineCount;
    if (text.boxLines != 0 && text.boxLines < lines) lines = text.boxLines;
    int sum = 0;
    for (int i = 0; i < lines; ++i) {
        const TextLine& line = text.ring()[static_cast<size_t>(i)];
        sum += line.spacing + text.lineHeight(line);
    }
    return sum == 0 && lines == 0 ? 0 : sum + 2 - text.lineSpacing;
}

int lettersOf(const Text& text, int from, int to) {
    int count = 0;
    for (int i = from; i < to && static_cast<size_t>(i) < text.ring().size(); ++i) count += text.ring()[static_cast<size_t>(i)].mainGlyphs;
    return count;
}

}  // namespace

// The options let the line on show be skipped: all of them, or the read ones.
bool EarlyMessageWin::optionsSkip() {
    const int all = engine_.options->skipAll;
    return all == 1 || (all == 0 && engine_.script().lineRead());
}

// ---- 0x4aa350 -------------------------------------------------------------------------------------------------------

// The window is stopped (startAsked is off).
void EarlyMessageWin::stopEarly() {
    Script& script = engine_.script();
    state = kNone;
    Task::onOpen();
    showAll(true);
    if (onShow(window) && !window.fades()) window.fadeOut(0x14);
    if (window.fades() && script.mayShorten()) {
        while (onShow(window)) Fiber::yield();
    }
    face().faceAway();
    facesGo = false;
    namePlate.visible = false;
    nameShown = 0;
    textsOff();
    if (notLaidOut) script.context().notAtEnd = true;
    notLaidOut = false;
    face().windowY = face().windowTop();
    voice = 0;
}

void EarlyMessageWin::beginRest() {
    autoLeft = std::max(static_cast<double>(engine_.logVoice().readingTime()), 1.0);
}

void EarlyMessageWin::main() {
    Script& script = engine_.script();
    endsIn = 0;
    autoLeft = 0.0;
    autoFor = -1;
    startAsked = true;
    for (bool first = true;; first = false) {
        if (!startAsked) {
            stopEarly();
            return;
        }
        if (!first) Fiber::yield();
        if (script.jumping()) continue;
        if (holdsScript == 1 && onShow(window) && !window.fades()) window.fadeOut(0x14);

        if (question == kJumpForward || question == kJumpBack || engine_.tasks->windowMinimised) {
            const RunMarks& m = script.marks;
            if (m.autoMode != 0 && engine_.logVoice().readingTime() != 0 && m.swipe == 0 && typed()) beginRest();
            continue;
        }
        const bool restoring = script.restoringOrLoaded();
        if ((state == kNew || state == kWhole) && !layOutEarly(restoring)) continue;
        // (While the page to save and load is open the state stays 2, and the frame goes on all the same: exe.)
        const bool stays = state == kLaidOut && !taskRuns(engine_.saveLoad()) && waitForWindowEarly();
        if (!stays) frameMiddleEarly();
        frameRestEarly(stays, restoring);
    }
}

// The text of this block that stood there before is laid out again, if it doesn't stand any more. startLine, startGlyph: the first
// line and letter behind it. True: the last of these texts goes on by itself.
bool EarlyMessageWin::relayEarlierTexts(int language, std::array<int32_t, 2>& startLine, std::array<int32_t, 2>& startGlyph) {
    Script& script = engine_.script();
    Context& c = script.context();
    const size_t l = static_cast<size_t>(language);
    Text& text = texts[language];
    const auto lastLine = [&] {
        startLine[l] = std::max(text.lineCount - 1, 0);
        const size_t at = static_cast<size_t>(startLine[l]);
        startGlyph[l] = at < text.ring().size() ? text.ring()[at].glyphs : 0;
    };
    if (c.shown.index == 0) {
        resetLines(language);
        text.clear();
        TextLayout::resetLine(names[l]);
    } else if (text.lineCount > 0) {
        lastLine();
    }
    bool goesOn = false;
    if (text.hasText() && !script.restoringOrLoaded() && !script.jumpedBack) {
        for (int i = 0; i < c.shown.index && i < ShownBlock::kTexts; ++i) {
            const ShownText& part = c.shown.texts[static_cast<size_t>(i)];
            if (part.given()) goesOn = c.marksBehind(part).cont;
        }
        lettersBefore[l] = letters;
        return goesOn;
    }
    text.clear();
    TextLayout::resetLine(names[l]);
    names[l].height = static_cast<int16_t>(face().rules().textSize[0]);
    startLine[l] = 0;  // (startGlyph stays: exe)
    lettersBefore[l] = 0;
    int32_t count = 0;
    for (int i = 0; i < c.shown.index && i < ShownBlock::kTexts; ++i) {
        const ShownText& part = c.shown.texts[static_cast<size_t>(i)];
        int32_t number = c.shown.numbers[static_cast<size_t>(i)];
        if (number == -2) number = c.textNumber;
        text.basePalette = c.machine().readFlags.isRead(c.scriptNumber(), std::max(number, 0)) ? 2 : 1;
        const std::u16string& shown = part.text[l];
        if (shown.empty() || (part.given() && c.marksBehind(part).log) || shown == u"\u3000") continue;
        const int32_t before = text.lineCount;
        text.setText(shown, -1);
        lastLine();
        count += lettersOf(text, before, text.lineCount);
        if (!marks.cont) {
            lettersBefore[l] += count;
            count = 0;
        }
    }
    return false;  // (their marks are not kept here: exe)
}

bool EarlyMessageWin::layOutEarly(bool restoring) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Context& c = script.context();
    const EarlyWindowRules& r = face().rules();
    // The voice before this one still fades out: next frame.
    if (voice > 0 && !script.mayShorten() && engine_.sound->voice(0).allFadingOut()) return false;

    Screen& screen = engine_.screen();
    if (!restoring && (!screen.opening() || screen.takenOver())) screen.list().apply();
    applyTextOptions();
    if (!onShow(window)) window.show(script.mayShorten() || script.restoringOrLoaded() ? 0 : r.openFrames);
    if (engine_.options->skipAll == 0 && !script.lineRead()) m.skipping = m.skipAsked = false;

    // ---- what stands already
    std::array<int32_t, 2> startLine{}, startGlyph{};
    std::array<bool, 2> goesOn{};
    for (int language = 0; language < kLanguages; ++language)
        goesOn[static_cast<size_t>(language)] = relayEarlierTexts(language, startLine, startGlyph);
    blockNumbers.fill(-1);
    for (int i = 0; i < c.shown.index && i < ShownBlock::kTexts; ++i)
        blockNumbers[static_cast<size_t>(i)] = c.shown.numbers[static_cast<size_t>(i)];

    // ---- this message's own text
    const size_t place = static_cast<size_t>(std::clamp(c.shown.index, 0, ShownBlock::kTexts - 1));
    for (int language = 0; language < kLanguages; ++language) {
        const size_t l = static_cast<size_t>(language);
        Text& text = texts[language];
        int32_t number = c.shown.numbers[place];
        if (number == -2) number = c.textNumber;
        text.basePalette = c.machine().readFlags.isRead(c.scriptNumber(), std::max(number, 0)) ? 2 : 1;
        closingFollows = false;
        if (marks.cont && script.restoringOrLoaded()) {
            closingFollows = true;
        } else {
            // (The exe means the wide space here, but compares the text's bytes with its Shift-JIS form, which no text in UTF-16 is.)
            text.setText(toShow[l], -1);
        }
        lineCounts[l] = text.lineCount;
        if (pageMode != 0) continue;
        if (text.nameState == 0) {
            TextLayout::resetLine(names[l]);
            names[l].height = static_cast<int16_t>(r.textSize[0]);
            nameShown = 0;
        } else {
            if (!onShow(namePlate)) namePlate.show(0);
            nameShown = 2;
        }
        text.lineSpacing = r.lineSpacing[l];
        text.lineSpacing = early_window::squeezedSpacing(r.lineSpacing[l], heightOf(text), text.height, text.lineCount);
    }

    typeEarly(startLine, startGlyph);
    script.setVariable(kVarOwnSpeed, 0);
    readySign();
    state = kLaidOut;

    // ---- the face
    if (script.restoringOrLoaded()) face().faceAway();
    if (messageFace != 0) {
        face().showFace(messageFace, 0xff, messageFaceFlip);
        messageFace = 0;
    } else if (!goesOn[static_cast<size_t>(engine_.language)]) {
        face().faceAway();
    }
    facesGo = false;
    script.endRestore();
    if (script.jumpedBack) {
        engine_.dialog().end();
        script.jumpedBack = false;
        script.startReadingAhead(true);
    }
    lookForVoice();
    blockTexts = c.shown.texts;
    laidOutIndex = index = c.shown.index;
    return true;
}

// Behind a message that goes on by itself: has the next one a voice?
void EarlyMessageWin::lookForVoice() {
    voiceFollows = false;
    if (!marks.cont) return;
    Script& script = engine_.script();
    Context& look = script.look;
    look.copyLight(script.context());
    while (look.started) {
        look.fetch();
        if (look.command() < 0) return;
        if (look.runOwn() || script.passChoice(look) || look.command() != op(Op::MESSAGE)) continue;
        voiceFollows = look.operands().i16() != 0;
        return;
    }
}

void EarlyMessageWin::typeEarly(const std::array<int32_t, 2>& startLine, const std::array<int32_t, 2>& startGlyph) {
    Script& script = engine_.script();
    const int language = static_cast<int>(engine_.language);
    const size_t l = static_cast<size_t>(language);
    Text& text = texts[language];
    for (TextReveal& reveal : reveals) {
        reveal.setting = engine_.options->textSpeed;
        reveal.language = language;
        reveal.rules = TextRules::littleBusters();
    }
    const std::u16string& shown = toShow[l];
    if (shown.empty() || shown == u"\u3000" || shown == u" ") {
        if (!reveals[0].hasText()) reveals[0].start(text, 0, text.lineCount, -1, 0);
        return;
    }
    reveals[0].skipGlyphs = startGlyph[l];
    reveals[0].skipLines = startLine[l];
    if (!text.separateName && text.nameState != 0 && ((startLine[l] == 0 && startGlyph[l] == 0) || pageMode != 0) && text.nameGlyphs != 0)
        reveals[0].extraGlyphs = text.nameGlyphs;
    else if (startGlyph[l] != 0)
        reveals[0].extraGlyphs = 0;

    const int32_t own = script.variable(kVarOwnSpeed);
    if (own != 0) {
        reveals[0].start(text, 0, lineCounts[l], -1, own);
    } else {
        // Each part that begins with a line of $w is typed at the same time as the others.
        const int speed = engine_.tasks->anyTask(TaskRule::PlainMessage) || script.variable(kVarWholeText) != 0 ? 0 : -1;
        size_t next = 0;
        int32_t from = 0, count = 0;
        const auto startPart = [&] {
            // (The exe has three objects and doesn't count.)
            if (next >= reveals.size()) fail("luca: message window: more than three parts of a text are typed at the same time");
            reveals[next++].start(text, from, count, -1, speed);
        };
        for (int32_t i = 0; i < lineCounts[l]; ++i) {
            if (!text.ring()[static_cast<size_t>(i)].partStart) {
                ++count;
                continue;
            }
            startPart();
            from += count;
            count = 1;
        }
        if (count != 0) startPart();
    }
    const RunMarks& m = script.marks;
    if (script.mayShorten() || script.restoringOrLoaded() || state == kWhole || m.swipe != 0 || m.emptyTexts != 0) showAll(true);
}

// State 2: the window opens, then the voice begins.
bool EarlyMessageWin::waitForWindowEarly() {
    Script& script = engine_.script();
    const RunMarks& m = script.marks;
    const Fader<int>& cover = engine_.app().waitingSign();
    if (window.fades() || !(cover.state == Fader<int>::Off || (cover.state == Fader<int>::Rising && cover.delay != 0.0f))) return true;
    const bool dropped = (m.skipKeyHeld && optionsSkip()) ||
                         (std::abs(m.swipe) > 1 && kSwipeAtEnd <= engine_.input->pointers.skipAmount(m.swipe != 0)) || m.skipping ||
                         script.rewindGoesOn() || script.jumpedBack || quiet;
    if (dropped) {
        // (The number stays: the end of the text still asks for it.)
        if (voice > 0) {
            if (const auto kind = engine_.files->soundKind(voice)) engine_.loader->release(*kind, voice);
        }
    } else if (!script.restoringOrLoaded() && voice > 0) {
        if (engine_.sound->voice(0).allFadingOut()) return true;
        engine_.sound->voice(0).play({.id = voice, .mode = -1});
    }
    if (!script.restoringOrLoaded()) state = kVoice;
    return false;
}

void EarlyMessageWin::frameMiddleEarly() {
    Script& script = engine_.script();
    Context& c = script.context();
    if (state == kVoice && marks.cont && !marks.wait && !c.notAtEnd && typed()) {
        // The script runs on; the next message gets the next place in the block.
        c.notAtEnd = true;
        if (!closingFollows && c.shown.index + 1 < ShownBlock::kTexts) {
            ++c.shown.index;
            if (script.stateReady) script.toSave.shown.index = c.shown.windowFrom + 1;
        }
        state = kMayEnd;
    }
    const Options& options = *engine_.options;
    const int language = static_cast<int>(engine_.language);
    const bool counts = options.characterWait != 0 && reveals[0].hasText();
    if (counts) letters = lettersOf(texts[language], 0, texts[language].lineCount);
    engine_.logVoice().setReadingTime(early_window::readingTime(
        options.baseWait, counts ? options.characterWait : 0, letters - lettersBefore[static_cast<size_t>(language)]));
}

void EarlyMessageWin::frameRestEarly(bool stays, bool restoring) {
    Script& script = engine_.script();
    const bool hidden = engine_.images->lookingAtCg;
    if (hidden && state >= kLaidOut && held != 0 && endsIn == 0 && holdsScript == 0) {
        if (script.marks.autoMode != 0 && autoLeft != 0.0) beginRest();
        return;
    }
    if (!(script.hasFocus() && !hidden && state > kNew && !stays && onShow(window) && !window.fades())) {
        withoutMessage();
        return;
    }
    if (endsIn == 0 && holdsScript == 0 && held != 0 && !standingMessage(restoring)) return;
    if (held != 0 && endsIn != 0 && !script.restoringOrLoaded() && --endsIn == 0) {
        endMessage();
        script.noteInput();
    }
    if (!script.startedWithParents()) close(-1, false);
}

// ---- a message holds the script -------------------------------------------------------------------------------------

// The keyword under the finger or the mouse is lit; its number if it was tapped.
int EarlyMessageWin::keywordUnderPointer() {
    KeywordLook& look = engine_.fonts->keywords;
    if (!engine_.script().hasFocus() || !look.marked) return 0;
    const Text& text = texts[static_cast<int>(engine_.language)];
    const Input& input = *engine_.input;
    int keyword = 0;
    if (input.pointers.down() || input.pointers.tapped()) {
        keyword = text.keywordAt(input.pointers[0].position.x, input.pointers[0].position.y);
    } else if (input.device == Device::Mouse && !input.mouse.cursorHidden()) {  // 0x4ef090
        keyword = text.keywordAt(input.mouse.x, input.mouse.y);
    }
    look.chosen = keyword;
    look.glow = keyword != 0 ? 0xff : 0;
    return input.pointers.tapped() ? keyword : 0;
}

bool EarlyMessageWin::standingMessage(bool restoring) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    const int keyword = keywordUnderPointer();

    // ---- one message back
    bool back = false;
    if (!script.mayGoBack() || engine_.saveLoad().startedWithParents()) {
        m.rewindMode = 0;
    } else if (!script.mayShorten() && !script.restoringOrLoaded() && !engine_.tasks->anyTask(TaskRule::NoRewinding) &&
               ((m.swipe == 0 && keys.isHeld(Action::RewindWhileHeld) && engine_.clock->counter() - rewindSince >= kRewindEvery) ||
                m.rewindMode != 0 || (m.swipe < -1 && 1.0f <= input.pointers.rewindAmount(m.swipe != 0)))) {
        script.mayReadHistoryAhead(keys.isPressed(Action::RewindSwitch));
        back = true;
    }
    if (menusOfStanding(back, restoring, keyword)) return false;
    askJumps(back);
    if (held == 0) return true;
    if (!onShow(window)) window.show(0x14);
    settleRunModeEarly();

    const bool lineRead = script.lineRead();
    int tappedArea = -1;
    if (keyword == 0 && input.pointers.tapped()) tappedArea = areas.under(input.pointers);
    restOfAuto(back);

    // ---- the end of the message
    skipOrGoBackEarly(back, lineRead);
    const auto over = [&] { return (!voiceFollows || voice == 0 || !engine_.sound->voice(0).busy()) && typed(); };
    if (marks.cont && !marks.wait && !keys.isPressed(Action::GoOn) && !keys.isPressed(Action::NextWholeMessage) &&
        !keys.isPressed(Action::RewindWhileHeld) && tappedArea == -1 && m.finishText == 0) {
        if (over()) endsIn = 1;  // it goes on by itself
    } else if (script.variable(kVarGoesOnAlone) != 0) {
        if (over()) endsIn = kAlone;
    } else {
        goOnEarly(back, tappedArea);
    }
    if (marks.finish && !marks.wait && typed()) endsIn = 1;
    return true;
}

// The system menu, a keyword's page, the log, quick load.
bool EarlyMessageWin::menusOfStanding(bool back, bool restoring, int keyword) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    TaskList& tasks = *engine_.tasks;
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    if (quiet || !texts[static_cast<int>(engine_.language)].hasText() || engine_.saveLoad().startedWithParents()) return false;

    if ((keys.isPressedAlone(Action::SystemMenu) || (input.pointers.flicksUp() && !keys.isHeld(~uint64_t{0})) ||
         (engine_.options->rightClick == 0 && input.mouse.right.clicked())) &&
        !back && !engine_.systemMenu().startedWithParents() && !tasks.anyTask(TaskRule::NoMenus) && !restoring && script.rebuildStep == 0 &&
        !m.skipping) {
        engine_.systemMenu().start();
        return true;
    }
    if (keyword != 0 && openKeyword && textReady() && !back) {
        engine_.sound->playSystem(kKeywordSound, kKeywordVolume);
        openKeyword(keyword);
        return true;
    }
    if (keywordListAsked && openKeyword && keywordListAsked() && textReady() && !back) {
        input.hideCursor();
        openKeyword(-1);
        if (keywordOpen && keywordOpen()) {
            engine_.sound->playSystem(kKeywordSound, kKeywordVolume);
            return true;
        }
    }
    if ((keys.isPressedAlone(Action::Log) || (input.pointers.flicksDown() && !keys.isHeld(~uint64_t{0}))) && textReady() && !back &&
        !m.skipping && !tasks.anyTask(TaskRule::NoMenus) && !tasks.anyTask(TaskRule::NoLog)) {
        engine_.sound->playSystem(kMenuSound);
        engine_.messageLog().open(false);
        return true;
    }
    if (keys.isPressedAlone(Action::QuickLoad)) {
        if (!engine_.saveLoad().startedWithParents() && !tasks.anyTask(TaskRule::NoMenus))
            engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
        return true;
    }
    engine_.languageIndicator().nextLanguage();
    // (In the developers' mode, 0xa64dc0, F changes to another font here, 0x4abc69.)
    return false;
}

// ---- the questions before a jump

bool EarlyMessageWin::forwardAsked() {
    const Input& input = *engine_.input;
    const int reversed = engine_.options->swipeReversed;
    return (areas.under(input.pointers) == 0 && ((reversed == 0 && input.pointers.flicksRight()) || (reversed == 1 && input.pointers.flicksLeft()))) ||
           input.keys.isPressedAlone(Action::JumpForward);
}

bool EarlyMessageWin::backAsked() {
    const Input& input = *engine_.input;
    const int reversed = engine_.options->swipeReversed;
    return (areas.under(input.pointers) == 0 && ((reversed == 0 && input.pointers.flicksLeft()) || (reversed == 1 && input.pointers.flicksRight()))) ||
           input.keys.isPressedAlone(Action::JumpBackward);
}

void EarlyMessageWin::question_(FixedText text, bool forward) {
    Dialog& dialog = engine_.dialog();
    dialog.shadeAtOnce(engine_.style->pageShade);
    dialog.reserved4234 = true;
    dialog.ask(Dialog::kQuestion, dialog.fixedText(text), -1, 0);
    if (engine_.input->keys.isPressedAlone(forward ? Action::JumpForward : Action::JumpBackward)) engine_.input->pointers.use(0);
    // The box comes from the side the finger went to. (For a key the exe sets the other side first, and then this one, too.)
    const float side = static_cast<float>(engine_.width);
    dialog.slideX = (engine_.options->swipeReversed == 0) == forward ? -side : side;
    question = forward ? kJumpForward : kJumpBack;
    engine_.sound->playSystem(kMenuSound);
}

void EarlyMessageWin::askForward() {
    engine_.fonts->keywords.chosen = engine_.fonts->keywords.glow = 0;
    const int goal = engine_.style->jumpsTo;
    question_((goal & 2) == 0  ? FixedText::AskJumpToChoice
              : (goal & 1) == 0 ? FixedText::AskJumpToChapter
                                : FixedText::AskJumpToEither,
              true);
}

void EarlyMessageWin::askBack() {
    Script& script = engine_.script();
    if ((engine_.style->jumpsTo & 2) == 0 || !script.undoIsScenarioStart())
        question_(FixedText::AskBackToChoice, false);
    else if (script.context().undoPending == 0 || script.undo.count < 1)
        question_(FixedText::AskToChapterStart, false);
    else
        question_(FixedText::AskBackToChapter, false);
}

void EarlyMessageWin::askJumps(bool back) {
    Script& script = engine_.script();
    const RunMarks& m = script.marks;
    TaskList& tasks = *engine_.tasks;
    if (back || m.mayBeSaved == 0 || tasks.anyTask(TaskRule::NoSaving) || tasks.anyTask(TaskRule::NoMenus)) return;
    if ((script.undo.count > 0 || script.context().undoPending != 0) && backAsked()) {
        askBack();
        return;
    }
    if (!m.skipping && textReady() && question == kNoQuestion && !quiet && !script.mayShorten() && endsIn == 0 && forwardAsked() &&
        script.blockRead())
        askForward();
}

// ---- run modes, the auto mode, the end

void EarlyMessageWin::settleRunModeEarly() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    bool goesOn = false;
    if (m.runMode != RunMarks::kNone) {
        if (!marks.cont) {
            Screen& screen = engine_.screen();
            for (int group = 0; group < screen.rules().groups; ++group)
                for (int i = 0; i < screen.perGroup(); ++i)
                    if (Image& image = screen.picture(group, i); image.gliding()) image.finishShortMove();
        } else {
            // It lasts through a message that goes on if another one follows.
            Context& look = script.look;
            look.copyLight(script.context());
            while (look.fetch() != op(Op::END) && look.command() >= 0) {
                const int command = look.command();
                if (command == op(Op::MESSAGE)) goesOn = true;
                if (goesOn || command == op(Op::MOVIE) || command == op(Op::SELECT) || command == op(Op::CLOSE_WINDOW)) break;
            }
        }
    }
    if (!goesOn) {
        m.runMode = RunMarks::kNone;
        if (m.finishText < 0) {
            m.finishText = 0;
            return;
        }
    }
    if (m.finishText != 0) m.finishText = -1;
}

void EarlyMessageWin::restOfAuto(bool back) {
    const RunMarks& m = engine_.script().marks;
    const Keys& keys = engine_.input->keys;
    const int32_t reading = engine_.logVoice().readingTime();
    if (m.autoMode == 0 || reading == 0 || m.swipe != 0) {
        autoLeft = 0.0;
        return;
    }
    if (typed() && !back && !keys.isHeld(Action::Log)) {
        if (autoLeft == 0.0 || autoFor != reading || keys.isHeld(Action::RewindWhileHeld) || questionOrQuiet()) {
            beginRest();
        } else {
            autoLeft = std::max(autoLeft - engine_.clock->units(), 1.0);
            if (engine_.sound->voice(0).busy() && autoLeft < kAfterVoice) autoLeft = kAfterVoice;
        }
    }
    autoFor = reading;
}

void EarlyMessageWin::skipOrGoBackEarly(bool back, bool lineRead) {
    Script& script = engine_.script();
    const Options& options = *engine_.options;
    if (textReady() && script.mayShorten() && (options.skipAll == 1 || (options.skipAll == 0 && lineRead))) {
        // 0x4ac33d: the rest of the frame follows, so a key or a tap counts all the same (it also ends the auto mode).
        if (!showAll(true)) {
            endsIn = 1;
            if (!marks.cont && options.keepVoice == 0) engine_.scriptSounds().stopVoices();
        }
        return;
    }
    if (back && textReady() && state > kLaidOut) {
        if (engine_.sound->voice(0).busy()) engine_.scriptSounds().stopVoices();
        showAll(true);
        Context& context = script.context();  // the script waits for nothing any more
        context.running = false;
        context.waits.frames = 0.0;
        script.goBack(false);
        held = 0;
    }
}

// 0x4ac66f to 0x4ac75a: a key or a finger hides the window.
bool EarlyMessageWin::hides() {
    const Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const Options& options = *engine_.options;
    if (keys.isPressed(Action::HideWindow) || keys.isPressed(Action::HideWindowStick) || keys.isPressed(Action::HideWindowStick2)) return true;
    if (options.twoFingers == 0 && input.pointers.pinch(200.0f, 200.0f, 10.0f) != 0.0f) return true;
    if (input.mouse.middle.clicked() || (options.rightClick == 1 && input.mouse.right.clicked())) return true;
    return options.twoFingers == 0 && (input.pointers.pressed(1) || (input.pointers.down(1) && input.pointers.pressed(0)));
}

// "Go on", a tap, or the auto mode.
void EarlyMessageWin::goOnEarly(bool back, int tappedArea) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const bool speaks = engine_.sound->voice(0).busy();
    if (keys.isPressed(Action::NextWholeMessage)) {
        if (showAll(true)) return;
        endsIn = 1;
        m.runMode = RunMarks::kNextWhole;
        input.pointers.use(0);
    } else if (keys.isPressed(Action::GoOn) || tappedArea >= 0) {
        if (keys.isPressed(Action::GoOn)) {
            input.pointers.use(0);
            input.hideCursor();
        }
        if (!keys.isPressed(bits(Key::Right, Key::WheelDown)) && m.autoMode == 1) {
            m.autoMode = 0;
        } else if (!showAll(true)) {
            if (speaks && engine_.options->keepVoice == 0) engine_.scriptSounds().stopVoices();
            endsIn = 1;
        }
    } else if (hides()) {
        if (!swipeSignDrawn && question == kNoQuestion) engine_.screen().evScroll().open(1);
    } else if (!back && autoLeft != 0.0 && autoLeft <= 1.0 && !speaks && !questionOrQuiet() && !showAll(true)) {
        endsIn = 1;
        input.hideCursor();
    }
}

void EarlyMessageWin::endMessage() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Context& context = script.context();
    engine_.fonts->keywords.chosen = engine_.fonts->keywords.glow = 0;
    if (script.variable(kVarRunsOn) != 0) m.runMode = RunMarks::kNextWhole;
    held = 0;
    if (!marks.cont) {
        m.emptyTexts = 0;
        if (engine_.options->keepVoice == 0) engine_.scriptSounds().stopVoices(0);
    }
    if (marks.finish) {
        face().stopMotions();
        markBlockRead();
        if (marks.wait || script.stateReady) script.pushHistory();
        context.endBlock();
        script.lastNumber = -1;
        script.lastScript = -1;
        letters = 0;
    } else if (!marks.cont) {
        if (marks.wait) {
            if (pageMode == 0) script.dropPreparedState();
            else script.pushHistory();
        }
        if (context.shown.index + 1 < ShownBlock::kTexts) ++context.shown.index;
        context.shown.windowFrom = context.shown.index;
        if (pageMode != 0) context.voice = 0;
    }
    if (!marks.cont) {
        textOnShow = false;
        showAll(true);
        context.notAtEnd = true;
    }
    if (script.variable(kVarRunsOn) == 0 && marks.finish) {
        script.look.copyLight(context);
        lookBehindBlock();
    }
}

// Behind the end of a block: with the picture that comes next the face goes (facesGo) and the speaker's name (nameShown 3), unless the
// next message is still by the same picture.
void EarlyMessageWin::lookBehindBlock() {
    Script& script = engine_.script();
    Context& look = script.look;
    const auto nameGoes = [this] {
        if (nameShown == 2) nameShown = 3;
    };
    const auto goWithPicture = [&] {
        facesGo = true;
        nameGoes();
    };
    int draws = 0;
    bool musicStopped = false, drawn = false;
    for (int fetched = look.fetch(); fetched != op(Op::END) && look.command() >= 0; fetched = look.fetch()) {
        const int command = look.command();
        OperandReader& in = look.operands();
        if (look.runOwn() || command == op(Op::SE_STOP) || command == op(Op::SETCGFLAG) || command == op(Op::SHAKE) ||
            command == op(Op::SHAKELIST))
            continue;
        if (command == op(Op::BGM)) {
            const int32_t number = in.i16(), frames = in.i16();
            if (number == 0 && frames != 0) {
                musicStopped = true;
            } else if (musicStopped && number != 0) {
                goWithPicture();
                musicStopped = false;
            }
            continue;
        }
        if (command == op(Op::SE)) {
            in.s8();
            in.i16();
            if (in.s8() != 1) continue;
            goWithPicture();
            return;
        }
        if (command == op(Op::WAIT)) {
            nameGoes();
            drawn = false;
            continue;
        }
        if (command == op(Op::DRAW) || command == op(Op::WIPE)) {
            if (++draws == 2) nameGoes();
            else drawn = true;
            continue;
        }
        if (command >= op(Op::INIT) && command <= op(Op::QUAKE)) {
            // The pictures' commands.
            if ((command == op(Op::IMAGELOAD) || command == op(Op::IMAGEUPDATE)) && drawn) goWithPicture();
            continue;
        }
        if (command == op(Op::VOLUME)) continue;
        if (command == op(Op::EX)) {
            const int32_t code = in.i16();
            if (code == 7 || code == 999) continue;
            return;
        }
        if (command == op(Op::WAIT_COUNT) && !marks.cont) {
            facesGo = true;
            nameShown = 3;
        }
        if (command == op(Op::MESSAGE) && (nameShown == 2 || face().faceOnShow())) {
            // As the exe reads it: a number, one text, a byte and two numbers, whatever the message has there.
            in.i16();
            in.text();
            in.s8();
            in.i16();
            if (in.i16() == 0) facesGo = true;
        }
        // (CLOSE_WINDOW ends it, too: 0xf5e900 is 1 and 0xf5e901 0.)
        return;
    }
}

// ---- no message holds the script, or the window is not open: the jumps only

void EarlyMessageWin::withoutMessage() {
    Script& script = engine_.script();
    const RunMarks& m = script.marks;
    TaskList& tasks = *engine_.tasks;
    ClearSave& clearSave = engine_.clearSave();
    Dialog& dialog2 = engine_.dialog2();
    SelectWin& choice = engine_.selectWin();
    if (autoLeft != 0.0) autoLeft = static_cast<double>(engine_.logVoice().readingTime());
    if (script.jumpState != 0 || question != kNoQuestion || quiet || script.restoringOrLoaded() || script.jumpedBack ||
        !(script.hasFocus() || clearSave.hasFocus() || dialog2.hasFocus()) || m.filmRuns || tasks.anyTask(TaskRule::NoSaving) ||
        m.finishText != 0 || m.swipeStep != 0 || m.skipping)
        return;
    if (!((m.mayBeSaved != 0 && script.startedWithParents() && (!choice.startedWithParents() || choice.notChoosing())) ||
          clearSave.startedWithParents()))
        return;
    if (dialog2.startedWithParents() && dialog2.kind == 0) return;
    if (!clearSave.startedWithParents() && forwardAsked()) {
        if (script.blockRead()) askForward();
    } else if ((script.undo.count > 0 || script.context().undoPending != 0) && !marks.cont && backAsked()) {
        engine_.fonts->keywords.chosen = engine_.fonts->keywords.glow = 0;
        askBack();
    }
}

// ---- 0x4a9050: the player's input -----------------------------------------------------------------------------------

void EarlyMessageWin::frameStartSecond() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Keys& keys = engine_.input->keys;
    const Pointers& pointers = engine_.input->pointers;
    if (!(script.startedWithParents() && (script.context().line != 0 || engine_.clearSave().startedWithParents())) && !runsDuring[1]) return;

    const auto mayBeSaved = [&] {
        return !startsScript && !engine_.tasks->anyTask(TaskRule::NoSaving) && script.variable(kVarNoSaving) == 0;
    };
    m.mayBeSaved = mayBeSaved();
    startsScript = false;
    if (script.rewindBegins() ||
        ((!keys.isHeld(Action::RewindWhileHeld) || script.rewindRequest < 2) && m.rewindMode == 0 &&
         (m.swipe > -2 || pointers.rewindAmount(m.swipe != 0) < 1.0f)) ||
        script.history.count < 1 || script.variable(kVarNothingBack) != 0)
        rewindSince = engine_.clock->counter();

    if (!script.jumping() && question == kNoQuestion && !quiet) {
        Fader<int>& cover = engine_.app().waitingSign();
        if (!script.mayShorten()) {
            if (messageFace != 0 || state == kNew) fadeWaitingSign(cover, engine_.motionRules);
        } else if (!script.restoringOrLoaded() && cover.state != Fader<int>::Off &&
                   !(cover.state == Fader<int>::Rising && cover.delay != 0.0f)) {
            cover.switchOff();
        }
        m.swipeStep = 0;
        if (!engine_.tasks->anyTask(TaskRule::KeepsAutoMode) && !engine_.images->lookingAtCg && keys.isPressed(uint64_t{0x2000}))
            m.autoMode = 0;
        if (!onShow(window)) {
            face().windowY = face().windowTop();
            placeTouchAreas();
        }
        if ((startedWithParents() && script.hasFocus() && !engine_.images->lookingAtCg) || runsDuring[0] || runsDuring[1]) swipesAndKeys();
        autoModeKeys();
        if (startedWithParents() && script.hasFocus() && keys.isPressedAlone(Action::QuickSave) && !pointers.down() && textOnShow &&
            state != kNew && state != kLaidOut && !m.skipping && m.rewindMode == 0 && !quiet && !engine_.tasks->anyTask(TaskRule::NoMenus)) {
            engine_.saveDataMan().quickSave();
            keys.use(keys.of(Action::QuickSave) & keys.held);
        }
        // (The developers' switch 0x8bbf6c at 2 changes the voices' loudness with two keys here.)
        swipeEnds();
    }
    answers();
    runsDuring[0] = false;
    // "Go on" while a text is typed that goes on by itself: the empty texts up to the next message are passed over.
    if (script.goOnAsked() && textOnShow && marks.cont && typed()) {
        script.findNextText();
        if (script.nextNumber > -1) m.emptyTexts = 1;
    }
    m.mayBeSaved = mayBeSaved();
    runsDuring[1] = false;
}

void EarlyMessageWin::swipesAndKeys() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    Pointers& pointers = input.pointers;
    const double ms = engine_.clock->time().milliseconds(), now = engine_.clock->counter();
    const bool hidden = engine_.images->lookingAtCg;
    SelectWin& choice = engine_.selectWin();
    const auto useHeld = [&](Action action) { keys.use(keys.of(action) & keys.held); };
    const auto swipeWay = [&] { return std::min(std::fabs(pointers.swipeAmount()), 1.0f); };
    // A step is due: at the end of the way in every frame, before it the slower the shorter the way.
    const auto stepDue = [&](float way) { return static_cast<double>(early_window::swipeStepMs(way)) < swipeStepped.elapsed(ms) || way == 1.0f; };
    const auto stepped = [&] {
        swipeStepped.restart(ms);
        if (m.swipe == 0) swipeBegan.restart(ms);
    };

    if (pointers.skipAmount(m.swipe != 0) == 0.0f) {
        // ---- going back: the keys, or a swipe the other way
        const auto may = [&] { return script.mayGoBack() && !script.restoringOrLoaded() && !keys.isHeld(Action::SkipWhileHeld); };
        if (may() && script.hasFocus() && !engine_.tasks->anyTask(TaskRule::NoRewinding) && !runsDuring[1]) {
            if (keys.isPressed(Action::RewindSwitch)) {
                if (held == 0 && m.rewindMode == 0) {
                    script.mayReadHistoryAhead(true);
                    m.rewindMode = 1;
                    script.goBack(false);
                    useHeld(Action::RewindSwitch);
                    m.skipping = m.skipAsked = false;
                }
            } else if (m.swipe == 0 && (keys.isPressed(Action::RewindWhileHeld) || keys.isPressedAlone(Action::RewindOnce) ||
                                        (keys.isHeld(Action::RewindWhileHeld) && now - rewindSince >= kRewindEvery) || m.rewindMode != 0)) {
                m.runMode = RunMarks::kNone;
                if (state >= 0) {
                    if (keys.isPressed(bit(Key::Left))) input.hideCursor();
                    script.mayReadHistoryAhead(keys.isPressed(Action::RewindWhileHeld) || keys.isPressedAlone(Action::RewindOnce));
                    script.goBack(false);
                }
            } else if (pointers.rewindAmount(m.swipe != 0) != 0.0f && m.swipeStep == 0 && may() && !m.skipping) {
                ++m.swipeStep;
                const float way = swipeWay();
                script.mayReadHistoryAhead(m.swipe == 0);
                if (m.swipe >= 0 || stepDue(way)) {
                    script.goBack(false);
                    stepped();
                    m.swipe = m.swipe < 0 ? std::max(m.swipe - 1, -2) : -1;
                }
            }
        }
        m.finishText = 0;
    } else if (m.swipeStep == 0 && !m.filmRuns) {
        // ---- a swipe that skips
        m.swipeStep = 1;
        const float way = swipeWay();
        if ((runsDuring[1] || optionsSkip()) && (m.swipe < 1 || (engine_.options->skipAll != 2 && stepDue(way)))) {
            m.finishText = 1;
            stepped();
            if (m.swipe < 0) {
                if (script.rewindRequest > 1) script.startReadingAhead(true);
                m.swipe = 1;
            } else {
                m.swipe = std::min(m.swipe + 1, 2);
            }
        }
    }

    // ---- skip mode: a flick or its key
    if (!engine_.tasks->anyTask(TaskRule::NoSkipMode) && !m.skipping && (!choice.startedWithParents() || choice.notChoosing()) && !hidden &&
        optionsSkip()) {
        const auto skip = [&] {
            script.askSkipMode();
            m.rewindMode = 0;
        };
        if (pointers.skipFlick()) {
            skip();
            if (pointers.down()) m.swipe = 2;
        }
        if (keys.isPressed(Action::SkipSwitch) && !keys.isHeld(Action::RewindWhileHeld)) {
            skip();
            useHeld(Action::SkipSwitch);
        }
    }

    // ---- rewind mode: a flick the other way or its key
    if (script.mayGoBack() && !runsDuring[1] && m.rewindMode == 0) {
        bool flick = false;
        const Pointer& finger = pointers[0];
        const int reversed = engine_.options->dragReversed;
        if (!script.mayShorten() && pointers.flickOverMessage() && (reversed == 0 || reversed == 1) && !finger.used && !finger.usedFlick) {
            const float sideways = larger(finger.movement.x, finger.mean.x), upright = larger(finger.movement.y, finger.mean.y);
            if (!(std::fabs(sideways) < std::fabs(upright))) flick = reversed == 0 ? finger.flick.x < 0.0f : finger.flick.x > 0.0f;
        }
        if (flick || (keys.isPressed(Action::RewindSwitch) && !keys.isHeld(Action::SkipWhileHeld))) {
            m.rewindMode = 1;
            m.skipping = m.skipAsked = false;
            pointers.useFlick();
            useHeld(Action::RewindSwitch);
            if (pointers.down()) m.swipe = 2;
        }
    }
}

// The auto mode: its key, or a finger that rests on the window.
void EarlyMessageWin::autoModeKeys() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Keys& keys = engine_.input->keys;
    Pointers& pointers = engine_.input->pointers;
    const Pointer& finger = pointers[0];
    if (!startedWithParents() || !script.hasFocus() || engine_.images->lookingAtCg || m.swipe != 0 || m.windowBusy != 0 || m.skipping ||
        m.rewindMode != 0)
        return;
    // A tap on a keyword opens it.
    const Text& text = texts[static_cast<int>(engine_.language)];
    if (textReady() && state >= kLaidOut && text.hasText() && pointers.tapped() && engine_.fonts->keywords.marked && openKeyword &&
        text.keywordAt(finger.position.x, finger.position.y) != 0)
        return;
    const bool rests = areas.under(pointers) == 1 && !(finger.stillFor < kLongPress) && !finger.used && !finger.usedLongPress &&
                       !(engine_.input->device == Device::Mouse && engine_.options->gestures == 0);
    if ((rests && !taskRuns(engine_.selectWin())) || keys.isPressedAlone(Action::AutoMode)) {
        if (m.autoMode == 0) autoSince = engine_.clock->counter();
        m.autoMode = m.autoMode == 0 ? 1 : 0;
        pointers.use(0);
        keys.use((keys.of(Action::AutoMode) | keys.of(Action::GoOn)) & keys.held);
    } else if (!engine_.tasks->anyTask(TaskRule::KeepsAutoMode) && m.autoMode != 0 && pointers.tapped()) {
        m.autoMode = 0;
        pointers.use(0);
    }
    // (A demo, 0x8bbf5b, would turn it on by itself after a while without input; nothing in the exe sets it.)
}

// A swipe ends, or changes its mind: the modes it has started end when the finger goes the other way, or stops.
void EarlyMessageWin::swipeEnds() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    const Pointers& pointers = engine_.input->pointers;
    const Pointer& finger = pointers[0];
    const double ms = engine_.clock->time().milliseconds();
    const float sideways = larger(finger.movement.x, finger.mean.x), upright = larger(finger.movement.y, finger.mean.y);
    if (m.swipe != 0) {
        const bool flicks = !finger.used && !finger.usedFlick && std::fabs(upright) <= std::fabs(sideways) && finger.earlyFlick.x != 0.0f;
        const int direction = engine_.options->dragReversed;
        if (!flicks && (direction == 0 || direction == 1)) {
            const auto goes = [&](bool right) { return !finger.used && (right ? kSwipeGoesOn <= sideways : sideways <= -kSwipeGoesOn); };
            if (m.skipping && !goes(direction == 0)) m.skipping = m.skipAsked = false;
            if (m.rewindMode != 0 && !goes(direction != 0)) m.rewindMode = 0;
        }
    }
    if (!pointers.down()) {
        if (m.swipe < 0 && script.rewindRequest > 1) script.startReadingAhead(true);
        m.swipe = 0;
        m.finishText = 0;
        swipeStepped.restart(ms);
    } else if (m.swipe == 0) {
        swipeStepped.restart(ms);
    }
}

// The questions before a jump have been answered.
void EarlyMessageWin::answers() {
    Script& script = engine_.script();
    Dialog& dialog = engine_.dialog();
    if (question == kJumpForward) {
        script.marks.runMode = RunMarks::kNone;
        if (!dialog.startedWithParents()) {
            if (dialog.answer == 1 && script.blockRead()) quiet = true;
            question = kNoQuestion;
        }
    }
    if (question == kJumpBack && !dialog.startedWithParents() && !engine_.tasks->anyTask(TaskRule::Selection)) {
        if (dialog.answer == 1 && script.jumpBack()) held = 0;
        question = kNoQuestion;
    }
}

}  // namespace nyan::luca
