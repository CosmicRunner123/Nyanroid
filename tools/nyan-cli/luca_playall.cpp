// nyan-cli playall for the Luca System: every script of a game from its start to its end in the engine without a window, and
// what goes wrong on the way: errors, files that are missing, tasks without a class, waits that never end, commands no run
// has reached.

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "luca_headless.hpp"
#include "nyan/common/error.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/loader_sounds.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/script_reach.hpp"
#include "nyan/luca/own_pictures.hpp"
#include "nyan/luca/tasks/litbus_guns.hpp"
#include "nyan/luca/tasks/litbus_maze.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::cli {
namespace {

constexpr int kSelect = static_cast<int>(Op::SELECT);
constexpr uint64_t kLongestWalk = 100000;  // frames in the maze without a new cell
constexpr uint64_t kLongestRound = 30000;  // frames with no command that is new to the run: a loop that a task which isn't there would end
constexpr uint64_t kGivesUpAfter = 40000;  // frames without another command: longer than any end roll

struct Settings {
    std::string dir;
    std::vector<std::pair<int, int>> scripts;  // from, to
    bool click = false;
    bool story = false;
    bool list = false;
    uint32_t seed = 1;
    int language = -1;
    int runs = 24;  // from a script's start, at most
    int from = 0;
    uint64_t quiet = 3000;
    int lost = 0;  // the variable that says 1 after a lost gun fight of Little Busters! English Edition: they count as won
};

struct Place {
    int script = 0, at = 0;
    bool operator<(const Place& o) const { return script != o.script ? script < o.script : at < o.at; }
};

class Player {
public:
    explicit Player(const Settings& settings) : set_(settings), time_(real_), random_(settings.seed) {
        time_.setMadeUp(true);
        time_.frameBegins();
        fresh();
    }

    ScriptLibrary& scripts() { return engine_->scriptMachine().scripts(); }

    // All commands of a script, in order.
    const std::vector<int>& commandsOf(int number) {
        std::vector<int>& all = commands_[number];
        if (!all.empty()) return all;
        const std::shared_ptr<const ScriptFile> script = scripts().script(number);
        for (int32_t at = 0; script;) {
            const ScriptInstruction one = script->at(at);
            if (one.command == ScriptInstruction::kEnd || one.next <= at) break;
            all.push_back(at);
            at = one.next;
        }
        return all;
    }

    // The commands of a script that a condition of numbers alone keeps the story away from.
    std::set<int32_t> behindConstantsOf(int number) {
        const ScriptDialect& dialect = engine_->scriptMachine().dialect();
        if (called_.empty())
            for (size_t i = 0; i < scripts().count(); ++i)
                if (const auto one = scripts().script(scripts().firstNumber() + static_cast<int>(i)); one && !one->name().empty() && one->name()[0] != '_')
                    addCalledPlaces(*one, dialect, called_);
        std::string name = scripts().nameOf(number);
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return behindConstants(*scripts().script(number), dialect, called_[name]);
    }

    // One script, from its start in all ways and then from what is left.
    void playScript(int number) {
        const std::string name = scripts().nameOf(number);
        const std::vector<int> all = commandsOf(number);
        int idle = 0, runs = 0;
        for (; runs < set_.runs && idle < 2; ++runs) {
            const size_t before = reached_[number].size();
            run(number, set_.from);
            idle = reached_[number].size() == before ? idle + 1 : 0;
            if (reached_[number].size() == all.size()) break;
        }
        const size_t fromStart = reached_[number].size();
        const std::set<int32_t> away = behindConstantsOf(number);
        int more = 0;
        std::vector<int> kept;
        for (size_t i = 0; i < all.size(); ++i) {
            if (all[i] < set_.from || reached_[number].count(all[i])) continue;
            if (away.count(all[i])) {
                kept.push_back(all[i]);
                continue;
            }
            if (set_.list) std::printf("  %s: not reached from the start: %d\n", name.c_str(), all[i]);
            run(number, all[i]);
            ++more;
            if (!reached_[number].count(all[i])) {
                report("a start at a command that never ran");
                reached_[number].insert(all[i]);
            }
        }
        std::printf("== %d %s: %zu of %zu commands reached from the start in %d runs, the rest in %d more; %llu frames\n", number, name.c_str(),
                    fromStart, all.size(), runs, more, static_cast<unsigned long long>(frames_));
        if (!kept.empty()) {
            std::printf("   %zu left out: behind conditions made of numbers alone, which never let the story there:", kept.size());
            for (const int at : kept) std::printf(" %d", at);
            std::printf("\n");
        }
        std::fflush(stdout);
    }

