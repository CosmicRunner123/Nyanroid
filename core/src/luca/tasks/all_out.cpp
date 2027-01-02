#include "nyan/luca/tasks/all_out.hpp"

#include <algorithm>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kWhite = 65000;  // pictures of one colour, made by the engine
constexpr int kBlack = 65001;
}  // namespace

AllOutRules allOutRulesFor(LucaGame game) {
    AllOutRules rules;
    switch (game) {
        case LucaGame::Cartagra:  // 0x1403c4550
        case LucaGame::SummerPocketsRB:  // guess: as in CARTAGRA.exe, whose slots are as long; not checked in SummerPocketsRB.exe
            rules.endsSoundsAfter = true;
            break;
        case LucaGame::Lunaria:  // 0x1403545e0
        case LucaGame::Air:      // 0x140356c30
        case LucaGame::Loopers:  // guess: as in LUNARiA.exe, not checked in LOOPERS.exe
            rules.groups = 9;
            break;
        case LucaGame::SnowGlobe:  // 0x140367f90
            rules.alwaysFades = true;
            rules.soundsGoOnIn = ExeImage::kHere | 0x1404a6538;
            break;
        default: break;  // KOUSAI_TOSHI.exe has AllFadeOut
    }
    return rules;
}

// The exe's constructor sets +0xdbb (CARTAGRA.exe +0xd2b): the player can't hide the window to look at the picture. Its slot 26 (Kanon.exe 0x140357360,
// CARTAGRA.exe 0x1403c4a90, LUNARiA.exe 0x140354a80, AIR.exe 0x1403570d0) sets the volume while a manual is open back to full
// (0x1405216d0), which changes nothing: no sound is marked for it (sound.md).
AllOut::AllOut(Engine& engine) : Task(*engine.tasks), engine_(engine), rules_(allOutRulesFor(engine.game)) {
    rule(TaskRule::NoPictureLook) = true;
}

void AllOut::emptyScene(Context& context) {
    ScriptCommands& commands = engine_.script().commands();
    for (int group = -1; group < rules_.groups; ++group) commands.initPictures(context, group, -1);
}

void AllOut::startFromScript(ScriptVm& script) {
    Context& context = *script.asContext();
    if (engine_.motion.replay < 1 && !engine_.motion.quiet) {
        kind_ = context.operands().i16();
        const int ms = context.operands().i16();
        rule(TaskRule::StillMoves) = true;
        frames_ = ms * 60 / 1000;
        context.running = false;
        start();
        return;
    }
    // The script runs without showing anything: the scene is empty at once, and no music plays.
    emptyScene(context);
    context.sounds.music.id = 0;
}

void AllOut::scriptCommand(ScriptVm& script) {
    emptyScene(*script.asContext());
    Task::scriptCommand(script);
}

// Nothing would change: the scene is black, and only the script's own effects sound.
bool AllOut::allDarkAndStill() {
    if (kind_ != kToBlack || engine_.screen().coveringPicture() != kBlack) return false;
    for (int channel = 16; channel < SoundPlayer::kEffects; ++channel) {
        if (engine_.sound->effect(channel).busy()) return false;
    }
    return !engine_.sound->music().busy();
}

bool AllOut::soundsGoOn() {
    if (rules_.soundsGoOnIn == 0 || !engine_.exe || !identifyExe(*engine_.exe).knownBuild) return false;
    const ScriptVm& script = engine_.script().context();
    return script.script() && script.script()->name().starts_with(engine_.exe->string(rules_.soundsGoOnIn));
}

void AllOut::fadeSounds() {
    SoundPlayer& sound = *engine_.sound;
    const bool goOn = soundsGoOn();
    if (!goOn && sound.music().busy()) engine_.scriptSounds().stopMusic(frames_, false);
    for (int channel = 0; channel < SoundPlayer::kEffects && !goOn; ++channel) {
        if (sound.effect(channel).busy()) sound.effect(channel).fadeOut(frames_);
    }
    if (engine_.options->keepVoice != 0) return;
    for (int channel = 0; channel < SoundPlayer::kVoices; ++channel) {
        if (sound.voice(channel).busy()) sound.voice(channel).fadeOut(frames_);
    }
}

void AllOut::endSounds() {
    SoundPlayer& sound = *engine_.sound;
    SoundRecords& records = engine_.script().context().sounds;
    for (int channel = 0; channel < SoundPlayer::kEffects; ++channel) {
        sound.effect(channel).stop(0);
        SoundRecord& record = records.effects[static_cast<size_t>(channel)];
        record.id = record.mode = record.pan = 0;  // its volume's fade stays (exe)
        record.gain = 0.0f;
        record.sounded = false;
    }
    if (engine_.options->keepVoice != 0) return;
    for (int channel = 0; channel < SoundPlayer::kVoices; ++channel) sound.voice(channel).fadeOutStop(0);
}

void AllOut::main() {
    if (rules_.alwaysFades || !allDarkAndStill()) {
        alpha_.put(255);
        alpha_.rise(frames_, engine_.motionRules);
        fadeSounds();
        while (alpha_.look(engine_.motion, engine_.motionRules), alpha_.busy()) Fiber::yield();
        if (rules_.endsSoundsAfter) endSounds();
    }

    Context& context = engine_.script().context();
    ScriptCommands& commands = engine_.script().commands();
    emptyScene(context);
    if (kind_ != kToBlack) commands.loadPicture(context, 0, 0, kWhite, 0, 0, 0.0f, 0.0f, 0, false);
    commands.draw(context, 0, 0, -1, -1, -1, -1, false);
    engine_.messageWin().clear(0, false);
    if (engine_.motion.replay > 0 || engine_.motion.quiet) {
        engine_.screen().forgetOldPicture();
        engine_.screen().keepOldPicture(true, false);
    }
}

bool AllOut::rebuild() {
    end();
    return false;
}

void AllOut::draw(DrawStep step) {
    if (step != DrawStep::MessageOver) return;
    alpha_.look(engine_.motion, engine_.motionRules);
    if (alpha_.value() == 0) return;
    const uint32_t alpha = static_cast<uint32_t>(std::min(alpha_.value(), 0xff)) << 24;
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height),
                                   kind_ == kToBlack ? alpha : alpha | 0xffffff, kind_ == kToWhiteAdded ? kModeAdd : kModeNormal);
}

}  // namespace nyan::luca
