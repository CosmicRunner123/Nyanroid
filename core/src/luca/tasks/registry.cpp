#include "registry.hpp"

// Which task objects a game has (private/docs/luca-trace/tasks-by-game.md), and the class of each. A class that isn't written
// yet has no header: its name is logged and left out, the engine runs without it, and Engine's accessor for it throws. When
// the header appears under the name used here, the class is made, with an Engine& as its constructor's argument.
//
// Not made, as in a player's start of the exes: DebugConnect, DebugConsole, DebugScriptValEdit, DebugTenKey, DebugImageView,
// DebugSelect, LUNARiA.exe's TestTask; and VolumeSetting, a child that Music and Movies each register (Kanon.exe 0x140082050,
// 0x14007e4b0): only the developers' switch starts it, and no script can ask for it, because a TASK command counts the game's own
// tasks alone and CARTAGRA.exe looks for `task::name.isRunning` among those, too (0x1401e10a0).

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
#include "nyan/luca/tasks/unread_tasks.hpp"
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
    // The next two exes can't be read: what their tasks do here is a guess, and most do nothing (unread_tasks.hpp). The names are
    // those their archives count (Data). TODO: write them if their code can ever be read.
    const auto credits = [&](std::string_view name, RollingCredits::Rules rules) {
        make<RollingCredits>(engine, set, name, std::move(rules));
        set.gameTasks.emplace_back(name);
    };
    if (loopers) {
        for (const char* name : {"task::Light_disp", "task::Side_Change", "task::EfDizzy", "task::AutoEventControl", "task::GlassParticle"})
            own(std::type_identity<UnreadTask>{}, name, std::string(name));
        // Data: the pictures, in four pieces. fitted: the song, the long version of the one the credits call the theme.
        credits("task::EndRoll", {{{{60105, 60106, 60107, 60108}, {60101, 60102, 60103, 60104}, {}}}, 100026, 80});
    }
    if (summer) {
        for (const char* name : {
            "task::DateEyeCatch", "task::MapSelect", "task::ShimakingSetFeed", "task::ShimakingCapture",
            "task::ShimakingSelect", "task::TitleShowAnime", "task::GraphicDialog", "task::TableTennis", "task::DagashiSelect",
            "task::ShimakingVSScreen", "task::ShimakingFight", "task::ShimakingSelectDeck", "task::ShimakingRanking",
            "task::Mayohiga", "task::EfButterflyKM0817", "task::EfButterflyKM0819", "task::EfButterflySR0821",
            "task::EfButterflyLine01", "task::EfButterflyUM0803", "task::BGPanLoop", "task::BGPanLoop2", "task::GetRecord",
            "task::PrologueDialog", "task::EfButterflySR0821_10", "task::EfThrob", "task::EfButterfly", "task::EfButterfly2",
            "task::EfButterflyCmb3", "task::EfButterflyCmb4", "task::EfButterflyCmb10", "task::EfLightBall",
            "task::EfLightBall2", "task::EfButterflyRel", "task::EfButterflyAI", "task::EfDizzy", "task::EfClimbTrees",
            "task::FontEffect", "task::AOFontEffect", "task::AOEndFontEffect", "task::PocketFontEffect",
            "task::TableTennisCutin", "task::MayoigaLight", "task::ShimamonCard", "task::CGBure", "task::SCFlash",
            "task::UmiDialog", "task::RenderShake", "task::DateEyeCatchMK", "task::ShimaponSelect",
            "task::RBTennisPartnerSelect", "task::RBTennisTournament", "task::RB_mng_table_tennis_flow",
            "task::RBTennisFreeMatch", "task::TableTennisCutinRB", "task::PataPataRB", "task::BGPanLoopEX",
            "task::EfButterfly3", "task::BGMove", "task::EFFNoise", "task::EFJimaku"})
            own(std::type_identity<UnreadTask>{}, name, std::string(name));
        own(std::type_identity<PlaceChoice>{}, "task::MapSelectRB");
        // Data: the pictures. guess: which belongs to which task, and that the song is the title's.
        credits("task::StaffRoll2", {{{{25688}, {25710}, {}}}, 100076, 50});
        credits("task::StaffRoll3", {{{{25659}, {}, {}}}, 100076, 40});
        credits("task::StaffRoll4", {{{{26916}, {}, {}}}, 100076, 40});
        credits("task::StaffRollRBTennis", {{{{26017}, {26018}, {}}}, 0, 60});
    }

    set.dialog2 = make<Dialog>(engine, set, "task::Dialog2", Dialog::Which::Dialog2);
    // LOOPERS.exe has older classes for the log, the options, the gallery and the music (cBackLog, cConfigWin, cCGMode, cMusicMode);
    // they can't be read, so the later games' pages do their work under their names. guess, not checked in LOOPERS.exe.
    set.messageLog = make<MessageLog>(engine, set, loopers ? "task::BackLog" : "task::MessageLog");
    set.systemMenu = make<SystemMenu>(engine, set, "task::SystemMenu");
    set.titleMenu = make<TitleMenu>(engine, set, "task::TitleMenu");
    set.saveLoad = make<SaveLoad>(engine, set, "task::SaveLoad");
    set.optionsMenu = make<OptionsMenu>(engine, set, loopers ? "task::ConfigWin" : "task::Options");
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
    if (lunaria || loopers) {
        set.chapterSelect = make<ChapterSelect>(engine, set, "task::ChapterSelect");
        set.chapterSelect->stage = stage;
    }
    if (air) {
        set.scenarioSelect = make<ScenarioSelect>(engine, set, "task::ScenarioSelect");
        set.scenarioSelect->stage = stage;
    }
#ifdef NYAN_LUCA_CG_GALLERY
    set.cgGallery = make<CGGallery>(engine, set, loopers ? "task::CGMode" : "task::CGGallery");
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
    set.music = make<Music>(engine, set, loopers ? "task::MusicMode" : "task::Music");
    set.music->stage = stage;
#else
    lacks(engine, set, loopers ? "task::MusicMode" : "task::Music");
#endif
    if (cartagra) {
#ifdef NYAN_LUCA_ENDING_LIST
        set.endingList = make<EndingList>(engine, set, "task::EndingList");
        set.endingList->stage = stage;
#else
        lacks(engine, set, "task::EndingList");
#endif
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
