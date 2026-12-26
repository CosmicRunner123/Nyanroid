#include "nyan/luca/tasks/custom_select.hpp"

#include <algorithm>
#include <limits>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/message_buttons.hpp"
#include "nyan/luca/tasks/message_log.hpp"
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

constexpr int kOpenSound = 2;             // of the system's sounds
constexpr int kDecidedSound = 4;
constexpr int kRefusedSound = 5;
constexpr float kSwipeBack = 100.0f;      // pixels: 0x1404a57c0, and -100.0 at 0x1404a5a28
constexpr double kRewindAgainAfter = 12.0;  // frames the key for rewinding is held: 0x1404a5530
constexpr uint64_t kLeftRight = 0xa0;
constexpr uint64_t kDirections = bits(Key::Up, Key::Right, Key::Down, Key::Left);  // 0xf0
constexpr int32_t kVarNothingBack = 26008;

constexpr char16_t kOpen = u'[', kClose = u']', kComma = u',';
constexpr std::u16string_view kNextItem = u"$d";  // 0x1404846bc

char16_t folded(char16_t c) { return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 0x20) : c; }

size_t findNext(std::u16string_view text, size_t from) {
    for (size_t i = from; i + kNextItem.size() <= text.size(); ++i) {
        if (folded(text[i]) == kNextItem[0] && folded(text[i + 1]) == kNextItem[1]) return i;
    }
    return text.size();
}

size_t findChar(std::u16string_view text, size_t from, char16_t c) {
    while (from < text.size() && folded(text[from]) != c) ++from;
    return from;
}

// Reads one item from `at` on, and leaves `at` behind the "$d" that ends it. False: its first condition is 0. `usable` is only
// written where there is a second condition; nullptr: it is passed over.
bool nextPiece(std::u16string_view text, size_t& at, bool firstLanguage, const std::function<int32_t(std::u16string_view)>& evaluate,
               std::u16string_view& piece, bool* usable) {
    const auto pastNext = [&] {
        at = findNext(text, at);
        const size_t end = at;
        if (at < text.size()) at += kNextItem.size();
        return end;
    };
    if (at < text.size() && text[at] == kOpen) {
        size_t mark = ++at;
        if (firstLanguage) {
            at = findChar(text, at, kComma);
            if (mark < at && evaluate(text.substr(mark, at - mark)) == 0) {
                pastNext();
                return false;
            }
            if (at < text.size()) ++at;
            mark = at;
        }
        at = findChar(text, at, kClose);
        if (firstLanguage && usable != nullptr && mark < at) *usable = evaluate(text.substr(mark, at - mark)) == 0;
        if (at < text.size()) ++at;
    }
    const size_t from = at, end = pastNext();
    piece = text.substr(from, end - from);
    return true;
}

}  // namespace

// The exe walks the texts with iterators that read UTF-8 or UTF-16 as the string says; here they are UTF-16 already.
std::vector<TaskChoiceItem> splitTaskChoice(const std::array<std::u16string, 3>& texts,
                                            const std::function<int32_t(std::u16string_view)>& evaluate) {
    std::vector<TaskChoiceItem> items;
    std::array<size_t, 3> at{};
    for (int number = 0; at[0] < texts[0].size(); ++number) {
        TaskChoiceItem item;
        item.number = number;
        for (size_t language = 0; language < 3; ++language) {
            std::u16string_view piece;
            if (nextPiece(texts[language], at[language], language == 0, evaluate, piece, &item.usable)) item.text[language] = piece;
        }
        if (!item.text[0].empty()) items.push_back(std::move(item));
    }
    return items;
}

std::u16string taskChoiceText(std::u16string_view text, int number, bool firstLanguage,
                              const std::function<int32_t(std::u16string_view)>& evaluate) {
    size_t at = 0;
    for (int i = 0; at < text.size(); ++i) {
        std::u16string_view piece;
        if (nextPiece(text, at, firstLanguage, evaluate, piece, nullptr) && i == number) return std::u16string(piece);
    }
    return {};
}

