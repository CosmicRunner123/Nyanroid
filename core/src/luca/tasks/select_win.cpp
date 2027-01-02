#include "nyan/luca/tasks/select_win.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_buttons.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/stage.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

namespace {

constexpr int kFadeFrames = 20;        // the choices come in so many frames; at once while a state is put back
constexpr int kLockedAlpha = 0x50;     // an item that can't be chosen
constexpr int kMouseShift = 0x10;      // where the mouse is put on an item: so far right of the middle of text and item
constexpr int kItemDelay = 3;          // from the second item on each comes so many frames after the one before
constexpr int kDecideSound = 4, kRefusedSound = 5;  // of the system's sounds
constexpr float kSwipeBack = 100.0f;   // pixels: 0x1404a57c0, and -100.0 at 0x1404a5a28
constexpr double kAutoChoosesAfter = 15000.0;  // milliseconds: 0x1404a56b0
constexpr int kNarrowBar = 0x28c, kMediumBar = 0x2cf, kWideBar = 0x370;  // of a choice
constexpr int kBarEnd = 0x40;          // the right end of its picture
constexpr uint64_t kKeepSkipKeys = 0x458;         // pressed, they leave skip mode as it is
constexpr uint64_t kTakingKeys = 0x100000009458;  // held, they keep the auto mode from choosing

// The script's variables that are asked for here.
constexpr int32_t kVarAutoChooses = 24002;
constexpr EngineVar kVarNothingBack{26008};

constexpr float kSkipSpeed = 5.0f;     // the fade's steps while the texts are skipped
constexpr int kTopOrder = 1000;        // the item under the cursor is drawn last

constexpr char16_t kOpen = u'[', kClose = u']', kComma = u',';
constexpr std::u16string_view kNextItem = u"$d";  // 0x1404846bc

char16_t folded(char16_t c) { return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 0x20) : c; }

// The place of "$d" from `from` on, without regard to case; the text's end if there is none (Kanon.exe 0x1400bf0b0 and the
// test that follows it in 0x140215b20).
size_t findNext(std::u16string_view text, size_t from) {
    for (size_t i = from; i + kNextItem.size() <= text.size(); ++i) {
        if (folded(text[i]) == kNextItem[0] && folded(text[i + 1]) == kNextItem[1]) return i;
    }
    return text.size();
}

size_t findChar(std::u16string_view text, size_t from, char16_t c) {
    size_t i = from;
    while (i < text.size() && folded(text[i]) != c) ++i;
    return i;
}

// A tag's letter behind "$", without regard to case.
bool tagAt(std::u16string_view text, size_t at, char16_t letter) {
    return at + 1 < text.size() && text[at] == u'$' && folded(text[at + 1]) == letter;
}

}  // namespace

// Kanon.exe 0x140216f80. Proven against the exe's function on UTF-16 texts (private/tests/luca/select_win_exe.cpp).
int splitChoice(std::array<std::u16string, 16>& items, std::u16string_view text,
                const std::function<int32_t(std::u16string_view)>& evaluate, bool leaveOut) {
    const size_t end = text.size();
    size_t at = 0, mark = 0;  // `mark`: where the last condition began; the last piece has to lie behind it
    int count = 0;
    bool out = false;
    const auto add = [&](size_t from, size_t to) {
        // (The exe doesn't look whether "$d" goes beyond the sixteen strings.)
        if (!out && count < static_cast<int>(items.size())) items[static_cast<size_t>(count)] += text.substr(from, to - from);
    };
    if (text.empty()) return 0;
    while (at < end) {
        out = false;
        if (text[at] == kOpen) {
            mark = ++at;
            at = findChar(text, at, kComma);
            if (mark < at) out = evaluate(text.substr(mark, at - mark)) == 0 && leaveOut;
            if (at < end) ++at;
            at = findChar(text, at, kClose);
            if (at < end) ++at;
        }
        size_t from = at;
        for (bool sameItem = true; sameItem;) {
            while (at < end && text[at] != u'$' && text[at] >= 0x20) ++at;
            if (at >= end) break;
            if (tagAt(text, at, u'd')) {
                add(from, at);
                if (!out) ++count;
                from = at += 2;
                sameItem = false;
            } else if (tagAt(text, at, u's')) {
                // "$S" and its number go.
                add(from, at);
                at += 2;
                size_t digit = at;
                if (digit < end && (text[digit] == u'-' || text[digit] == u'+')) ++digit;
                const auto isDigit = [&](size_t i) { return i < end && text[i] >= u'0' && text[i] <= u'9'; };
                if (isDigit(digit)) {
                    while (isDigit(digit)) ++digit;
                    at = digit;
                }
                from = at;
            } else if (tagAt(text, at, u'[')) {
                add(from, at);
                at += 2;
                from = at;
            } else if (tagAt(text, at, u'/')) {
                // The reading of "$[word$/reading$]" goes.
                add(from, at);
                while (at < end && !tagAt(text, at, u']')) ++at;
                if (at >= end) fail("Luca System: a choice's reading has no end");  // the exe never comes back from there
                at += 2;
                from = at;
            } else if (text[at] == u'\r' || text[at] == u'\n') {
                const char16_t other = text[at] == u'\r' ? u'\n' : u'\r';
                add(from, at);
                if (!out && count == 15) return 15;
                if (!out) ++count;
                ++at;
                if (at < end && text[at] == other) ++at;
                from = at;
                sameItem = false;
            } else {
                ++at;
            }
        }
        if (at >= end) {
            if (mark < end && !out) {
                add(from, end);  // empty behind a "$d" or a line break that ended the text; it counts all the same
                ++count;
            }
        }
    }
    return count;
}

// What slot 11 sets, each game its own.
SelectWinRules selectWinRulesFor(LucaGame game) {
    SelectWinRules rules;
    switch (game) {
    case LucaGame::Kanon: rules.barPicture = 0xfb2d, rules.readBackColour = 0x80000000; break;
    case LucaGame::Air: rules.barPicture = 0xfb2e; break;
    case LucaGame::Harmonia:
    case LucaGame::SnowGlobe:
    case LucaGame::KousaiToshi: {
        // Drawn boxes as in LUNARiA.exe: HarmoniaFHD.exe 0x140353a70, planetarian_SnowGlobe.exe 0x140372c40, KOUSAI_TOSHI.exe
        // 0x1403ce080. Left out: slot 11 opens a picture that nothing draws (0x140353730, 0x140372900, 0x1403cdd30).
        const bool planet = game == LucaGame::SnowGlobe, kousai = game == LucaGame::KousaiToshi;
        rules.look = SelectWinRules::Look::Frames;
        rules.slidesIn = false;
        rules.readTextsOff = 1;
        rules.mouseFollows = 1;
        rules.questionEndsSkipMode = false;
        const int size = planet ? 30 : kousai ? 52 : 44;
        rules.textSize.fill(size);
        rules.frameRadius = size;
        // HarmoniaFHD.exe 0x14020eea0, planetarian_SnowGlobe.exe 0x1402234c3, KOUSAI_TOSHI.exe in 0x140252c20
        rules.itemWidth = planet ? 0x500 : 0x540, rules.itemHeight = kousai ? 0x6e : 0x60;
        rules.itemStep = planet ? 0x62 : kousai ? 0xac : 0x94;
        rules.bottomPlace = planet ? 0x28b : 0x3d0;             // 0x14020dc30, 0x140221f00, 0x140252710
        rules.placedForMouse = game != LucaGame::Harmonia;      // 0x14020aff0, 0x14020dc30
        rules.mouseBelowText = game != LucaGame::Harmonia;      // 0x14021f3b6, 0x14024f439
        rules.skipMode = SelectWinRules::SkipMode::NotHere;
        if (kousai) {
            rules.skipMode = SelectWinRules::SkipMode::OnlyEnds;
            rules.systemMenuVariable = EngineVar{26043};
            rules.autoLooksOn = true;       // in 0x14024f1f0
            rules.goOnNeedsUsable = true;   // the same
            rules.countsFastRewind = true;  // the same
        }
        break;
    }
    case LucaGame::Lunaria:
        rules.barName = 0x14049f418;  // opened, but its items are drawn without it
        rules.textSize = {44, 44, 44};
        rules.look = SelectWinRules::Look::Frames;
        rules.slidesIn = false;
        rules.itemWidth = 0x480, rules.itemHeight = 0x60;  // LUNARiA.exe 0x140212be1
        rules.readTextsOff = 1;
        rules.mouseFollows = 1;
        rules.placedForMouse = false;
        rules.itemStep = 0x94;
        rules.bottomPlace = 0x3d0;
        rules.skipMode = SelectWinRules::SkipMode::NotHere;
        rules.questionEndsSkipMode = false;
        break;
    case LucaGame::Cartagra:
        rules.barName = 0x140508a40;
        rules.textSize = {44, 44, 44};
        rules.look = SelectWinRules::Look::Strip;
        rules.systemMenuVariable = EngineVar{26043};
        rules.autoLooksOn = true;
        rules.startKeepsFastestSkip = true;
        rules.countsFastRewind = true;
        rules.mouseFollows = 1;
        rules.mouseBelowText = true;
        rules.slidesIn = false;
        rules.itemWidth = 0x438, rules.itemHeight = 0x7a;  // CARTAGRA.exe 0x14027c092
        rules.itemStep = 0xa0;
        rules.skipMode = SelectWinRules::SkipMode::ReadAnswer;
        rules.questionEndsSkipMode = false;
        rules.goOnNeedsUsable = true;
        rules.autoBeginsFastestSkip = true;
        rules.bottomPlace = 0x3d0;
        break;
    default:
        // Their slot 11 is encrypted: not checked in LOOPERS.exe, not checked in SummerPocketsRB.exe. guess: the sizes are LUNARiA.exe's
        // and CARTAGRA.exe's, and so is the rest; so is LOOPERS.exe's look, for which it has no picture.
        rules.look = SelectWinRules::Look::Frames;
        rules.slidesIn = false;
        rules.itemWidth = 0x480, rules.itemHeight = 0x60;
        rules.itemStep = 0x94;
        rules.bottomPlace = 0x3d0;
        rules.textSize = {44, 44, 44};
        rules.readTextsOff = game == LucaGame::Loopers ? 1 : 0;  // guess, as in text_sample.cpp
        // guess: LUNARiA.exe's and CARTAGRA.exe's, as their script rules.
        rules.mouseFollows = 1;
        rules.skipMode = game == LucaGame::Loopers ? SelectWinRules::SkipMode::NotHere : SelectWinRules::SkipMode::ReadAnswer;
        rules.questionEndsSkipMode = false;
        // Data: slot 3, which begins with the mouse in the others, is 317 bytes long in Kanon.exe, AIR.exe, CARTAGRA.exe and SummerPocketsRB.exe
        // (0x140260a70), 190 in LUNARiA.exe, 129 in LOOPERS.exe (0x1401c2360): too short for it.
        rules.placedForMouse = game != LucaGame::Loopers;
        if (game == LucaGame::SummerPocketsRB) {
            rules.look = SelectWinRules::Look::Plate;
            rules.barPicture = 64311;  // Data: it bears the name that Kanon.exe's and CARTAGRA.exe's pictures for this have
            rules.itemHeight = 0x6f;   // Data: half the picture's height
        }
        break;
    }
    return rules;
}