    // The game from this script on, through all that follow, until it is over.
    void playStory(int number) {
        run(number, set_.from);
        size_t all = 0, reached = 0;
        for (const auto& [script, places] : reached_) {
            all += commandsOf(script).size();
            reached += places.size();
        }
        std::printf("== story %u from %d: %zu of %zu commands of %zu scripts; %llu frames, then %s\n", set_.seed, number, reached, all, reached_.size(),
                    static_cast<unsigned long long>(frames_), engine_->whatRuns().substr(0, 200).c_str());
    }

    int faults() const { return faults_; }

private:
    void fresh() {
        engine_.reset();
        host_ = std::make_unique<HeadlessHost>(time_);
        host_->silentFilms = true;
        host_->onLog = [this](const std::string& line) {
            if (line.find("no class yet") != std::string::npos || line.find(": trophy ") != std::string::npos) return;  // known, or news and no fault
            if (line.find("Luca System") != std::string::npos || line.find("SCR") != std::string::npos || line.find("VARSTR") != std::string::npos) report(line);
        };
        EngineSetup setup;
        setup.folder = std::make_shared<DirectoryGameFolder>(set_.dir);
        setup.saves = std::make_shared<MemorySaves>();
        setup.host = host_.get();
        setup.time = &host_->engineTime;
        engine_ = std::make_unique<luca::Engine>(std::move(setup));
        host_->sound.setData(LoaderSounds::data(*engine_->loader));
        if (set_.language >= 0) engine_->setLanguage(static_cast<Language>(set_.language));
        engine_->options->skipAll = 1;
        toTitle();
        engine_->loader->onMissing = [this](FileKind kind, int id) {
            static constexpr const char* kKinds[kFileKinds] = {"script", "image", "voice", "music", "effect", "system sound", "font"};
            report(std::string("there is no ") + kKinds[static_cast<int>(kind)] + " " + std::to_string(id));
        };
        engine_->script().watched = [this](const Context& c) { command(c); };
    }

    void report(const std::string& line) {
        if (!told_.insert(line).second) return;  // each only once
        ++faults_;
        std::string where;
        if (engine_ && engine_->hasScript() && engine_->script().context().scriptNumber() > 0) {
            const Context& c = engine_->script().context();
            where = " [" + scripts().nameOf(c.scriptNumber()) + " " + std::to_string(c.position) + "]";
        }
        std::printf("  ! %s%s\n", line.c_str(), where.c_str());
        std::fflush(stdout);
    }

    void command(const Context& c) {
        last_ = {c.scriptNumber(), c.position};
        quietSince_ = frames_;
        reached_[last_.script].insert(last_.at);
        if (thisRun_.insert({last_.script, last_.at}).second) newSince_ = frames_;
        if (c.command() == static_cast<int>(Op::SELECT)) choosing_ = last_;
    }

    void frame() {
        ++frames_;
        // Real time stands still for the engine: what it waits for gets the time to come.
        // (A film's file is being read for as long as it plays: only a moment for what isn't urgent.)
        luca::Loader& loader = *engine_->loader;
        for (int i = 0; i < 100000 && (loader.urgentOpen() || loader.emptying() || (i < 20 && !loader.resting())); ++i)
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        const auto fights = [&] {
            const auto& own = engine_->tasks->gameTasks();
            return set_.lost != 0 && std::any_of(own.begin(), own.end(), [](const Task* task) { return task->startedWithParents() && dynamic_cast<const LitbusGuns*>(task); });
        };
        const bool fought = fights();
        engine_->frame();
        if (fought || fights()) engine_->script().setVariable(set_.lost, 0);
    }