// (Its slot 0 is 0x14020baf0. CARTAGRA.exe's sets two fields more, +0x343d = 0 and +0x3450 = 20, for the parts of its loop that are
// not here: see choose().)
CustomSelectRules customSelectRulesFor(LucaGame game) {
    CustomSelectRules rules;
    if (game == LucaGame::Cartagra) {
        rules.screensWithoutList = rules.eachFrameUnlessDone = rules.fastestRewindHeld = rules.upDownStopJumps = true;
        rules.stickIsNoJump = rules.notesUnread = rules.jumpNeedsReadBlock = rules.logSeesFlick = true;
        rules.swipeNeedsFinger = rules.windowButtonsAsk = true;
    }
    rules.quickLoadAsksItself = game == LucaGame::Cartagra || game == LucaGame::Lunaria;
    rules.questionEndsSkipMode = game != LucaGame::Lunaria;
    // Not checked in SummerPocketsRB.exe: it has the keys of LUNARiA.exe and AIR.exe.
    rules.fastestRewindSwitch = game == LucaGame::Cartagra || game == LucaGame::Lunaria || game == LucaGame::Air ||
                                game == LucaGame::SummerPocketsRB;
    return rules;
}

CustomSelect::CustomSelect(Engine& engine)
    : Task(*engine.tasks), engine_(engine), rules_(customSelectRulesFor(engine.game)), list_(engine), hints_(engine) {
    countsAsChoice = true;
    stopsLooks = true;
    rule(TaskRule::Selection) = true;
    if (engine.game == LucaGame::Cartagra) skippingGoesOn = true;
}

CustomSelect::Command CustomSelect::readCommand(Context& c) {
    OperandReader& in = c.operands();
    Command command;
    command.variable = in.i16();
    command.number = in.i16();
    command.operand = in.i16();
    command.firstText = in.u16();
    command.items = in.i16();
    c.shown.what = ShownBlock::kChoiceOfTask;
    c.voice = 0;
    c.marks = {};
    c.shown.texts[0] = c.readTexts();
    return command;
}

void CustomSelect::init() { swipeArea_ = engine_.messageWin().areaBoxes[2]; }  // 0x14113c5bc: the message's place

void CustomSelect::resetFields() {
    // (And 0x141075710 = 0, a mark of the input that nothing sets.)
    engine_.script().marks.filmRuns = false;  // 0x140593b43
    items_.clear();
}

void CustomSelect::onBackToTitle() {
    if (startedWithParents()) end();
}

void CustomSelect::startFromScript(ScriptVm& vm) {
    Context& c = *vm.asContext();
    Script& script = engine_.script();
    MessageWin& window = engine_.messageWin();
    Input& input = *engine_.input;
    if (script.jumpState >= 1 || window.quiet) {
        // A choice always ends a jump: the command runs again when the screen is back.
        window.close(1, false);
        script.jumpState = 2;
        c.repeat();
        return;
    }
    takesInput = true;
    engine_.tasks->findActive();
    // (0x1414dffa0 = 0x1414dff98: nothing reads it.)
    script.stateReady = false;
    if (isChoice_ || !script.restoringOrLoaded()) {
        script.marks.skipping = false;
        script.marks.fastestSkip = false;  // all but Kanon.exe, which has no such mark
        input.pointers.use(0);
    }
    input.keys.use(input.keys.held & input.keys.of(Action::RewindWhileHeld));
    window.textsOff();
    script.context().endBlock();
    command_ = readCommand(c);
    c.running = c.notAtEnd = false;
    start();
}

// A look ahead comes past: the choice is taken as the player did the last time, as Script::passChoice() does it for a SELECT.
void CustomSelect::scriptCommand(ScriptVm& vm) {
    queueFiles();
    Context& walker = *vm.asContext();
    const Script& script = engine_.script();
    const Command command = readCommand(walker);
    ChoiceState& choice = walker.choice;
    choice.number = command.number;
    int number = command.number;
    const int8_t group = number >= 0 && static_cast<size_t>(number) < script.choiceGroupPlaces.size()
                             ? static_cast<int8_t>(script.choiceGroupPlaces[static_cast<size_t>(number)])
                             : int8_t{-1};
    if (group >= 0 && static_cast<size_t>(group) < choice.groupCounts.size()) {
        number += static_cast<int8_t>(choice.groupCounts[static_cast<size_t>(group)]);
    } else if (number > -1) {
        number += choice.repeat;
    }
    // One of the last three: the script goes round.
    if (std::find(choice.lastPassed.begin(), choice.lastPassed.end(), number) != choice.lastPassed.end()) walker.notAtEnd = false;
    if (!walker.notAtEnd) return;
    walker.write(command.variable, std::max(0, engine_.systemData().chosen(number)));
    choice.lastPassed[static_cast<size_t>(choice.passed % 3)] = number;
    ++choice.passed;
}

