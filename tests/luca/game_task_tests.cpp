// The games' own tasks, as a script starts and ends them, in a made-up game: every one a script can name begins, lies under two
// messages and goes, also when the game is saved and loaded, the language changes and the device loses its pictures meanwhile.

#include <algorithm>
#include <string>
#include <vector>

#include "check.hpp"
#include "made_game.hpp"

#include "nyan/luca/tasks/script.hpp"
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

// The batting practice: left for the title, begun again, its device lost, its language changed, its menu opened and closed. (The made-up
// exe has none of the films the figures show later on, so it isn't played to its end here.)
void practice() {
    MadeGame game(LucaGame::LittleBusters);
    game.tables["_task"] = Out().nul("task::PtParameterUp").data;  // with it the game's own tasks are numbered, and end with the story
    Assembler s(game.dialect);
    s.message("Before it.");
    s.add(Op::PT, Out().nul("18").nul("0").nul("0"));
    s.message("After it.");
    s.message("Still after it.");
    s.end();
    game.script("practice", s);
    const int script = game.number("practice");

    MadePlay play(game);
    CHECK(play.toTitle());
    // The made-up game has none of its sounds and pictures.
    const auto noOtherFaults = [](MadePlay& of, const char* where) {
        std::erase_if(of.host.faults, [](const std::string& fault) { return fault.starts_with("no file "); });
        return of.noFaults(where);
    };
    const auto begins = [&] {
        CHECK(play.play(script) && play.goOn());
        luca::Task* const task = play->findTask("task::Pt");
        CHECK(task != nullptr && play.until([&] { return play.open(*task); }, 600));
        return task;
    };
    begins();
    play.frames(200);
    CHECK(play.toTitle());
    CHECK(noOtherFaults(play, "the practice, left"));

    luca::Task* const task = begins();
    play.frames(100);
    play.host.lose();
    play->textures->restore();
    for (const auto language : play->languages()) {
        play->setLanguage(language);
        play.frames(20);
    }
    for (int i = 0; i < 20; ++i) play.press(Key::Decide), play.frames(20);
    CHECK(play.open(*task));
    play.press(Key::Escape);  // its menu, and away again
    play.frames(60);
    play.press(Key::Escape);
    play.frames(60);
    CHECK(play.open(*task));
    CHECK(play.toTitle());
    CHECK(noOtherFaults(play, "the practice, left again"));
}

}  // namespace

void gameTaskTests() {
    if (std::find(madeGames.begin(), madeGames.end(), LucaGame::LittleBusters) != madeGames.end()) practice();
    for (const LucaGame which : madeGames) {
        MadeGame game(which);
        std::vector<std::string> names = MadePlay(game)->gameTaskNames();
        Out table;
        for (const std::string& name : names) table.nul(name);
        game.tables["_task"] = table.data;
        // SummerPocketsRB.exe: most of its tasks have no code here (UnreadTask), so a few of them say as much as all.
        // LITBUS_WIN32.exe: the batting practice begins with a command of its own, and its explanations with it; TASK can't name them.
        const auto left = [&](size_t i) {
            if (names[i] == "task::Pt" || names[i] == "task::PtEvent") return true;
            return which == LucaGame::SummerPocketsRB && i > 3 && i + 6 < names.size();
        };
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
            s.add(Op::TASK, Out().i16(number).i16(map ? 6001 : !early ? 0 : wires ? 0x6584 : endOf(names[i])).i16(0));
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
            if (kept && !(second.toTitle() && second.quickLoad() && ends())) bad("doesn't end after loading", second);
            CHECK(second.noFaults(name + ", loaded"));
        }
    }
}

}  // namespace luca_tests