    // Presses a key for `held` frames and waits as long.
    void press(int code, Key key, int held = 3) {
        engine_->input->keys.setKey(code, bit(key), true);
        for (int i = 0; i < held; ++i) frame();
        engine_->input->keys.setKey(code, bit(key), false);
        for (int i = 0; i < held; ++i) frame();
    }

    void toTitle() {
        // Frames pass quicker here than files come from a busy disk (the glyph sheets have a thread of their own): by the clock, too.
        const auto began = std::chrono::steady_clock::now();
        for (int i = 0; i < 20000 || std::chrono::steady_clock::now() - began < std::chrono::minutes(2); ++i) {
            if (i >= 3000) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (engine_->hasScript() && engine_->titleMenu().startedWithParents() && !engine_->script().startedWithParents() &&
                !engine_->backToTitle().startedWithParents() && engine_->tasks->active() == &engine_->titleMenu()) {
                for (int n = 0; n < 5; ++n) frame();
                return;
            }
            if (engine_->inStory() && engine_->script().context().started && i % 50 == 0) engine_->returnToTitle();
            // It asks whether that is wanted: Y, and for CARTAGRA.exe, which doesn't know that key, one button and then the other.
            const bool started = engine_->hasScript();
            const bool asked = started && engine_->dialog().startedWithParents();
            engine_->input->keys.setCode(0x59, asked && i % 20 < 3);
            engine_->input->keys.setKey(0x25, bit(Key::Left), asked && i % 120 >= 60 && i % 120 < 63);
            engine_->input->keys.setKey(0x0d, bit(Key::Decide), !started || asked ? i % 60 >= 40 && i % 60 < 43 : false);
            frame();
        }
        fail("the title doesn't come: " + engine_->whatRuns().substr(0, 300));
    }

    // The way through a choice that was taken least often so far.
    void choose() {
        SelectWin& choice = engine_->selectWin();
        const int items = choice.itemCount();
        if (items <= 0) return;
        std::vector<int>& taken = taken_[choosing_];
        taken.resize(static_cast<size_t>(items));
        int item = 0;
        for (int i = 1; i < items; ++i) {
            if (taken[static_cast<size_t>(i)] < taken[static_cast<size_t>(item)]) item = i;
        }
        if (set_.story) {  // another way with every seed
            random_ = random_ * 1103515245u + 12345u;
            item = static_cast<int>((random_ >> 16) % static_cast<uint32_t>(items));
        }
        ++taken[static_cast<size_t>(item)];
        for (int i = 0; i < 20 && choice.itemCount() == items; ++i) {
            if (choice.cursorPlace() == item) break;
            press(0x28, Key::Down);
        }
        press(0x0d, Key::Decide);
        for (int i = 0; i < 600 && !choice.notChoosing(); ++i) frame();
    }

    bool mazeLaid() {
        for (int n = 0; n < 260; ++n)
            if (engine_->script().variable(maze::kState + n) & 1) return true;
        return false;
    }

    // The cells for which a script has something: it compares the two variables with the player's place with numbers.
    const std::set<std::pair<int, int>>& placesNamed(int number) {
        const auto [known, added] = named_.try_emplace(number);
        if (!added) return known->second;
        const ScriptDialect& dialect = engine_->scriptMachine().dialect();
        const std::string x = "#" + std::to_string(maze::kStartX) + "==", y = "#" + std::to_string(maze::kStartY) + "==";
        const std::shared_ptr<const ScriptFile> script = scripts().script(number);
        for (const int at : commandsOf(number)) {
            const ScriptInstruction one = script->at(at);
            if (const Op op = dialect.op(one.command); op != Op::IFN && op != Op::IFY) continue;
            const DecodedOperands operands = decodeOperands(one, dialect);
            const std::string text = operands.list.empty() ? "" : operands.list[0].text.utf8();
            for (size_t i = text.find(x); i != std::string::npos; i = text.find(x, i + 1))
                if (const size_t other = text.find(y, i); other != std::string::npos)
                    known->second.insert({std::atoi(text.c_str() + i + x.size()), std::atoi(text.c_str() + other + y.size())});
        }
        return known->second;
    }