void CustomSelect::scriptCommandAhead(ScriptVm& into, ScriptVm& look) {
    Context& from = *look.asContext();
    readCommand(from);
    into.asContext()->shown.texts[0] = from.shown.texts[0];
}

// The message log and a save's description. `context` is the state they are about.
void CustomSelect::writeLog(Text& into, ScriptVm& vm, int language) {
    const Context& context = *vm.asContext();
    const size_t l = static_cast<size_t>(language);
    into.baseColour = engine_.messageLog().boxColour();
    const int item = context.choice.item;
    if (item < 0) {
        // Not decided yet: what stands under the cursor. (`value` is what the derived class has put there, a place in the list.)
        const int at = list_.choice().value;
        if (at >= 0 && static_cast<size_t>(at) < items_.size()) into.setRawText(items_[static_cast<size_t>(at)].text[l], 1);
        return;
    }
    // Whatever the language, the first one's text has to be there.
    if (context.shown.texts[0].text[0].empty()) return;
    const std::u16string& text = context.shown.texts[0].text[l];
    const std::u16string piece =
        taskChoiceText(text, item, language == 0, [&](std::u16string_view what) { return engine_.script().context().evaluate(what); });
    into.setText(piece, 1);  // empty: nothing
}

// The same choice again and again keeps every answer under a number of its own, as with SELECT. Returns the number with that counted
// in. In MAIN, 0x14020c568 to 0x14020c65e.
int CustomSelect::countRepeats() {
    Script& script = engine_.script();
    ChoiceState& choice = script.context().choice;
    const SystemData& data = engine_.systemData();
    int number = command_.number;
    if (!script.restoringOrLoaded() && !script.jumpedBack) {
        if (number == choice.number) {
            const int last = data.chosen(number + choice.repeat);
            for (int i = 0; i < choice.repeat; ++i) {
                if (data.chosen(number + i) != last) continue;
                --choice.repeat;
                break;
            }
            if (choice.repeat < command_.items) ++choice.repeat;
            else number = -1;
        } else {
            choice.repeat = 0;
        }
    }
    choice.number = number;
    // (For the number -1 the exe looks one byte before its table; see ScriptCommands::select().)
    if (number < 0) return number;
    const size_t place = static_cast<size_t>(number);
    const int8_t group = place < script.choiceGroupPlaces.size() ? static_cast<int8_t>(script.choiceGroupPlaces[place]) : int8_t{-1};
    if (group < 0 || static_cast<size_t>(group) >= choice.groupCounts.size()) return number + choice.repeat;
    return number + static_cast<int8_t>(choice.groupCounts[static_cast<size_t>(group)]);
}

// Skipping, rewinding and swipes begin anew. In MAIN, 0x14020d661 to 0x14020d6c1.
void CustomSelect::forgetRunMarks() {
    Script& script = engine_.script();
    RunMarks& marks = script.marks;
    marks.skipKeyHeld = false;
    if (marks.runMode == RunMarks::kNextWhole) script.noteRunModeOver();
    marks.runMode = RunMarks::kNone;
    marks.skipping = marks.skipAsked = marks.skipsAll = marks.alwaysSkips = false;
    marks.rewindMode = 0;
    marks.finishText = 0;
    marks.emptyTexts = 0;
    marks.goOnAnswer = 0;
    marks.swipe = 0;
    script.updateRunMarks();
}