// Kanon.exe 0x140211c80, CARTAGRA.exe 0x140276f90. The sizes and colours it sets are written over by init() in every game.
SelectWin::SelectWin(Engine& engine)
    : Task(*engine.tasks), engine_(engine), rules_(selectWinRulesFor(engine.game)), list_(engine), bar_(engine), pictures_(engine) {
    rule(TaskRule::Selection) = true;      // +0xda7, which MAIN sets again
    rule(TaskRule::KeepsAutoMode) = true;  // +0xdb8
    // CARTAGRA.exe 0x140277195, KOUSAI_TOSHI.exe 0x1416ccd1f.
    if (engine.game == LucaGame::Cartagra || engine.game == LucaGame::KousaiToshi) skippingGoesOn = true;
    textSize = {35, 35, 35};
    textSpacing = {1, 0, 1};
    ink = {0xffffffff, 0, 0xff000000};
    readInk = {0xff00ffff, 0, 0xff000000};
    lockedInk = {0xff808080, 0, 0xff000000};
    alpha_.skips = true;
    bySelect_ = true;
}

// Slot 11, the game's own. Kanon.exe 0x140368c40, CARTAGRA.exe 0x1403cf7e0, LUNARiA.exe 0x140369730, AIR.exe 0x1403632d0.
// Left out, because nothing reads them: Kanon.exe's second picture (0xfb2e at +0x4f80), and in it and AIR.exe the nine cells at
// 0x14170ace0 and the numbers 0, 10, 20, 10 at +0x72b8.
void SelectWin::init() {
    int picture = rules_.barPicture;
    if (rules_.barName != 0) {
        // LUNARiA.exe 0x140102030, CARTAGRA.exe 0x140160c60: by a name that the exe holds.
        if (!identifyExe(*engine_.exe).knownBuild) fail("Luca System: this build of the exe is not known, the choices' picture can't be found");
        const std::optional<int> id = engine_.files->find(FileKind::Images, engine_.exe->string(rules_.barName));
        if (id) picture = *id;
    }
    if (picture != 0) bar_.open(picture, false);
    textSize = rules_.textSize;
    textSpacing = {1, 0, 1};
    textLineSpacing = textSpaceWidth = {};
    ink = {0xffffffff, 2, 0xe1000000};
    lockedInk = {0xff505050, 0, 0xff000000};
}

bool SelectWin::restoring() {
    const Script& script = engine_.script();
    return script.fromSave || script.restoring;  // 0x1414db449, 0x1414dffcd
}

// Kanon.exe 0x1401cd100.
bool SelectWin::notChoosing() {
    const bool started = startedWithParents();
    if (!(started && usesPhases && phase() == Phase::Open)) {
        if (!started) return true;
        if (usesPhases && phase() != Phase::Run) return true;
    }
    if ((started || asked_ == 0 || selected_ < 0) && !holdsJumpEnd) return false;
    return true;
}

// Slot 85. Kanon.exe 0x140215b00.
bool SelectWin::clearItems() {
    list_.clearPages();
    return true;
}

// Slot 83. Kanon.exe 0x140215a00.
bool SelectWin::open() {
    start();
    if ((alpha_.state != Fader<int>::Rising || alpha_.delay == 0.0f) && alpha_.state != Fader<int>::Off) alpha_.switchOff();
    alpha_.put(255);
    alpha_.rise(restoring() ? 0 : kFadeFrames);
    return true;
}

// Kanon.exe 0x140215b20 (5201 bytes), LUNARiA.exe 0x140211d80, AIR.exe 0x14021aa70, CARTAGRA.exe 0x14027b070.
// The exe walks the three languages' texts with iterators
// that read UTF-8 or UTF-16 as the string says; here they are UTF-16 already. Read in the decompiled code, not run against
// the exe's function.
bool SelectWin::setup(int32_t variable, int32_t number, int32_t firstText, const std::array<std::u16string, kMostLanguages>& texts) {
    // The task that new parts belong to is this one for the time of the call (0x140633c58): the script's task calls it, and the
    // list listens to the keys and the mouse only while the task it belongs to is in front.
    struct AsCurrent {
        TaskList& tasks;
        FiberTask* const before = tasks.current();
        ~AsCurrent() { tasks.setCurrent(before); }
    } const asCurrent{*engine_.tasks};
    engine_.tasks->setCurrent(this);
    clearItems();
    ItemSelect::Page& page = list_.addPage();
    bySelect_ = true;
    texts_ = texts;
    Script& script = engine_.script();
    std::array<size_t, kMostLanguages> at{};
    int32_t item = 0;
    int y = 0;
    while (at[0] < texts_[0].size()) {
        bool usable = true;
        std::array<std::u16string_view, kMostLanguages> pieces;
        for (size_t language = 0; language < static_cast<size_t>(languageCount(engine_.game)); ++language) {
            const std::u16string_view text = texts_[language];
            size_t& cur = at[language];
            bool hidden = false;
            if (cur < text.size() && folded(text[cur]) == kOpen) {
                ++cur;
                if (language == 0) {
                    // "[show,lock]": only the first language's conditions count.
                    size_t mark = cur;
                    cur = findChar(text, cur, kComma);
                    if (mark < cur && script.context().evaluate(text.substr(mark, cur - mark)) == 0) {
                        cur = findNext(text, cur);
                        if (cur < text.size()) cur += kNextItem.size();
                        hidden = true;
                    } else {
                        if (cur < text.size()) ++cur;
                        mark = cur;
                        cur = findChar(text, cur, kClose);
                        if (mark < cur) usable = script.context().evaluate(text.substr(mark, cur - mark)) == 0;
                    }
                } else {
                    cur = findChar(text, cur, kClose);
                }
                if (!hidden && cur < text.size()) ++cur;
            }
            if (hidden) continue;  // the first language's piece stays empty: no item
            const size_t mark = cur;
            cur = findNext(text, cur);
            pieces[language] = text.substr(mark, cur - mark);
            if (cur < text.size()) cur += kNextItem.size();
        }
        if (!pieces[0].empty()) {
            ItemSelect::Caption caption;
            for (size_t language = 0; language < static_cast<size_t>(languageCount(engine_.game)); ++language) {
                caption.text[language] = std::u16string(pieces[language]);
                caption.utf16[language] = true;
            }
            caption.size = textSize, caption.spacing = textSpacing;
            caption.lineSpacing = textLineSpacing, caption.spaceWidth = textSpaceWidth;
            caption.colour = ink.colour, caption.style = ink.style, caption.backColour = ink.backColour;
            caption.font = &script.context();  // the main context: its variables fill the text's tags
            // Kanon.exe 0x1400622b0: an item without pictures at (0, y) with this text.
            ItemSelect::Item& made = page.add(0, static_cast<int16_t>(y), nullptr, {0, 0, static_cast<int16_t>(rules_.itemWidth), static_cast<int16_t>(rules_.itemHeight)});
            made.caption = caption;
            made.alpha.put(255);
            made.greyAlpha.put(kLockedAlpha);
            made.onPrepareDraw = [this](ItemSelect::Item& it, ItemSelect::Cursor&) { inkFor(it); };
            made.draw = [this](ItemSelect::Item& it, ItemSelect::Cursor& cursor) { drawItem(it, cursor); };
            made.usable = usable;
            made.choice.value = item;
            made.choice.value2 = firstText + item;
            y += rules_.itemStep;
        }
        ++item;
    }
    const ItemSelect::Box box = page.bounds();
    width_ = box.w;
    height_ = box.h;
    variable_ = variable;
    number_ = number;
    firstText_ = firstText;
    open();
    // (+0x6df0, 8 bytes, = 0.)
    return true;
}

