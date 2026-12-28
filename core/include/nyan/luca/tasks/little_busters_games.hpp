#pragma once

// The games inside LITBUS_WIN32.exe: the ranking battles, the party's fights, baseball practice, the small games. The script
// machine only knows their commands; whoever plays them fills these functions. The plain versions answer nothing and hold nothing
// up, so that the story goes on without them. Addresses are LITBUS_WIN32.exe's.
//
// A function that takes a context reads its operands from it (script_ops_litbus.cpp says which) and may stop the frame's run with
// context.running = false or have the command come again with context.repeat().

#include <cstdint>

#include "nyan/luca/context.hpp"

namespace nyan::luca {

class LittleBustersGames {
public:
    virtual ~LittleBustersGames() = default;

    // Variable 24005: the table at 0xa65ab0, 20 fighters by 20, `row` from variable 6074 and `column` from 6073. The caller has
    // looked that both are 0 to 19.
    virtual int32_t matchTable(int32_t /*row*/, int32_t /*column*/) const { return 0; }

    // One of the four pages of the fights is open (0x4388f0 of 0xf99910, 0xfa4b88, 0xf98d68 and 0xfa36d8): no date on the scene.
    virtual bool hidesDate() const { return false; }

    // BTFUNC: H the variable for the answer, H function; what follows is by the function (0x515190). Most leave their answer in
    // the variable.
    virtual void battleFunction(Context& /*context*/) {}
    // BATTLE: the operands are cBattle's own (0x56c1a0). The frame's run has ended already.
    virtual void battle(Context& /*context*/) {}
    // A look ahead for files comes to a BATTLE: it asks for what the fight needs (cBattle slot 62). True: the walk ends here, which
    // is so for the function 10 alone.
    virtual bool battleAhead(Context& walker) { return walker.operands().i16() == 10; }
    // BT_ACCESSORY_SELECT (0x5164a0): a choice among the things a fighter owns.
    virtual void chooseAccessory(Context& /*context*/) {}
    // PTFUNC with the function 0, in the main context alone (0x5c5210).
    virtual void partyFunction(Context& /*context*/, int32_t /*first*/, int32_t /*second*/, int32_t /*third*/) {}
    // PT (0x595090). The frame's run has ended already.
    virtual void party(Context& /*context*/, int32_t /*first*/, int32_t /*second*/, int32_t /*third*/) {}
    // A look ahead comes to a PT (0x59b010). True: the walk ends here, but for the first value 20.
    virtual bool partyAhead(Context& /*walker*/, int32_t first, int32_t /*second*/, int32_t /*third*/) { return first != 20; }
    // GMFUNC: H function (0x515190): the rules of the match (litbus_match_rules.hpp).
    virtual void smallGame(Engine& engine, Context& context);
    // LBFUNC: H function (0x515190).
    virtual void baseball(Context& /*context*/) {}
};

}  // namespace nyan::luca
