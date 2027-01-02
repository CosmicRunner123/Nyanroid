// The menus' voices: what an entry says when it is chosen, and a character's sample on the options' page Voice.
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/texture_store.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/voice_adjust.hpp"

namespace nyan::luca {

namespace {

constexpr int kSilence = 0x14;  // the sample on show ends
constexpr int kSample = 0x15;   // of a character's voice
constexpr int kFirstSample = 65000;  // ids of the system sounds from here on are the samples

// Which sample belongs to a character of _voice_param. Kanon.exe 0x140469400 and LUNARiA.exe (made in 0x1402de650) have a table;
// CARTAGRA.exe 0x140355a90 and AIR.exe 0x1402f1bb0 count from 65000.
int sampleOf(LucaGame game, int character) {
    static constexpr std::array<int, 15> kKanon{65007, 65000, 65006, 65013, 65008, 65012, 65001, 65002,
                                                65010, 65005, 65003, 65014, 65009, 65011, 65004};
    static constexpr std::array<int, 6> kLunaria{203, 28, 398, 328, 10, 340};
    static constexpr std::array<int, 6> kHarmonia{65000, 65001, 65003, 65002, 65004, 65005};              // 0x1402d4020
    static constexpr std::array<int, 6> kSnowGlobe{0, 65000, 65004, 65005, 65006, 65007};                 // 0x1402fa720
    static constexpr std::array<int, 10> kKousaiToshi{842, 214, 5062, 894, 5063, 2774, 2608, 764, 486, 145};  // 0x140330e60
    const auto at = [&](const auto& table) {
        return character >= 0 && static_cast<size_t>(character) < table.size() ? table[static_cast<size_t>(character)] : 0;
    };
    switch (game) {
        case LucaGame::Harmonia:
        case LucaGame::SnowGlobe:
            // The fifth of these has two samples, which are heard in turn.
            if (character == 4) {
                static int turn = 0;
                character += turn;
                turn ^= 1;
            } else if (character == 5 && game == LucaGame::SnowGlobe) {
                return 0;
            }
            return at(game == LucaGame::Harmonia ? kHarmonia : kSnowGlobe);
        case LucaGame::KousaiToshi: return at(kKousaiToshi);
        case LucaGame::Kanon: return at(kKanon);
        case LucaGame::Lunaria: return at(kLunaria);
        // guess: their code can't be read; as in most of the others. Not checked in SummerPocketsRB.exe and LOOPERS.exe.
        case LucaGame::SummerPocketsRB:
        case LucaGame::Loopers:
        default: return kFirstSample + character;
    }
}

float gainOf(int quarters) { return std::pow(10.0f, (static_cast<float>(quarters) * 0.25f) / 20.0f); }

int numberAt(const auto& list, int i) { return i >= 0 && static_cast<size_t>(i) < list.size() ? static_cast<int>(list[static_cast<size_t>(i)]) : 0; }

}  // namespace

// Kanon.exe 0x1402f2dd0, CARTAGRA.exe 0x140355a90, LUNARiA.exe 0x1402de650, AIR.exe 0x1402f1bb0.
void Engine::playMenuVoice(int event, int character) {
    SoundPlayer& sound = *this->sound;
    const Options& options = *this->options;
    SoundChannel& names = sound.systemVoice(0);
    SoundChannel& samples = sound.systemVoice(1);
    const auto end = [](SoundChannel& channel) {
        if (channel.busy()) channel.fadeOutStop(8);
    };
    if (character == -1) character = options.systemVoice;
    if (event == kSilence || event == kSample) {
        end(names);
        end(samples);
        end(sound.voice(0));
        if (event == kSilence) {
            samples.ownVolume = options.systemVoiceVolume;
            return;  // the exe plays number 0 here, too, which no archive has
        }
        // The options' own volume of the character; and how loud the character is made by the game's sets, of which the one
        // behind the options is the live copy of set 0.
        const std::vector<int>& volumes = options.characterVolume;
        samples.ownVolume = character >= 0 && static_cast<size_t>(character) < volumes.size()
                                ? volumes[static_cast<size_t>(character)]
                                : SoundSettings::kFull;
        const Script& script = this->script();
        const int quarters = script.mainContext.volumeSet == 0 ? numberAt(script.playerQuarterDb, character)
                             : script.playerVolumeSets.empty() ? 0
                                                               : numberAt(script.playerVolumeSets.front(), character);
        const auto* adjust = dynamic_cast<const SampleVoiceAdjust*>(findTask("task::OptionsSampleVoiceAdjust"));
        // The one's gain is a factor of the other's quarters of a dB (Kanon.exe 0x1402f2f2e to 59): without a number for the
        // sample it is 1.
        const float own = gainOf(quarters);
        const float volume = std::pow(10.0f, ((own * static_cast<float>(adjust ? numberAt(adjust->volume, character) : 0)) * 0.25f) / 20.0f);
        samples.play({.id = sampleOf(game, character), .mode = -1, .volume = volume});
        return;
    }
    // An event of the menus. The exes ask for number 0, whatever the event, and no archive has a file of that number: all
    // that is left of these voices is that the sample ends. (Only if there were a file 0, the message's voice would, too.)
    if (options.systemVoiceVolume == 0) return;
    end(names);
    end(samples);
    if (samples.holds(0)) end(sound.voice(0));
    samples.ownVolume = options.systemVoiceVolume;
    samples.play({.id = 0, .mode = -1});
}

}  // namespace nyan::luca