// Kanon.exe 0x14017e990.
void SelectWin::select(int32_t answer) {
    if (list_.pageCount() == 0) return;
    ItemSelect::Page& page = list_.currentPage();
    for (ItemSelect::Item& item : page.items) {
        if (item.choice.value != answer - engine_.style->firstChoiceNumber) continue;
        list_.setCursor(item.index);
        return;
    }
}

// Kanon.exe 0x140218470: the item under the cursor is the answer for now, so that reading ahead finds the right files.
void SelectWin::noteSelected() {
    Script& script = engine_.script();
    selected_ = list_.item().choice.value;
    script.context().choice.item = list_.item().choice.value;
    script.setVariable(variable_, engine_.style->firstChoiceNumber + script.context().choice.item);
}

// Kanon.exe 0x1402185d0 (the lambda of 0x140215b20).
void SelectWin::inkFor(ItemSelect::Item& item) {
    const Ink* chosen = &ink;
    if (item.hidden || !item.usable) {
        chosen = &lockedInk;
    } else if (engine_.options->readTexts != rules_.readTextsOff) {
        if (mainTextRead(engine_.script().context(), item.choice.value2)) chosen = &readInk;
    }
    item.caption.colour = chosen->colour;
    item.caption.style = chosen->style;
    item.caption.backColour = chosen->backColour;
}

// An item comes from the top of the page to its place in so many frames, `delay` frames later. Kanon.exe 0x140368ae0.
void SelectWin::itemComes(ItemSelect::Item& item, int x, int y, int frames, int delay) {
    if (frames == 0) {
        item.placeX.put(static_cast<float>(x));
        item.placeY.put(static_cast<float>(y));
        return;
    }
    item.placeX.glide(static_cast<float>(x), frames, 0);
    item.placeY.glide(static_cast<float>(y), frames, 0);
    if (delay == 0) return;
    if (item.placeX.busy()) item.placeX.delay = static_cast<float>(delay);
    if (item.placeY.busy()) item.placeY.delay = static_cast<float>(delay);
}

// An item goes to the place of the chosen one and fades out; that one stays, above all others. Kanon.exe 0x140368fb0.
void SelectWin::itemGoes(ItemSelect::Item& item) {
    ItemSelect::Item& chosen = list_.item();
    if (item.index == chosen.index) {
        item.reserved2a4 = kTopOrder;
        return;
    }
    item.reserved2a4 = item.index;
    item.alpha.glide(0, kFadeFrames, 0);
    item.greyAlpha.glide(0, kFadeFrames, 0);
    const int x = static_cast<int>(item.placeX.now(engine_));  // the exe keeps its own x, not the chosen one's
    item.placeY.now(engine_);
    chosen.placeX.now(engine_);
    const int y = static_cast<int>(chosen.placeY.now(engine_));
    item.placeX.glide(static_cast<float>(x), kFadeFrames, 0);
    item.placeY.glide(static_cast<float>(y), kFadeFrames, 0);
}

// How wide the bars are, for the longest text of the page: a table by letters in Japanese, measured in English, always the
// narrowest in Chinese. In Kanon.exe 0x1403690d0.
int SelectWin::barWidth() {
    int width = kNarrowBar;
    const auto textOf = [](const ItemSelect::Item& item, int language) -> const std::u16string& {
        return item.caption.text[static_cast<size_t>(languageWithText(item.caption.text, language))];  // 0x14017d190
    };
    if (engine_.language == Language::Japanese) {
        // The exe counts as if the text were UTF-8, but the script's texts are UTF-16: a kana counts as two, and a pair of bytes
        // that looks like the beginning of three as one.
        int longest = 0;
        for (const ItemSelect::Item& item : list_.currentPage().items) {
            const std::u16string& text = textOf(item, 0);
            const bool wide = item.caption.utf16[static_cast<size_t>(languageWithText(item.caption.text, 0))];
            longest = std::max(longest, choiceLetters(text, wide));
        }
        if (longest > 13) width = longest < 20 ? kMediumBar : kWideBar;
    } else if (engine_.language == Language::English) {
        const int size = textSize[1];
        for (const ItemSelect::Item& item : list_.currentPage().items) {
            const TextFont* font = engine_.fonts->find(size);
            const int text = font ? engine_.fonts->width(*font, static_cast<float>(size), textOf(item, 1)) : 0;
            width = std::max(width, text + size * 6);
        }
    }
    return width;
}

int choiceLetters(std::u16string_view text, bool utf16) {
    std::string bytes;
    if (utf16) {
        for (const char16_t c : text) bytes.push_back(static_cast<char>(c & 0xff)), bytes.push_back(static_cast<char>(c >> 8));
    } else {
        bytes = utf16ToUtf8(text);
    }
    int letters = 0;
    for (size_t at = 0; at < bytes.size(); ++letters) {
        const uint8_t c = static_cast<uint8_t>(bytes[at++]);
        if (c < 0x80) continue;
        ++at;
        if (static_cast<int8_t>(static_cast<uint8_t>((c & 0xf0) + 0x20)) >= 0) ++at;
    }
    return letters;
}

// Kanon.exe 0x1403690d0, AIR.exe 0x140363970, LUNARiA.exe 0x140369a70, CARTAGRA.exe 0x1403cfb30: what stands behind the text, and
// the text.
void SelectWin::drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    ItemSelect::Page& page = *item.page;
    int alpha = (item.usable ? item.alpha : item.greyAlpha).now(engine_) * page.drawnAlpha / 0xff;
    if (list_.rules().pageHasStrength) alpha = page.strength.now(engine_) * alpha / 0xff;  // CARTAGRA.exe 0x1400b4b90
    const float bars = rules_.look == SelectWinRules::Look::Bars ? static_cast<float>(barWidth()) : 0.0f;
    const bool leftOut = leaveOutTop(item, bars);
    switch (rules_.look) {
    case SelectWinRules::Look::Bars: drawBars(item, cursor, alpha); break;
    case SelectWinRules::Look::Frames: drawFrames(item, cursor, alpha); break;
    case SelectWinRules::Look::Strip: drawStrip(item, cursor, alpha); break;
    case SelectWinRules::Look::Plate: drawPlate(item, cursor, alpha); break;
    }
    list_.drawItemText(item);  // 0x1400620c0
    if (leftOut) engine_.canvas->clipShape(0, 0, 0, 0, 0);
}

