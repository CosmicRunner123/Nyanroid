// The message window, first half (task::cMessageWin, Kanon.exe 0x1401cdb10 to 0x1401d6c00): INIT, the small
// questions, the other language, and the beginning of its MAIN (0x1401d0a80); the slots that run once a frame are in
// message_win_input.cpp. tasks/message_win.hpp has the class, private/docs/luca-trace/tasks-message-1.md the table of what is
// ported and what is not.
//
// Addresses without a name are Kanon.exe's.

#include "nyan/luca/tasks/message_win.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/script_vars.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_buttons.hpp"
#include "nyan/luca/tasks/message_buttons.hpp"
#include "nyan/luca/tasks/message_look.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/stage.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr EngineVar kVarAutoStays{26003};       // "go on" doesn't end the auto mode, and its key is off
constexpr EngineVar kVarBehindDialogs{26019};
constexpr EngineVar kVarRestLater{26020};
constexpr EngineVar kVarPagesByThemselves{26025};
constexpr EngineVar kVarKeepsOpen{26036};
constexpr EngineVar kVarNoSystemMenu{26043};    // CARTAGRA.exe's: the system menu is refused
constexpr EngineVar kVarOpenFrames{30013};   // the window opens in so many frames less one; 0 = 20

constexpr float kSwipeAtEnd = 0.6f;        // of a swipe's way: 0x1404a5368
constexpr double kPagesWithin = 180.0;     // frames since the layout, with variable 26025: 0x1404a5600
constexpr int kPageFrames = 14;            // a page scrolls by one line (0x1401d4035)

// A picture is on show: 0x140032170 (as in message_win_draw.cpp).
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

constexpr int op(Op o) { return static_cast<int>(o); }

// The exe's comparison of a name with a word of its own: letters A to Z count as small ones (as in message_win_text.cpp).
bool sameWord(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; };
        return low(x) == low(y);
    });
}

int languageOf(const Engine& engine) { return static_cast<int>(engine.language); }
// The exe reads its tables by language with "below 3, else 0".
size_t tableLanguage(const Engine& engine) {
    const int language = languageOf(engine);
    return language >= 0 && language < int(kMostLanguages) ? static_cast<size_t>(language) : 0;
}

}  // namespace

// Kanon.exe 0x1401cd450 (CARTAGRA.exe 0x140230160). The values the exe's constructor gives were compared with Kanon.exe's
// only; the pictures of the game's own look are MessageLook's.
MessageWin::MessageWin(Engine& engine)
    : Task(*engine.tasks),
      texts(engine),
      shortcutPicture(engine),
      namePlate(engine),
      window(engine),
      buttons(engine),
      bar(makeMessageButtons(*this, engine)),
      engine_(engine),
      rules_(messageWinRulesFor(engine.game)),
      look_(makeMessageLook(*this, engine)) {
    // Kanon.exe 0x1401cd450, after the members' constructors. The members from +0x27c10 on (pictures, two picture lists,
    // an ImageRef, a pImage, an ImageList, the three records at +0x41fc0) are the game's own look: makeLook() and the
    // functions from 0x1403505e0 on, here the class MessageLook (message_look.hpp).
    const double now = engine.clock->counter();  // 0x14170b1d8
    rewindSince = now;                 // +0x2138
    signSince = now;                   // +0x24db0
    value24db8 = now;                  // +0x24db8
    autoSince = now;                   // +0x24dc0
    laidOutAt = now;                   // +0x24dc8
    // +0x24e98, +0x24ec0 and a third one at +0x24ef0 that nothing else names: timers, made with the time of day and not
    // started.
    value24f20 = now;                  // +0x24f20
    marks = MessageMarks{};            // +0x24f33: 01 01 00 01, +0x24f37 = 0
    marks.undo = true;
    marks.wait = true;
    marks.cont = false;
    marks.finish = true;
    marks.log = false;
    messageBegan = now;                // +0x25840
    blockBegan = now;                  // +0x25848
    stackSize = 0x40000;               // +0xe0
    asksOnce = true;                   // +0xda
    blockNumbers.fill(-1);             // +0x25748: sixteen times -1 (0x1404a6960)
    // Written as 0 and so by their declarations: +0x20bc, +0x20ac to +0x20b8, +0x20d8, +0x212c, +0x24f4e, +0x210c, +0x25788
    // to 8b, +0x2130, +0x24f30, +0x24f2f, +0x2578f, +0x20a0, +0x2114 to +0x211a, +0x25828, +0x2582c, +0x24f32, +0x24f4b,
    // +0x24f38, +0x27c08 to 0a.
}

// Slot 0, 0x1401cdb10: the destructor 0x1401cd1e0, which gives back the members.
MessageWin::~MessageWin() = default;

ItemSelect* MessageWin::shownButtons() {
    ItemSelect* const list = bar ? bar->current() : &buttons;
    return list && !list->pages.empty() ? list : nullptr;
}

RunMarks& MessageWin::runMarks() { return engine_.script().marks; }

// 0x1401cd030 / 0x14022fc90.
bool MessageWin::menuAsked() const {
    return asked.log != 0 || asked.menu != 0 || asked.quickSave != 0 || asked.manual != 0 || asked.quickLoad != 0 ||
           asked.jumpForward != 0 || asked.jumpBack != 0;
}

// 0x1401cd020: the first four of them.
void MessageWin::forgetAsked() { asked.log = asked.menu = asked.quickSave = asked.manual = 0; }

// 0x1401cd0a0 / 0x14022fd00.
bool MessageWin::pageWaits() {
    if (!reveals[0].waiting() || pageMode != 0) return false;
    Text& text = texts[languageOf(engine_)];
    return text.height < text.textHeight();
}

bool MessageWin::windowHidden() { return engine_.images->lookingAtCg; }

// ---- INIT -----------------------------------------------------------------------------------------------------------

