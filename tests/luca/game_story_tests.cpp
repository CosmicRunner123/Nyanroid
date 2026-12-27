// The whole engine on a made-up game (made_game.hpp): it starts, its title comes, a script is played to its end, saved and
// loaded, for every game there are rules for.

#include "check.hpp"
#include "made_game.hpp"

#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace luca_tests {

using luca::Key;
using luca::LucaGame;
using luca::Op;

namespace {

// Every fault the host took note of is one here.
void noFaults(const MadePlay& play, const MadeGame& game, const char* where) {
    for (const std::string& fault : play.host.faults) std::printf("     %s, %s: %s\n", nameOf(game.game).c_str(), where, fault.c_str());
    CHECK(play.host.faults.empty());
}

// A new game, line by line, up to the question at its end, and back at the title.
void storyTests(LucaGame which) {
    MadeGame game(which);
    MadePlay play(game);
    CHECK(play.toTitle());
    CHECK(play.play(1));
    CHECK(play.goOn());
    CHECK(play.goOn());
    // The note at the end of a scenario, then the title.
    CHECK(play.until([&] { return play.open(play->clearSave()); }));
    CHECK(play.toTitle());
    CHECK(play->systemData().scriptPlayed(1));
    noFaults(play, game, "a story");
}

}  // namespace

void gameStoryTests() {
    for (const LucaGame which : kMadeGames) storyTests(which);
}

}  // namespace luca_tests