bool SelectWin::leaveOutTop(ItemSelect::Item& item, float barWidth) {
    const ItemSelect::Item* top = &item;
    for (const ItemSelect::Item& other : list_.currentPage().items) {
        if (other.reserved2a4 >= top->reserved2a4) top = &other;
    }
    const bool moves = item.placeX.moving(engine_) || item.placeY.moving(engine_);  // 0x140079540
    if (!moves || item.index == top->index) return false;
    Canvas& canvas = *engine_.canvas;
    const float y = static_cast<float>(static_cast<int>(top->y));
    const float x = static_cast<float>(static_cast<int>(item.x));
    const float w = static_cast<float>(static_cast<int>(item.width)), h = static_cast<float>(static_cast<int>(item.height));
    canvas.setDepth(1);
    canvas.moveBaseZ(-1.0f);
    canvas.fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0u, 1);
    canvas.moveBaseZ(-9.0f);
    switch (rules_.look) {
    case SelectWinRules::Look::Bars:
        engine_.parts->ball(32, static_cast<float>((width - static_cast<int>(barWidth)) / 2), y + 4.0f, barWidth, 64.0f, 0);
        break;
    case SelectWinRules::Look::Frames: engine_.parts->ball(rules_.frameRadius, x, y, w, h, 0); break;
    case SelectWinRules::Look::Strip: engine_.parts->ball(16, x + 14.0f, y + 8.0f, w - 28.0f, h - 16.0f, 0); break;
    case SelectWinRules::Look::Plate: break;  // (its items don't slide in)
    }
    canvas.moveBaseZ(2.0f);
    canvas.setDepth(3);
    return true;
}

// A bar cut from two ends of one picture (its rows: plain, under the cursor, the glow over that).
void SelectWin::drawBars(ItemSelect::Item& item, ItemSelect::Cursor& cursor, int alpha) {
    const int y = static_cast<int>(item.y);
    ImageRef left(engine_), right(engine_);
    left.refer(bar_);
    right.refer(bar_);
    const int row = left.ownHeight / 3;
    const int w = barWidth();
    const int x = (width - w) / 2;
    item.circle = {};
    item.touchX = static_cast<float>(x - 8), item.touchY = 0.0f;
    item.touchW = static_cast<float>(w + 0x10), item.touchH = 74.0f;

    const float rowHeight = static_cast<float>(row), cut = static_cast<float>(w - kBarEnd), end = static_cast<float>(width - kBarEnd);
    const auto bar = [&](float from, int withAlpha) {
        left.setSource(0.0f, from, cut, rowHeight);
        left.setPlace(x, y);
        left.drawPlain(withAlpha);
        // The right end is asked for as wide as the left part; the picture ends after 64 pixels.
        right.setSource(end, from, cut, rowHeight);
        right.setPlace(x + w - kBarEnd, y);
        right.drawPlain(withAlpha);
    };
    if (item.index == cursor.item) {
        bar(rowHeight, alpha);
        bar(static_cast<float>(row * 2), list_.glow(cursor) * alpha / 0xff);
    } else {
        bar(0.0f, alpha);
    }
}

// A dark box with a light edge; under the cursor three glowing layers are added.
void SelectWin::drawFrames(ItemSelect::Item& item, ItemSelect::Cursor& cursor, int alpha) {
    const float x = static_cast<float>(static_cast<int>(item.x)), y = static_cast<float>(static_cast<int>(item.y));
    const float w = static_cast<float>(static_cast<int>(item.width)), h = static_cast<float>(static_cast<int>(item.height));
    const auto box = [&](int mode, int style, int strength, uint32_t colour) {
        const uint32_t a = static_cast<uint32_t>(std::min(strength, 0xff)) << 24;
        engine_.parts->frameWithMode(mode, rules_.frameRadius, x, y, w, h, style, a | colour);
    };
    box(kModeNormal, 1, alpha * 0xeb / 0xff, 0x4b3c34);
    box(kModeNormal, 6, alpha, 0xebebeb);
    if (item.index != cursor.item) return;
    const int glow = list_.glow(cursor) * alpha / 0xff;
    box(kModeAdd, 1, glow * 30 / 100, 0xc4a088);
    box(kModeAdd, 7, glow * 20 / 100, 0xffebe1);
    box(kModeAdd, 8, glow * 40 / 100, 0xffebe1);
}

// guess, as LUNARiA.exe draws the choices of its dialogs (0x1402f3ea0) from a picture of the same form.
void SelectWin::drawPlate(ItemSelect::Item& item, ItemSelect::Cursor& cursor, int alpha) {
    const int row = bar_.canvasHeight() / 2;
    const auto draw = [&](int from, int withAlpha) {
        bar_.drawStrip(withAlpha, 0.0f, static_cast<float>(static_cast<int>(item.y)), 0.0f, static_cast<float>(from), width, row);
    };
    draw(0, alpha);
    if (item.index == cursor.item) draw(row, list_.glow(cursor) * alpha / 0xff);
}

// One picture without its outer 100 pixels; its rows are those of drawBars(), the glow is added.
void SelectWin::drawStrip(ItemSelect::Item& item, ItemSelect::Cursor& cursor, int alpha) {
    const float w = static_cast<float>(bar_.ownWidth - 200);
    const int row = bar_.ownHeight / 3;
    const float rowHeight = static_cast<float>(row);
    bar_.setPlace(static_cast<int>(item.x), static_cast<int>(item.y) + 2);
    if (item.index != cursor.item) {
        bar_.setSource(100.0f, 0.0f, w, rowHeight);
        bar_.drawPlain(alpha);
        return;
    }
    bar_.setSource(100.0f, rowHeight, w, rowHeight);
    bar_.drawPlain(alpha);
    bar_.setSource(100.0f, static_cast<float>(row * 2), w, rowHeight);
    bar_.params.mode = kModeAdd;  // +0x10dc
    bar_.drawPlain(list_.glow(cursor) * alpha / 0xff);
    bar_.params.mode = kModeNormal;
}

// In the middle of the screen, or with its lower edge at a fixed height (Options::choicePlace).
void SelectWin::placePage(ItemSelect::Page& page) {
    page.layout.x = (width - width_) / 2;
    page.layout.y = engine_.options->choicePlace == 0 ? (height - height_) / 2 : rules_.bottomPlace - height_;
}

// Kanon.exe 0x140062530.
void SelectWin::restartGlow() {
    if (ItemSelect::Page* page = list_.pageAt(list_.page)) page->cursor.since = engine_.clock->counter() + static_cast<double>(list_.glowLead);
}

// Slot 3. Kanon.exe 0x140215670.
void SelectWin::prepareDraw() {
    if (list_.pageCount() == 0) return;  // the exe has an empty page for this case
    if (rules_.placedForMouse && mode_ == 2 && engine_.input->device == Device::Mouse && engine_.options->snapPointer != 0) {
        ItemSelect::Page& page = list_.currentPage();
        if (!page.items.empty()) {
            const int at = page.cursor.item < 0 ? ~page.cursor.item : page.cursor.item;
            const ItemSelect::Item& item = page.items[static_cast<size_t>(at)];
            if (static_cast<int>(item.seenX) == static_cast<int>(item.x) && static_cast<int>(item.seenY) == static_cast<int>(item.y)) {
                page.putMouseOnCursor(false);
            }
        }
    }
    ItemSelect::Page& page = list_.currentPage();
    placePage(page);
    page.place();
    // The colour for what was chosen before: the player's choice among the style's twenty (set 0x140514d9c, which is 0).
    int choice = engine_.options->readColour < 20 ? engine_.options->readColour : 0;
    if (choice < 0) choice = 0;
    readInk.colour = engine_.style->readColor(choice, 0);
    readInk.style = 2;
    readInk.backColour = rules_.readBackColour;
}

// Slot 14. Kanon.exe 0x1402120a0.
void SelectWin::onStart() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    alpha_.skips = false;
    alpha_.put(255);
    alpha_.rise(restoring() ? 0 : kFadeFrames);
    if (restoring() && list_.pageCount() != 0) {
        for (ItemSelect::Item& item : list_.currentPage().items) {
            // Kanon.exe 0x1400765d0: where it slides to, it is at once.
            if (item.placeX.busy()) item.placeX.finishNow(engine_);
            if (item.placeY.busy()) item.placeY.finishNow(engine_);
        }
    }
    drawn_ = false;
    if (script.marks.runMode == RunMarks::kNextWhole) script.noteRunModeOver();
    // 0x141074f30; CARTAGRA.exe 0x141179ce8 and 0x141179ce0, LUNARiA.exe and AIR.exe the same two. (Kanon.exe has no second key.)
    input.keys.used |= (input.keys.of(Action::RewindSwitch) | input.keys.of(Action::FastestRewindWhileHeld)) & input.keys.held;
    script.marks.choicesBegin(rules_.startKeepsFastestSkip);
    Pointer& first = input.pointers[0];
    if (first.down || first.tap || first.flick.x != 0.0f || first.flick.y != 0.0f) first.used = true;
    asked_ = 0;
    flag6e0d_ = false;
    holdsJumpEnd = false;
    engine_.logVoice().setReadingTime(engine_.options->baseWait * 15);  // 0x140593b28
    if (whenStarted) whenStarted();
    selected_ = -1;
}

