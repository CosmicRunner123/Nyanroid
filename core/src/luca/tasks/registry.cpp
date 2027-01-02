#include "registry.hpp"

// Which task objects a game has (private/docs/luca-trace/tasks-by-game.md), and the class of each. Two classes of
// SummerPocketsRB.exe, whose code can't be read, have no port: their names are logged and left out (lacks()).
//
// Not made, as in a player's start of the exes: DebugConnect, DebugConsole, DebugScriptValEdit, DebugTenKey, DebugImageView,
// DebugSelect, LUNARiA.exe's TestTask; and VolumeSetting, a child that Music and Movies each register (Kanon.exe 0x140082050,
// 0x14007e4b0): only the developers' switch starts it, and no script can ask for it, because a TASK command counts the game's own
// tasks alone and CARTAGRA.exe looks for `task::name.isRunning` among those, too (0x1401e10a0).

#include <algorithm>
#include <iterator>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/tasks/air_end_roll.hpp"
#include "nyan/luca/tasks/air_event.hpp"
#include "nyan/luca/tasks/all_out.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/archive_date.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/bgm_select.hpp"
#include "nyan/luca/tasks/boot_logo.hpp"
#include "nyan/luca/tasks/cg_gallery.hpp"
#include "nyan/luca/tasks/chapter_select.hpp"
#include "nyan/luca/tasks/chapter_select_newer.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/date_eye_catch.hpp"
#include "nyan/luca/tasks/date_win.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/early_system_menu.hpp"
#include "nyan/luca/tasks/early_title_menu.hpp"
#include "nyan/luca/tasks/eff_noise.hpp"
#include "nyan/luca/tasks/harmonia_effects.hpp"
#include "nyan/luca/tasks/planet_effects.hpp"
#include "nyan/luca/tasks/harmonia_end_roll.hpp"
#include "nyan/luca/tasks/end_roll900.hpp"
#include "nyan/luca/tasks/end_roll995.hpp"
#include "nyan/luca/tasks/ending_list.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/flash.hpp"
#include "nyan/luca/tasks/fragment.hpp"
#include "nyan/luca/tasks/kanon_end_roll.hpp"
#include "nyan/luca/tasks/litbus_battle.hpp"
#include "nyan/luca/tasks/litbus_battle_pages.hpp"
#include "nyan/luca/tasks/litbus_letters.hpp"
#include "nyan/luca/tasks/litbus_match.hpp"
#include "nyan/luca/tasks/litbus_meeting.hpp"
#include "nyan/luca/tasks/litbus_maze.hpp"
#include "nyan/luca/tasks/litbus_maze_shows.hpp"
#include "nyan/luca/tasks/litbus_notices.hpp"
#include "nyan/luca/tasks/litbus_sculptures.hpp"
#include "nyan/luca/tasks/litbus_swing.hpp"
#include "nyan/luca/tasks/litbus_dialogs.hpp"
#include "nyan/luca/tasks/litbus_gun_clock.hpp"
#include "nyan/luca/tasks/litbus_gun_duel.hpp"
#include "nyan/luca/tasks/litbus_gun_range.hpp"
#include "nyan/luca/tasks/litbus_gun_small.hpp"
#include "nyan/luca/tasks/litbus_layers.hpp"
#include "nyan/luca/tasks/litbus_scenes.hpp"
#include "nyan/luca/tasks/litbus_practice.hpp"
#include "nyan/luca/tasks/litbus_rolls.hpp"
#include "nyan/luca/tasks/litbus_shows.hpp"
#include "nyan/luca/tasks/litbus_states.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/language_list.hpp"
#include "nyan/luca/tasks/line_noise.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/kousai_effects.hpp"
#include "nyan/luca/tasks/lunaria_end_roll.hpp"
#include "nyan/luca/tasks/manual.hpp"
#include "nyan/luca/tasks/manual_help.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/early_message_log.hpp"
#include "nyan/luca/tasks/early_message_win.hpp"
#include "nyan/luca/tasks/early_bgm_select.hpp"
#include "nyan/luca/tasks/early_config_win.hpp"
#include "nyan/luca/tasks/early_gallery.hpp"
#include "nyan/luca/tasks/early_keywords.hpp"
#include "nyan/luca/tasks/early_music.hpp"
#include "nyan/luca/tasks/early_select_win.hpp"
#include "nyan/luca/tasks/early_status.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/moji000.hpp"
#include "nyan/luca/tasks/moji0206.hpp"
#include "nyan/luca/tasks/moji269.hpp"
#include "nyan/luca/tasks/moji414.hpp"
#include "nyan/luca/tasks/moji415.hpp"
#include "nyan/luca/tasks/moji424.hpp"
#include "nyan/luca/tasks/moji511.hpp"
#include "nyan/luca/tasks/moji512.hpp"
#include "nyan/luca/tasks/moji513.hpp"
#include "nyan/luca/tasks/moji514.hpp"
#include "nyan/luca/tasks/moji_a1.hpp"
#include "nyan/luca/tasks/moji_a2.hpp"
#include "nyan/luca/tasks/moji_op1.hpp"
#include "nyan/luca/tasks/moji_op2.hpp"
#include "nyan/luca/tasks/moji_prologue.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/movies.hpp"
#include "nyan/luca/tasks/music.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/particle.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/scenario_select.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/shortcut_menu.hpp"
#include "nyan/luca/tasks/snow_cartagra.hpp"
#include "nyan/luca/tasks/snow_kanon.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/tasks/trophy.hpp"
#include "nyan/luca/tasks/mayohiga.hpp"
#include "nyan/luca/tasks/picture_question.hpp"
#include "nyan/luca/tasks/summer_date.hpp"
#include "nyan/luca/tasks/summer_effects.hpp"
#include "nyan/luca/tasks/unread_tasks.hpp"
#include "nyan/luca/tasks/voice_adjust.hpp"
#include "nyan/luca/tasks/wall_paper_popup.hpp"
#include "nyan/luca/tasks/white_flash.hpp"

