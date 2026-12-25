#pragma once

#include "nyan/luca/game_files.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_output.hpp"
#include "nyan/luca/sound_player.hpp"

namespace nyan::luca {

// The sounds' files as the engine has them: found in the archives, read by the loader, handed to the output without a
// copy. A sound keeps its file for as long as it plays, whatever the loader lets go of.
class LoaderSounds final : public SoundFiles {
public:
    LoaderSounds(const GameFiles& files, Loader& loader) : files_(files), loader_(loader) {}

    static FileKind kind(SoundArchive archive) {
        switch (archive) {
        case SoundArchive::Music: return FileKind::Music;
        case SoundArchive::Effect: return FileKind::Effects;
        case SoundArchive::Voice: return FileKind::Voices;
        case SoundArchive::System: break;
        }
        return FileKind::SystemSounds;
    }

    std::optional<SoundFile> find(const std::vector<SoundArchive>& archives, int id) override {
        for (const SoundArchive archive : archives) {
            if (auto file = describeSound(files_, archive, id)) return file;
        }
        return std::nullopt;
    }

    bool load(const SoundFile& file, int id) override { return loader_.get(kind(file.archive), id) != nullptr; }

    // For SoundMixer::setData().
    static SoundMixer::Data data(Loader& loader) {
        return [&loader](const SoundFile& file, int id) -> std::shared_ptr<const Bytes> {
            std::shared_ptr<const LoadedFile> loaded = loader.read(kind(file.archive), id);
            if (!loaded || loaded->data.empty()) return nullptr;
            return {loaded, &loaded->data};
        };
    }

private:
    const GameFiles& files_;
    Loader& loader_;
};

}  // namespace nyan::luca