void CustomSelect::main() {
    Script& script = engine_.script();
    if (leftRightOwn_) ownKeys = kLeftRight;
    flagNumber_ = countRepeats();

    const std::vector<TaskChoiceItem> made =
        splitTaskChoice(script.context().shown.texts[0].text, [&](std::u16string_view what) { return script.context().evaluate(what); });
    items_.insert(items_.end(), made.begin(), made.end());

    const bool putBack = script.restoringOrLoaded() || script.jumpedBack;
    int selected = script.context().choice.item;
    if (selected < 0 || !putBack) selected = flagNumber_ >= 0 ? engine_.systemData().chosen(flagNumber_) : -1;

    if (isChoice_ || !script.restoringOrLoaded()) forgetRunMarks();
    // (The exe runs showItems() in a fiber of its own, a step a frame.)
    if (!putBack) {
        showItems(items_, selected, false);
    } else {
        showItems(items_, selected, script.fromSave && !script.jumpedBack);
        script.endRestore();
        if (script.jumpedBack) engine_.dialog().end();
        script.jumpedBack = false;
        if (!list_.pages.empty()) {
            ItemSelect::Page& page = *list_.pages.back();
            page.mouseFollows = 1;
            page.mouseX = page.mouseY = std::numeric_limits<float>::quiet_NaN();
        }
        list_.enter();
    }
    choose();
    if (isChoice_) {
        script.pushUndo();
        script.pushHistory();
    }
    script.goOn();
}

void CustomSelect::playSound(int id) { engine_.sound->system().play({.id = id, .mode = -1}); }

void CustomSelect::waitWhileOpen(const FiberTask& other, bool listBegins) {
    while (other.startedWithParents()) {
        if (listBegins) list_.begins = true;
        Fiber::yield();
    }
}

// CARTAGRA.exe 0x140274e80.
void CustomSelect::onTaken() { playSound(kDecidedSound); }

// A screen without a list: Decide or a tap takes its answer. True: nothing else happens in this turn.
// CARTAGRA.exe 0x140272e61 to 0x140273019.
bool CustomSelect::takesWithoutList(bool& taken) {
    Input& input = *engine_.input;
    const uint64_t decide = bit(Key::Decide);
    if (!input.keys.isPressed(decide) && !input.pointers.tapped()) return false;
    input.keys.use(input.keys.held & kDirections);
    const bool hit = reserved85();
    if (answerState() == 1 && (input.keys.isPressed(decide) || hit)) {
        taken = decided();
        return true;
    }
    if (answerState() == 0) playSound(kRefusedSound);
    return false;
}

// Waits for the decision, with everything the player can do meanwhile. CARTAGRA.exe also prints a developers' line at the key W
// (0x1400f9720, to the debugger or its log file), which is left out.
void CustomSelect::choose() {
    Script& script = engine_.script();
    list_.start();
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        if (!hasFocus() || engine_.saveLoad().startedWithParents() || engine_.saveDataMan().startedWithParents() ||
            engine_.screen().evScrollStarted()) {
            list_.begins = true;
            continue;
        }
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (list_.decided != ItemSelect::kNothing && (!list_.pages.empty() || !rules_.screensWithoutList)) {
            if (decided()) {
                script.startReadingAhead();
                while (list_.running || list_.inCallback) Fiber::yield();
                break;
            }
            // Only CARTAGRA.exe's slot can refuse: the list goes on.
            if (list_.running || list_.inCallback) list_.decided = ItemSelect::kNothing;
            else list_.start();
            continue;
        }
        if (bool taken = false; list_.pages.empty() && rules_.screensWithoutList && takesWithoutList(taken)) {
            if (!taken) continue;
            script.startReadingAhead();
            double left = waitAfter_;  // +0x3470
            onTaken();
            while (left != 0.0) {
                left = std::max(0.0, left - engine_.clock->units());
                Fiber::yield();
            }
            break;
        }
        goBackByKey();
        jumps();
        if (menus() == Turn::FromTheTop) continue;
        waysBack();
        if (!rules_.eachFrameUnlessDone || !reserved85()) eachFrame();
        engine_.languageIndicator().nextLanguage();
    }
    hideItems();
    takesInput = false;
    engine_.tasks->findActive();
    hints_.unlink();
}