// Slot 11, 0x1401d0790.
void MessageWin::init() {
    const Style& style = *engine_.style;
    for (int language = 0; language < languageCount(engine_.game); ++language) {
        const size_t l = static_cast<size_t>(language);
        Text& text = texts[language];
        text.create(style.textWidth[l], 0x20, style.keptLines << 5, 0);
        text.lineSpacing = style.lineSpacing[l];
        const int height = (style.textSize[l] + style.lineSpacing[l]) * style.textLines[l] - style.lineSpacing[l];
        text.height = height;
        text.fullHeight = height;
        // (The exe also sets the text's +0x2dd, CARTAGRA.exe +0x305, to 1: only the constructor touches that byte besides, and
        // no function of the four exes reads it.)
        text.paletteColours = palette.data();
        text.language = language;
    }
    boxLines = 0x20;
    pageMode = 0;
    state = kNone;
    nameShown = 0;
    value2120 = 0x10;
    value211c = 0x10;
    held = 0;
    letters = 0;
    value2110 = 0;
    textOnShow = false;

    // The three places a finger can be: above the window, and twice the window.
    const float top = static_cast<float>(style.windowTop[tableLanguage(engine_)]);
    areaBoxes[0] = {0.0f, 0.0f, static_cast<float>(width), top};
    areaBoxes[2] = {0.0f, top, static_cast<float>(width), static_cast<float>(height) - top};
    areaBoxes[1] = areaBoxes[2];
    for (int place = 0; place < 3; ++place) {
        // 0x14003e190 keeps the address of the box, which slot 22 changes with the language.
        TouchAreas::Area area;
        area.id = place;
        area.box = [this, place] { return areaBoxes[static_cast<size_t>(place)]; };
        areas.add(std::move(area));
    }
    // (0x141640625, Style +0x4d5: a render of the window's own (+0x22e10, cRender) would be made, 0x140287c10. No exe sets the mark,
    // and no game's data can: the style is written by the exe's own code, Style's constructor.)
    makeLook();
}

// Slot 14, 0x1401d0a70.
void MessageWin::onStart() {
    forgetAsked();
    applyTextOptions();
}

// Slot 15, 0x1401d0390.
void MessageWin::afterFibers() {
    if (ranWhenBegun && runMarks().runMode == RunMarks::kNone) ranWhenBegun = false;
}

// Slot 68, 0x1401d03b0, CARTAGRA.exe 0x1402338b0, LUNARiA.exe 0x1401cd950, AIR.exe 0x1401d5840: another language. The text on show is there at once in the new one, up to the page it was at.
void MessageWin::onLanguageChange() {
    Script& script = engine_.script();
    const int language = languageOf(engine_);
    Text& text = texts[language];
    if (!reveals[0].running()) {
        if (pageScroll.stepsWhenRead) pageScroll.step(engine_.motion, engine_.motionRules, -1);
        if (pageScroll.value() == 0.0f && !moreLines && (pageMode != 0 || text.textHeight() <= text.height)) {
            moreLines = false;
            return;
        }
    }
    pageScroll.put(0.0f);
    firstLine = 0;
    setRevealOptions();
    const int lines = lineCounts[static_cast<size_t>(language)];
    const int perPage = pageMode != 0 ? -1 : linesPerPage[tableLanguage(engine_)];
    if (lines != 0) {
        const bool wasTyped = typed();
        showAll(true);
        bool done = false;
        if (!engine_.style->value2615) {
            reveals[0].start(text, 0, lines, perPage, rules_.typingSpeedFromZero ? std::max(typingSpeed, -1) : -1);
            if (rules_.languageRestartsPages) laidOutAt = engine_.clock->counter();
        } else {
            const int speed = rules_.typingSpeedFromZero ? std::max(typingSpeed, -1) : typingSpeed != 0 ? typingSpeed : -1;
            reveals[0].start(text, 0, lines, perPage, speed);
            if (script.variable(kVarPagesByThemselves) == 0 && perPage < lines) {
                if (wasTyped) {
                    // The last page: the lines before it are scrolled away.
                    endPageWait();
                    firstLine = text.lineCount - linesPerPage[tableLanguage(engine_)];
                    int pixels = 0;
                    const int spacing = engine_.style->lineSpacing[tableLanguage(engine_)];
                    for (int i = 0; i < firstLine; ++i)
                        pixels += text.lineHeightOf(linesPerPage[tableLanguage(engine_)] + i) + spacing;  // 0x14017b0f0 on the line
                    pageScroll.put(static_cast<float>(pixels));
                }
                done = true;
            }
        }
        if (!done) {
            if (held == 0 || (wasTyped && script.variable(kVarPagesByThemselves) != 0))
                endPageWait();
            else
                showAll(true);
        }
    }
    pageWaited = 0.0f;
    moreLines = reveals[0].waiting() && firstLine < text.lineCount - linesPerPage[tableLanguage(engine_)];
}

// CARTAGRA.exe makes the picture with the rest of its window's bar, 0x1403bf790; here it is opened when it is first asked for.
Image& MessageWin::shortcutIcons() {
    if (rules_.shortcutPicture == 0) fail("Luca System: this game's message window has no picture for a shortcut menu");
    if (!shortcutsOpen_) shortcutPicture.open(rules_.shortcutPicture);
    shortcutsOpen_ = true;
    return shortcutPicture;
}

// ---- MAIN -----------------------------------------------------------------------------------------------------------

// The window is stopped (startAsked is off): the first part of 0x1401d0a80, 0x1401d0b93 to 0x1401d0d0e.
void MessageWin::stop() {
    Script& script = engine_.script();
    state = kNone;
    Task::onOpen();  // slot 41 of cTask
    showAll(true);
    if (onShow(window) && !window.fades()) window.fadeOut(0x14, 0);
    if (window.fades() && script.mayShorten()) {
        while (onShow(window)) Fiber::yield();
    }
    // The ten pictures of the faces' group, 0x1413c0710 (Screen +0x80f70 + 80 * 0x1de0).
    Screen& screen = engine_.screen();
    for (int i = 0; i < engine_.screen().perGroup(); ++i) screen.picture(screen.rules().groups, i).init();  // 0x140107710
    facesGo = false;
    namePlate.visible = false;  // +0x22874
    restoredText = false;       // CARTAGRA.exe +0x27bc
    value29133 = false;         // CARTAGRA.exe +0x29133
    nameShown = 0;
    textsOff();
    for (int language = 0; language < languageCount(engine_.game); ++language) texts[language].clear();
    if (notLaidOut) script.context().notAtEnd = true;
    notLaidOut = false;
    voice = 0;
    forgetAsked();
}

