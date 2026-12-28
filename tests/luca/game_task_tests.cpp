// The games' own tasks, as a script starts and ends them, in a made-up game: every one a script can name begins, lies under two
// messages and goes, also when the game is saved and loaded, the language changes and the device loses its pictures meanwhile.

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

void gameTaskTests() {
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
            s.add(Op::TASK, Out().i16(number).i16(map ? 6001 : !early ? 0 : wires ? 0x6584 : names[i] == "task::M134" ? -1 : 1).i16(0));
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
            // (LITBUS_WIN32.exe's hold the story until they stand; the player can't save before.)
            if (which == LucaGame::LittleBusters) {
                int turn = 0;  // two of them wait for a key
                const bool stands = first.until([&] {
                    first.hold(Key::Decide, turn % 60 > 56);
                    return ++turn % 60 == 30 && first.messageStands();
                }, 1200);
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
