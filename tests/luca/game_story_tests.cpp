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
    CHECK(play.noFaults(nameOf(which) + ", a story"));
}

}  // namespace

void gameStoryTests() {
    for (const LucaGame which : kMadeGames) storyTests(which);
}

}  // namespace luca_tests