// Slot 18. Kanon.exe 0x1402157b0: step 5.
void SelectWin::draw(DrawStep step) {
    if (step != DrawStep::Message || !drawn_ || engine_.images->framesStandStill) return;
    if (engine_.screen().evScrollStarted()) {
        restartGlow();
        return;
    }
    alpha_.stepsWhenAsked = false;
    alpha_.stepsWhenRead = false;
    if (alpha_.step(engine_.motion, engine_.motionRules, restoring() ? 1 : 0) != 0) {
        if (alpha_.busy()) restartGlow();
        const int alpha = alpha_.value();
        if (drawUnder) drawUnder(alpha);
        list_.draw(alpha_.value());
        if (drawOver) drawOver(alpha);
    }
    engine_.canvas->setDepth(1);
}

// Slot 25. Kanon.exe 0x140215930.
void SelectWin::onEnd() {
    clearItems();
    takesInput = false;
    engine_.tasks->findActive();
    if ((alpha_.state != Fader<int>::Rising || alpha_.delay == 0.0f) && alpha_.state != Fader<int>::Off) alpha_.switchOff();
    variable_ = 0;
    pictures_.unlink();
    if (!restoring()) engine_.script().lastNumber = engine_.script().lastScript = -1;  // 0x1414dffec, f0
}

// Slot 26. Kanon.exe 0x1402159d0.
void SelectWin::onJump() {
    if (startedWithParents()) end();
}

void SelectWin::resetFields() {
    list_.unlink();
    // (+0x72b0, 12 bytes, = 0.)
}

// Slot 12, up to its loop. Kanon.exe 0x1402122f0 to 0x140212b06.
void SelectWin::begin() {
    Script& script = engine_.script();
    MessageWin& window = engine_.messageWin();
    rule(TaskRule::Selection) = true;
    drawn_ = true;
    list_.waitAfter = list_.waitAfterTouch = 0;  // the list's +0x190, 8 bytes
    // The cursor: without a place for flags on the first item, else on the first one from where it is that can be chosen;
    // if there is none, where it was.
    if (number_ < 0) list_.setCursor(0);
    firstCursor_ = list_.cursorItem();
    for (;;) {
        const ItemSelect::Item& item = list_.item();
        if (!item.hidden && item.usable) break;
        const int count = list_.pageCount() == 0 ? 0 : static_cast<int>(list_.currentPage().items.size());
        if (count - 1 <= list_.item().index) {
            list_.setCursor(firstCursor_);
            break;
        }
        list_.setCursor(list_.item().index + 1);
    }
    ItemSelect::Page& page = list_.currentPage();
    {
        const int at = page.cursor.item < 0 ? ~page.cursor.item : page.cursor.item;
        const ItemSelect::Item& item = page.items[static_cast<size_t>(at)];
        const ItemSelect::Box text = list_.captionBox(item);
        page.mouseFollows = rules_.mouseFollows;
        if (rules_.mouseBelowText) {
            page.mouseX = static_cast<float>(static_cast<int>(item.width) / 2);
            page.mouseY = static_cast<float>(text.y + text.h);
        } else {
            page.mouseX = static_cast<float>((text.w + static_cast<int>(item.width)) / 2 + kMouseShift);
            page.mouseY = std::numeric_limits<float>::quiet_NaN();
        }
    }
    if (rules_.placedForMouse && !page.items.empty() && engine_.options->snapPointer != 0) {
        placePage(page);
        page.place(false);
        page.place(true);
    }
    const int count = static_cast<int>(page.items.size());
    for (ItemSelect::Item& item : page.items) {
        item.reserved2a4 = count - item.index - 1;
        const float x = item.placeX.now(engine_);
        item.placeY.now(engine_);
        item.placeX.now(engine_);
        const float y = item.placeY.now(engine_);
        item.alpha.put(255);
        item.greyAlpha.put(kLockedAlpha);
        if (rules_.slidesIn) {
            item.placeX.put(static_cast<float>(static_cast<int>(x)));
            item.placeY.put(0.0f);
            itemComes(item, static_cast<int>(x), static_cast<int>(y), kFadeFrames, item.index > 0 ? (item.index - 1) * kItemDelay : 0);
        }
        if (item.index == list_.item().index) item.reserved2a4 = kTopOrder;
        if (script.restoringOrLoaded()) {
            if (item.placeX.busy()) item.placeX.finish();
            if (item.placeY.busy()) item.placeY.finish();
        }
    }
    takesInput = true;
    engine_.tasks->findActive();
    if (!bySelect_) {
        if (!window.startedWithParents()) {
            window.textsOff();
            window.prepareText();
        }
        window.textOnShow = false;  // 0x14113c59d
    } else if (script.context().shown.index == 0 && engine_.style->choiceClosesWindow &&
               window.startedWithParents() && (!window.usesPhases || window.phase() == Phase::Run)) {  // 0x14017b680
        window.close(-1, false);  // the second argument: 0 in LUNARiA.exe, AIR.exe and CARTAGRA.exe, not set by Kanon.exe's caller
    }
    window.question = MessageWin::kNoQuestion;
    script.endRestore();
    if (script.jumpedBack) engine_.dialog().end();
    script.jumpedBack = false;
    fadeWaitingSign(engine_.app().waitingSign(), engine_.motionRules);
    noteSelected();
    engine_.script().readAheadAnew();
    mode_ = 1;
    list_.start();
}

// Kanon.exe 0x140214d90 to 0x140214e35 and on to 0x14021517d: the list has decided, the item under the cursor is the answer.
void SelectWin::takeItem() {
    Script& script = engine_.script();
    MessageWin& window = engine_.messageWin();
    Screen& screen = engine_.screen();
    if (screen.opening()) screen.endOpening();  // 0x1401ef7e0
    itemsGo();
    asked_ = 1;
    if (engine_.style->choiceClosesWindow && window.state != MessageWin::kNone) window.close(kFadeFrames, false);
    noteSelected();
    if (whenAnswered) whenAnswered();
    engine_.script().readAheadAnew();
    script.pushUndo();
    script.pushHistory();
    if (whenKept) whenKept();
    lookAhead();
    takesInput = false;
    engine_.tasks->findActive();
}

void SelectWin::playSound(int id) { engine_.sound->system().play({.id = id, .mode = -1}); }

// Kanon.exe 0x140214e3a to 0x14021518a (in slot 12): the auto mode takes the item under the cursor. (The player's own
// decision is takeItem().)
void SelectWin::decide() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    MessageWin& window = engine_.messageWin();
    if (input.keys.isPressed(Action::SkipSwitch)) script.askSkipMode();  // 0x140583b15
    if (rules_.autoBeginsFastestSkip && input.keys.isPressed(Action::FastestSkipSwitch)) script.marks.fastestSkip = true;
    if (input.keys.isPressed(Action::GoOn)) input.hideCursor();                   // 0x1402856c0
    if (input.keys.isPressed(Action::NextWholeMessage)) script.setRunMode(RunMarks::kNextWhole);  // 0x14008bdc0(1)
    playSound(kDecideSound);
    asked_ = 1;
    if (engine_.style->choiceClosesWindow && window.state != MessageWin::kNone) window.close(kFadeFrames, false);  // 0x141119720
    noteSelected();
    if (whenAnswered) whenAnswered();
    script.pushUndo();
    script.pushHistory();
    if (whenKept) whenKept();
    script.lastNumber = script.lastScript = -1;
    script.findNextText();
    script.findBlockEnd();
}

// Kanon.exe 0x14021518a to 0x140215660 (in slot 12): the choices fade out, then the answer is written down and the script
// runs on.
void SelectWin::leave() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    MessageWin& window = engine_.messageWin();
    holdsJumpEnd = true;
    alpha_.fall(engine_.motion.skipping ? 0 : kFadeFrames, 0);
    alpha_.delay = static_cast<float>(kFadeFrames);
    rule(TaskRule::Selection) = false;
    while (window.question != MessageWin::kNoQuestion) Fiber::yield();
    while (!((alpha_.state == Fader<int>::Rising && alpha_.delay != 0.0f) || alpha_.state == Fader<int>::Off)) {
        if (engine_.motion.skipping) alpha_.speed = kSkipSpeed;
        // "The next message whole" while it fades. The exe writes 0x14008bdc0 out here: every task hears of it, and the mark is
        // set unless variable 26013 forbids it.
        if (input.keys.isPressed(Action::NextWholeMessage)) script.setRunMode(RunMarks::kNextWhole);
        Fiber::yield();
    }
    pictures_.unlink();
    drawn_ = false;
    if (variable_ > 0) writeAnswer(false);
    lookAhead();
}

