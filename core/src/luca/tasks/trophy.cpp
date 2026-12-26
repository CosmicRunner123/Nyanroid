#include "nyan/luca/tasks/trophy.hpp"

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"

namespace nyan::luca {

TrophyRules trophyRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::Kanon: return {14};
        case LucaGame::Cartagra: return {21};
        case LucaGame::Lunaria: return {14};
        case LucaGame::Air: return {15};
        default: return {};  // LOOPERS.exe, SummerPocketsRB.exe: the number stands in code that can't be read
    }
}

// Left out: the names for Steam that INIT makes, asking Steam for the state (0x1402d4940, 0x1402d4e60) and its answers
// (0x1402d4e10 to 0x1402d5460).
Trophy::Trophy(Engine& engine) : Task(*engine.tasks), rules_(trophyRulesFor(engine.game)) {}

bool Trophy::mark(int trophy) {
    if (trophy < 0 || (rules_.count > 0 && trophy >= rules_.count)) return false;
    const size_t at = static_cast<size_t>(trophy);
    if (at >= given_.size()) given_.resize(at + 1);
    if (given_[at]) return false;
    given_[at] = true;
    return true;
}

void Trophy::give(int trophy) {
    if (mark(trophy) && onNew) onNew(trophy);
    if (rules_.count == 0) return;
    for (int other = 1; other < rules_.count; ++other) {
        if (!given(other)) return;
    }
    if (mark(0) && onNew) onNew(0);
}

}  // namespace nyan::luca
