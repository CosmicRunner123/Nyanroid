#include "nyan/luca/script_reach.hpp"

#include <algorithm>
#include <functional>
#include <vector>

#include "nyan/luca/script_expression.hpp"
#include "nyan/luca/script_vm.hpp"

namespace nyan::luca {

namespace {

std::string lower(std::string name) {
    for (char& c : name)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return name;
}

// Everything a run from `starts` can come to. `follow`: constant conditions go their one way only.
std::set<int32_t> reachable(const ScriptFile& script, const ScriptDialect& dialect, const std::set<int32_t>& starts, bool follow) {
    std::set<int32_t> reached;
    std::vector<int32_t> open(starts.begin(), starts.end());
    open.push_back(0);
    while (!open.empty()) {
        const int32_t at = open.back();
        open.pop_back();
        if (at < 0 || at >= script.size() || !reached.insert(at).second) continue;
        const ScriptInstruction one = script.at(at);
        if (one.command == ScriptInstruction::kEnd || one.next <= at) continue;
        const Op op = dialect.op(one.command);
        bool goesOn = true, jumps = true;
        const DecodedOperands operands = decodeOperands(one, dialect);
        switch (op) {
            case Op::GOTO: goesOn = false; break;
            case Op::END: goesOn = false; break;
            case Op::RETURN: case Op::FARRETURN:
                goesOn = dialect.returnForgets && operands.present(0) && operands.integer(0) < 0;
                break;
            case Op::JUMP: case Op::FARCALL: {
                goesOn = op == Op::FARCALL;
                jumps = std::any_of(operands.list.begin(), operands.list.end(), [&](const Operand& o) {
                    return !o.text.empty() && lower(o.text.utf8()) == lower(script.name());
                });
                break;
            }
            case Op::IFY: case Op::IFN:
                if (const std::optional<int32_t> value = follow ? constantCondition(one, dialect) : std::nullopt) {
                    jumps = (*value != 0) == (op == Op::IFY);
                    goesOn = !jumps;
                }
                break;
            default: break;
        }
        if (goesOn) open.push_back(one.next);
        if (!jumps) continue;
        for (const Operand& o : operands.list)
            if (o.type == OperandType::Label && o.present) open.push_back(o.value);
    }
    return reached;
}

}  // namespace

std::optional<int32_t> constantCondition(const ScriptInstruction& instruction, const ScriptDialect& dialect) {
    const DecodedOperands operands = decodeOperands(instruction, dialect);
    if (operands.list.empty() || operands.list[0].type != OperandType::Expression || !operands.list[0].present) return std::nullopt;
    const Operand& condition = operands.list[0];
    if (condition.text.empty()) return dialect.twoRanks ? 0 : condition.value;
    const std::u16string text = condition.text.str();
    const bool plain = std::all_of(text.begin(), text.end(), [](char16_t c) { return c < 0x80 && std::string_view("0123456789+-*/%=!<>&|() ").find(static_cast<char>(c)) != std::string_view::npos; });
    if (!plain) return std::nullopt;
    if (dialect.twoRanks) return evaluateTwoRanks(condition.text.utf8(), [](int32_t) { return 0; });
    size_t used = 0;
    const int32_t value = plainExpression(text, used);
    return used == text.size() ? std::optional(value) : std::nullopt;
}

void addCalledPlaces(const ScriptFile& script, const ScriptDialect& dialect, std::map<std::string, std::set<int32_t>>& called) {
    for (int32_t at = 0;;) {
        const ScriptInstruction one = script.at(at);
        if (one.command == ScriptInstruction::kEnd || one.next <= at) return;
        at = one.next;
        const Op op = dialect.op(one.command);
        if (op != Op::JUMP && op != Op::FARCALL) continue;
        std::string name;
        int32_t place = 0;
        for (const Operand& o : decodeOperands(one, dialect).list) {
            if (o.type == OperandType::Label) place = o.value;
            else if (name.empty() && !o.text.empty() && o.type != OperandType::Expression) name = lower(o.text.utf8());
        }
        called[name].insert(place);
    }
}

std::set<int32_t> behindConstants(const ScriptFile& script, const ScriptDialect& dialect, const std::set<int32_t>& starts) {
    std::set<int32_t> all = reachable(script, dialect, starts, false);
    for (const int32_t at : reachable(script, dialect, starts, true)) all.erase(at);
    return all;
}

}  // namespace nyan::luca
