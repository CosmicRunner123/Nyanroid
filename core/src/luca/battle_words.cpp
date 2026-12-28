#include "nyan/luca/battle_words.hpp"

#include "nyan/luca/script_ops.hpp"

namespace nyan::luca {

bool BattleWords::read(int function, OperandReader& in) {
    if (function == 0) {
        things.assign(kThings, {});
        for (Thing& thing : things) {
            thing.kind = static_cast<int8_t>(in.s8());
            thing.value = static_cast<int8_t>(in.s8());
            thing.icon = static_cast<int8_t>(in.s8());
            for (std::u16string& name : thing.name) name = in.utf16Text().str();
        }
        return true;
    }
    if (function == 1) {
        parts.assign(kParts, {});
        for (auto& part : parts) {
            for (std::u16string& text : part) text = in.utf16Text().str();
        }
        return true;
    }
    return false;
}

std::u16string BattleWords::title(int first, int second, int language, const std::u16string& between) const {
    const auto part = [&](int number) -> const std::u16string* {
        // 0x57aa90: the first one of the list is number 1.
        const bool there = number >= 1 && static_cast<size_t>(number) <= parts.size();
        return there ? &parts[static_cast<size_t>(number) - 1][static_cast<size_t>(language)] : nullptr;
    };
    std::u16string all;
    if (const std::u16string* one = part(first)) all = *one;
    if (const std::u16string* two = part(second)) {
        if (language == 1) all += between;
        all += *two;
    }
    return all;
}

}  // namespace nyan::luca
