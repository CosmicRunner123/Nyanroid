// Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_battle_games.hpp"

#include "nyan/luca/battle_words.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/tasks/litbus_battle.hpp"
#include "nyan/luca/tasks/litbus_battle_pages.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"

namespace nyan::luca {

namespace {

constexpr uint32_t kIcons = 0x7a5a98;                          // tags of small pictures, by BattleWords::Thing::icon
constexpr uint32_t kNextItem = 0x7946a4, kNoItem = 0x79b194;  // what parts two items of a choice; an item that can't be chosen
constexpr int kNothing = 0x8d, kNever = 0xff;                  // things that stand for an empty place

}  // namespace

const BattleTables& LitbusBattleGames::tables() {
    if (!tables_) tables_ = std::make_unique<const BattleTables>(readBattleTables(*engine_.exe));
    return *tables_;
}

void LitbusBattleGames::battleFunction(Context& c) {
    OperandReader& in = c.operands();
    const int32_t answer = in.i16();
    const int function = in.i16();
    const auto variable = [&] { return c.read(in.i16()); };
    BattleRules rules(tables(), {[&](int32_t number) { return c.read(number); },
                                 [&](int32_t number, int32_t value) { c.write(number, value); }, c.random});
    switch (function) {
        case 100: c.write(answer, rules.find(variable())); break;
        case 101: {  // the exe takes the numbers up to 255 out of whatever lies behind the 142 things
            const BattleWords::Thing* const thing =
                engine_.script().commands().battleWords.thing(variable() & 0xff);
            c.write(0x1826, thing != nullptr ? thing->value : 0);
            c.write(0x1827, thing != nullptr ? thing->icon : 0);
            break;
        }
        case 102: {
            const int32_t side = in.i16(), person = variable(), other = variable();
            rules.throwThings(side, person, other);
            break;
        }
        case 103: rules.raiseThings(variable()); break;
        case 104: rules.turn(); break;
        case 105: rules.strongTurn(); break;
        case 106: rules.judge(); break;
        case 107: rules.throwFixed(2); break;
        case 108: rules.throwFixed(3); break;
        case 200: c.write(answer, rules.choosePerson()); break;
        case 201: {
            const int32_t situation = variable(), person = variable(), known = variable();
            rules.giveTitle(situation, person, known);
            break;
        }
        case 300: c.write(answer, rules.kindOf(in.i16())); break;
        default: break;
    }
}

void LitbusBattleGames::battle(Context& c) {
    if (LitbusBattle* const page = battlePage<LitbusBattle>(engine_)) page->startFromScript(c);
}

bool LitbusBattleGames::battleAhead(Context& walker) {
    LitbusBattle* const page = battlePage<LitbusBattle>(engine_);
    return page ? page->ahead(walker) : LittleBustersGames::battleAhead(walker);
}

bool LitbusBattleGames::hidesDate() const {
    const auto open = [](const Task* page) { return page && page->startedWithParents(); };
    return open(battlePage<LitbusBattle>(engine_)) || open(battlePage<LitbusBattleVs>(engine_)) || open(battlePage<LitbusRankWindow>(engine_)) ||
           open(battlePage<LitbusBattleRanking>(engine_));
}

std::u16string LitbusBattleGames::nameOf(int thing, size_t language) const {
    const BattleWords::Thing* const it = engine_.script().commands().battleWords.thing(thing);
    if (it == nullptr) return {};
    return utf8ToUtf16(engine_.exe->wideString(engine_.exe->u32(kIcons + 4 * static_cast<uint32_t>(it->icon)))) + it->name[language];
}

// I the variable for the answer, I unused, I the choice's id, I whether the last item is given as S per language or as the number of a
// thing. The first three items are what person 6 has.
void LitbusBattleGames::chooseAccessory(Context& c) {
    OperandReader& in = c.operands();
    const int32_t variable = in.i16();
    in.i16();
    c.choice.id = in.i16();
    c.shown.what = ShownBlock::kChoiceOfTask;
    c.shown.index = 0;
    const bool ownText = in.i16() != 0;
    const int last = ownText ? 0 : c.value() & 0xff;
    const std::u16string next = utf8ToUtf16(engine_.exe->wideString(kNextItem));
    const std::u16string empty = utf8ToUtf16(engine_.exe->wideString(kNoItem));
    std::array<std::u16string, kMostLanguages> texts;
    for (size_t language = 0; language < 2; ++language) {
        std::u16string& text = texts[language];
        for (const int32_t has : {0x190b, 0x191a, 0x1929}) {
            if (has != 0x190b) text += next;
            const int thing = c.read(has) & 0xff;
            text += thing == kNever || thing == kNothing ? empty : nameOf(thing, language);
        }
        if (ownText) text += next + in.utf16Text().str();
        else if (last != kNothing) text += next + nameOf(last, language);
    }
    engine_.selectWin().setup(variable, -1, c.textNumber, texts);
    MessageWin& win = engine_.messageWin();
    if (c.shown.index == 0) win.textsOff();
    win.pageMode = 0;
    c.running = c.notAtEnd = false;
}

}  // namespace nyan::luca