// Slot 12, 0x1401d0a80 / 0x140233fb0: one turn of the loop is a frame. script.md 13.15 tells it step by step; the parts are
// functions of their own here, the header has the exe's borders of each.
void MessageWin::main() {
    Script& script = engine_.script();

    endsIn = 0;
    autoLeft = 0.0;
    autoFor = -1;
    startAsked = true;
    for (bool first = true;; first = false) {
        if (!startAsked) {
            stop();
            return;
        }
        if (!first) Fiber::yield();
        // (A developers' key, bit 0x4000 of 0x141073f40, writes a line to their console here.)
        if (script.jumping()) continue;

        if (holdsScript == 1 && onShow(window) && !window.fades()) window.fadeOut(0x14, 0);

        // Shut while a question about a jump is open and while the game's window is minimised (0x140ba2880, which the window
        // procedure 0x1402b5d90 sets from WM_ACTIVATE), unless variable 26019 keeps the script going behind the dialogs.
        if (!(script.variable(kVarBehindDialogs) != 0 ||
              ((question != kJumpForward && question != kJumpBack) && !engine_.tasks->windowMinimised))) {
            frameBehindGate();
            continue;
        }

        const bool restoring = script.restoringOrLoaded();
        if (state != kNew && state != kWhole) {
            // "Go on" has ended the typing without showing the rest: it comes now.
            if (showsRestLater && script.variable(kVarRestLater) != 0) {
                showAll(true);
                showsRestLater = false;
            }
        } else if (!layOut(restoring)) {
            continue;
        }

        // 0x1401d3664
        if (variable26036 && !window.fades()) {
            staysOpen = true;  // the exe writes 1 as 16 bits over both
            variable26036 = false;
        }
        typingWhenFrameBegan = typing();  // CARTAGRA.exe 0x140236c1b; only its frameRest() asks
        const bool stays = state == kLaidOut && waitForWindow(restoring);
        if (!stays && !frameMiddle(restoring)) continue;
        frameRest(stays, restoring);
    }
}

