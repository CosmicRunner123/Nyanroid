#pragma once

// The battles behind the script's commands in LITBUS_WIN32.exe: BTFUNC (battle_rules.hpp), BATTLE (litbus_battle.hpp) and
// BT_ACCESSORY_SELECT.

#include <memory>
#include <string>

#include "nyan/luca/battle_rules.hpp"
#include "nyan/luca/tasks/little_busters_games.hpp"

namespace nyan::luca {

class Engine;

class LitbusBattleGames : public LittleBustersGames {
public:
    explicit LitbusBattleGames(Engine& engine) : engine_(engine) {}

    void battleFunction(Context& context) override;   // 0x515190, case 91
    void chooseAccessory(Context& context) override;  // 0x5164a0, case 94
    void battle(Context& context) override;           // 0x5164a0, case 92: cBattle's
    bool battleAhead(Context& walker) override;       // 0x56f950
    bool hidesDate() const override;

private:
    const BattleTables& tables();
    std::u16string nameOf(int thing, size_t language) const;  // with the tag of the small picture before it

    Engine& engine_;
    std::unique_ptr<const BattleTables> tables_;
};

}  // namespace nyan::luca
