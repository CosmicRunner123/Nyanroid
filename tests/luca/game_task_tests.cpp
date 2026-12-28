// The games' own tasks, as a script starts and ends them, in a made-up game: every one a script can name begins, lies under two
// messages and goes, also when the game is saved and loaded, the language changes and the device loses its pictures meanwhile.

#include <algorithm>
#include <string>
#include <vector>

#include "check.hpp"
#include "made_game.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

#include "nyan/luca/texture_store.hpp"

namespace luca_tests {

using luca::Key;
using luca::LucaGame;
using luca::Op;

namespace {

// LITBUS_WIN32.exe: the state that ends a task of a scene, where it has one.
int endOf(const std::string& name) {
    if (name == "task::M134") return -1;
    if (name == "task::Sekizou") return 30;
    if (name == "task::Sword" || name == "task::Laser") return 20;
    return 1;
}

// LITBUS_WIN32.exe's question inside the story, 0x54ee20: three buttons, of which the second is lit; the answer is variable 6001.
void infoSelectTest() {
    MadeGame game(LucaGame::LittleBusters);
    Out table;
    table.nul("task::InfoSelect");
    game.tables["_task"] = table.data;
    Assembler s(game.dialect);
    s.picture(0, 0, 700);
    s.draw(4);
    s.message("Before it.");
    s.add(Op::TASK, Out().i16(1).i16(3).i16(0));
    s.message("Behind it.");
    s.end();
    game.script("asks", s);
    MadePlay play(game);
    CHECK(play.toTitle());
    const auto answer = [&] { return play->script().variable(6001); };
    luca::Task* const task = play->findTask("task::InfoSelect");
    CHECK(task != nullptr);
    if (!task) return;
    const auto asks = [&](int snap) {
        play->options->snapPointer = snap;
        const bool there = play.play(game.number("asks")) && play.goOn() && play.until([&] { return play.open(*task); }, 300);
        play.frames(30);
        CHECK(there && answer() == 1 && play->script().context().shown.what == 102);
        return there;
    };
    const auto goesOn = [&] {
        const bool gone = play.messageShown();
        CHECK(gone && !play.open(*task));
        play.toTitle();
    };
    if (!asks(0)) return;
    play.press(Key::Right);
    CHECK(answer() == 2);
    play.press(Key::Right);
    CHECK(answer() == 0);
    CHECK(play.open(*task));
    // (As in a message the left key also goes back one, 0x4a9614, unless the options give it to nothing.)
    luca::InputOptions free;
    free.left = 1;
    play->input->setOptions(free);
    play.press(Key::Left);
    CHECK(answer() == 2);
    // The system menu, the log and the quick save open over it, and it stays.
    CHECK(play.quickSave());
    CHECK(play.open(*task) && answer() == 2);
    play.press(Key::Escape);
    play.frames(40);
    CHECK(play.open(play->systemMenu()));
    play.press(Key::Escape);
    play.frames(60);
    CHECK(!play.open(play->systemMenu()) && play.open(*task));
    play.press(Key::Decide);
    CHECK(answer() == 2);
    goesOn();
    // It is asked again after a load.
    CHECK(play.quickLoad());
    CHECK(play.until([&] { return play.open(*task); }, 600) && answer() == 1);
    play.frames(30);
    play->input->keys.setCode(luca::Keys::kCodeY, true);
    play.frames(3);
    play->input->keys.setCode(luca::Keys::kCodeY, false);
    play.frames(3);
    CHECK(answer() == 0);
    goesOn();
    CHECK(play.noFaults("InfoSelect"));
}

}  // namespace

void gameTaskTests() {
    if (std::find(madeGames.begin(), madeGames.end(), LucaGame::LittleBusters) != madeGames.end()) infoSelectTest();
    for (const LucaGame which : madeGames) {
        MadeGame game(which);
        std::vector<std::string> names = MadePlay(game)->gameTaskNames();
        Out table;
        for (const std::string& name : names) table.nul(name);
        game.tables["_task"] = table.data;
        // SummerPocketsRB.exe: most of its tasks have no code here (UnreadTask), so a few of them say as much as all.
        const auto left = [&](size_t i) { return which == LucaGame::SummerPocketsRB && i > 3 && i + 6 < names.size(); };
        for (size_t i = 0; i < names.size(); ++i) {
            if (left(i)) continue;
            const int number = static_cast<int>(i) + 1;
            Assembler s(game.dialect);
            s.picture(0, 0, 700);
            s.draw(4);
            s.message("Before it.");
            const bool map = names[i] == "task::MapSelectRB";  // a choice: its first number is the variable for the answer
            // LITBUS_WIN32.exe's begin with 0 and go through states of their own.
            const bool early = which == LucaGame::LittleBusters;
            const bool wires = names[i] == "task::Densen";  // its number is the first of three pictures: two of them move in their own ways
            s.add(Op::TASK, Out().i16(number).i16(map ? 6001 : wires ? 0x6581 : early ? 0 : 1).i16(3));
            s.message("Over it.");
            s.message("Still over it.");
            // LITBUS_WIN32.exe 0x554460: with nothing for its second number it would hold the story for good.
            const bool words = names[i] == "task::MojiKm9510";
            s.add(Op::TASK, Out().i16(number).i16(map ? 6001 : !early ? 0 : wires ? 0x6584 : words ? 2 : endOf(names[i])).i16(words ? 1 : 0));
            s.message("After it.");
            s.end();
            game.script("task" + std::to_string(number), s);
        }

        MadePlay first(game);
        CHECK(first.toTitle());
        for (size_t i = 0; i < names.size(); ++i) {
            if (left(i)) continue;
            const std::string name = nameOf(which) + " " + names[i];
            const auto bad = [&](const char* what, MadePlay& play) {
                std::printf("  %s, %s: %s\n", name.c_str(), what, play.state().c_str());
                CHECK(false);
            };
            const int script = game.number("task" + std::to_string(i + 1));
            if (!first.play(script) || !first.goOn()) { bad("can't start", first); first.toTitle(); continue; }
            // To the title from the middle of it.
            first.frames(30);
            if (!first.toTitle()) bad("keeps the title from coming", first);
            CHECK(first.noFaults(name + ", left"));
            if (!first.play(script) || !first.goOn()) { bad("can't start again", first); first.toTitle(); continue; }
            // Two end rolls go with their song, and the made-up one is short and begins again: back to the title from their middle. A page
            // is closed with a key.
            if (name.ends_with("::ED02") || name.ends_with("::ED04") || (which == LucaGame::LittleBusters && name.ends_with("::Status"))) {
                luca::Task* const task = first->findTask(names[i]);
                first.frames(400);
                if (task == nullptr || !first.open(*task)) bad("isn't there", first);
                if (name.ends_with("::Status")) {
                    for (int k = 0; k < 3 && first.open(*task); ++k) first.press(Key::Cancel), first.frames(60);
                    if (first.open(*task)) bad("doesn't close", first);
                }
                first.toTitle();
                CHECK(first.noFaults(name + ", closed"));
                continue;
            }
            // (LITBUS_WIN32.exe's hold the story until they stand; the player can't save before.)
            if (which == LucaGame::LittleBusters) {
                int turn = 0;  // two of them wait for a key
                const bool stands = first.until([&] {
                    first.hold(Key::Decide, turn % 60 > 56);
                    return ++turn % 60 == 30 && first.messageStands();
                }, 4000);
                first.hold(Key::Decide, false);
                if (!stands) bad("holds the story", first);
            }
            first.frames(20);
            const bool kept = first.quickSave();
            if (!kept) bad("can't be saved", first);
            for (const auto language : first->languages()) {
                first->setLanguage(language);
                first.frames(6);
            }
            first.host.lose();
            first->textures->restore();
            int took = 0;
            first.eachFrame = [&] { ++took; };
            if (!first.playToEnd()) { bad("doesn't end", first); first.toTitle(); continue; }
            CHECK(first.noFaults(name + ", played"));

            MadePlay second(game, first.saves);
            // One's credits last ten minutes: back to the title from their middle.
            const auto ends = [&] {
                if (took < 1000) return second.playToEnd();
                for (int i = 0; i < 30; ++i) second.press(Key::Decide, 5);
                return second.toTitle();
            };
            // LITBUS_WIN32.exe 0x55b750 holds the story for a line though its page isn't there: no message can lie within it.
            if (name.ends_with("::Tnr")) continue;
            if (kept && !(second.toTitle() && second.quickLoad() && ends())) bad("doesn't end after loading", second);
            CHECK(second.noFaults(name + ", loaded"));
        }
    }
}

}  // namespace luca_tests
