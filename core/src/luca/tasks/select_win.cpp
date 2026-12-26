#include "nyan/luca/tasks/select_win.hpp"

#include <limits>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kFadeFrames = 20;        // the choices come in so many frames; at once while a state is put back
constexpr int kItemStep = 100;         // from one item to the next, before the page is laid out
constexpr int kBottomPlace = 0x28b;    // Options::choicePlace 1: the items end here
constexpr int kLockedAlpha = 0x50;     // an item that can't be chosen
constexpr int kMouseShift = 0x10;      // where the mouse is put on an item: so far right of the middle of text and item
constexpr int kDecideSound = 4;         // of the system's sounds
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

}  // namespace

// TODO: the constructor. CARTAGRA.exe 0x140276f90 (dialog.cpp names it); it fills the inks, the sizes of the texts and the
// three functions, and was not read here. What stands below is only what the other functions need.
SelectWin::SelectWin(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    rule(TaskRule::Selection) = true;  // +0xda7, which MAIN sets again
    alpha_.put(255);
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

// Kanon.exe 0x140215b20 (5201 bytes), CARTAGRA.exe 0x14027c390. The exe walks the three languages' texts with iterators
// that read UTF-8 or UTF-16 as the string says; here they are UTF-16 already. Read in the decompiled code, not run against
// the exe's function.
bool SelectWin::setup(int32_t variable, int32_t number, int32_t firstText, const std::array<std::u16string, 3>& texts) {
    // (The exe makes itself the task that new parts belong to, 0x140633c58, for the time of the call.)
    clearItems();
    ItemSelect::Page& page = list_.addPage();
    bySelect_ = true;
    texts_ = texts;
    Script& script = engine_.script();
    std::array<size_t, 3> at{};
    int32_t item = 0;
    int y = 0;
    while (at[0] < texts_[0].size()) {
        bool usable = true;
        std::array<std::u16string_view, 3> pieces;
        for (size_t language = 0; language < 3; ++language) {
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
            for (size_t language = 0; language < 3; ++language) {
                caption.text[language] = std::u16string(pieces[language]);
                caption.utf16[language] = true;
            }
            caption.size = textSize, caption.spacing = textSpacing;
            caption.lineSpacing = textLineSpacing, caption.spaceWidth = textSpaceWidth;
            caption.colour = ink.colour, caption.style = ink.style, caption.backColour = ink.backColour;
            caption.font = &script.context();  // the main context: its variables fill the text's tags
            // Kanon.exe 0x1400622b0: an item without pictures at (0, y) with this text.
            ItemSelect::Item& made = page.add(0, static_cast<int16_t>(y), nullptr);
            made.caption = caption;
            made.alpha.put(255);
            made.greyAlpha.put(kLockedAlpha);
            made.onPrepareDraw = [this](ItemSelect::Item& it, ItemSelect::Cursor&) { inkFor(it); };
            made.draw = [this](ItemSelect::Item& it, ItemSelect::Cursor& cursor) { drawItem(it, cursor); };
            made.usable = usable;
            made.choice.value = item;
            made.choice.value2 = firstText + item;
            y += kItemStep;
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
    } else if (engine_.options->readTexts != 0) {
        const Context& c = engine_.script().context();
        if (engine_.scriptMachine().readFlags.isRead(c.scriptNumber(), item.choice.value2)) chosen = &readInk;
    }
    item.caption.colour = chosen->colour;
    item.caption.style = chosen->style;
    item.caption.backColour = chosen->backColour;
}

// TODO: Kanon.exe 0x1403690d0 (2400 bytes, among the game's own functions, outside this task's range): how an item is
// drawn. Not ported; the list's own drawing of the text stands in.
void SelectWin::drawItem(ItemSelect::Item& item, ItemSelect::Cursor& /*cursor*/) {
    list_.drawCaption(item, item.caption);
}

// In the middle of the screen, or with its lower edge at 0x28b (Options::choicePlace).
void SelectWin::placePage(ItemSelect::Page& page) {
    page.layout.x = (width - width_) / 2;
    page.layout.y = engine_.options->choicePlace == 0 ? (height - height_) / 2 : kBottomPlace - height_;
}

// Kanon.exe 0x140062530.
void SelectWin::restartGlow() {
    if (ItemSelect::Page* page = list_.pageAt(list_.page)) page->cursor.since = engine_.clock->counter() + static_cast<double>(list_.glowLead);
}

// Slot 3. Kanon.exe 0x140215670.
void SelectWin::prepareDraw() {
    if (list_.pageCount() == 0) return;  // the exe has an empty page for this case
    if (mode_ == 2 && engine_.input->device == Device::Mouse && engine_.options->snapPointer != 0) {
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
    readInk.backColour = 0x80000000;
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
    input.keys.used |= input.keys.of(Action::FastestSkipSwitch) & input.keys.held;  // 0x141074f30
    script.marks.runMode = RunMarks::kNone;
    script.marks.skipping = false;
    script.marks.rewindMode = 0;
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
    if (step != DrawStep::Message || !drawn_ || engine_.screen().filmsOnly >= 1) return;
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
    // TODO: the object at +0x6f18 is emptied here (its slot 4); the constructor that makes it was not read.
    if (!restoring()) engine_.script().lastNumber = engine_.script().lastScript = -1;  // 0x1414dffec, f0
}

// Slot 26. Kanon.exe 0x1402159d0.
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
    const int before = list_.cursorItem();
    for (;;) {
        const ItemSelect::Item& item = list_.item();
        if (!item.hidden && item.usable) break;
        const int count = list_.pageCount() == 0 ? 0 : static_cast<int>(list_.currentPage().items.size());
        if (count - 1 <= list_.item().index) {
            list_.setCursor(before);
            break;
        }
        list_.setCursor(list_.item().index + 1);
    }
    ItemSelect::Page& page = list_.currentPage();
    {
        const int at = page.cursor.item < 0 ? ~page.cursor.item : page.cursor.item;
        const ItemSelect::Item& item = page.items[static_cast<size_t>(at)];
        const ItemSelect::Box text = list_.captionBox(item);
        page.mouseFollows = 0;
        page.mouseX = static_cast<float>((text.w + static_cast<int>(item.width)) / 2 + kMouseShift);
        page.mouseY = std::numeric_limits<float>::quiet_NaN();
    }
    if (!page.items.empty() && engine_.options->snapPointer != 0) {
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
        item.placeX.put(static_cast<float>(static_cast<int>(x)));
        item.placeY.put(0.0f);
        // TODO: Kanon.exe 0x140368ae0(item, {(int)x, (int)y}, 20), among the game's own functions and outside this task's
        // range: how the items come in. Not ported: they stand where the page puts them.
        (void)y;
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
        window.close(-1, false);  // guess: the second argument is not set by the caller
    }
    window.question = MessageWin::kNoQuestion;
    script.endRestore();
    if (script.jumpedBack) engine_.dialog().end();
    script.jumpedBack = false;
    fadeWaitingSign(engine_.app().waitingSign(), engine_.motionRules);
    noteSelected();
    // Reading ahead begins anew from here, with the answer the cursor stands on.
    script.readAheadRestarted = true;  // 0x140bd23aa
    engine_.loader->cancel();
    script.readAhead = script.context();
    script.readAhead.notAtEnd = script.readAhead.started = true;
    script.readAhead.voicesToPass = script.mayShorten() ? 0 : 3;
    script.readAhead.choice.passed = 0;
    script.readAhead.choice.lastPassed = {-1, -1, -1};
    script.readAheadIsNew = true;      // 0x1414e000d
    script.rewindRequest = 0;          // 0x1414dffd0
    // (0x140593b54 = 0: nothing else in the exe writes or reads it.)
    mode_ = 1;
    list_.start();
}

void SelectWin::playSound(int id) { engine_.sound->system().play({.id = id, .mode = -1}); }

// Kanon.exe 0x140214e3a to 0x14021518a (in slot 12): the item under the cursor is taken.
void SelectWin::decide() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    MessageWin& window = engine_.messageWin();
    if (input.keys.isPressed(Action::SkipSwitch)) script.marks.skipAsked = true;  // 0x140583b15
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
    // TODO: the object at +0x6f18, its slot 4 (see onEnd()).
    drawn_ = false;
    if (variable_ > 0) {
        noteSelected();
        const ItemSelect::Choice answer = list_.item().choice;
        // Which item was taken at this choice, for the next time (Kanon.exe 0x14015d9a0 on 0x141076b53; the count 0x140507dc8).
        if (number_ >= 0 && answer.value + 1 >= 0) {  // choose() itself keeps to the count
            engine_.systemData().choose(number_, answer.value);
        }
        script.context().endBlock();     // 0x1401a1270
        script.context().choice.id = -1;  // 0x1414d42b8
        if (engine_.style->choiceClosesWindow) window.textsOff();
        script.goOn();                   // 0x140201b00
        variable_ = 0;
        // The item's text counts as read (0x14015d9a0 on the script's flags, written out).
        if (number_ >= 0 && answer.value2 >= 0) engine_.scriptMachine().readFlags.mark(script.context().scriptNumber(), answer.value2);
        // One more choice of its group is made (`_select_count`, which no game has).
        const int32_t place = script.context().choice.number;
        if (place >= 0 && static_cast<size_t>(place) < script.choiceGroupPlaces.size() &&
            static_cast<int8_t>(script.choiceGroupPlaces[static_cast<size_t>(place)]) >= 0) {
            ++script.context().choice.groupCounts[script.choiceGroupPlaces[static_cast<size_t>(place)]];
        }
    }
    script.lastNumber = script.lastScript = -1;
    script.look = script.context();  // 0x140180a50
    script.findNextText(script.look, script.nextNumber, script.nextScript);
    script.findBlockEnd();
}

// Slot 12. Kanon.exe 0x1402122f0 (13170 bytes), CARTAGRA.exe 0x140277660.
void SelectWin::main() {
    begin();
    // TODO: Kanon.exe 0x140212b06 to 0x140214e3a, the loop: the list runs until an item is decided; meanwhile the keys, the
    // mouse's buttons and the flicks for "next choice" and "last choice" (asked with Dialog), one message back, the message
    // log, quick save, the system menu, SaveLoad and the manual. Not ported; tasks-choices.md says what was read of it.
    fail("Luca System: the choices' loop is not written yet (Kanon.exe 0x140212b06)");
    // What follows the loop when the cursor's item is taken:
    decide();
    leave();
}

}  // namespace nyan::luca