// What comes next is looked for from the script's place on. Three times in slot 12.
void SelectWin::lookAhead() {
    Script& script = engine_.script();
    script.lastNumber = script.lastScript = -1;
    script.look = script.context();  // 0x140180a50
    script.findNextText(script.look, script.nextNumber, script.nextScript);
    script.findBlockEnd();
}

// The answer is written down and the script runs on. Kanon.exe 0x140215259 to 0x1402153a0; `jumping`: 0x140214b00 to
// 0x140214d10, the same but for the message's text, which always goes, and the count of the choice's group, which stays.
void SelectWin::writeAnswer(bool jumping) {
    Script& script = engine_.script();
    noteSelected();
    const ItemSelect::Choice answer = list_.item().choice;
    // Which item was taken at this choice, for the next time (Kanon.exe 0x14015d9a0 on 0x141076b53; the count 0x140507dc8).
    if (number_ >= 0 && answer.value + 1 >= 0) {  // choose() itself keeps to the count
        engine_.systemData().choose(number_, answer.value);
    }
    script.context().endBlock();      // 0x1401a1270
    script.context().choice.id = -1;  // 0x1414d42b8
    if (jumping || engine_.style->choiceClosesWindow) engine_.messageWin().textsOff();
    script.goOn();                    // 0x140201b00
    variable_ = 0;
    // The item's text counts as read (0x14015d9a0 on the script's flags, written out).
    if (number_ >= 0 && answer.value2 >= 0) engine_.scriptMachine().readFlags.mark(script.context().scriptNumber(), answer.value2);
    if (jumping) return;
    // One more choice of its group is made (`_select_count`, which no game has).
    const int32_t place = script.context().choice.number;
    if (place >= 0 && static_cast<size_t>(place) < script.choiceGroupPlaces.size() &&
        static_cast<int8_t>(script.choiceGroupPlaces[static_cast<size_t>(place)]) >= 0) {
        ++script.context().choice.groupCounts[script.choiceGroupPlaces[static_cast<size_t>(place)]];
    }
}

// ---- the loop: Kanon.exe 0x140212b06 to 0x140214e3a ------------------------------------------------------------------

// The choices are gone at once. Kanon.exe 0x1400236f0 with 0 frames; the ways back have it written out.
void SelectWin::switchOff() {
    if ((alpha_.state != Fader<int>::Rising || alpha_.delay == 0.0f) && alpha_.state != Fader<int>::Off) alpha_.switchOff();
}

// Every item goes to where the chosen one stands (Kanon.exe 0x140368fb0 for each).
void SelectWin::itemsGo() {
    for (ItemSelect::Item& item : list_.currentPage().items) itemGoes(item);
}

// What the exe asks of the pointer over a page's items: the first pointer in whole pixels in what reacts of one of them.
bool SelectWin::pointerOnItem() {
    const Input& input = *engine_.input;
    const bool pointing = input.device == Device::Touch || input.device == Device::Mouse;  // 0x141034ba8
    if (!pointing) return false;
    const Point at = input.pointers[0].position;
    MessageWin& window = engine_.messageWin();
    bool on = false;
    if (ItemSelect* const list = window.shownButtons(); list && (window.choiceNext || window.staysOpen)) {
        for (const ItemSelect::Item& item : list->currentPage().items) {
            on = on || pointIn(static_cast<int>(at.x), static_cast<int>(at.y), static_cast<float>(static_cast<int>(item.x)),
                               static_cast<float>(static_cast<int>(item.y)), static_cast<float>(static_cast<int>(item.width)),
                               static_cast<float>(static_cast<int>(item.height)));
        }
    }
    if (list_.pageCount() != 0) {
        for (const ItemSelect::Item& item : list_.currentPage().items) {
            on = on || pointIn(static_cast<int>(at.x), static_cast<int>(at.y), item.touchFrom.x, item.touchFrom.y, item.touchSize.x,
                               item.touchSize.y);
        }
    }
    return on;
}

// Kanon.exe 0x1401de1f0, and written out for the own items: the point moves with what the task draws, the area with the task.
bool SelectWin::pointIn(int px, int py, float left, float top, float w, float h) {
    if (const FiberTask* task = engine_.tasks->current()) {
        const float drawnX = task->drawnX ? task->drawnX->value() : 0.0f, drawnY = task->drawnY ? task->drawnY->value() : 0.0f;
        px = static_cast<int>(static_cast<float>(px) + task->x() + drawnX);
        py = static_cast<int>(static_cast<float>(py) + task->y() + drawnY);
        left += task->x();
        top += task->y();
    }
    const float x = static_cast<float>(px), y = static_cast<float>(py);
    return left <= x && x < w + left && top <= y && y < h + top;
}

// A drag over the message, against the way that skips and longer than 100 pixels, that is no quick movement.
// `sideways`: only if it goes further sideways than up or down. Twice in the loop, once with that test and once without.
bool SelectWin::swipesBack(bool sideways) {
    const Pointers& pointers = engine_.input->pointers;
    if (!pointers.flickOverMessage() || pointers.earlyFlickX() != 0.0f) return false;
    const float x = pointers.dragX();
    if (sideways && !(std::fabs(pointers.dragY()) < std::fabs(x))) return false;
    const int direction = engine_.options->dragReversed;  // 0x140514cf4
    return direction == 0 ? x < -kSwipeBack : direction == 1 && kSwipeBack < x;
}

// One message back by the finger. The caller ends the choosing afterwards.
void SelectWin::goBackBySwipe() {
    Script& script = engine_.script();
    if (script.rewindRequest == 2 || script.marks.swipe == 0) askHistoryAhead();
    script.marks.swipe = -1;
    engine_.messageWin().swipeStepped.restart(engine_.clock->time().milliseconds());
    asked_ = 0;
    switchOff();
    script.goBack(false);
    ++script.marks.swipeStep;
}

// The messages before this one are read ahead from the newest on (0x1414dffd0, d4, d8).
void SelectWin::askHistoryAhead() {
    Script& script = engine_.script();
    script.readsHistoryAhead = true;
    script.historyPlace = script.history.count + 1;
    script.rewindRequest = 3;
}

// The player hides the window to look at the picture. MessageWin::wantsToHide() without the pinch.
// Left out: with the developers' switch 0x140583b0c above 1 the pad's Down takes the first action's place.
bool SelectWin::wantsToHide() {
    const Input& input = *engine_.input;
    const Options& options = *engine_.options;
    if (input.keys.isPressed(Action::HideWindow) || input.keys.isPressed(Action::HideWindowStick) ||
        input.keys.isPressed(Action::HideWindowStick2))
        return true;
    if (options.rightClick == 1 && input.mouse.right.clicked()) return true;
    if (options.wheelButton == 1 && input.mouse.middle.clicked()) return true;
    return options.twoFingers == 0 && (input.pointers.pressed(1) || (input.pointers.down(1) && input.pointers.pressed(0)));
}

void SelectWin::waitWhileOpen(const FiberTask& other) {
    while (other.startedWithParents()) Fiber::yield();
}

// 0x1401e1f20 with its key.
void SelectWin::quickSave() {
    Keys& keys = engine_.input->keys;
    engine_.saveDataMan().quickSave();
    keys.use(keys.held & keys.of(Action::QuickSave));
}

