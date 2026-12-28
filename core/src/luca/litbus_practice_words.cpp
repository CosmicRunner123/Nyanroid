#include "nyan/luca/litbus_practice_words.hpp"

namespace nyan::luca::practice {

Words::Words(const ExeImage& exe) {
    // LITBUS_WIN32.exe: the announcements 0x5a7c40 to 0x5a8ca0, and the lines 0x5c87b0 to 0x5cd6a5.
    scan(exe, 0x5a7c40, 0x5a8e10);
    scan(exe, 0x5c87b0, 0x5cd6b0);
}

void Words::scan(const ExeImage& exe, uint64_t from, uint64_t to) {
    if (!exe.contains(from, to - from)) return;
    const Bytes code = exe.read(from, to - from);
    constexpr uint8_t kPush = 0x68;
    for (size_t at = 0; at + 15 <= code.size(); ++at) {
        if (code[at] != kPush || code[at + 5] != kPush || code[at + 10] != kPush) continue;
        const uint32_t english = readLE32(&code[at + 1]), japanese = readLE32(&code[at + 6]), voice = readLE32(&code[at + 11]);
        if (voice == 0 || 0xffff < voice || !exe.contains(english, 2) || !exe.contains(japanese, 2)) continue;
        std::vector<Text>& texts = found_[static_cast<int>(voice)];
        bool known = false;
        for (const Text& text : texts) known = known || (text.japanese == japanese && text.english == english);
        if (!known) texts.push_back({japanese, english});
    }
}

Words::Text Words::find(int voice, int which) const {
    const auto it = found_.find(voice);
    if (it == found_.end() || which < 0 || static_cast<size_t>(which) >= it->second.size()) return {};
    return it->second[static_cast<size_t>(which)];
}

}  // namespace nyan::luca::practice