// Kanon.exe 0x1401d0e7b to 0x1401d3664.
bool MessageWin::layOut(bool restoring) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Context& c = script.context();
    const Style& style = *engine_.style;
    const auto var = [&script](EngineVar number) { return script.variable(number); };

    variable26036 = var(kVarKeepsOpen) != 0 || var(kVarWindowStaysOpenToo) != 0;  // KOUSAI_TOSHI.exe 0x14020965c
    typingSpeed = var(kVarTypingSpeed);
    // The message only waits: no text in the language on show, and it goes on without waiting or finishing.
    const bool onlyWaits = toShow[tableLanguage(engine_)].empty() && marks.cont && !marks.wait && !marks.finish;
    const double now = engine_.clock->counter();
    messageBegan = now;
    laidOutAt = now;
    if (c.shown.index == 0) {
        ranWhenBegun = m.runMode != RunMarks::kNone || m.finishText != 0;
        signOnShow = false;
        blockBegan = now;
        value24f4c = false;
    }
    // The voice before this one still fades out: next frame.
    if (voice > 0 && !script.mayShorten() && engine_.sound->voice(0).allFadingOut()) return false;

    Screen& screen = engine_.screen();
    if (!restoring && (!screen.opening() || screen.takenOver()) &&
        (!screen.opening() || !screen.list().pictureAsked()))
        screen.list().apply();
    applyTextOptions();
    if (!onShow(window) || window.alpha.value() == 0) {
        int frames = var(kVarOpenFrames);
        frames = frames == 0 ? 0x14 : frames - 1;
        script.setVariable(kVarOpenFrames, 0);
        if (script.mayShorten() || script.restoringOrLoaded() || script.fromSave) frames = 0;
        window.show(frames, 0);
    }
    if (engine_.options->skipAll == 0 && !script.lineRead()) {
        m.skipAsked = false;
        m.skipping = false;
    }

    // ---- 0x1401d1040: what stands already. The first line and letter of it that this message types, by language. The exe takes
    // the records of the lines by their place in the ring, not by their age, here and below.
    std::array<int32_t, kMostLanguages> startLine{}, startGlyph{};
    // The lines' own widths as they were when the whole block was laid out (variable 26023).
    std::array<std::vector<int16_t>, kMostLanguages> blockWidths;
    const auto isRead = [&](int32_t number) {  // 0x14015a960
        if (number == -2) number = c.textNumber;
        if (number == -1) number = 0;
        return c.machine().readFlags.isRead(c.scriptNumber(), number);
    };
    const auto ringLine = [](Text& text, int32_t i) -> const TextLine* {
        return i >= 0 && static_cast<size_t>(i) < text.ring().size() ? &text.ring()[static_cast<size_t>(i)] : nullptr;
    };
    const auto lastLine = [&](int language, bool glyphsAlways) {
        const size_t l = static_cast<size_t>(language);
        Text& text = texts[language];
        startLine[l] = text.lineCount - 1;
        const bool none = startLine[l] < 0;
        if (none) startLine[l] = 0;
        if (none && !glyphsAlways) return;
        const TextLine* line = ringLine(text, startLine[l]);
        startGlyph[l] = line ? line->glyphs : 0;
    };
    // Text over the screen that has something already: a text that begins with "`" starts a new line. 0x1401e0f80, 0x1401e1050.
    const auto breaksLine = [&](Text& text, const std::u16string& next) {
        if (text.hasText() && pageMode != 0 && !next.empty() && next.front() == u'`') text.newLine = 1;
    };

    for (int language = 0; language < languageCount(engine_.game); ++language) {
        const size_t l = static_cast<size_t>(language);
        Text& text = texts[language];
        if (index == 0) {
            resetLines(language);
            text.clear();
            TextLayout::resetLine(names[l]);
        } else {
            lastLine(language, false);
        }
        if (text.hasText() && !script.restoringOrLoaded() && !script.jumpedBack && !script.fromSave &&
            !(index != 0 && script.maySkipScene())) {
            // (The marks of the earlier texts are read here, too, into a table that nothing looks at.)
            lettersBefore[l] = letters;
            continue;
        }

        // The block's earlier texts are laid out again.
        if (var(kVarWholeBlockAtOnce) != 0) {
            text.clear();
            for (int i = 0; i < ShownBlock::kTexts; ++i) {
                const std::u16string& part = c.shown.texts[static_cast<size_t>(i)].text[l];
                if (!part.empty()) text.setText(part, i != 0 ? 1 : 0);
            }
            for (int32_t i = 0; i < text.lineCount; ++i) {
                const TextLine* line = ringLine(text, i);  // 0x14003dbe0
                blockWidths[l].push_back(!line ? int16_t{0} : line->forcedWidth != 0 ? line->forcedWidth : line->width);
            }
        }
        text.clear();
        TextLayout::resetLine(names[l]);
        startLine[l] = 0;
        lettersBefore[l] = 0;
        int32_t count = 0;
        for (int32_t i = 0; i < c.shown.index && i < ShownBlock::kTexts; ++i) {
            const ShownText& part = c.shown.texts[static_cast<size_t>(i)];
            const std::u16string& shown = part.text[l];
            text.basePalette = isRead(c.shown.numbers[static_cast<size_t>(i)]) ? 2 : 1;
            if (shown.empty()) continue;
            const MessageMarks behind = part.given() ? c.marksBehind(part) : MessageMarks{};
            if (behind.log) continue;
            breaksLine(text, shown);
            if (shown == u"\u3000") continue;
            const int32_t before = text.lineCount;
            c.shown.pageFrom = i;
            text.setText(shown, -1);  // (0x140189520 asks once more for the mark "log")
            lastLine(language, true);
            for (int32_t line = before; line < text.lineCount; ++line) {
                if (const TextLine* record = ringLine(text, line)) count += record->mainGlyphs;  // 0x140055fe0
            }
            if (!marks.cont) {
                lettersBefore[l] += count;
                count = 0;
            }
        }
    }
    blockNumbers.fill(-1);
    for (int32_t i = 0; i < c.shown.index && i < ShownBlock::kTexts; ++i)
        blockNumbers[static_cast<size_t>(i)] = c.shown.numbers[static_cast<size_t>(i)];
    c.shown.pageFrom = c.shown.index;

    // ---- 0x1401d1a70: this message's own text
    const size_t place = static_cast<size_t>(std::clamp(c.shown.index, 0, ShownBlock::kTexts - 1));
    for (int language = 0; language < languageCount(engine_.game); ++language) {
        const size_t l = static_cast<size_t>(language);
        Text& text = texts[language];
        text.basePalette = isRead(c.shown.numbers[place]) ? 2 : 1;
        closingFollows = false;
        const bool closing = !marks.finish && closingMessageComes();
        if (!marks.wait && marks.cont && script.restoringOrLoaded() && !closing) {
            closingFollows = true;
        } else {
            bool out = marks.log;
            if (!(c.shown.index == 0 && startLine[l] == 0 && startGlyph[l] == 0)) {
                breaksLine(text, toShow[l]);
                const std::u16string& shown = c.shown.texts[place].text[l];
                out = shown == u"\u3000" || shown.empty() || marks.log;
            }
            if (!out) text.setText(toShow[l], -1);
        }
        // The widths the lines had with the whole block.
        if (!blockWidths[l].empty()) {
            const int32_t lines = std::min<int32_t>(text.lineCount, static_cast<int32_t>(
                                                                        std::min(blockWidths[l].size(), text.ring().size())));
            for (int32_t i = 0; i < lines; ++i)
                text.lines_[static_cast<size_t>(i)].forcedWidth = blockWidths[l][static_cast<size_t>(i)];
        }
        lineCounts[l] = text.lineCount;
        if (pageMode == 0) {
            if (text.nameState == 0) {
                TextLayout::resetLine(names[l]);
                nameShown = 0;
            } else {
                if (!onShow(namePlate)) namePlate.show(0, 0);
                nameShown = 2;
            }
            text.lineSpacing = style.lineSpacing[l];
        }
    }

    // ---- 0x1401d263e: lines that are typed at the same time ($w), and how many fit
    const size_t shownLanguage = tableLanguage(engine_);
    if (!ownTypingSpeed()) {
        for (int32_t i = 0; i < lineCounts[shownLanguage]; ++i) {
            const TextLine* line = ringLine(texts[static_cast<int>(shownLanguage)], i);
            if (line && line->partStart) linesTogether = true;
        }
    }
    for (int language = 0; language < languageCount(engine_.game); ++language) {
        const size_t l = static_cast<size_t>(language);
        Text& text = texts[language];
        linesPerPage[l] = style.textLines[l];
        bool all = true;
        for (int32_t i = 0; i < text.lineCount; ++i) {
            const TextLine* line = ringLine(text, i);
            if (line && text.height < text.lineHeight(*line) + line->y) {
                linesPerPage[l] = i;
                all = false;
                break;
            }
        }
        if (all && linesPerPage[l] < text.lineCount) linesPerPage[l] = text.lineCount;
    }

    beginTyping(onlyWaits, startLine, startGlyph);

    // ---- 0x1401d2f71
    // CARTAGRA.exe leaves the variable to the block's end (endMessage()).
    if (marks.finish && !rules_.typingSpeedUnset) script.setVariable(kVarTypingSpeed, 0);
    pageWaited = 0.0f;
    if (!signOnShow) readySign();
    state = kLaidOut;
    if (!facesTaken) {
        for (int i = 0; i < engine_.screen().perGroup(); ++i) {
            Image& face = screen.picture(screen.facesGroup(), i);
            if (face.asked.init) {
                face.clear();  // 0x14010fa60
                face.asked.init = false;
            }
            if (face.asked.picture == 0) {
                if (face.stateNow() != -1) face.drop();
            } else if (!face.asked.update) {
                face.letGo(false);  // 0x140109500
            }
        }
        facePicture = 0;
        takeFaces();
    }
    facesGo = false;
    facesTaken = false;
    restoredText = rules_.restoredPagesGoOn && script.restoringOrLoaded();
    while (engine_.app().waitingSign().value() != 0) Fiber::yield();  // 0x140522230
    script.endRestore();
    if (script.jumpedBack) {
        engine_.dialog().end();  // slot 10 of 0x1410b69f0
        script.jumpedBack = false;
        script.startReadingAhead(true);
    }
    lookBehindMessage();
    blockTexts = c.shown.texts;
    laidOutIndex = c.shown.index;
    index = c.shown.index;

    // A run mode that finishes texts: this one is shown up to the end of its page.
    if (m.runMode == RunMarks::kNextWhole || m.finishText != 0 || m.emptyTexts != 0) {
        if (hurriesOverPage(rules_, index, blockTexts[place].text[0].empty(), c.marks.finish, textOnShow, typed())) {
            m.emptyTexts = endPageWait() ? 1 : 0;
            if (m.runMode == RunMarks::kNextWhole) script.setRunMode(RunMarks::kFinish);
            m.finishText = 0;
            Keys& keys = engine_.input->keys;
            keys.use(keys.held & 0x6000);
        }
    }
    return true;
}

