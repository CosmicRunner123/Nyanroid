// The commands of Little Busters!' small games: tasks/little_busters_games.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/little_busters_games.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/litbus_match_rules.hpp"

namespace nyan::luca {
namespace {

struct ContextVariables : MatchRules::Variables {
    explicit ContextVariables(Context& context) : context(context) {}
    int32_t read(int number) const override { return context.read(number); }
    void write(int number, int32_t value) override { context.write(number, value); }
    Context& context;
};

}  // namespace

void LittleBustersGames::smallGame(Engine& engine, Context& context) {
    MatchRules::Tables tables;
    if (engine.exe) {
        for (const ExeRow& row : readExeTable(*engine.exe, little_busters::kStrokeDirections))
            tables.directions.push_back(static_cast<int8_t>(row[0].number));
        tables.throws = readExeNumbers(*engine.exe, little_busters::kThrowKinds);
    }
    ContextVariables variables(context);
    MatchRules rules(variables, context.random, tables);
    const int function = context.operands().i16();
    if (function != 100) return rules.run(function);
    const int32_t side = context.value(), slot = context.value();
    rules.findPlayer(side, slot);
}

}  // namespace nyan::luca
