// Choices and the message window in the whole engine, on a made-up game: every way to choose, what the choices end, what is
// saved and gone back to, the questions the player may ask the window.

#include "check.hpp"
#include "made_game.hpp"

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/early_select_win.hpp"
#include "nyan/luca/tasks/select_win.hpp"

namespace luca_tests {

using luca::Action;
using luca::Key;
using luca::LucaGame;
using luca::Op;
using luca::RunMarks;

namespace {

constexpr int kAnswer = 6001;  // the variable of the choice, a byte

MadeGame choiceGame(LucaGame which) {
    MadeGame game(which);
    Assembler code(game.dialect);
    code.message("A line.");
    code.message("Which one?");
    code.choose(kAnswer, "The first$dThe second$dThe third");
    code.message("So be it.");
    code.message("Another line.");
    code.end();
    game.script("opening", code);
    return game;
}

bool choosing(MadePlay& play) {
    return play.until([&] { return play.open(play->selectWin()) && !play->selectWin().notChoosing(); }, 600);
}

// Plays up to the choice, and until its items stand.
bool toChoice(MadePlay& play) {
    const bool there = play.toTitle() && play.play(1) && play.goOn() && play.goOn() && choosing(play);
    play.frames(40);
    return there;
}

// The answer that has been given, once the next message stands.
int answered(MadePlay& play) {
    if (!play.until([&] { return !play.open(play->selectWin()); }, 300) || !play.messageShown()) return -1;
    return play->script().variable(kAnswer);
}

// With keys, the mouse and a finger.
void chooseTests(LucaGame which) {
    const MadeGame game = choiceGame(which);
    for (const int way : {0, 1, 2, 3}) {
        MadePlay play(game);  // (the next time the cursor would begin on the last answer)
        CHECK(toChoice(play));
        CHECK(play->selectWin().itemCount() == 3);
        play.press(Key::Down);
        play.frames(20);
        float x = static_cast<float>(play->width) / 2.0f, y = 0.0f;
        if (const auto* early = dynamic_cast<const luca::EarlySelectWin*>(&play->selectWin())) {
            x = early->middleOf(1).x, y = early->middleOf(1).y;
        } else {
            const auto& item = play->selectWin().itemUnderCursor();
            y = static_cast<float>(item.y) + static_cast<float>(item.height) / 2.0f;
        }
        if (way == 1) play.press(Key::Down);
        if (way < 2) play.press(Key::Decide);
        if (way == 2) play.click(x, y);
        if (way == 3) play.tap(x, y);
        CHECK(answered(play) == (way == 1 ? 2 : 1));
        CHECK(play.noFaults(nameOf(which) + ", choosing"));
    }
}

// What a choice ends when it begins: the ways of going on and of going back, but skipping at a set speed not in CARTAGRA.exe
// (nor in SummerPocketsRB.exe, which goes by its rules). The keys for going back that are held have had their turn.
void marksTests(LucaGame which) {
    const MadeGame game = choiceGame(which);
    MadePlay play(game);
    play->options->skipSpeed = 3;  // else no key is the one for going back at a set speed
    CHECK(play.toTitle() && play.play(1) && play.goOn());
    luca::Keys& keys = play->input->keys;
    const uint64_t back = keys.of(Action::FastestRewindWhileHeld);
    if (which == LucaGame::Cartagra || which == LucaGame::Lunaria || which == LucaGame::Air) CHECK(back != 0);  // Kanon.exe has none
    play->script().watched = [&](const luca::Context& c) {
        if (c.command() != play->script().context().machine().dialect().command(Op::SELECT)) return;
        RunMarks& marks = play->script().marks;
        marks.fastestSkip = true;
        marks.rewindMode = 1;
        marks.fastestRewind = 1;
        keys.held |= back;
    };
    RunMarks begun;
    uint64_t used = 0;
    play->selectWin().whenStarted = [&] { begun = play->script().marks, used = keys.used; };
    CHECK(play.goOn());
    CHECK(choosing(play));
    const bool keeps = luca::selectWinRulesFor(which).startKeepsFastestSkip;
    CHECK(begun.fastestSkip == keeps);
    CHECK(begun.rewindMode == 0);
    CHECK(begun.fastestRewind == 0);
    CHECK((used & back) == back);
}

// Skip mode runs up to the choice, waits there, and goes on after it.
void skipTests(LucaGame which) {
    const MadeGame game = choiceGame(which);
    MadePlay play(game);
    play->options->skipAll = 1;
    CHECK(play.toTitle() && play.play(1) && play.messageShown());
    play->setSkip(true);
    CHECK(choosing(play));
    play.frames(60);
    CHECK(choosing(play));
    play.press(Key::Decide);
    CHECK(play.until([&] { return !play.open(play->selectWin()); }, 300));
    play.frames(60);
    // (LUNARiA.exe's and LITBUS_WIN32.exe's skip mode, 0x4c240b, runs at once and is what the choice ends; LOOPERS.exe goes by its rules.)
    const bool ends = which == LucaGame::Lunaria || which == LucaGame::Loopers || which == LucaGame::LittleBusters;
    CHECK(play.open(play->clearSave()) == !ends);
}

// The mark that a choice comes next belongs to the choice: a window that closes leaves it alone.
void closingTests(LucaGame which) {
    const MadeGame game = choiceGame(which);
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(1) && play.messageShown());
    luca::MessageWin& window = play->messageWin();
    window.choiceNext = window.staysOpen = window.variable26036 = true;
    window.close(0, false);
    CHECK(window.choiceNext);
    if (which == LucaGame::LittleBusters) return;  // it has no such marks
    CHECK(!window.staysOpen);
    CHECK(!window.variable26036);
}

// Saved at the choice, and loaded by another engine: the same choice stands there, and the message before it comes back.
void saveTests(LucaGame which) {
    const MadeGame game = choiceGame(which);
    MadePlay play(game);
    CHECK(toChoice(play));
    CHECK(play.quickSave());
    MadePlay later(game, play.saves);
    CHECK(later.toTitle() && later.quickLoad() && choosing(later));
    later.frames(40);
    CHECK(later->selectWin().itemCount() == 3);
    later.press(Key::Down);
    later.press(Key::Decide);
    CHECK(answered(later) == 1);
    later->script().goBack(false);
    CHECK(choosing(later));
    CHECK(play.noFaults(nameOf(which) + ", saved at a choice"));
    CHECK(later.noFaults(nameOf(which) + ", loaded at a choice"));
}

// The key for the next choice while a block that was read ends without a wait: AIR.exe asks nothing there.
void jumpTests(LucaGame which) {
    for (const bool waits : {true, false}) {
        MadeGame game(which);
        Assembler code(game.dialect);
        code.message("A line.");
        code.message("A longer line, which takes its time.", 0, Assembler::kUndo | (waits ? Assembler::kWait : 0) | Assembler::kFinish);
        code.wait(200);
        code.message("Which one?");
        code.choose(kAnswer, "The first$dThe second");
        code.end();
        game.script("opening", code);
        MadePlay play(game);
        CHECK(play.toTitle() && play.play(1));
        play->scriptMachine().readFlags.setAll(true);
        CHECK(play.goOn());
        CHECK(play.until([&] { return play->messageWin().state >= luca::MessageWin::kVoice; }, 200));
        play->input->keys.setKey(0x91, play->input->keys.of(Action::JumpForward), true);
        play.frames(3);
        play->input->keys.setKey(0x91, play->input->keys.of(Action::JumpForward), false);
        play.frames(3);
        const bool asked = play.open(play->dialog()) || play->messageWin().question != luca::MessageWin::kNoQuestion;
        CHECK(asked == (waits || which != LucaGame::Air));
    }
}

}  // namespace

void gameChoiceTests() {
    for (const LucaGame which : madeGames) {
        chooseTests(which);
        marksTests(which);
        skipTests(which);
        closingTests(which);
        saveTests(which);
        jumpTests(which);
    }
}

}  // namespace luca_tests