// The keys, buttons and flicks for the system menu, the manual, the log, quick load, the next language and quick save, and the
// auto mode, which takes the item under the cursor after 15 seconds without input. True: it has been taken.
// Kanon.exe 0x1402136f0 to 0x140213d30, one long chain of "if ... else".
bool SelectWin::menus() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    const Options& options = *engine_.options;
    TaskList& tasks = *engine_.tasks;
    const auto noMenus = [&] { return tasks.anyTask(TaskRule::NoMenus) || script.variable(kVarRunsBehindDialogs) != 0; };

    if (wantsToHide()) {
        engine_.screen().evScroll().open(1);
        return false;
    }
    if ((!rules_.systemMenuVariable || script.variable(rules_.systemMenuVariable) == 0) &&
        (keys.isPressed(Action::SystemMenu) || input.pointers.flicksUp() || (options.rightClick == 0 && input.mouse.right.clicked()) ||
         (options.wheelButton == 2 && input.mouse.middle.clicked()))) {
        if (!engine_.systemMenu().startedWithParents() && !noMenus() && menusOff_ == 0) {
            engine_.systemMenu().start();
            waitWhileOpen(engine_.systemMenu());
        }
        return false;
    }
    if (keys.isPressedAlone(Action::ButtonHelp)) {
        input.pointers.use(0);
        playSound(engine_.sound->rules().openSound);
        engine_.stage().openManual();  // slot 8 of 0x1410f1fa0
        if (const Task* manual = engine_.findTask("task::Manual")) waitWhileOpen(*manual);
        return false;
    }
    if ((keys.isPressedAlone(Action::Log) || input.pointers.flicksDown()) && !tasks.anyTask(TaskRule::NoLog) && menusOff_ == 0) {
        asked_ = 0;
        noteSelected();
        const bool withKey = !keys.isPressed(bit(Key::PadY)) && !input.pointers.flicksDown();
        if (engine_.messageLog().open(withKey)) playSound(engine_.sound->rules().openSound);
        input.pointers.use(0);
        waitWhileOpen(engine_.messageLog());
        return false;
    }
    if (keys.isPressedAlone(Action::QuickLoad) || (options.loadKey == 1 && keys.codePressed(Keys::kCodeL))) {
        if (engine_.game == LucaGame::LittleBusters) {  // 0x4c24d0: no variable forbids it
            if (!engine_.saveLoad().startedWithParents() && !tasks.anyTask(TaskRule::NoMenus)) engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
        } else if (!engine_.saveLoad().startedWithParents() && !noMenus() && script.variable(kVarNoQuickSaveQuietly) == 0) {
            if (engine_.saveLoad().startedWithParents() || tasks.anyTask(TaskRule::NoMenus) || script.variable(kVarNoQuickSave) != 0) {
                Dialog& dialog = engine_.dialog();
                dialog.ask(Dialog::kButton, dialog.fixedText(FixedText::QuickLoadForbidden), -1, 0);
                dialog.shade = Dialog::kMenuShade;  // 0x1410bac04
            } else {
                engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);  // slot 7 with 3
            }
        }
        return false;
    }
    if (engine_.languageIndicator().nextLanguage()) return false;
    // 0x100000009458: "go on" and whatever else would take the item itself is not held.
    const bool autoTakes = !keys.isHeld(kTakingKeys) && script.marks.autoMode != 0 && script.variable(kVarAutoChooses) != 0 &&
                           !(script.sinceInput.elapsed(engine_.clock->now()) < kAutoChoosesAfter);
    if (autoTakes) {
        const auto usable = [&] { return !list_.item().hidden && list_.item().usable; };
        if (rules_.autoLooksOn && list_.pageCount() != 0) {  // CARTAGRA.exe 0x140278c56 on
            const int count = static_cast<int>(list_.currentPage().items.size());
            while (!usable()) {
                if (count - 1 <= list_.item().index) {
                    list_.setCursor(firstCursor_);  // where it was when the choice began
                    break;
                }
                list_.setCursor(list_.item().index + 1);
            }
        }
        if (usable()) return true;
        if (!keys.isPressed(Action::SkipSwitch)) playSound(kRefusedSound);
        return false;
    }
    if (keys.isPressedAlone(Action::QuickSave) && !input.pointers.down() && !noMenus()) quickSave();
    return false;
}

// Kanon.exe 0x140212ebe to 0x14021415f: a frame in which the list has decided nothing.
SelectWin::Turn SelectWin::undecided() {
    Script& script = engine_.script();
    RunMarks& marks = script.marks;
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    TaskList& tasks = *engine_.tasks;

    // ---- skip mode: its key asks for it, any other one but those that move the cursor ends it
    if (rules_.skipMode == SelectWinRules::SkipMode::ReadAnswer) {
        if (!marks.skipAsked && keys.isPressed(Action::SkipSwitch) && !keys.isHeld(Action::RewindWhileHeld) && answerRead()) {
            marks.skipAsked = true;
            marks.rewindMode = marks.fastestRewind = 0;
            keys.use(keys.held & keys.of(Action::SkipSwitch));
        }
    } else if (rules_.skipMode == SelectWinRules::SkipMode::AnyKeyEnds) {
        if (!marks.skipAsked && keys.isPressed(Action::SkipSwitch) && !keys.isHeld(Action::RewindWhileHeld)) {
            marks.skipAsked = true;
            marks.rewindMode = 0;
            keys.use(keys.held & keys.of(Action::SkipSwitch));
        } else if (keys.isPressed(~uint64_t{0}) && !keys.isPressed(kKeepSkipKeys)) {
            marks.skipAsked = false;
            keys.use(keys.held & keys.of(Action::SkipSwitch));
        }
        if (!pointerOnItem() && (input.pointers[0].pressed || input.mouse.middle.clicked() || input.mouse.right.clicked()))
            marks.skipAsked = false;
    }

    const auto mayGoBack = [&] { return marks.canGoBack && script.variable(kVarNothingBack) == 0; };  // 0x140bd23a8
    if (mayGoBack() && swipesBack(true)) {
        goBackBySwipe();
        takesInput = false;
        tasks.findActive();
        return Turn::Leaves;  // 0x14021517d
    }

    if (menus()) return Turn::Takes;

    // ---- the auto mode's key, or the ways back
    if (keys.isPressedAlone(Action::AutoMode)) {
        if (marks.autoMode == 0) engine_.messageWin().autoSince = engine_.clock->counter();
        marks.autoMode = marks.autoMode == 0 ? 1 : 0;
        keys.use(keys.held & keys.of(Action::AutoMode));
    } else if (mayGoBack() && !keys.isHeld(Action::SkipWhileHeld) && !tasks.anyTask(TaskRule::NoRewinding)) {
        // Rewinding at a set speed has keys of its own (MessageWinRules::fastestModes), and CARTAGRA.exe's window a button for the way
        // the player has chosen (+0x2e7b8).
        MessageWin& window = engine_.messageWin();
        const bool fastest = window.rules().fastestModes;
        const bool button = window.bar && window.bar->goBackAsked, usual = engine_.options->skipSpeed == 8;
        if (keys.isPressed(Action::RewindWhileHeld) || keys.isPressed(Action::RewindOnce) || keys.isPressed(Action::RewindSwitch) ||
            (fastest && (keys.isPressed(Action::FastestRewindWhileHeld) || keys.isPressed(Action::FastestRewindSwitch))) || button) {
            if (keys.isPressed(Action::RewindSwitch) || (button && usual)) {
                marks.rewindMode = 1;
                keys.use(keys.held & keys.of(Action::RewindSwitch));
                askHistoryAhead();
            }
            if ((fastest && keys.isPressed(Action::FastestRewindSwitch)) || (button && !usual)) {
                marks.fastestRewind = 1;
                keys.use(keys.held & keys.of(Action::FastestRewindSwitch));
                askHistoryAhead();
            }
            asked_ = 0;
            switchOff();
            if (script.rewindRequest == 2 || marks.swipe == 0) askHistoryAhead();
            script.goBack(false);
            if (rules_.countsFastRewind && keys.isPressed(Action::FastestRewindWhileHeld)) {
                const double passed = engine_.clock->units() * 1000.0 / 60.0;
                window.fastRewindFor += passed;
                if (window.fastRewindClock < skipStepMs(window.fastRewindFor, engine_.options->skipSpeed, skipCurveFor(engine_.game)))
                    window.fastRewindClock += passed;
            }
            endAndYield();
        }
        if (swipesBack(false)) {
            goBackBySwipe();
            endAndYield();
        }
    }
    return Turn::GoesOn;
}

// The question before a jump: the box comes from the side the finger went to, over a shade that is there at once
// (0x140032880, written out).
void SelectWin::askToJump(FixedText text, bool fromLeft) {
    Dialog& dialog = engine_.dialog();
    Keys& keys = engine_.input->keys;
    dialog.shadeAtOnce(engine_.style->pageShade);
    dialog.reserved4234 = true;
    if (rules_.questionEndsSkipMode) engine_.script().marks.skipAsked = false;
    keys.use(keys.held & bits(Key::Right, Key::Left));
    dialog.ask(Dialog::kQuestion, dialog.fixedText(text), -1, 0);
    dialog.slideX = static_cast<float>(fromLeft ? -width : width);
    playSound(engine_.sound->rules().openSound);
}