// In 0x1401d0a80, 0x1401d1aa6 to 0x1401d1e8a: from the main context on, past everything up to the next message, a choice, the
// script's end or a task that stops the looks ahead. Only a MESSAGE without a text (in the first language) and with "finish" is
// the block's closing one.
bool MessageWin::closingMessageComes() {
    Script& script = engine_.script();
    Context& look = script.look;
    look.copyLight(script.context());
    while (look.started) {
        look.fetch();
        if (look.runOwn() || script.passChoice(look)) continue;
        const int command = look.command();
        if (command == op(Op::MESSAGE)) {
            look.operands().i16();
            const ShownText text = look.readTexts();
            const MessageMarks next = look.operands().messageMarks();
            return text.text[0].empty() && next.finish;
        }
        if (command == op(Op::SELECT)) return false;
        if (command != op(Op::TASK)) continue;
        const Task* task = script.askedTask(look);
        // (The exe also reads two operands of the task that takes everything away, and does nothing with them.)
        if (task && task->stopsLooks) return false;
    }
    return false;
}

// In 0x1401d0a80, 0x1401d30ca to 0x1401d3529: behind a message that goes on by itself ("cont" and not "wait"), up to the next
// one with a text or with "wait".
void MessageWin::lookBehindMessage() {
    voiceFollows = choiceFollows = choiceIsTask = false;
    if (marks.wait || !marks.cont) return;
    Script& script = engine_.script();
    Context& look = script.look;
    look.copyLight(script.context());
    while (look.started) {
        look.fetch();
        if (look.runOwn() || script.passChoice(look)) continue;
        const int command = look.command();
        if (command == op(Op::MESSAGE)) {
            if (look.operands().i16() != 0) voiceFollows = true;
            const ShownText text = look.readTexts();
            const MessageMarks next = look.operands().messageMarks();
            if (!text.text[0].empty() || next.wait) return;
            continue;
        }
        if (command == op(Op::SELECT)) {
            choiceFollows = true;
            return;
        }
        if (command != op(Op::TASK)) continue;
        Task* task = script.askedTask(look);
        if (!task) continue;
        bool choice;
        if (sameWord(task->name(), "task::AllOut")) {
            look.operands().i16();
            look.operands().i16();
            choice = look.operands().s8(1) == 0;
        } else {
            choice = task->rule(TaskRule::NoMenus);
        }
        choiceIsTask = choice;
        choiceFollows = choice;
        if (task->stopsLooks) return;
    }
}

// Variable 30020 says how fast this message is typed. 0 is no speed of its own, in CARTAGRA.exe (0x140233fb0) below 0 is none
// and 0 one.
bool MessageWin::ownTypingSpeed() const {
    const int32_t speed = engine_.script().variable(kVarTypingSpeed);
    return rules_.typingSpeedUnset ? static_cast<int16_t>(speed) >= 0 : speed != 0;
}

// The three typing objects read the player's text speed and the language where they need them (0x140514cd8, 0x140514d64); the
// port's keep a copy.
void MessageWin::setRevealOptions() {
    for (TextReveal& reveal : reveals) {
        reveal.setting = engine_.options->textSpeed;
        reveal.language = languageOf(engine_);
    }
}

