#include "nyan/luca/tasks/voice_adjust.hpp"

#include <algorithm>
#include <optional>
#include <vector>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/params.hpp"
#include "nyan/luca/tasks/app.hpp"

namespace nyan::luca {

SampleVoiceAdjust::SampleVoiceAdjust(Engine& engine) : Task(*engine.tasks), engine_(engine) {}

void SampleVoiceAdjust::readTable(const Bytes& table, int characters, std::array<int32_t, kCharacters>& first,
                                  std::array<int32_t, kCharacters>& second) {
    if (table.empty()) return;
    const int count = std::min(characters, static_cast<int>(kCharacters));  // the exe has no such limit, and no game so many
    TableReader reader(table);  // a number the table has no room for is 0
    const std::vector<int32_t> values = readSampleVoiceVolumes(reader, count);
    for (size_t i = 0; i < values.size(); ++i) first[i] = second[i] = values[i];
}

// Kanon.exe 0x14030f3e0
void SampleVoiceAdjust::init() {
    const std::optional<int> id = engine_.files->find(FileKind::Scripts, "_samplevoice_volume");
    if (!id) return;
    readTable(engine_.files->read(FileKind::Scripts, *id), static_cast<int>(engine_.app().voices().characters.size()), fromTable, volume);
}

}  // namespace nyan::luca