// Kanon.exe 0x14021415f to 0x140214e35: "next choice" and "last choice" by a flick outside the message, a key or a side button.
bool SelectWin::jumps() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    const Options& options = *engine_.options;
    MessageWin& window = engine_.messageWin();
    Dialog& dialog = engine_.dialog();
    if (window.rules().jumpNotesUnread && list_.pageCount() != 0) {
        // CARTAGRA.exe 0x1402793b7 to 0x14027947f: here it is the text behind the answer under the cursor that has to be read
        // for the button "next choice" (+0x2e7bb, +0x2e7bc).
        window.blockUnread = !answerRead();
        window.blockUnreadKnown = true;
    }
    if (script.marks.mayBeSaved == 0 || engine_.tasks->anyTask(TaskRule::NoSaving)) return false;  // 0x140507e0c
    const auto outside = [&] { return window.areas.under(input.pointers) == 0; };
    const bool sides = options.sideButtons == 1;

    if ((options.swipeReversed == 0 && input.pointers.flicksRight() && outside()) ||
        (options.swipeReversed == 1 && input.pointers.flicksLeft() && outside()) || input.keys.isPressed(Action::JumpForward) ||
        (sides && input.mouse.forward.clicked()) || (window.bar && window.bar->nextChoiceAsked)) {
        // Only past a choice whose item under the cursor was taken before, if the choice keeps that at all.
        if (number_ >= 0) {
            const ItemSelect::Item& item = list_.item();
            if (item.hidden || !item.usable) return true;
            if (!answerRead()) return true;
        }
        const uint32_t goal = static_cast<uint32_t>(script.variable(kVarJumpGoal));  // 0x14008fa90 of 0x1416406b8
        const bool choicesOnly = window.jumpsToChoicesOnly();
        FixedText text;
        if ((goal & 1) == 0 || (goal & 2) == 0 || choicesOnly) {
            text = (goal & 2) == 0 || choicesOnly ? FixedText::AskJumpToChoice : FixedText::AskJumpToChapter;
        } else {
            text = (goal & 7) == 7 && !script.choiceComesFirst() ? FixedText::AskJumpToChapter : FixedText::AskJumpToEither;
        }
        askToJump(text, options.swipeReversed == 0);
        list_.flags = 0xffffffff;
        while (dialog.startedWithParents() && (dialog.answer < 0 || !dialog.leaving)) Fiber::yield();
        if (dialog.answer == 1) {
            script.marks.skipAsked = false;
            jumpForward();
        }
        list_.flags = 0;
        return true;
    }

    if (script.undo.count > 0 &&  // 0x140b9deec
        ((options.swipeReversed == 0 && input.pointers.flicksLeft() && outside()) ||
         (options.swipeReversed == 1 && input.pointers.flicksRight() && outside()) || input.keys.isPressed(Action::JumpBackward) ||
         (sides && input.mouse.back.clicked()) || (window.bar && window.bar->lastChoiceAsked))) {
        const Style& style = *engine_.style;
        FixedText text;
        if ((style.value2611 || style.value2612) && script.undoWaitsForJumpPoint() && script.undo.count == 1) {
            text = FixedText::AskToGameStart;
        } else if ((window.rules().backToChapterByVariable && (script.variable(kVarJumpGoal) & 2) == 0) ||  // AIR.exe 0x1402172b0
                   !script.undoIsScenarioStart() || window.jumpsToChoicesOnly()) {
            text = script.mayJumpBack() ? FixedText::AskBackToChoice : FixedText::AskToGameStart;
        } else {
            text = script.context().undoPending == 0 || script.undo.count < 1 ? FixedText::AskToChapterStart : FixedText::AskBackToChapter;
        }
        askToJump(text, options.swipeReversed != 0);
        waitWhileOpen(dialog);
        if (dialog.answer == 1) {
            script.marks.skipAsked = false;
            if (script.jumpBack()) endAndYield();
        }
        return true;
    }
    return false;
}

// CARTAGRA.exe 0x1402793b7 on: the text behind the answer under the cursor has been read.
bool SelectWin::answerRead() { return mainTextRead(engine_.script().context(), list_.item().choice.value2); }

// CARTAGRA.exe 0x14027a0bb to 0x14027a1e0, the end of a frame without a jump: a finger beside the items and beside the buttons on the
// message window ends every kind of skipping, its key skip mode alone.
void SelectWin::endSkipMode() {
    RunMarks& marks = engine_.script().marks;
    if ((marks.skipping || marks.skipAsked) && engine_.input->keys.isPressed(Action::SkipSwitch)) {
        marks.skipping = marks.skipAsked = false;
        return;
    }
    const Pointer& finger = engine_.input->pointers[0];
    if (!finger.down || finger.used) return;
    if (engine_.options->shortcutMenu != 0) {
        ItemSelect* const buttons = engine_.messageWin().shownButtons();
        if (buttons && buttons->currentPage().itemAt(finger.position) >= 0) return;
    }
    if (list_.pageCount() != 0 && list_.currentPage().itemAt(finger.position) >= 0) return;
    marks.fastestSkip = false;
    if (rules_.skipMode != SelectWinRules::SkipMode::OnlyEnds) marks.skipping = marks.skipAsked = false;
}

// Kanon.exe 0x140214700 to 0x140214d89: the item under the cursor is the answer, and the jump begins behind it.
void SelectWin::jumpForward() {
    Script& script = engine_.script();
    MessageWin& window = engine_.messageWin();
    if (mode_ != 0) {
        alpha_.finishNow(engine_);
        Fiber::yield();
        mode_ = 0;
    }
    asked_ = 1;
    if (engine_.style->choiceClosesWindow && window.state != MessageWin::kNone) window.close(kFadeFrames, false);
    list_.decided = ItemSelect::kBlocked;
    itemsGo();
    alpha_.fall(kFadeFrames, 0);
    alpha_.delay = static_cast<float>(kFadeFrames);
    while (window.question != MessageWin::kNoQuestion) Fiber::yield();
    while (!((alpha_.state == Fader<int>::Rising && alpha_.delay != 0.0f) || alpha_.state == Fader<int>::Off)) Fiber::yield();
    noteSelected();
    if (whenAnswered) whenAnswered();
    script.pushUndo();
    script.pushHistory();
    if (whenKept) whenKept();
    script.context().choice.id = -1;
    script.startJump(1);
    window.choiceNext = false;  // 0x14113f258
    writeAnswer(true);
    lookAhead();
    takesInput = false;
    engine_.tasks->findActive();
    endAndYield();
}

// Slot 12. Kanon.exe 0x1402122f0 (13170 bytes), CARTAGRA.exe 0x140277660.
void SelectWin::main() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    const Options& options = *engine_.options;
    begin();
    const auto jumpsOrEnd = [this] {
        const bool ends = rules_.skipMode == SelectWinRules::SkipMode::ReadAnswer || rules_.skipMode == SelectWinRules::SkipMode::OnlyEnds;
        if (!jumps() && ends) endSkipMode();
    };
    for (bool first = true;; first = false) {
        // ---- 0x140212b06: the list's part of the frame
        if (holdsScript < 0) break;  // +0xddc
        if (!first) Fiber::yield();
        uint32_t flags = 0;
        if (mode_ != 0) flags = 5u + (engine_.saveLoad().startedWithParents() ? 0x200u : 0u) + (options.snapPointer != 0 ? 8u : 0u);
        list_.flags = flags | (input.options().stickIsDirection ? 0u : 0x40u);
        ownKeys = input.options().stickIsDirection ? 0x30050 : 0x50;
        bool settled = true;
        if (mode_ >= 1 && ++mode_ >= 1) {
            if (alpha_.moving(engine_) || list_.pageCount() == 0 || engine_.saveLoad().startedWithParents()) settled = true;
            else mode_ = -1, settled = false;
        }
        if (settled && mode_ == -1) {
            mode_ = 0;
            if (rules_.placedForMouse && list_.pageCount() != 0 && !list_.currentPage().items.empty() && options.snapPointer != 0)
                list_.currentPage().putMouseOnCursor(false);
        }
        engine_.messageWin().autoSince = engine_.clock->counter();  // 0x14113c410
        if (!notChoosing()) {
            script.marks.finishText = 0;
            script.marks.skipKeyHeld = false;
            if (script.marks.runMode == RunMarks::kNextWhole) script.noteRunModeOver();
            script.marks.runMode = RunMarks::kNone;
        }
        if (engine_.screen().evScrollStarted()) {
            // The picture is being looked at: only quick save works.
            if (input.keys.isPressed(Action::QuickSave) && !engine_.tasks->anyTask(TaskRule::NoMenus) &&
                script.variable(kVarRunsBehindDialogs) == 0)
                quickSave();
            list_.begins = true;
            continue;
        }
        if (!hasFocus()) continue;

        // ---- while the choices come in, and always at the end of a turn: the jumps
        if (flag6e0d_ || alpha_.moving(engine_)) {
            jumpsOrEnd();
            continue;
        }
        if (input.keys.isPressed(Action::GoOn) && list_.decided == ItemSelect::kNothing &&
            !(rules_.goOnNeedsUsable && (list_.item().hidden || !list_.item().usable))) {
            list_.decided = ItemSelect::kBlocked;
            playSound(kDecideSound);
        }
        if (list_.decided == ItemSelect::kNothing) {
            const Turn turn = undecided();
            if (turn == Turn::Takes) decide();
            if (turn != Turn::GoesOn) break;
            jumpsOrEnd();
            continue;
        }
        takeItem();
        break;
    }
    leave();
}

}  // namespace nyan::luca