// In 0x1401d0a80, 0x1401d283d to 0x1401d2f71. startLine and startGlyph: what of the text stood there before this message.
// (0x140249a30 gets the mark "text over the screen" as a last argument, which Kanon.exe's doesn't look at.)
void MessageWin::beginTyping(bool onlyWaits, const std::array<int32_t, kMostLanguages>& startLine, const std::array<int32_t, kMostLanguages>& startGlyph) {
    if (onlyWaits) return;
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    const size_t language = tableLanguage(engine_);
    Text& text = texts[static_cast<int>(language)];
    const int32_t lines = lineCounts[language];
    const auto var = [&script](EngineVar number) { return script.variable(number); };
    // At once if a task (+0xdb1) or the script wants it, else at the player's speed.
    const auto usualSpeed = [&] {
        return engine_.tasks->anyTask(TaskRule::PlainMessage) || var(kVarTextAtOnce) != 0 ? 0 : -1;  // 0x14015f1e0
    };
    setRevealOptions();

    const auto scrollStands = [&] {
        pageScroll.look(engine_.motion, engine_.motionRules);
        return pageScroll.value() == 0.0f;
    };
    // A speed of the script's own is only passed over while the page scrolls.
    const auto mayBeWhole = [&] { return !ownTypingSpeed() || !scrollStands(); };

    if (!linesTogether) {
        const std::u16string& shown = toShow[language];
        if (shown.empty() || shown == u"\u3000" || shown == u" ") {
            if (!reveals[0].hasText()) reveals[0].start(text, 0, text.lineCount, -1, 0);
            return;
        }
        bool parts = false;
        for (int32_t i = 0; i < lines && static_cast<size_t>(i) < text.ring().size(); ++i)
            parts |= text.ring()[static_cast<size_t>(i)].partStart;
        const int32_t pauseAt = script.maySkipScene() || pageMode != 0 ? -1 : linesPerPage[language];
        if (parts && !marks.wait && marks.cont) return;
        TextReveal& reveal = reveals[0];
        reveal.skipLines = startLine[language];    // 0x1401cd010
        reveal.skipGlyphs = startGlyph[language];
        if (!text.separateName && text.nameState != 0 &&
            ((startLine[language] == 0 && startGlyph[language] == 0) || pageMode != 0) && text.nameGlyphs != 0) {
            reveal.extraGlyphs = text.nameGlyphs;  // 0x1401cd000
        } else if (startGlyph[language] != 0) {
            reveal.extraGlyphs = 0;
        }
        if (ownTypingSpeed()) {
            reveal.start(text, 0, lines, pauseAt, var(kVarTypingSpeed));
            if (rules_.typingSpeedUnset && script.restoringOrLoaded()) showAll(true);  // CARTAGRA.exe 0x140233fb0 only
        } else if (lines != 0) {
            reveal.start(text, 0, lines, pauseAt, usualSpeed());
        }
        if (mayBeWhole() && (script.mayShorten() || script.restoringOrLoaded() || state == kWhole ||
                             (m.swipe != 0 && m.lineMayBeSkipped) || m.emptyTexts != 0)) {
            showAll(true);
            // (The block's copies are still those of the message before: they are made at the layout's end.)
            // CARTAGRA.exe has two run modes more that run on; the others never set them.
            const bool runsOn = m.runMode == RunMarks::kNextWhole || m.runMode == RunMarks::kToNextWait ||
                                m.runMode == RunMarks::kPastOneWait;
            if (script.context().marks.finish &&
                (pageMode != 0 || !blockTexts[0].text[0].empty() || !runsOn)) {
                script.setRunMode(RunMarks::kNone);
                m.finishText = 0;
            }
            m.emptyTexts = 0;
            Keys& keys = engine_.input->keys;
            keys.use(keys.held & 0x6000);  // 0x14003e280
        }
        return;
    }

    // ---- 0x1401d28b0: lines that are typed at the same time
    if (mayBeWhole() && (script.mayShorten() || script.restoringOrLoaded() || state == kWhole || m.swipe != 0 || m.emptyTexts != 0))
        linesWhole = true;
    if (!marks.wait && marks.cont) {
        showAll(true);
        return;
    }
    if (linesWhole) {
        reveals[0].start(text, 0, text.lineCount, -1, 0);
        showAll(true);
        return;
    }
    int32_t from = 0, count = 0;
    size_t next = 0;
    const auto startPart = [&] {
        // The exe has three objects and doesn't count; a fourth part would lie behind them.
        if (next >= reveals.size()) fail("luca: message window: more than three parts of a text are typed at the same time");
        reveals[next++].start(text, from, count, -1, usualSpeed());
    };
    for (int32_t i = 0; i < lines && static_cast<size_t>(i) < text.ring().size(); ++i) {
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

// Kanon.exe 0x1401d3664 to 0x1401d3929.
bool MessageWin::waitForWindow(bool restoring) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    SaveLoad& saveLoad = engine_.saveLoad();
    SoundChannel& channel = engine_.sound->voice(0);
    if (!window.fades()) choiceNext = false;
    bool stays = false;
    if (saveLoad.startedWithParents() || window.fades() || engine_.app().waitingSign().busy()) {  // 0x1400236d0
        stays = true;
    } else {
        const bool passes = m.skipKeyHeld && (engine_.options->skipAll == 1 || (engine_.options->skipAll == 0 && script.lineRead()));
        const bool dropped = passes || (std::abs(m.swipe) > 1 && kSwipeAtEnd <= engine_.input->pointers.skipAmount(m.swipe != 0)) ||
                             m.skipping || script.rewindGoesOn() || script.jumpedBack || quiet ||
                             (rules_.voiceDropsWhenHurrying && m.hurrying);
        if (dropped) {
            // It isn't played: its file may go. 0x140156c30.
            if (voice > 0) {
                if (const auto kind = engine_.files->soundKind(voice)) engine_.loader->release(*kind, voice);
            }
            voice = 0;
        } else if (!script.restoringOrLoaded() && voice > 0) {
            if (channel.allFadingOut()) {
                stays = true;
            } else {
                if (channel.busy()) channel.fadeOutStop(8);  // 0x140023d10
                channel.play({.id = voice, .mode = -1});
                voice = 0;
            }
        }
        if (!stays && !script.restoringOrLoaded()) {
            state = kVoice;
            // The state stays: a page's end still holds the text, and the end of the block's typing is main2's.
            if (rules_.goesOnWithVoice && !marks.wait && marks.cont && !script.context().notAtEnd && engine_.style->waitsForTyping)
                letScriptOn(false);
            // (0x14015efc0: slot 72 of all tasks, which no class of the game does anything in.)
        }
    }
    const double now = engine_.clock->counter();
    messageBegan = now;
    if (index == 0 || restoring || saveLoad.startedWithParents()) blockBegan = now;
    if (m.runMode == RunMarks::kUntilMessage) script.setRunMode(RunMarks::kNone);
    return stays;
}

// The script runs on behind a message that goes on by itself; the next one gets the next place in the block. Kanon.exe
// 0x1401d3929 on, CARTAGRA.exe 0x140236e8c and 0x140236fab. heedsBlock: not once the block has waited.
void MessageWin::letScriptOn(bool heedsBlock) {
    Script& script = engine_.script();
    Context& c = script.context();
    c.notAtEnd = true;
    if (closingFollows || c.shown.index + 1 >= ShownBlock::kTexts) return;
    ++c.shown.index;
    if (rules_.goesOnWithVoice) {
        for (std::u16string& text : c.shown.texts[static_cast<size_t>(c.shown.index)].text) text.clear();
    }
    index = c.shown.index;
    // The state that waits to be saved goes along (0x1414dd0f8, +0x1ca8 of the context 0x1414db450).
    if (script.stateReady && !(heedsBlock && c.blockWaited)) script.toSave.shown.index = c.shown.windowFrom + 1;
}

// Kanon.exe 0x1401d3929 to 0x1401d48fb.
bool MessageWin::frameMiddle(bool restoring) {
    Script& script = engine_.script();
    Context& c = script.context();

    // ---- a message that goes on by itself: the script runs on while the text is typed
    if (state == kVoice && !marks.wait && marks.cont && !c.notAtEnd && 
        (!engine_.style->waitsForTyping || (!rules_.goesOnWithVoice && typed()))) {
        letScriptOn(true);
        state = kMayEnd;
        restoredText = false;
    }

    if (held == 0) return !menusOfEndedMessage(restoring);

    const bool pagesGoOn = restoredText && script.variable(kVarPagesByThemselves) != 0;
    if (reveals[0].waiting() && !pagesGoOn) {
        if (!frameOfPageEnd()) return false;
    } else {
        const bool before = menuAsked();
        menus(script.restoringOrLoaded());
        if (menuAsked() != before) return false;
        pageWaited = 0.0f;
    }
    countReadingTime();
    return true;
}

// Kanon.exe 0x1401d39ee to 0x1401d4297. "Next" is 0x14024a8b0 on the first typing object, which types one line more.
bool MessageWin::frameOfPageEnd() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Keys& keys = engine_.input->keys;
    const Pointers& pointers = engine_.input->pointers;
    const Style& style = *engine_.style;
    const auto scroll = [this] {  // 0x14003e730
        pageScroll.look(engine_.motion, engine_.motionRules);
        return pageScroll.value();
    };
    const auto shownText = [this]() -> Text& { return texts[languageOf(engine_)]; };
    const auto perPage = [this] { return linesPerPage[tableLanguage(engine_)]; };
    // The height of the first line below the page, and the room above it.
    const auto nextLineHeight = [&] {
        return shownText().lineHeightOf(perPage() + firstLine) + style.lineSpacing[tableLanguage(engine_)];
    };

    if (script.hasFocus())
        pageWaited = static_cast<float>(static_cast<double>(pageWaited) + engine_.clock->units());
    if (scroll() == 0.0f) {
        script.setRunMode(RunMarks::kNone);
        m.finishText = finishNextPage != 0 ? 1 : 0;
        finishNextPage = 0;
        if (m.autoMode != 0) {
            // The reading time of the lines up to the last page (as many as the style shows, not as many as fit).
            int32_t reading = engine_.options->baseWait * 15;
            if (engine_.options->characterWait != 0 && reveals[0].hasText()) {
                const Text& text = shownText();
                const int32_t before = text.lineCount - style.textLines[tableLanguage(engine_)];
                letters = 0;
                for (int32_t i = 0; i < before && static_cast<size_t>(i) < text.ring().size(); ++i)
                    letters += text.ring()[static_cast<size_t>(i)].mainGlyphs;
                if (languageOf(engine_) == 1) letters /= 2;
                reading += (letters - lettersBefore[tableLanguage(engine_)]) * engine_.options->characterWait * 12 / 16;
            }
            engine_.logVoice().setReadingTime(reading);  // 0x140593b28
        }
    }

    const bool goesOn = script.hasFocus() &&
                        (scroll() != 0.0f ||
                         (m.autoMode != 0 && pageWaited > static_cast<float>(engine_.logVoice().readingTime())) ||
                         keys.isPressed(Action::GoOn) || keys.isPressed(Action::NextWholeMessage) || pointers.tapped() ||
                         script.mayShorten() || script.variable(kVarPagesByThemselves) != 0);
    if (!goesOn) {
        if (pageMode == 0 && shownText().height < shownText().textHeight()) moreLines = true;
        return true;
    }
    if (shownText().lineCount <= perPage() + firstLine) {
        reveals[0].nextLine();
        return true;
    }

    if (keys.isPressed(Action::NextWholeMessage)) {
        // All the rest at once.
        while (firstLine < shownText().lineCount - perPage()) {
            const int height = nextLineHeight();
            reveals[0].nextLine();
            showAll(true);
            pageScroll.put(scroll() + static_cast<float>(height));  // 0x140025a20
            ++firstLine;
        }
        keys.use(keys.of(Action::NextWholeMessage) & keys.held);
        return true;
    }

    // Line after line, until there is something to type again.
    bool waitedAgain = false;
    do {
        if (engine_.options->textSpeed == 0 && (!rules_.typingSpeedUnset || script.variable(kVarTypingSpeed) < 1)) {
            const int line = perPage() + firstLine;
            if (line < shownText().lineCount) shownText().setLineAlpha(line, 0xff);  // 0x14017b190, LUNARiA.exe 0x140177060
        }
        const int height = nextLineHeight();
        // Variable 26025: the scroll waits until 180 frames have gone by since the layout.
        if (const double since = engine_.clock->counter() - laidOutAt; script.variable(kVarPagesByThemselves) != 0 && since < kPagesWithin)
            pageScroll.delay = static_cast<float>(static_cast<int32_t>(kPagesWithin - since));  // 0x1401a6500
        pageScroll.glide(scroll() + static_cast<float>(height), kPageFrames);  // slot 8
        pageScroll.skips = true;                                              // +0x257e8
        const int languageThen = languageOf(engine_);
        const auto moves = [&] {  // 0x140025480
            pageScroll.look(engine_.motion, engine_.motionRules);
            return pageScroll.busy();
        };
        const bool waits = !rules_.scrollWaitsForTyping || (textOnShow && !typed());  // CARTAGRA.exe: 0x140241540
        while (waits && moves() && !restoredText && !script.mayShorten() && !script.restoringOrLoaded() && !script.rewindBegins()) {
            menus(script.restoringOrLoaded());
            Fiber::yield();
            if (keys.isPressed(Action::GoOn) || pointers.tapped()) pageScroll.delay = 0.0f;  // +0x257d4
            if (keys.isPressed(Action::NextWholeMessage)) {
                pageScroll.finish();
                if (rules_.scrollWaitsForTyping) script.setRunMode(RunMarks::kFinish);
                break;
            }
        }
        if (languageOf(engine_) != languageThen) break;

        const bool stillWaits = reveals[0].waiting();
        if (!stillWaits) pageScroll.finish();  // 0x14003d890
        reveals[0].nextLine();
        if (script.mayShorten() && !stillWaits) {
            showAll(true);
        } else if (stillWaits) {
            waitedAgain = true;
        }
        engine_.clock->countNextAsOne();  // 0x14170b100
        ++firstLine;
    } while (reveals[0].speed() == 0 && firstLine < shownText().lineCount - perPage());
    return !waitedAgain;
}