    // One step through the maze of Little Busters! English Edition, turning first: on the shortest way to the cell that was entered
    // least often. Which sides are open now is in the cells' variables, as for the maze itself (LITBUS_WIN32.exe 0x5d9298).
    void walkOn() {
        const auto value = [&](int number) { return engine_->script().variable(number); };
        const auto walking = [&] {
            const LitbusLb* maze = LitbusLb::of(*engine_);
            return maze && maze->startedWithParents() && !engine_->script().context().notAtEnd;
        };
        const int floor = value(maze::kFloor), x = value(maze::kX), y = value(maze::kY);
        if (floor != mazeFloor_) mazeEntered_.clear(), mazeWalls_.clear();
        mazeFloor_ = floor;
        const MazeView& view = dynamic_cast<LittleBustersPictures&>(*engine_->images->ownPictures).view();
        const auto open = [&](int cellX, int cellY, int way) {
            const auto side = static_cast<size_t>(way);
            return (view.stateAt(cellX, cellY) & 0x80 >> way) == 0 && (view.stateAt(cellX + maze::kStepX[side], cellY + maze::kStepY[side]) & 1) != 0 &&
                   !mazeWalls_.count({cellX, cellY, way});
        };
        struct Reached { int x, y, firstWay; };
        std::vector<Reached> reached{{x, y, -1}};
        std::set<std::pair<int, int>> seen{{x, y}};
        int best = -1, least = 0;
        const std::set<std::pair<int, int>>& named = placesNamed(engine_->script().context().scriptNumber());
        for (size_t i = 0; i < reached.size(); ++i) {
            const Reached at = reached[i];
            if (at.firstWay >= 0) {  // once everywhere, then only where the script asks for the place
                int entered = mazeEntered_[{at.x, at.y}];
                if (entered > 0 && !named.count({at.x, at.y})) entered += 1000;
                if (best < 0 || entered < least) best = at.firstWay, least = entered;
            }
            for (int way = 0; way < 4; ++way) {
                const auto side = static_cast<size_t>(way);
                const std::pair<int, int> to{at.x + maze::kStepX[side], at.y + maze::kStepY[side]};
                if (open(at.x, at.y, way) && seen.insert(to).second) reached.push_back({to.first, to.second, at.firstWay < 0 ? way : at.firstWay});
            }
        }
        // The round of the seventh floor: along all its corridors, twice.
        if (floor == 6 && value(6340) == 1 && value(358) == 0) {
            static const maze::Tables tables = maze::readTables(*engine_->exe);
            const maze::Tables::Path& round = tables.paths[0];
            if (x == round.x[0] && y == round.y[0]) mazeRound_ = 0;
            const size_t next = mazeRound_ + 1;
            if (next < round.x.size() && x == round.x[mazeRound_] && y == round.y[mazeRound_]) {
                for (int way = 0; way < 4; ++way)
                    if (x + maze::kStepX[static_cast<size_t>(way)] == round.x[next] && y + maze::kStepY[static_cast<size_t>(way)] == round.y[next]) best = way;
                mazeRound_ = next;
            }
        }
        if (best < 0) {  // what stopped him may have gone
            mazeWalls_.clear();
            return;
        }
        for (int i = 0; i < 8 && walking() && value(maze::kDirection) != best; ++i) {
            press(0x27, Key::Right);
            for (int n = 0; n < 40; ++n) frame();
        }
        press(0x26, Key::Up);
        for (int n = 0; n < 60 && walking() && value(maze::kX) == x && value(maze::kY) == y; ++n) frame();
        if (value(maze::kX) == x && value(maze::kY) == y) {
            if (walking()) mazeWalls_.insert({x, y, best});
            else ++mazeEntered_[{x + maze::kStepX[static_cast<size_t>(best)], y + maze::kStepY[static_cast<size_t>(best)]}];
        } else {
            if (++mazeEntered_[{value(maze::kX), value(maze::kY)}] == 1) quietSince_ = newSince_ = frames_;
        }
        for (int n = 0; n < 30 && walking(); ++n) frame();
    }