// The key for rewinding: pressed; held only in a screen that is no step of the story. On the first page alone.
void CustomSelect::goBackByKey() {
    Script& script = engine_.script();
    const Keys& keys = engine_.input->keys;
    MessageWin& window = engine_.messageWin();
    const bool pressed = keys.isPressed(Action::RewindWhileHeld);
    const bool goes = pressed || (!isChoice_ && ((keys.isHeld(Action::RewindWhileHeld) &&
                                                  kRewindAgainAfter <= engine_.clock->counter() - window.rewindSince) ||
                                                 script.marks.rewindMode != 0));
    if (goes && list_.page == 0) {
        if (pressed) window.rewindSince = engine_.clock->counter();
        script.goBack(false);
    }
    // CARTAGRA.exe 0x1402730ac: the key for rewinding at a set speed; its clock begins anew.
    if (rules_.fastestRewindHeld && keys.isPressed(Action::FastestRewindWhileHeld) && list_.page == 0) {
        window.restartRewindClock();
        askHistoryAhead();
        script.goBack(false);
    }
}

// Up and down belong to the cursor, and so does L1 on a page behind the first one.
bool CustomSelect::cursorKeysHeld() {
    uint64_t own = bits(Key::Up, Key::Down);
    if (!list_.pages.empty() && list_.pageCount() > 1 && list_.page > 0) own |= bit(Key::PadL1);
    return engine_.input->keys.isHeld(own);
}

// A flick outside the message, the key, or the mouse's side button.
bool CustomSelect::jumpAsked(bool forward) {
    const Input& input = *engine_.input;
    const Pointers& pointers = input.pointers;
    const Options& options = *engine_.options;
    const auto flicks = [&] {
        if (noFlickJumps_ || pointers[0].used || engine_.messageWin().areas.under(pointers) != 0 || pointers.steady()) return false;
        const int toTheRight = forward ? 0 : 1;
        return (options.swipeReversed == toTheRight && pointers.flicksRight()) ||
               (options.swipeReversed == 1 - toTheRight && pointers.flicksLeft());
    };
    if (flicks()) return true;
    const bool stick = rules_.stickIsNoJump && input.keys.isPressed(bit(forward ? Key::StickRight : Key::StickLeft));
    if (!stick && input.keys.isPressed(forward ? Action::JumpForward : Action::JumpBackward)) return true;
    if (options.sideButtons == 1 && (forward ? input.mouse.forward : input.mouse.back).clicked()) return true;
    // CARTAGRA.exe 0x141260ca9, caa: the buttons of its message window.
    const MessageButtons* const bar = engine_.messageWin().bar.get();
    return rules_.windowButtonsAsk && bar != nullptr && (forward ? bar->nextChoiceAsked : bar->lastChoiceAsked);
}

// 0x14020ddd0 to 0x14020eb96.
void CustomSelect::jumps() {
    Script& script = engine_.script();
    if (rules_.upDownStopJumps && cursorKeysHeld()) return;
    if (rules_.notesUnread) {
        MessageWin& window = engine_.messageWin();
        window.blockUnread = !mainTextRead(script.context(), list_.item().choice.value2);
        window.blockUnreadKnown = true;
    }
    if (noJumps_ || script.marks.mayBeSaved == 0 || engine_.tasks->anyTask(TaskRule::NoSaving)) return;
    if (!noJumpForward_ && jumpAsked(true)) jumpForward();
    else if (script.undo.count >= 1 && jumpAsked(false)) jumpBackward();
}

// As SelectWin::askToJump(), but left and right are not used up.
void CustomSelect::askToJump(FixedText text, bool fromLeft) {
    Dialog& dialog = engine_.dialog();
    dialog.shadeAtOnce(engine_.style->pageShade);
    dialog.reserved4234 = true;
    if (rules_.questionEndsSkipMode) engine_.script().marks.skipAsked = false;
    dialog.ask(Dialog::kQuestion, dialog.fixedText(text), -1, 0);
    dialog.slideX = static_cast<float>(fromLeft ? -width : width);
    playSound(kOpenSound);
    waitWhileOpen(dialog, false);
}