// Kanon.exe 0x1401d3ca4 to 0x1401d3dbd. In quarters of a second and, for each letter that this message has added, in three
// quarters of the option's steps; an English letter counts half.
void MessageWin::countReadingTime() {
    int32_t reading = engine_.options->baseWait * 15;
    if (engine_.options->characterWait != 0 && reveals[0].hasText()) {
        pageScroll.look(engine_.motion, engine_.motionRules);
        const Text& text = texts[languageOf(engine_)];
        letters = 0;
        for (int32_t i = pageScroll.value() != 0.0f ? firstLine : 0;
             i < text.lineCount && static_cast<size_t>(i) < text.ring().size(); ++i)
            letters += text.ring()[static_cast<size_t>(i)].mainGlyphs;
        if (languageOf(engine_) == 1) letters /= 2;
        reading += (letters - lettersBefore[tableLanguage(engine_)]) * engine_.options->characterWait * 12 / 16;
    }
    engine_.logVoice().setReadingTime(std::max(reading, 2));  // 0x140593b28
}

// Kanon.exe 0x1401d42f2 to 0x1401d48eb. As menusOfStandingMessage(), but without the manual, and a request that was made while
// nothing held the script (goesOnUnheld) opens its page although the window isn't there.
bool MessageWin::menusOfEndedMessage(bool restoring) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    TaskList& tasks = *engine_.tasks;
    if (marks.finish && !goesOnUnheld) return false;
    const bool unheld = goesOnUnheld;
    goesOnUnheld = false;
    if (quiet) return false;
    if (!texts[languageOf(engine_)].hasText() && !unheld) return false;
    if (!script.hasFocus() || windowHidden()) return false;
    if (following().closes && !unheld) return false;
    const bool behindDialogs = script.variable(kVarBehindDialogs) != 0;

    if (rules_.blockEndLooksAhead && endsWithoutWait()) return false;

    // ---- the system menu
    if (systemMenuAsked() && (!rules_.menusByVariables || script.variable(kVarNoSystemMenu) == 0) &&
        !engine_.systemMenu().startedWithParents() && (textReady() || unheld) &&
        !tasks.anyTask(TaskRule::NoMenus) && !behindDialogs && !restoring && script.rebuildStep == 0 && !m.skipping && !choiceIsTask) {
        if (stands() || unheld) {
            asked.menu = 0;
            engine_.systemMenu().start();
            return true;
        }
        if (!menuAsked()) {
            asked.menu = 1;
            script.setRunMode(RunMarks::kFinish);
        }
    }

    // ---- the log
    if (logAsked() && (!rules_.menusByVariables || script.variable(kVarNoLog) == 0) && (textReady() || unheld) && !m.skipping && !tasks.anyTask(TaskRule::NoMenus) &&
        !tasks.anyTask(TaskRule::NoLog) && !behindDialogs && !choiceIsTask) {
        if (stands()) {  // here goesOnUnheld makes no difference (0x1401d45a6)
            openLog();
            return true;
        }
        if (!menuAsked()) {
            asked.log = static_cast<uint8_t>((engine_.input->pointers.flicksDown() ? 1 : 0) + 1);
            script.setRunMode(RunMarks::kFinish);
        }
    }

    // ---- quick load
    if ((!quickLoadPressed() && asked.quickLoad == 0) || behindDialogs) return false;
    // CARTAGRA.exe refuses here without a notice.
    if (rules_.menusByVariables && script.variable(kVarNoQuickSave) != 0) return false;
    FixedText refusal = FixedText::QuickLoadForbidden;
    if (!engine_.saveLoad().startedWithParents() && !tasks.anyTask(TaskRule::NoMenus) && script.variable(kVarNoQuickSave) == 0 &&
        script.variable(kVarNoQuickSaveQuietly) == 0 && !choiceIsTask) {
        const int found = engine_.saveDataMan().quickLoad();  // 0x14121f060
        if (found == 1) {
            if (stands() || unheld) {
                engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
                asked.quickLoad = 0;
            } else if (!menuAsked()) {
                asked.quickLoad = 1;
                script.setRunMode(RunMarks::kFinish);
            }
            return true;
        }
        refusal = found == 2 ? FixedText::QuickSaveBroken : FixedText::NoQuickSave;
    } else if (script.variable(kVarNoQuickSaveQuietly) != 0) {
        return true;
    }
    Dialog& dialog = engine_.dialog();
    dialog.ask(Dialog::kButton, dialog.fixedText(refusal), -1, 0);
    dialog.shade = Dialog::kMenuShade;  // 0x1410bac04
    return true;
}

}  // namespace nyan::luca
