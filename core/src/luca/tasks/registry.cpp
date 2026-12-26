#include "registry.hpp"

// Which task objects a game has (private/docs/luca-trace/tasks-by-game.md), and the class of each. A class that isn't written
// yet has no header: its name is logged and left out, the engine runs without it, and Engine's accessor for it throws. When
// the header appears under the name used here, the class is made, with an Engine& as its constructor's argument.
//
// Not made, as in a player's start of the exes: DebugConnect, DebugConsole, DebugScriptValEdit, DebugTenKey, DebugImageView,
// DebugSelect, LUNARiA.exe's TestTask.

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/tasks/all_out.hpp"
#include "nyan/luca/tasks/air_end_roll.hpp"
#include "nyan/luca/tasks/air_event.hpp"
#include "nyan/luca/tasks/archive_date.hpp"
#include "nyan/luca/tasks/date_eye_catch.hpp"
#include "nyan/luca/tasks/date_win.hpp"
#include "nyan/luca/tasks/eff_noise.hpp"
#include "nyan/luca/tasks/end_roll900.hpp"
#include "nyan/luca/tasks/end_roll995.hpp"
#include "nyan/luca/tasks/flash.hpp"
#include "nyan/luca/tasks/fragment.hpp"
#include "nyan/luca/tasks/kanon_end_roll.hpp"
#include "nyan/luca/tasks/line_noise.hpp"
#include "nyan/luca/tasks/lunaria_end_roll.hpp"
#include "nyan/luca/tasks/moji000.hpp"
#include "nyan/luca/tasks/moji269.hpp"
#include "nyan/luca/tasks/moji414.hpp"
#include "nyan/luca/tasks/moji415.hpp"
#include "nyan/luca/tasks/moji424.hpp"
#include "nyan/luca/tasks/moji511.hpp"
#include "nyan/luca/tasks/moji512.hpp"
#include "nyan/luca/tasks/moji513.hpp"
#include "nyan/luca/tasks/moji514.hpp"
#include "nyan/luca/tasks/moji0206.hpp"
#include "nyan/luca/tasks/moji_a1.hpp"
#include "nyan/luca/tasks/moji_a2.hpp"
#include "nyan/luca/tasks/moji_op1.hpp"
#include "nyan/luca/tasks/moji_op2.hpp"
#include "nyan/luca/tasks/moji_prologue.hpp"
#include "nyan/luca/tasks/particle.hpp"
#include "nyan/luca/tasks/snow_cartagra.hpp"
#include "nyan/luca/tasks/snow_kanon.hpp"
#include "nyan/luca/tasks/white_flash.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/boot_logo.hpp"
#include "nyan/luca/tasks/chapter_select.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/language_list.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/scenario_select.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/tasks/shortcut_menu.hpp"
#include "nyan/luca/tasks/trophy.hpp"
#include "nyan/luca/tasks/voice_adjust.hpp"
#include "nyan/luca/tasks/wall_paper_popup.hpp"

#include <type_traits>

#if __has_include("nyan/luca/tasks/clear_save.hpp")
#include "nyan/luca/tasks/clear_save.hpp"
#define NYAN_LUCA_CLEAR_SAVE 1
#endif
#if __has_include("nyan/luca/tasks/save_data_man.hpp")
#include "nyan/luca/tasks/save_data_man.hpp"
#define NYAN_LUCA_SAVE_DATA_MAN 1
#endif
#if __has_include("nyan/luca/tasks/select_win.hpp")
#include "nyan/luca/tasks/select_win.hpp"
#define NYAN_LUCA_SELECT_WIN 1
#endif
#if __has_include("nyan/luca/tasks/manual.hpp")
#include "nyan/luca/tasks/manual.hpp"
#define NYAN_LUCA_MANUAL 1
#endif
#if __has_include("nyan/luca/tasks/manual_help.hpp")
#include "nyan/luca/tasks/manual_help.hpp"
#define NYAN_LUCA_MANUAL_HELP 1
#endif
#if __has_include("nyan/luca/tasks/bgm_select.hpp")
#include "nyan/luca/tasks/bgm_select.hpp"
#define NYAN_LUCA_BGM_SELECT 1
#endif
#if __has_include("nyan/luca/tasks/cg_gallery.hpp")
#include "nyan/luca/tasks/cg_gallery.hpp"
#define NYAN_LUCA_CG_GALLERY 1
#endif
#if __has_include("nyan/luca/tasks/music.hpp")
#include "nyan/luca/tasks/music.hpp"
#define NYAN_LUCA_MUSIC 1
#endif
#if __has_include("nyan/luca/tasks/movies.hpp")
#include "nyan/luca/tasks/movies.hpp"
#define NYAN_LUCA_MOVIES 1
#endif
#if __has_include("nyan/luca/tasks/ending_list.hpp")
#include "nyan/luca/tasks/ending_list.hpp"
#define NYAN_LUCA_ENDING_LIST 1
#endif