void CustomSelect::jumpForward() {
    Script& script = engine_.script();
    const auto usable = [&] { return !list_.item().hidden && list_.item().usable; };
    if (rules_.screensWithoutList && list_.pages.empty()) {
        if (answerState() != 1 || !decided()) return;
    } else if (!(rules_.screensWithoutList && list_.pageCount() == 0) && !usable()) {
        return;
    }
    if (!mayJumpFromItem()) return;
    // Only past an item that was taken before, if it has a text number at all.
    const int text = list_.item().choice.value2;
    if (text != 0 && (!usable() || !mainTextRead(script.context(), text))) return;
    if (decidesBeforeQuestion_) decided();
    if (rules_.jumpNeedsReadBlock && !script.blockRead()) return;

    const uint32_t goal = static_cast<uint32_t>(script.variable(kVarJumpGoal));
    const bool choicesOnly = engine_.messageWin().jumpsToChoicesOnly();
    FixedText question;
    if ((goal & 1) == 0 || (goal & 2) == 0 || choicesOnly) {
        question = (goal & 2) == 0 || choicesOnly ? FixedText::AskJumpToChoice : FixedText::AskJumpToChapter;
    } else {
        question = (goal & 7) == 7 && !script.choiceComesFirst() ? FixedText::AskJumpToChapter : FixedText::AskJumpToEither;
    }
    askToJump(question, engine_.options->swipeReversed == 0);
    if (engine_.dialog().answer != 1) return;
    if (!decidesBeforeQuestion_) decided();
    list_.stop();
    script.pushUndo();
    script.pushHistory();
    script.startJump(1);
    script.goOn();
    endAndYield();
}

void CustomSelect::jumpBackward() {
    Script& script = engine_.script();
    const Style& style = *engine_.style;
    FixedText question;
    if ((style.value2611 || style.value2612) && script.undoWaitsForJumpPoint() && script.undo.count == 1) {
        question = FixedText::AskToGameStart;
    } else if (!script.undoIsScenarioStart() || engine_.messageWin().jumpsToChoicesOnly()) {
        question = script.mayJumpBack() ? FixedText::AskBackToChoice : FixedText::AskToGameStart;
    } else {
        question = FixedText::AskBackToChapter;
    }
    askToJump(question, engine_.options->swipeReversed != 0);
    if (engine_.dialog().answer == 1 && script.jumpBack()) endAndYield();
}

// The system menu, the manual, the log, quick save, quick load and the auto mode's key. 0x14020eb96 to 0x14020f6f0.
CustomSelect::Turn CustomSelect::menus() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    const Options& options = *engine_.options;
    TaskList& tasks = *engine_.tasks;
    const auto noMenus = [&] { return tasks.anyTask(TaskRule::NoMenus) || script.variable(kVarRunsBehindDialogs) != 0; };

    if (keys.isPressed(Action::SystemMenu) || input.pointers.flicksUp() || (options.rightClick == 0 && input.mouse.right.clicked()) ||
        (options.wheelButton == 2 && input.mouse.middle.clicked())) {
        if (!engine_.systemMenu().startedWithParents() && !noMenus()) {
            engine_.systemMenu().start();
            waitWhileOpen(engine_.systemMenu(), true);
            return Turn::FromTheTop;
        }
    }
    if (keys.isPressedAlone(Action::ButtonHelp)) {
        input.pointers.use(0);
        playSound(kOpenSound);
        engine_.stage().openManual();
        if (const Task* manual = engine_.findTask("task::Manual")) waitWhileOpen(*manual, false);
    }
    // CARTAGRA.exe 0x140274195 and 0x1402744cb: a flick where no log may open leaves the rest of this alone.
    if (keys.isPressedAlone(Action::Log) ||
        (input.pointers.flicksDown() && !(rules_.logSeesFlick && tasks.anyTask(TaskRule::NoLog)))) {
        // The others use the flick up first, so that it never counts for `withKey`.
        if (!rules_.logSeesFlick) input.pointers.use(0);
        if (!engine_.messageLog().startedWithParents() && !tasks.anyTask(TaskRule::NoLog)) {
            const bool withKey = !keys.isPressed(bit(Key::PadY)) && !input.pointers.flicksDown();
            if (engine_.messageLog().open(withKey)) playSound(kOpenSound);
            input.pointers.use(0);
            waitWhileOpen(engine_.messageLog(), true);
            return Turn::FromTheTop;
        }
    } else if (keys.isPressedAlone(Action::QuickSave) && !input.pointers.down() && !noMenus()) {
        engine_.saveDataMan().quickSave();
        keys.use(keys.held & keys.of(Action::QuickSave));
    }
    if ((keys.isPressedAlone(Action::QuickLoad) || (options.loadKey == 1 && keys.codePressed(Keys::kCodeL))) &&
        !engine_.saveLoad().startedWithParents() && !noMenus()) {
        quickLoad();
    }
    if (keys.isPressedAlone(Action::AutoMode)) {
        if (script.marks.autoMode == 0) engine_.messageWin().autoSince = engine_.clock->counter();
        script.marks.autoMode = script.marks.autoMode == 0 ? 1 : 0;
        keys.use(keys.held & keys.of(Action::AutoMode));
    }
    return Turn::GoesOn;
}