    void run(int number, int place) {
        try {
            toTitle();
            if (!engine_->playScript(number, place)) fail("the script can't be started");
            follow(number);
        } catch (const std::exception& e) {
            report(std::string("error: ") + e.what());
            fresh();
        }
        engine_->input->keys.setKey(0x11, bit(Key::Ctrl), false);
        engine_->input->keys.setKey(0x0d, bit(Key::Decide), false);
    }

    // Goes on until the script is over, another one begins, or nothing happens any more.
    void follow(int number) {
        quietSince_ = frames_;
        thisRun_.clear();
        newSince_ = frames_;
        bool told = false, sceneBefore = false;
        std::optional<std::chrono::steady_clock::time_point> filmSince;
        while (!host_->over) {
            Script& script = engine_->script();
            if (!script.startedWithParents()) return;
            const Context& c = script.context();
            if (!set_.story && c.scriptNumber() != number && c.scriptNumber() > 0 && c.variables.callDepth == 0) return;
            const bool choosing = engine_->selectWin().startedWithParents() && !engine_->selectWin().notChoosing();
            if (choosing) {
                engine_->input->keys.setKey(0x11, bit(Key::Ctrl), false);
                engine_->input->keys.setKey(0x0d, bit(Key::Decide), false);
                for (int i = 0; i < 40; ++i) frame();
                if (engine_->selectWin().startedWithParents() && !engine_->selectWin().notChoosing() && engine_->selectWin().itemCount() <= 0) {
                    // Begun behind the commands that say which answers there are: nobody could go on.
                    report("a choice without answers");
                    return fresh();
                }
                choose();
                quietSince_ = frames_;
                continue;
            }
            if (const LitbusLb* maze = LitbusLb::of(*engine_); maze && maze->startedWithParents() && !c.notAtEnd && !engine_->dialog().open()) {
                engine_->input->keys.setKey(0x11, bit(Key::Ctrl), false);
                engine_->input->keys.setKey(0x0d, bit(Key::Decide), false);
                if (!mazeLaid()) return fresh();  // begun behind the commands that lay its cells
                walkOn();
                if (frames_ - quietSince_ > kLongestWalk) fail("doesn't find the way through floor " + std::to_string(mazeFloor_));
                continue;
            }
            // A question ("save now?") is answered, whatever else is open is clicked away.
            const bool asked = engine_->dialog().startedWithParents() || !c.started;
            engine_->input->keys.setKey(0x11, bit(Key::Ctrl), !set_.click && !asked);
            engine_->input->keys.setKey(0x0d, bit(Key::Decide), (set_.click || asked || frames_ - quietSince_ > 600) && frames_ % 8 < 3);
            frame();
            // A scene of the game's own, such as an end roll, goes on for as long as its music.
            const auto& own = engine_->tasks->gameTasks();
            const bool scene = std::any_of(own.begin(), own.end(), [](const Task* task) { return task->startedWithParents() && (task->holdsScript || task->hasFocus()); });
            if (std::exchange(sceneBefore, scene) && !scene) quietSince_ = frames_;  // the wait is counted from its end
            // A film nobody may skip yet goes as fast as it is decoded, and the frames here run far ahead of that: it has five
            // minutes by the real clock.
            const Task* film = engine_->findTask("task::Movie");
            if (film && film->startedWithParents()) {
                const auto now = std::chrono::steady_clock::now();
                if (!filmSince) filmSince = now;
                if (now - *filmSince < std::chrono::minutes(5)) {
                    quietSince_ = std::max(quietSince_, frames_ - std::min<uint64_t>(frames_, 1000));
                    newSince_ = std::max(newSince_, quietSince_);  // nor is it a round
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            } else {
                filmSince.reset();
            }
            const uint64_t quiet = frames_ - quietSince_;
            if (quiet < 10) told = false;
            if (quiet > (scene ? set_.quiet * 10 : set_.quiet) && !told) {
                told = true;
                report("no progress for " + std::to_string(quiet) + " frames: " + engine_->whatRuns().substr(0, 400));
            }
            // One that is known to go round isn't waited for so long again.
            if (!set_.story && endless_.count(last_.script) && frames_ - newSince_ > 1500) return fresh();
            // (A baseball match of Little Busters! says the same for many innings.)
            const Task* match = engine_->findTask("task::Gm");
            if (!set_.story && frames_ - newSince_ > kLongestRound * (match && match->startedWithParents() ? 5 : 1)) {
                endless_.insert(last_.script);
                fail("goes round and round at " + scripts().nameOf(last_.script) + " " + std::to_string(last_.at) + ": " + engine_->whatRuns().substr(0, 300));
            }
            if (quiet > kGivesUpAfter) fail("gave up at " + scripts().nameOf(last_.script) + " " + std::to_string(last_.at));
        }
        if (host_->over) {
            report("the game ended itself");
            fresh();
        }
    }

    std::set<int> endless_;  // scripts a run didn't come out of
    Settings set_;
    SystemTime real_;
    DisplayTime time_;
    uint32_t random_;
    std::unique_ptr<HeadlessHost> host_;
    std::unique_ptr<luca::Engine> engine_;
    std::map<int, std::vector<int>> commands_;
    std::map<std::string, std::set<int32_t>> called_;  // where other scripts begin one, by its name in lower case
    std::map<int, std::set<std::pair<int, int>>> named_;
    std::map<int, std::set<int>> reached_;
    std::set<std::pair<int, int>> thisRun_;
    uint64_t newSince_ = 0;
    std::map<Place, std::vector<int>> taken_;
    std::set<std::string> told_;
    Place last_, choosing_;
    uint64_t frames_ = 0, quietSince_ = 0;
    int mazeFloor_ = -1;
    size_t mazeRound_ = 0;  // so far on the way of kMazePaths
    std::map<std::pair<int, int>, int> mazeEntered_;
    std::set<std::tuple<int, int, int>> mazeWalls_;
    int faults_ = 0;
};

}  // namespace

std::optional<int> playAll(const std::vector<std::string>& args) {
    Settings set;
    set.dir = args[1];
    std::string which;
    for (size_t i = 2; i < args.size(); ++i) {
        const bool more = i + 1 < args.size();
        if (args[i] == "--click") set.click = true;
        else if (args[i] == "--list") set.list = true;
        else if (args[i] == "--story" && more) {
            set.story = true;
            set.seed = static_cast<uint32_t>(std::stoul(args[++i]));
        } else if (args[i] == "--language" && more) set.language = std::clamp(std::stoi(args[++i]), 0, 2);
        else if (args[i] == "--runs" && more) set.runs = std::stoi(args[++i]);
        else if (args[i] == "--from" && more) set.from = std::stoi(args[++i]);
        else if (args[i] == "--quiet" && more) set.quiet = std::stoull(args[++i]);
        else if (args[i] == "--fights-won" && more) set.lost = std::stoi(args[++i]);
        else if (which.empty() && args[i][0] != '-') which = args[i];
        else return std::nullopt;
    }
    Player player(set);
    const ScriptLibrary& scripts = player.scripts();  // until the first run: an error makes a new engine
    const int first = scripts.firstNumber(), last = first + static_cast<int>(scripts.count()) - 1;
    std::vector<int> wanted;
    for (size_t at = 0; at < which.size();) {  // numbers, ranges, names
        const size_t end = std::min(which.find(',', at), which.size());
        const std::string one = which.substr(at, end - at);
        at = end + 1;
        int from = 0, to = 0;
        if (const int n = scripts.numberOf(one); n >= 0) wanted.push_back(n);  // first: a name may look like a range
        else if (std::sscanf(one.c_str(), "%d-%d", &from, &to) == 2) {
            for (int i = from; i <= to; ++i) wanted.push_back(i);
        } else wanted.push_back(std::atoi(one.c_str()));
    }
    if (which.empty()) {
        for (int n = first; n <= last; ++n) wanted.push_back(n);
    }
    for (const int n : wanted) {
        const std::string name = player.scripts().nameOf(n);
        if (n < first || n > last || name.empty() || name[0] == '_') continue;  // the last are tables
        if (set.story) player.playStory(n);
        else player.playScript(n);
    }
    std::printf("%d faults\n", player.faults());
    return player.faults() ? 1 : 0;
}

}  // namespace nyan::cli
