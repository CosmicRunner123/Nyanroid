#include "nyan/luca/tasks/trophy.hpp"

#include <algorithm>
#include <array>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/save_file.hpp"

namespace nyan::luca {

TrophyRules trophyRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::Kanon: return {14};
        case LucaGame::Harmonia: return {21};     // 0x1402b5e00
        case LucaGame::KousaiToshi: return {10};  // 0x14030f610
        case LucaGame::Cartagra: return {21};
        case LucaGame::Lunaria: return {14};
        case LucaGame::SnowGlobe: return {12};    // 0x1402dc060
        case LucaGame::Air: return {15};
        case LucaGame::LittleBusters: return {28, false};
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
    if (!rules_.lastGivesFirst && trophy == 0) return;
    if (mark(trophy)) tell(trophy);
    if (rules_.count == 0 || !rules_.lastGivesFirst) return;
    for (int other = 1; other < rules_.count; ++other) {
        if (!given(other)) return;
    }
    if (mark(0)) tell(0);
}

void Trophy::tell(int trophy) {
    if (saves_) saves_->write(kFile, writeFile(given_));
    if (onNew) onNew(trophy);
}

namespace {
constexpr std::array<uint8_t, 4> kMark{'N', 'Y', 'T', '1'};
}

std::vector<bool> Trophy::readFile(ByteSpan data) {
    std::vector<bool> given;
    if (data.size() < kMark.size() || !std::equal(kMark.begin(), kMark.end(), data.begin())) return given;
    for (const uint8_t one : data.subspan(kMark.size())) given.push_back(one == 1);
    return given;
}

Bytes Trophy::writeFile(const std::vector<bool>& given) {
    Bytes data(kMark.begin(), kMark.end());
    for (const bool one : given) data.push_back(one ? 1 : 0);
    return data;
}

void Trophy::keepIn(SaveStorage& saves) {
    saves_ = &saves;
    const std::vector<bool> given = readFile(saves.read(kFile));
    for (size_t i = 0; i < given.size(); ++i) {
        if (given[i]) restore(static_cast<int>(i));
    }
}

}  // namespace nyan::luca