#include <type_traits>

#include "nyan/common/error.hpp"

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

// The developers' DebugSelect of planetarian_SnowGlobe.exe (object 0x1418e4390) and KOUSAI_TOSHI.exe (0x1418fb5a0): the exes make
// it in every start, but nothing else in them uses the object, and no script starts it (Data). It only keeps its place in the list.
class DevelopersTask : public Task {
public:
    DevelopersTask(Engine& engine, std::string name) : Task(*engine.tasks), name_(std::move(name)) {}
    void startFromScript(ScriptVm&) override { fail("a script starts the developers' " + name_); }

private:
    std::string name_;
};

void lacks(Engine& engine, TaskSet& set, std::string_view name) {
    set.missing.emplace_back(name);
    engine.log("Luca System: no class yet for the task " + std::string(name) + ", left out");
}

// LITBUS_WIN32.exe 0x513d40: its own tasks in the order it registers them. The scenes and a save count them, and they run and draw one
// after the other. The games within the game stand here before they are made.
void sortLitbusTasks(std::vector<std::string>& names) {
    static constexpr std::string_view kOrder[] = {
        "Calender", "Meigen", "Mission", "Popup", "InfoSelect", "Moji", "MojiKm", "MojiKm9510", "MojiKm9510_03", "MojiYk", "VcName",
        "Seen4003", "TuAn", "Tnr", "Sea", "Heart", "Noise2513", "EpisodeIn", "Hamon", "FinalKinniku", "Battle", "BattleVS", "BtRankWin",
        "BattleRanking", "MgNA", "MgHZ", "Pt", "PtEvent", "PtParameterUp", "GmMeeting", "Gm", "MojiSsKuro", "WorldAnihilation",
        "MojiSsFilm", "MojiSs", "MojiSsKuro2", "MuscleCarnival", "Hato", "Anime", "Densen", "Noise0518", "MgGsT", "MgGs1", "MgGs2",
        "MgGsTK", "MgGsN", "Lb", "LbFloorIO", "Gas", "RotationRoom", "Kama", "Bakuha", "LbEventMap", "LbKaifuku", "LbGameStart",
        "LbGameOver", "Sekizou", "Sword", "Laser", "TokikazeKinsetu", "TokikazeSentou", "M134", "ElevatorLoop", "SayaLtB", "ExInfo",
        "ED00", "ED01", "ED02", "ED04", "ED05", "Keyword"};
    const auto place = [](const std::string& name) {
        return std::find(std::begin(kOrder), std::end(kOrder), std::string_view(name).substr(6));  // behind "task::"
    };
    std::stable_sort(names.begin(), names.end(), [&](const std::string& a, const std::string& b) { return place(a) < place(b); });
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
    const bool litbus = game == LucaGame::LittleBusters;
    LogVoiceStage* stage = &engine.stage();

    // ---- App's children, in its INIT's order (tasks/app.cpp)
    set.exit = make<Exit>(engine, set, "task::Exit");
    set.screen = make<Screen>(engine, set, "task::Screen");
    set.backToTitle = make<BackToTitle>(engine, set, "task::BackToTitle");
    set.backToTitle->stage = stage;
    set.bootLogo = make<BootLogo>(engine, set, "task::BootLogo");
    if (litbus)
        set.messageWin = make<EarlyMessageWin>(engine, set, "task::MessageWin");
    else
        set.messageWin = make<MessageWin>(engine, set, "task::MessageWin");
    if (game == LucaGame::LittleBusters)
        set.selectWin = make<EarlySelectWin>(engine, set, "task::SelectWin");
    else
        set.selectWin = make<SelectWin>(engine, set, "task::SelectWin");
    set.movie = make<Movie>(engine, set, "task::Movie");
    set.logVoice = make<LogVoice>(engine, set, "task::LogVoice");
    set.logVoice->stage = stage;
    set.clearSave = make<ClearSave>(engine, set, "task::ClearSave");

    // ---- the game's own (tasks-by-game.md 2), in the exe's order: a script's TASK command counts them. Kanon.exe 0x1402f62f0,
    // CARTAGRA.exe 0x140358d90, LUNARiA.exe 0x1402e29a0, AIR.exe 0x1402f50b0. TODO: those of LOOPERS.exe and
    // SummerPocketsRB.exe, whose code can't be read.
    // KOUSAI_TOSHI.exe has the class cAllOut, too, but never registers it.
    if (game == LucaGame::KousaiToshi) make<AllFadeOut>(engine, set, "task::AllFadeOut");
    else set.allOut = make<AllOut>(engine, set, "task::AllOut");
    if (!litbus) set.gameTasks.emplace_back(game == LucaGame::KousaiToshi ? "task::AllFadeOut" : "task::AllOut");  // LITBUS_WIN32.exe has no such class
    const auto own = [&]<typename T>(std::type_identity<T>, std::string_view name, auto... args) {
        T* const made = make<T>(engine, set, name, args...);
        set.gameTasks.emplace_back(name);
        return made;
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
    if (game == LucaGame::LittleBusters) {  // the effects of its scenes, LITBUS_WIN32.exe 0x513d40
        own(std::type_identity<LitbusMoji>{}, "task::Moji");
        own(std::type_identity<LitbusMojiKm>{}, "task::MojiKm");
        own(std::type_identity<LitbusMojiKm9510>{}, "task::MojiKm9510");
        own(std::type_identity<LitbusMojiKm951003>{}, "task::MojiKm9510_03");
        own(std::type_identity<LitbusMojiYk>{}, "task::MojiYk");
        own(std::type_identity<LitbusVcName>{}, "task::VcName");
        own(std::type_identity<LitbusTuAn>{}, "task::TuAn");
        own(std::type_identity<LitbusTnr>{}, "task::Tnr");
        own(std::type_identity<LitbusMojiSsKuro>{}, "task::MojiSsKuro");
        own(std::type_identity<LitbusMojiSsFilm>{}, "task::MojiSsFilm");
        own(std::type_identity<LitbusMojiSs>{}, "task::MojiSs");
        own(std::type_identity<LitbusMojiSsKuro2>{}, "task::MojiSsKuro2");
        own(std::type_identity<LitbusMission>{}, "task::Mission");
        own(std::type_identity<LitbusEpisodeIn>{}, "task::EpisodeIn");
        own(std::type_identity<LitbusExInfo>{}, "task::ExInfo");
        own(std::type_identity<LitbusHeart>{}, "task::Heart");
        own(std::type_identity<LitbusSea>{}, "task::Sea");
        own(std::type_identity<LitbusHato>{}, "task::Hato");
        own(std::type_identity<LitbusNoise2513>{}, "task::Noise2513");
        own(std::type_identity<LitbusNoise0518>{}, "task::Noise0518");
        own(std::type_identity<LitbusBakuha>{}, "task::Bakuha");
        own(std::type_identity<LitbusLb>{}, "task::Lb");
        own(std::type_identity<LitbusLbFloorIO>{}, "task::LbFloorIO");
        own(std::type_identity<LitbusLbEventMap>{}, "task::LbEventMap");
        own(std::type_identity<LitbusLbKaifuku>{}, "task::LbKaifuku");
        own(std::type_identity<LitbusLbGameStart>{}, "task::LbGameStart");
        own(std::type_identity<LitbusLbGameOver>{}, "task::LbGameOver");
        own(std::type_identity<LitbusKama>{}, "task::Kama");
        own(std::type_identity<LitbusCalender>{}, "task::Calender");
        own(std::type_identity<LitbusMeigen>{}, "task::Meigen");
        own(std::type_identity<LitbusPopup>{}, "task::Popup");
        own(std::type_identity<LitbusInfoSelect>{}, "task::InfoSelect");
        own(std::type_identity<LitbusWorldAnihilation>{}, "task::WorldAnihilation");
        own(std::type_identity<LitbusSekizou>{}, "task::Sekizou");
        own(std::type_identity<LitbusHamon>{}, "task::Hamon");
        own(std::type_identity<LitbusMuscleCarnival>{}, "task::MuscleCarnival");
        own(std::type_identity<LitbusFinalKinniku>{}, "task::FinalKinniku");
        own(std::type_identity<LitbusBattle>{}, "task::Battle");
        own(std::type_identity<LitbusBattleVs>{}, "task::BattleVS");
        own(std::type_identity<LitbusRankWindow>{}, "task::BtRankWin");
        own(std::type_identity<LitbusBattleRanking>{}, "task::BattleRanking");
        own(std::type_identity<LitbusDensen>{}, "task::Densen");
        own(std::type_identity<LitbusSaya>{}, "task::SayaLtB");
        own(std::type_identity<LitbusLastRoll>{}, "task::ED05");
        own(std::type_identity<LitbusChapterEnd>{}, "task::Seen4003");
        own(std::type_identity<LitbusNameRoll>{}, "task::ED00");
        own(std::type_identity<LitbusLineRoll>{}, "task::ED01");
        own(std::type_identity<LitbusSceneRoll>{}, "task::ED02", false);
        own(std::type_identity<LitbusSceneRoll>{}, "task::ED04", true);
        own(std::type_identity<LitbusGas>{}, "task::Gas");
        own(std::type_identity<LitbusAnime>{}, "task::Anime");
        own(std::type_identity<LitbusTokikazeSentou>{}, "task::TokikazeSentou");
        own(std::type_identity<LitbusLaser>{}, "task::Laser");
        own(std::type_identity<LitbusRotationRoom>{}, "task::RotationRoom");
        own(std::type_identity<LitbusM134>{}, "task::M134");
        own(std::type_identity<LitbusElevatorLoop>{}, "task::ElevatorLoop");
        own(std::type_identity<LitbusTokikazeKinsetu>{}, "task::TokikazeKinsetu");
        own(std::type_identity<LitbusSword>{}, "task::Sword");
        own(std::type_identity<LitbusMatch>{}, "task::Gm");
        own(std::type_identity<LitbusSwing>{}, "task::MgNA");
        own(std::type_identity<LitbusSculptures>{}, "task::MgHZ");
        own(std::type_identity<LitbusMeeting>{}, "task::GmMeeting");
        own(std::type_identity<LitbusGunClock>{}, "task::MgGs1");
        own(std::type_identity<LitbusGunRange>{}, "task::MgGs2");
        own(std::type_identity<LitbusGunDuel>{}, "task::MgGsTK");
        own(std::type_identity<LitbusGunLesson>{}, "task::MgGsT");
        own(std::type_identity<LitbusGunBehindScene>{}, "task::MgGsN");
        // The batting practice; the script asks for it with commands of its own.
        set.script->commands().games->practice = own(std::type_identity<LitbusPractice>{}, "task::Pt");
        own(std::type_identity<LitbusPracticeEvent>{}, "task::PtEvent");
        own(std::type_identity<LitbusPracticeGrowth>{}, "task::PtParameterUp");
    }
    if (litbus) {
        own(std::type_identity<EarlyKeywords>{}, "task::Keyword");
        make<EarlyStatus>(engine, set, "task::Status");  // the system menu's alone, 0x538570
        sortLitbusTasks(set.gameTasks);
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
        own(std::type_identity<EFFNoise>{}, "task::EFFNoise", +EFFNoise::kSheet);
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
    const bool harmonia = game == LucaGame::Harmonia, snowGlobe = game == LucaGame::SnowGlobe, kousai = game == LucaGame::KousaiToshi;
    if (harmonia) {  // HarmoniaFHD.exe 0x1402d7860
        own(std::type_identity<SandStorm>{}, "task::SandStorm");
        own(std::type_identity<SionaHorrorFlash>{}, "task::SionaHorrorFlash");
        own(std::type_identity<CollapseNoise>{}, "task::CollapseNoise");
        own(std::type_identity<SoftFilter>{}, "task::SoftFilter");
        own(std::type_identity<HarmoniaEndRoll>{}, "task::EndRoll");
    }
    if (snowGlobe) {  // planetarian_SnowGlobe.exe 0x1402fdd00
        own(std::type_identity<DevelopersTask>{}, "task::DebugSelect", std::string("task::DebugSelect"));
        own(std::type_identity<PlanetEndRoll>{}, "task::EndRoll");
        own(std::type_identity<PlanetSlit>{}, "task::Effect02");
        own(std::type_identity<PlanetSnow1>{}, "task::Snow1");
        own(std::type_identity<PlanetSnow2>{}, "task::Snow2");
    }
    if (kousai) {  // KOUSAI_TOSHI.exe 0x1403351e0
        own(std::type_identity<DevelopersTask>{}, "task::DebugSelect", std::string("task::DebugSelect"));
        own(std::type_identity<KousaiEndRoll>{}, "task::EndRoll");
        own(std::type_identity<EFFNoise>{}, "task::EFFNoise", +EFFNoise::kSheetOfKousai, 2);
        own(std::type_identity<KousaiFlash>{}, "task::Flash");
        own(std::type_identity<TimeDisp>{}, "task::TimeDisp");
        own(std::type_identity<UnreadTask>{}, "task::EfDizzy", std::string("task::EfDizzy"));  // 0x1403ba0d0; no script starts it (Data)
        own(std::type_identity<WeatherC>{}, "task::WeatherC");
        own(std::type_identity<DZPlay>{}, "task::DZPlay");
    }
    // The next two exes can't be read: their own tasks do here what their operands and pictures say, and most do nothing (unread_tasks.hpp).
    // The names are those their archives count (Data). TODO: write them if their code can ever be read.
    if (loopers) {
        for (const char* name : {"task::Light_disp", "task::Side_Change", "task::EfDizzy", "task::AutoEventControl", "task::GlassParticle", "task::EndRoll"})
            own(std::type_identity<UnreadTask>{}, name, std::string(name));
    }
    if (summer) {
        for (const char* name : {
            "task::MapSelect", "task::ShimakingSetFeed", "task::ShimakingCapture",
            "task::ShimakingSelect", "task::GraphicDialog", "task::TableTennis", "task::DagashiSelect",
            "task::ShimakingVSScreen", "task::ShimakingFight", "task::ShimakingSelectDeck", "task::ShimakingRanking",
            "task::EfThrob",
            "task::EfButterflyAI", "task::EfDizzy", "task::EfClimbTrees",
            "task::PocketFontEffect",
            "task::TableTennisCutin", "task::MayoigaLight", "task::ShimamonCard", "task::CGBure", 
            "task::RenderShake", "task::ShimaponSelect",
            "task::RBTennisPartnerSelect", "task::RBTennisTournament", "task::RB_mng_table_tennis_flow",
            "task::RBTennisFreeMatch", "task::TableTennisCutinRB", "task::PataPataRB",
            "task::BGMove",
            "task::GetRecord", "task::TitleShowAnime", "task::SCFlash", "task::EFJimaku", "task::EfLightBall", "task::EfLightBall2",
            "task::EfButterfly", "task::EfButterfly2", "task::EfButterfly3", "task::EfButterflyCmb3", "task::EfButterflyCmb4",
            "task::EfButterflyCmb10", "task::EfButterflyRel", "task::EfButterflyLine01", "task::EfButterflySR0821_10",
            "task::EfButterflyKM0817", "task::EfButterflyKM0819", "task::EfButterflySR0821", "task::EfButterflyUM0803",
            "task::StaffRoll2", "task::StaffRoll3", "task::StaffRoll4", "task::StaffRollRBTennis"})
            own(std::type_identity<UnreadTask>{}, name, std::string(name));
        own(std::type_identity<PlaceChoice>{}, "task::MapSelectRB");
        own(std::type_identity<Mayohiga>{}, "task::Mayohiga");
        own(std::type_identity<EFFNoise>{}, "task::EFFNoise", +EFFNoise::kSheetOfSummerPockets);
        for (const char* const name : {"task::BGPanLoop", "task::BGPanLoop2", "task::BGPanLoopEX"}) own(std::type_identity<PanLoop>{}, name);
        own(std::type_identity<SheetLines>{}, "task::FontEffect", SheetLines::Kind::Thoughts);
        own(std::type_identity<SheetLines>{}, "task::AOFontEffect", SheetLines::Kind::Love);
        own(std::type_identity<SheetLines>{}, "task::AOEndFontEffect", SheetLines::Kind::Voice);
        own(std::type_identity<PictureQuestion>{}, "task::PrologueDialog", PictureQuestion::prologue());
        own(std::type_identity<PictureQuestion>{}, "task::UmiDialog", PictureQuestion::umi());
        own(std::type_identity<SummerDate>{}, "task::DateEyeCatch", SummerDate::Kind::White);
        own(std::type_identity<SummerDate>{}, "task::DateEyeCatchMK", SummerDate::Kind::Black);
    }

    set.dialog2 = make<Dialog>(engine, set, "task::Dialog2", Dialog::Which::Dialog2);
    // LOOPERS.exe has older classes for the log, the options, the gallery and the music (cBackLog, cConfigWin, cCGMode, cMusicMode);
    // they can't be read, so LUNARiA.exe's pages do their work under their names. guess, not checked in LOOPERS.exe. Data: cBackLog overrides
    // the same slots as LUNARiA.exe's cMessageLog, nearly all as long as there, and cCGMode and cMusicMode have most of its cCGGallery's
    // and cMusic's lengths; cConfigWin's MAIN is another (2953 bytes, 33607 there).
    if (litbus)
        set.messageLog = make<EarlyMessageLog>(engine, set, "task::BackLog");
    else
        set.messageLog = make<MessageLog>(engine, set, loopers ? "task::BackLog" : "task::MessageLog");
    if (litbus)
        set.systemMenu = make<EarlySystemMenu>(engine, set, "task::SystemMenu");
    else
        set.systemMenu = make<SystemMenu>(engine, set, "task::SystemMenu");
    if (litbus)
        set.titleMenu = make<EarlyTitleMenu>(engine, set, "task::TitleMenu");
    else
        set.titleMenu = make<TitleMenu>(engine, set, "task::TitleMenu");
    set.saveLoad = make<SaveLoad>(engine, set, "task::SaveLoad");
    if (litbus)
        set.optionsPage = make<EarlyConfigWin>(engine, set, "task::ConfigWin");
    else
        set.optionsPage = set.optionsMenu = make<OptionsMenu>(engine, set, loopers ? "task::ConfigWin" : "task::Options");
    set.trophy = make<Trophy>(engine, set, "task::Trophy");
    set.saveDataMan = make<SaveDataMan>(engine, set, "task::SaveDataMan");
    set.dialog = make<Dialog>(engine, set, "task::Dialog", Dialog::Which::Dialog);
    set.languageIndicator = make<LanguageIndicator>(engine, set, "task::LanguageIndicator");
    set.manual = make<Manual>(engine, set, "task::Manual");
    set.manualHelp = make<ManualHelp>(engine, set, "task::ManualHelp");
    if (summer) lacks(engine, set, "task::HelpViewer");
    set.dialog3 = make<Dialog>(engine, set, "task::Dialog3", Dialog::Which::Dialog3);

    // ---- children of the others (tasks-by-game.md 3); their parents register them
    // Options: LanguageList in every game but CARTAGRA.exe, which has ShortcutMenuMinimum instead. CARTAGRA.exe builds a
    // cLanguageList too (0x1417c5680, by 0x14001eca0), but nothing in it uses the object or registers a task for it.
    if (!cartagra) set.languageList = make<LanguageList>(engine, set, "task::LanguageList");
    else set.shortcutMenuMinimum = make<ShortcutMenuMinimum>(engine, set, "task::ShortcutMenuMinimum");
    set.sampleVoiceAdjust = make<SampleVoiceAdjust>(engine, set, loopers || litbus ? "task::ConfigSampleVoiceAdjust" : "task::OptionsSampleVoiceAdjust");
    // TitleMenu and SystemMenu
    if (lunaria || loopers || harmonia || snowGlobe || kousai) {
        if (snowGlobe) set.chapterSelect = make<ChapterSelectPlanet>(engine, set, "task::ChapterSelect");
        else if (kousai) set.chapterSelect = make<ChapterSelectKousai>(engine, set, "task::ChapterSelect");
        else set.chapterSelect = make<ChapterSelect>(engine, set, "task::ChapterSelect");
        set.chapterSelect->stage = stage;
    }
    if (air) {
        set.scenarioSelect = make<ScenarioSelect>(engine, set, "task::ScenarioSelect");
        set.scenarioSelect->stage = stage;
    }
    if (litbus) {
        make<EarlyGallery>(engine, set, "task::CGMode");
        make<EarlyBgmSelect>(engine, set, "task::BGMSelect");
    } else {
        set.cgGallery = make<CGGallery>(engine, set, loopers ? "task::CGMode" : "task::CGGallery");
        set.cgGallery->stage = stage;
        set.bgmSelect = make<BGMSelect>(engine, set, "task::BGMSelect");
    }
    if (litbus) {
        make<EarlyMusic>(engine, set, "task::MusicMode");
    } else {
        set.music = make<Music>(engine, set, loopers ? "task::MusicMode" : "task::Music");
        set.music->stage = stage;
    }
    if (cartagra) {
        set.endingList = make<EndingList>(engine, set, "task::EndingList");
        set.endingList->stage = stage;
    }
    if (!loopers && !litbus) {
        set.movies = make<Movies>(engine, set, "task::Movies");
        set.movies->stage = stage;
    }
    // The class is in all four exes, but none of them registers an object of it: no TASK command can reach it. It is made for
    // whoever calls it directly, and stays out of the list of tasks.
    set.wallPaperPopup = make<WallPaperPopup>(engine, set, "WallPaperPopup");
}

}  // namespace nyan::luca