namespace nyan::luca {

Task* TaskSet::find(std::string_view name) const {
    for (const auto& [known, task] : named)
        if (known == name) return task;
    return nullptr;
}

void TaskSet::clear() {
    while (!owned.empty()) owned.pop_back();
    named.clear();
}

namespace {

template <typename T, typename... Args>
T* make(Engine& engine, TaskSet& set, std::string_view name, Args&&... args) {
    auto task = std::make_unique<T>(engine, std::forward<Args>(args)...);
    T* raw = task.get();
    set.named.emplace_back(std::string(name), raw);
    set.owned.push_back(std::move(task));
    return raw;
}

void lacks(Engine& engine, TaskSet& set, std::string_view name) {
    set.missing.emplace_back(name);
    engine.log("Luca System: no class yet for the task " + std::string(name) + ", left out");
}

}  // namespace

void makeApp(Engine& engine, TaskSet& set) { set.app = make<App>(engine, set, "App"); }

void makeScript(Engine& engine, TaskSet& set, ScriptCommands& commands) {
    set.script = make<Script>(engine, set, "task::Script", commands);
}

void makeTasks(Engine& engine, TaskSet& set) {
    const LucaGame game = engine.game;
    const bool cartagra = game == LucaGame::Cartagra, lunaria = game == LucaGame::Lunaria,
               air = game == LucaGame::Air, summer = game == LucaGame::SummerPocketsRB, loopers = game == LucaGame::Loopers;
    LogVoiceStage* stage = &engine.stage();

    // ---- App's children, in its INIT's order (tasks/app.cpp)
    set.exit = make<Exit>(engine, set, "task::Exit");
    set.screen = make<Screen>(engine, set, "task::Screen");
    set.backToTitle = make<BackToTitle>(engine, set, "task::BackToTitle");
    set.backToTitle->stage = stage;
    set.bootLogo = make<BootLogo>(engine, set, "task::BootLogo");
    set.messageWin = make<MessageWin>(engine, set, "task::MessageWin");
#ifdef NYAN_LUCA_SELECT_WIN
    set.selectWin = make<SelectWin>(engine, set, "task::SelectWin");
#else
    lacks(engine, set, "task::SelectWin");
#endif
    set.movie = make<Movie>(engine, set, "task::Movie");
    set.logVoice = make<LogVoice>(engine, set, "task::LogVoice");
    set.logVoice->stage = stage;
#ifdef NYAN_LUCA_CLEAR_SAVE
    set.clearSave = make<ClearSave>(engine, set, "task::ClearSave");
#else
    lacks(engine, set, "task::ClearSave");
#endif

    // ---- the game's own (tasks-by-game.md 2), in the exe's order: a script's TASK command counts them. Kanon.exe 0x1402f62f0,
    // CARTAGRA.exe 0x140358d90, LUNARiA.exe 0x1402e29a0, AIR.exe 0x1402f50b0. TODO: those of LOOPERS.exe and
    // SummerPocketsRB.exe, whose code can't be read.
    set.allOut = make<AllOut>(engine, set, "task::AllOut");
    set.gameTasks.emplace_back("task::AllOut");
    const auto own = [&]<typename T>(std::type_identity<T>, std::string_view name, auto... args) {
        make<T>(engine, set, name, args...);
        set.gameTasks.emplace_back(name);
    };
    if (game == LucaGame::Kanon) {
        own(std::type_identity<KanonEndRoll>{}, "task::Kanon_EndRoll");
        own(std::type_identity<WhiteFlash>{}, "task::WhiteFlash");
        own(std::type_identity<SnowKanon>{}, "task::Snow");
        own(std::type_identity<Moji000>{}, "task::Moji000");
        own(std::type_identity<Moji269>{}, "task::Moji269");
        own(std::type_identity<Moji414>{}, "task::Moji414");
        own(std::type_identity<Moji415>{}, "task::Moji415");
        own(std::type_identity<Moji424>{}, "task::Moji424");
        own(std::type_identity<Moji511>{}, "task::Moji511");
        own(std::type_identity<Moji512>{}, "task::Moji512");
        own(std::type_identity<Moji513>{}, "task::Moji513");
        own(std::type_identity<Moji514>{}, "task::Moji514");
    }
    if (cartagra) {
        own(std::type_identity<DateWin>{}, "task::DateWin");
        own(std::type_identity<DateEyeCatch>{}, "task::DateEyeCatch");
        own(std::type_identity<SnowCartagra>{}, "task::Snow");
        own(std::type_identity<LineNoise>{}, "task::LineNoise");
        own(std::type_identity<MojiPrologue>{}, "task::MojiPrologue");
        own(std::type_identity<MojiOp1>{}, "task::MojiOp1");
        own(std::type_identity<MojiOp2>{}, "task::MojiOp2");
        own(std::type_identity<MojiA1>{}, "task::MojiA1");
        own(std::type_identity<Moji0206>{}, "task::Moji0206");
        own(std::type_identity<MojiA2>{}, "task::MojiA2");
    }
    if (lunaria) {
        own(std::type_identity<LunariaEndRoll>{}, "task::EndRoll");
        own(std::type_identity<Particle>{}, "task::Particle");
        own(std::type_identity<Fragment>{}, "task::Fragment");
        own(std::type_identity<ArchiveDate>{}, "task::ArchiveDate");
        own(std::type_identity<EFFNoise>{}, "task::EFFNoise");
    }
    if (air) {
        own(std::type_identity<AirEndRoll>{}, "task::EndRoll");
        own(std::type_identity<EndRoll900>{}, "task::EndRoll900");
        own(std::type_identity<EndRoll995>{}, "task::EndRoll995");
        own(std::type_identity<Event996Leaf>{}, "task::Event996_LEAF");
        own(std::type_identity<Flash>{}, "task::Flash", Flash::Which::Plain);
        own(std::type_identity<Flash>{}, "task::Flash_CHAR", Flash::Which::Character);
        own(std::type_identity<EventScroll>{}, "task::EventScroll");
    }

    set.dialog2 = make<Dialog>(engine, set, "task::Dialog2", Dialog::Which::Dialog2);
    // LOOPERS.exe: its log is the older class cBackLog, registered as task::BackLog. Not checked in LOOPERS.exe.
    if (loopers) lacks(engine, set, "task::BackLog");
    else set.messageLog = make<MessageLog>(engine, set, "task::MessageLog");
    set.systemMenu = make<SystemMenu>(engine, set, "task::SystemMenu");
    set.titleMenu = make<TitleMenu>(engine, set, "task::TitleMenu");
    set.saveLoad = make<SaveLoad>(engine, set, "task::SaveLoad");
    // LOOPERS.exe: cConfigWin, registered as task::ConfigWin. Not checked in LOOPERS.exe.
    if (loopers) lacks(engine, set, "task::ConfigWin");
    else set.optionsMenu = make<OptionsMenu>(engine, set, "task::Options");
    set.trophy = make<Trophy>(engine, set, "task::Trophy");
#ifdef NYAN_LUCA_SAVE_DATA_MAN
    set.saveDataMan = make<SaveDataMan>(engine, set, "task::SaveDataMan");
#else
    lacks(engine, set, "task::SaveDataMan");
#endif
    set.dialog = make<Dialog>(engine, set, "task::Dialog", Dialog::Which::Dialog);
    set.languageIndicator = make<LanguageIndicator>(engine, set, "task::LanguageIndicator");
#ifdef NYAN_LUCA_MANUAL
    set.manual = make<Manual>(engine, set, "task::Manual");
#else
    lacks(engine, set, "task::Manual");
#endif
#ifdef NYAN_LUCA_MANUAL_HELP
    set.manualHelp = make<ManualHelp>(engine, set, "task::ManualHelp");
#else
    lacks(engine, set, "task::ManualHelp");
#endif
    if (summer) lacks(engine, set, "task::HelpViewer");
    set.dialog3 = make<Dialog>(engine, set, "task::Dialog3", Dialog::Which::Dialog3);

    // ---- children of the others (tasks-by-game.md 3); their parents register them
    // Options: LanguageList in every game but CARTAGRA.exe, which has ShortcutMenuMinimum instead.
    if (!cartagra) set.languageList = make<LanguageList>(engine, set, "task::LanguageList");
    else set.shortcutMenuMinimum = make<ShortcutMenuMinimum>(engine, set, "task::ShortcutMenuMinimum");
    set.sampleVoiceAdjust = make<SampleVoiceAdjust>(engine, set, loopers ? "task::ConfigSampleVoiceAdjust" : "task::OptionsSampleVoiceAdjust");
    // TitleMenu and SystemMenu
    if (lunaria) {
        set.chapterSelect = make<ChapterSelect>(engine, set, "task::ChapterSelect");
        set.chapterSelect->stage = stage;
    }
    if (loopers) lacks(engine, set, "task::ChapterSelect");  // another class than LUNARiA.exe's? Not checked in LOOPERS.exe
    if (air) {
        set.scenarioSelect = make<ScenarioSelect>(engine, set, "task::ScenarioSelect");
        set.scenarioSelect->stage = stage;
    }
#ifdef NYAN_LUCA_CG_GALLERY
    set.cgGallery = make<CGGallery>(engine, set, "task::CGGallery");
    set.cgGallery->stage = stage;
#else
    lacks(engine, set, loopers ? "task::CGMode" : "task::CGGallery");
#endif
#ifdef NYAN_LUCA_BGM_SELECT
    set.bgmSelect = make<BGMSelect>(engine, set, "task::BGMSelect");
#else
    lacks(engine, set, "task::BGMSelect");
#endif
#ifdef NYAN_LUCA_MUSIC
    set.music = make<Music>(engine, set, "task::Music");
    set.music->stage = stage;
#else
    lacks(engine, set, loopers ? "task::MusicMode" : "task::Music");
#endif
    lacks(engine, set, "task::VolumeSetting");
    if (cartagra) {
#ifdef NYAN_LUCA_ENDING_LIST
        set.endingList = make<EndingList>(engine, set, "task::EndingList");
        set.endingList->stage = stage;
#else
        lacks(engine, set, "task::EndingList");
#endif
        lacks(engine, set, "task::MemoEdit");
    }
    if (!loopers) {
#ifdef NYAN_LUCA_MOVIES
        set.movies = make<Movies>(engine, set, "task::Movies");
        set.movies->stage = stage;
#else
        lacks(engine, set, "task::Movies");
#endif
    }
    if (summer) lacks(engine, set, "task::RecordList");
    // The class is in all four exes, but none of them registers an object of it: no TASK command can reach it. It is made for
    // whoever calls it directly, and stays out of the list of tasks.
    set.wallPaperPopup = make<WallPaperPopup>(engine, set, "WallPaperPopup");
}

}  // namespace nyan::luca