void CustomSelect::quickLoad() {
    if (rules_.quickLoadAsksItself) {
        engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
        return;
    }
    const int found = engine_.saveDataMan().quickLoad();  // 0x14121f060
    if (found == 1) {
        playSound(kOpenSound);
        engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
        return;
    }
    Dialog& dialog = engine_.dialog();
    dialog.ask(Dialog::kButton, dialog.fixedText(found == 2 ? FixedText::QuickSaveBroken : FixedText::NoQuickSave), -1, 0);
    dialog.shade = Dialog::kMenuShade;
}

// The messages before this one are read ahead from the newest on (0x1414dffd0, d4, d8).
void CustomSelect::askHistoryAhead() {
    Script& script = engine_.script();
    script.readsHistoryAhead = true;
    script.historyPlace = script.history.count + 1;
    script.rewindRequest = 3;
}

// Rewinding goes on by itself from here, at the usual speed or at a set one.
void CustomSelect::rewindOn(int32_t& mode, Action key) {
    Keys& keys = engine_.input->keys;
    mode = 1;
    keys.use(keys.held & keys.of(key));
    askHistoryAhead();
    engine_.script().goBack(false);
    endAndYield();
}

// The key that switches rewinding on, and a swipe that begins in swipeArea_. 0x14020f6f0 to 0x14020fb34.
void CustomSelect::waysBack() {
    Script& script = engine_.script();
    RunMarks& marks = script.marks;
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    const auto mayGoBack = [&] { return marks.canGoBack && script.variable(kVarNothingBack) == 0; };
    if (!mayGoBack()) return;
    if (!keys.isHeld(Action::SkipWhileHeld) && !engine_.tasks->anyTask(TaskRule::NoRewinding)) {
        // CARTAGRA.exe's window has a button for the way the player has chosen (0x141260ca8, 0x1405929ac).
        const MessageButtons* const bar = engine_.messageWin().bar.get();
        const bool button = rules_.windowButtonsAsk && bar != nullptr && bar->goBackAsked, usual = engine_.options->skipSpeed == 8;
        if (keys.isPressed(Action::RewindSwitch) || (button && usual)) rewindOn(marks.rewindMode, Action::RewindSwitch);
        if (rules_.fastestRewindSwitch && (keys.isPressed(Action::FastestRewindSwitch) || (button && !usual)))
            rewindOn(marks.fastestRewind, Action::FastestRewindSwitch);
    }

    const Pointers& pointers = input.pointers;
    if (rules_.swipeNeedsFinger && !pointers.flickOverMessage()) return;
    const Point start = pointers[0].start;
    const float drag = pointers.dragX();
    const int direction = engine_.options->dragReversed;
    if (!(direction == 0 ? drag < -kSwipeBack : direction == 1 && kSwipeBack < drag)) return;
    if (start == Point{-1.0f, -1.0f} || engine_.messageWin().areas.at(start) != 1) return;
    // The point moves with what the task draws, the area with the task alone.
    float px = start.x, py = start.y, left = swipeArea_.x, top = swipeArea_.y;
    if (const FiberTask* task = engine_.tasks->current()) {
        px += (task->drawnX ? task->drawnX->value() : 0.0f) + task->x();
        py += (task->drawnY ? task->drawnY->value() : 0.0f) + task->y();
        left += task->x();
        top += task->y();
    }
    if (!(left <= px && px < left + swipeArea_.width && top <= py && py < top + swipeArea_.height)) return;
    if (script.rewindRequest == 2 || marks.swipe == 0) askHistoryAhead();
    marks.swipe = -1;
    engine_.messageWin().swipeStepped.restart(engine_.clock->time().milliseconds());
    script.goBack(false);
    ++marks.swipeStep;
    endAndYield();
}

}  // namespace nyan::luca
