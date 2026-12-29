// The maze of Little Busters! English Edition: tasks/litbus_maze.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_maze.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/litbus_scenes.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace maze {
namespace {

constexpr int kSide = 20;
constexpr int kMapX = 0x3a5, kMapY = 64, kMapCell = 16;  // where the map stands and how large a cell is
constexpr float kPi = 3.1415927410125732f;               // 0x7bf930

Cut cutOf(const ExeRow& row) { return {row[0].number, row[1].number, row[2].number, row[3].number}; }

std::vector<Cut> cutsOf(const ExeImage& exe, const ExeTable& table) {
    std::vector<Cut> out;
    for (const ExeRow& row : readExeTable(exe, table)) out.push_back(cutOf(row));
    return out;
}

}  // namespace

Tables readTables(const ExeImage& exe) {
    namespace lb = little_busters;
    if (const LucaExe build = identifyExe(exe); build.game != LucaGame::LittleBusters || !build.knownBuild)
        fail("Luca System: the maze can't be read from this build of the exe");
    Tables t;
    t.grounds = readExeNumbers(exe, lb::kMazeGrounds);
    t.badges = readExeNumbers(exe, lb::kMazeBadgeOfFloor);
    t.badgeCuts = cutsOf(exe, lb::kMazeBadges);
    t.hearts = cutsOf(exe, lb::kMazeHearts);
    t.sheet = cutsOf(exe, lb::kMazeSheet);
    t.something = cutsOf(exe, lb::kMazeSomething)[0];
    t.bumps = readExeNumbers(exe, lb::kMazeBumpVoices);
    t.bumpsDeep = readExeNumbers(exe, lb::kMazeBumpVoicesDeep);
    for (size_t i = 0; i < 4; ++i)
        for (const ExeRow& row : readExeTable(exe, lb::kMazePaths[i]))
            (i % 2 == 0 ? t.paths[i / 2].y : t.paths[i / 2].x).push_back(static_cast<int8_t>(row[0].number));
    return t;
}

int pictureOf(const std::function<int(int, int)>& state, const std::vector<int32_t>& grounds, int x, int y, int direction) {
    const int cell = state(x, y);
    if ((cell & 1) == 0) return 0xc6;
    // The sides of the map as the player sees them: ahead, right, behind, left; from each side's own table (0x7c01d0 north, 0x7c0230
    // east, 0x7c0240 south, 0x7c00a0 west).
    static constexpr int kSeenAs[4][4] = {{0, 3, 2, 1}, {1, 0, 3, 2}, {2, 1, 0, 3}, {3, 2, 1, 0}};
    std::array<bool, 4> open{}, stairs{};
    for (int side = 0; side < 4; ++side) {
        if (cell & 0x80 >> side) continue;
        const int next = state(x + kStepX[static_cast<size_t>(side)], y + kStepY[static_cast<size_t>(side)]);
        const size_t seen = static_cast<size_t>(kSeenAs[side][direction & 3]);
        if (next & 1) open[seen] = true;
        if (next & 2) stairs[seen] = true;
    }
    size_t i = (open[0] ? 8u : 0u) + (open[1] ? 4u : 0u) + (open[2] ? 2u : 0u) + (open[3] ? 1u : 0u) + (stairs[0] ? 16u : 0u);
    if (cell & 2) {
        i += 32;
        if (cell & 4) i += cell & 8 ? 32 : 16;
    }
    return i < grounds.size() ? grounds[i] : 0;
}

std::vector<MapPiece> mapPieces(const std::function<int(int, int)>& number, const std::function<int32_t(int)>& read, const Tables& tables,
                                int playerX, int playerY) {
    const auto stateAt = [&](int x, int y) {
        const int n = x < 0 || y < 0 || x >= kSide || y >= kSide ? -1 : number(x, y);
        return n < 0 ? 0 : read(kState + n) & 0xff;
    };
    const auto piece = [&](int x, int y, size_t place, uint32_t colour) {
        return MapPiece{kMapX + x * kMapCell, kMapY + y * kMapCell, place < tables.sheet.size() ? tables.sheet[place] : Cut{}, colour};
    };
    std::vector<MapPiece> out;
    int stairs = 0;
    for (int y = 0; y < kSide; ++y) {
        for (int x = 0; x < kSide; ++x) {
            const int cell = stateAt(x, y);
            if ((cell & 1) == 0) {
                if (cell & 2) ++stairs;
                continue;
            }
            int open = 0;
            for (int side = 0; side < 4; ++side) {
                if ((cell & 0x80 >> side) == 0 && (stateAt(x + kStepX[static_cast<size_t>(side)], y + kStepY[static_cast<size_t>(side)]) & 1))
                    open += 8 >> side;
            }
            int kind = 0;
            if (cell & 2) {
                open += 16;
                kind = read(kStairs + stairs++);
            }
            const int n = number(x, y);
            if (read(kSeen + n) == 0 && !(x == playerX && y == playerY)) continue;
            out.push_back(piece(x, y, static_cast<size_t>(Tables::kCells + open), 0xffbebebe));
            if (kind != 0) out.push_back(piece(x, y, static_cast<size_t>(kind), 0xffffffff));
            if (read(kSomething + n) != 0) out.push_back({kMapX + x * kMapCell, kMapY + y * kMapCell, tables.something, 0xffffffff});
        }
    }
    return out;
}

Cut heartOver(int i, int quarters, const Cut& full) {
    if (quarters / 4 > i) return full;
    const int part = quarters % 4;
    if (quarters / 4 != i || part == 0) return {};
    Cut cut = full;
    cut[2] = (full[2] - 1) * part / 4 + 1;
    return cut;
}

void runFunction(int function, const std::function<int(int, int)>& number, const std::function<int32_t(int)>& read,
                 const std::function<void(int, int32_t)>& write, const std::array<Tables::Path, 2>& paths) {
    constexpr int kCells = 260, kAnswer = 0x4e21;
    constexpr int kMark1 = 0x409, kMark2 = 0x40a;  // which of the two marks the player has found
    const int x = read(kStartX), y = read(kStartY);
    const auto on = [&](size_t path, int step) {
        const Tables::Path& way = paths[path];
        const size_t i = static_cast<size_t>(step);
        return i < way.x.size() && i < way.y.size() && x == way.x[i] && y == way.y[i];
    };
    // Whether the step so many still is on the way that belongs to the marks. Without a mark every way is right.
    const auto onTheWay = [&](int step) {
        if (step >= 0x25) return false;
        bool first = read(kMark1) != 0, second = read(kMark2) != 0;
        if (!first && !second) {
            if (const int n = number(15, 3); n >= 0 && read(kSomething + n) != 0) first = true, write(kMark1, 1);
            if (const int n = number(16, 4); n >= 0 && read(kSomething + n) != 0) second = true, write(kMark2, 1);
        }
        return !(first && !on(1, step)) && !(second && !on(0, step));
    };
    const auto anyWithout = [&](int from) {  // a cell of the floor whose variable is 0
        bool any = false;
        for (int n = 0; n < kCells; ++n) any = any || ((read(kState + n) & 1) != 0 && read(from + n) == 0);
        return any ? 1 : 0;
    };
    switch (function) {
        case 0: write(kAnswer, anyWithout(kSeen)); break;
        case 1: {
            bool any = false;
            for (int i = 0; i < 18; ++i) any = any || read(kStairs + i) == 1;
            write(kAnswer, any ? 1 : 0);
            break;
        }
        case 2: {
            const int step = std::min(read(0x18ca) + 1, 255);
            write(0x18ca, step);
            if (!onTheWay(step)) write(0x18cb, 0);
            write(0x18cc, step < 0x25 && read(0x18cb) == 1 ? 1 : 0);
            break;
        }
        case 3: {
            const int step = read(0x18d2) + 1;
            write(0x18d2, step);
            if (!onTheWay(step)) write(0x167, 0);
            write(0x168, step == 0x24 && read(0x167) == 1 ? 1 : 0);
            break;
        }
        case 4: write(kAnswer, anyWithout(kSomething)); break;
        case 5: {
            const int step = read(0x18d2) + 1;
            write(0x18d2, step);
            if (step > 0x16 || !on(1, step)) write(0x167, 0);
            write(0x168, step == 0x16 && read(0x167) == 1 ? 1 : 0);
            break;
        }
        case 6:
            for (int n = kState; n < 0x18ca; ++n) write(n, 0);
            break;
        default: break;
    }
}

int bumpVoice(int bumps, bool deep) { return bumps % 4 != 0 ? -1 : std::min(bumps / 4 - 1, deep ? 8 : 6); }

int onlyWay(const std::function<int(int, int)>& state, int x, int y, int direction, bool first) {
    const auto open = [&](int way) {
        return (state(x, y) & 0x80 >> way) == 0 && (state(x + kStepX[static_cast<size_t>(way)], y + kStepY[static_cast<size_t>(way)]) & 1) != 0;
    };
    if (first && open(direction)) return direction;
    const int behind = (direction + 2) & 3;
    int ways = 0, last = -1;
    for (int way = 0; way < 4; ++way) {
        if (way == behind || !open(way)) continue;
        ++ways;
        last = way;
    }
    return ways == 1 ? last : -1;
}

int arrowAlpha(int frames) {
    if (frames < 0) return 255;
    const double wave = std::cos(static_cast<double>(static_cast<float>(frames) * kPi / 30.0f));
    return static_cast<int>(static_cast<float>(wave) * 127.0f + 128.0f);
}

}  // namespace maze

namespace {

constexpr float kQuarter = 1.5707963705062866f;  // 0x3fc90fdb
constexpr int kTurnFrames = 15, kStepFrames = 16;
constexpr float kHurriedTurn = 1.5f, kHurriedStep = 2.667f;  // 0x3fc00000, 0x402ab021
constexpr int kRestsMs = 200;                                    // 0x7bf9c0: so long a finger lies there before the player goes
constexpr float kStill = 0.6f;                                   // 0x7bf540
constexpr int kMapSheet = 0x63b2, kBadges = 0x63b3, kFrame = 0x6396, kHearts = 0x6398, kBar = 0x6399;
constexpr int kBarLength = 0x1f43, kHasHearts = 0x133, kStrength = 0x18dc;
constexpr int kNoGoingBack = 0x6596;
constexpr int kStep = 0x31377, kStepAtStairs = 0x31378, kTurn = 0x31379, kBump = 0x3137a;
constexpr int kMusic = 0x186e2;
constexpr int kOwnView = 0xe1, kBlack = 65001;

}  // namespace

LitbusLb::LitbusLb(Engine& engine) : LitbusEffect(engine), list_(engine), render_(engine) {
    commandsInOrder = stopsLooks = true;  // +0x9ea, +0x9eb: 0x5d6a00
    stepsItself(atX_), stepsItself(atY_), stepsItself(turned_);
    atX_.skips = atY_.skips = turned_.skips = true;
}

LitbusLb::~LitbusLb() = default;

LitbusLb* LitbusLb::of(Engine& engine) {
    for (Task* task : engine.tasks->gameTasks())
        if (auto* maze = dynamic_cast<LitbusLb*>(task)) return maze;
    return nullptr;
}

void LitbusLb::runFunction(ScriptVm& vm) {
    OperandReader words = vm.operands();
    maze::runFunction(words.i16(), [this](int x, int y) { return numberAt(x, y); }, [&](int number) { return vm.read(number); },
                      [&](int number, int32_t value) { vm.write(number, value); }, tables().paths);
}

const maze::Tables& LitbusLb::tables() {
    if (!tables_) tables_ = std::make_unique<maze::Tables>(maze::readTables(*engine_.exe));
    return *tables_;
}

LittleBustersPictures& LitbusLb::pictures() { return dynamic_cast<LittleBustersPictures&>(*engine_.images->ownPictures); }
const MazeView& LitbusLb::view() { return pictures().view(); }
int LitbusLb::numberAt(int x, int y) { return view().cellAt(x, y); }

int LitbusLb::pictureAt(int x, int y, int direction) {
    return maze::pictureOf([this](int cellX, int cellY) { return view().stateAt(cellX, cellY); }, tables().grounds, x, y, direction);
}

void LitbusLb::listFiles(FileList& list) { filesOf(variable(maze::kFloor), list); }

void LitbusLb::filesOfWalk(Context& walker, FileList& list) { filesOf(walker.read(maze::kFloor), list); }

void LitbusLb::filesOf(int floor, FileList& list) {
    for (const int id : {kMapSheet, kBadges, kFrame + (floor > 8 ? 1 : 0), kHearts, kBar, 0x659c, 0x103}) list.add(FileKind::Images, id);
    for (int id = kStep; id <= kBump; ++id) list.add(FileKind::Effects, id);
    const int voices = floor < 9 ? 0x970e : 0x9713;
    for (int i = 0; i < 5; ++i) list.add(FileKind::Voices, voices + i);
}

void LitbusLb::startFromScript(ScriptVm& vm) {
    const bool quiet = engine_.messageWin().quiet;
    if (script().jumpState >= 1 || quiet) {
        // A jump ends in front of the maze.
        if (script().jumpState >= 1 && !quiet) script().jumpState = 2;
        vm.repeat();
        return;
    }
    vm.notAtEnd = false;
    if (startedWithParents()) {
        if (answer_ == kQuiet) {
            step_ = 1;
            return;
        }
    } else {
        start();
        step_ = 0;
        vm.notAtEnd = false;
    }
    if (Context* context = vm.asContext()) {
        context->endBlock();
        context->shown.what = 0x66;
    }
}

// ---- what a cell has in store

// The command that brought the maze goes on with what the script says for a cell, up to the maze's next command. Here a copy of the
// script runs it, to see whether anything is to be seen.
LitbusLb::Answer LitbusLb::whatIsAt(int x, int y, int direction) {
    Context walker = Context::light(script().context());
    walker.write(maze::kX, x);
    walker.write(maze::kY, y);
    walker.write(maze::kDirection, direction);
    walker.write(maze::kStartX, x);
    walker.write(maze::kStartY, y);
    Answer answer = kNothing;
    for (;;) {
        switch (static_cast<Op>(walker.fetch())) {
            case Op::TASK: return script().askedTask(walker) == this ? answer : kScene;
            case Op::IFN: case Op::GOTO: case Op::LBFUNC: break;
            case Op::EQU: case Op::EQUN: case Op::ADD: {  // a variable is set; those from 22000 on don't count
                OperandReader words = walker.operands();
                if (words.i16() / 1000 != 22) answer = kQuiet;
                break;
            }
            case Op::FFSTOP: case Op::CLOSE_WINDOW: case Op::LBBG: continue;
            default: return kScene;
        }
        walker.runOwn();
    }
}

void LitbusLb::lookOn() {
    if (look_ == Look::Rests) look_ = Look::Begins;
}

// While the player stands or walks, a copy of the script follows the only way there is and asks for the files of the scenes it
// finds. The way ends at the first fork or where the player is. (The exe also counts the scenes after which the script comes
// back to the maze and says at the fifth that this is enough, but takes that back at once: 0x5db31a, 0x5db33c.)
void LitbusLb::readWayOn() {
    if (look_ == Look::Rests) return;
    constexpr double kMilliseconds = 4.0;  // 0x7bf850
    constexpr int kMostSteps = 400;        // not in the exe, for a clock that stands still within a frame: as many as there are cells
    TimeSource& time = engine_.clock->time();
    const double began = time.milliseconds();
    Script& s = script();
    for (int steps = 0; steps < kMostSteps && time.milliseconds() - began <= kMilliseconds; ++steps) {
        if (look_ == Look::Done) return askForMaze();
        if (look_ == Look::Begins) {
            wayOn_ = {std::make_unique<Context>(s.context()), 0, 0, 0, 0, true};
            wayOn_.x = wayOn_.walker->read(maze::kX);
            wayOn_.y = wayOn_.walker->read(maze::kY);
            wayOn_.direction = wayOn_.walker->read(maze::kDirection);
            look_ = Look::Walks;
        }
        if (look_ == Look::Walks) {
            const int way = maze::onlyWay([this](int x, int y) { return view().stateAt(x, y); }, wayOn_.x, wayOn_.y, wayOn_.direction,
                                          wayOn_.steps == 0);
            if (way >= 0) {
                wayOn_.direction = way;
                wayOn_.x += maze::kStepX[static_cast<size_t>(way)];
                wayOn_.y += maze::kStepY[static_cast<size_t>(way)];
            }
            if (way < 0 || (wayOn_.x == variable(maze::kX) && wayOn_.y == variable(maze::kY))) {
                look_ = Look::Done;
                continue;
            }
            Context& walker = *wayOn_.walker;
            walker.write(maze::kX, wayOn_.x);
            walker.write(maze::kY, wayOn_.y);
            walker.write(maze::kDirection, wayOn_.direction);
            walker.write(maze::kStartX, wayOn_.x);
            walker.write(maze::kStartY, wayOn_.y);
            if (whatIsAt(wayOn_.x, wayOn_.y, wayOn_.direction) != kNothing) {
                s.startReadingAhead(walker, wayOn_.forgets);
                look_ = Look::Reads;
            }
        } else if (look_ == Look::Reads) {
            if (s.readAhead.started && !s.readAheadHeld) return;  // 0xee258e, 0xee258f: it is not at the end yet
            wayOn_.forgets = false;
            ++wayOn_.steps;
            look_ = Look::Walks;
        }
    }
}

void LitbusLb::askForMaze() {
    Loader& loader = *engine_.loader;
    if (loader.emptying() || loader.urgentWaiting()) return;
    for (int picture = 0xc7; picture <= 0xd6; ++picture) Image::askForFiles(engine_, picture);  // 0x4b58c0
    const bool deep = variable(maze::kFloor) >= 9;
    FileList voices;
    for (int voice = deep ? 0x9713 : 0x970e; voice <= (deep ? 0x9718 : 0x9712); ++voice) voices.add(FileKind::Voices, voice);
    voices.requestOnly(loader);  // 0x43ed70
    requestFiles();  // 0x443310
    look_ = Look::Rests;
}

void LitbusLb::enter() {
    setVariable(maze::kSeen + numberAt(x_, y_), 1);
    setVariable(maze::kX, x_);
    setVariable(maze::kY, y_);
}

void LitbusLb::enterForScene() {
    enter();
    setVariable(maze::kStartX, x_);
    setVariable(maze::kStartY, y_);
    recordOnly(kOwnView);
}

bool LitbusLb::stopsFor(Answer answer) {
    while (engine_.messageLog().startedWithParents()) Fiber::yield();
    if (answer == kQuiet) {
        enterForScene();
        setVariable(0x1f41, kOwnView);
        goOn();
        script().earlyRunCommands();
    }
    return answer == kScene;
}

// ---- the picture

void LitbusLb::onStart() {
    takesInput = true;  // 0x5d72ca: the keys are the maze's, not the story's
    engine_.tasks->findActive();
    map_ = arrow_ = frame_ = hearts_ = nullptr;
    MessageWin& window = engine_.messageWin();
    if (window.startedWithParents() && isThere(window.window)) window.close(-1, false);
    areas_.unlink();
    areas_.add(0, {280.0f, 100.0f, 720.0f, 430.0f});  // ahead; left, right, back
    areas_.add(1, {0.0f, 100.0f, 280.0f, 430.0f});
    areas_.add(2, {1000.0f, 100.0f, 460.0f, 430.0f});
    areas_.add(3, {400.0f, 530.0f, 480.0f, static_cast<float>(engine_.height - 0x212)});
    touched_ = -1;
    shown_ = false;
    script().marks.windowBusy = -1;
    forScene_ = false;
    if (script().marks.autoMode != 0) engine_.input->pointers.use(0);
    atX_.skips = atY_.skips = turned_.skips = false;
    engine_.input->keys.used |= engine_.input->keys.held & ~bits(Key::Ctrl, Key::C);
}

void LitbusLb::showPictures() {
    const maze::Tables& t = tables();
    const int floor = variable(maze::kFloor);
    map_ = &open(list_, kMapSheet);
    frame_ = &open(list_, kFrame + (floor > 8 ? 1 : 0));
    showAs(*frame_, 0, 0, 0);
    frame_->setPlace(20, 20);
    hearts_ = &open(list_, kHearts);
    if (const int part = variable(kBarLength); part != 0) {
        Image& bar = open(list_, kBar);
        const int width = bar.canvasWidth(), height = bar.canvasHeight();
        showAs(bar, 0, 0, 0);
        bar.setPlace(90, 23);
        bar.setSource(0.0f, 0.0f, static_cast<float>(width * part / 1000), static_cast<float>(height));
    }
    Image& badge = open(list_, kBadges);
    showAs(badge, 0, 0, 0);
    badge.setPlace(engine_.width - badge.canvasWidth() - 20, 20);
    if (floor >= 0 && static_cast<size_t>(floor) < t.badges.size()) {
        const maze::Cut& cut = t.badgeCuts.at(static_cast<size_t>(t.badges[static_cast<size_t>(floor)]));
        badge.setSource(static_cast<float>(cut[0]), static_cast<float>(cut[1]), static_cast<float>(cut[2]), static_cast<float>(cut[3]));
    }
    arrow_ = &list_.add(*map_);
    shown_ = true;
}

void LitbusLb::begin() {
    showPictures();
    x_ = variable(maze::kX);
    y_ = variable(maze::kY);
    direction_ = variable(maze::kDirection);
    setVariable(maze::kSeen + numberAt(x_, y_), 1);
    atX_.put(static_cast<float>(x_));
    atY_.put(static_cast<float>(y_));
    turned_.put(0.0f);
    engine_.screen().showPicture(kBlack, 0);
    const int floor = variable(maze::kFloor);
    if (floor == 14) {  // the middle of it alone
        for (int x = 8; x < 17; ++x)
            for (int y = 3; y < 10; ++y)
                if (const int n = numberAt(x, y); n >= 0) setVariable(maze::kSeen + n, 1);
    } else if (floor > 8) {
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 20; ++x)
                if (const int n = numberAt(x, y); n >= 0) setVariable(maze::kSeen + n, 1);
    }
    restartArrow(kTurnFrames);
    way_ = nextWay_ = -1;
    bumps_ = touchForward_ = touchBack_ = 0;
    lookAgain_ = true;
    script().marks.filmRuns = true;
    engine_.images->framesStandStill = true;
    engine_.input->pointers.use(0);
}

void LitbusLb::beginMusic() {
    script().endRestore();
    if (script().jumpedBack && engine_.dialog().open()) engine_.dialog().end();
    script().jumpedBack = false;
    engine_.scriptSounds().playMusic(kMusic, 2, 1.0f);
}

bool LitbusLb::isGliding(Fader<float>& fader) const {
    fader.look(engine_.motion, engine_.motionRules);
    return fader.busy();
}

float LitbusLb::now(Fader<float>& fader) const {
    fader.look(engine_.motion, engine_.motionRules);
    return fader.value();
}

void LitbusLb::renderTextures() {
    if (!shown_) return;
    const auto moving = [&] { return isGliding(atX_) || isGliding(atY_) || isGliding(turned_); };
    if (!moving() && !lookAgain_ && render_.filled()) return;
    pictures().draw(view().look(now(atX_), now(atY_), direction_, now(turned_)), render_);
    lookAgain_ = moving();
}

void LitbusLb::drawCells(Image& sheet, const std::vector<maze::MapPiece>& pieces) {
    if (pieces.empty()) return;
    sheet.prepare();
    engine_.canvas->beginBatch(sheet.params, sheet.params.texture, static_cast<int>(pieces.size()));
    for (const maze::MapPiece& piece : pieces) {
        const float w = static_cast<float>(piece.cut[2]), h = static_cast<float>(piece.cut[3]);
        engine_.canvas->batchRect(sheet.params, piece.colour, piece.colour, piece.colour, piece.colour, static_cast<float>(piece.x),
                                  static_cast<float>(piece.y), w, h, static_cast<float>(piece.cut[0]), static_cast<float>(piece.cut[1]), w, h);
    }
    engine_.canvas->endBatch(sheet.params);
}

void LitbusLb::drawMap(Image& sheet) {
    if (sheet.stateNow() == -1) return;
    sheet.setColor(255, 255, 255, 255);
    drawCells(sheet, maze::mapPieces([this](int x, int y) { return numberAt(x, y); }, [this](int number) { return variable(number); }, tables(),
                                     x_, y_));
}

void LitbusLb::draw(DrawStep step) {
    if (step != DrawStep::Scene || !shown_) return;
    plate(0, 255);
    render_.draw();
    list_.draw();
    if (variable(kHasHearts) != 0) {
        const uint32_t colour = static_cast<uint32_t>(std::min(valueOf(frame_->alpha), 255)) << 24 | 0xffffff;
        const int quarters = variable(kStrength);
        std::vector<maze::MapPiece> pieces;
        for (int i = 0; i < 5; ++i) {
            const int x = 0x104 + i * 0x2e;  // a row: x in xmm2, y in xmm3 (0x5da6a6, 0x468430)
            pieces.push_back({x, 48, tables().hearts[0], colour});
            if (const maze::Cut over = maze::heartOver(i, quarters, tables().hearts[1]); over[2] != 0) pieces.push_back({x, 48, over, colour});
        }
        drawCells(*hearts_, pieces);
    }
    drawMap(*map_);
    if (!arrow_) return;
    const maze::Cut& cut = tables().sheet[static_cast<size_t>(maze::Tables::kArrow + (variable(maze::kDirection) & 3))];
    arrow_->setSource(static_cast<float>(cut[0]), static_cast<float>(cut[1]), static_cast<float>(cut[2]), static_cast<float>(cut[3]));
    arrow_->setPlace(0x3a5 + x_ * 16, (y_ + 4) * 16);
    arrow_->drawPlain(hasFocus() ? maze::arrowAlpha(static_cast<int>(clock() - arrowFrom_)) : 255);
}

// ---- the player's wishes

int LitbusLb::area() const {
    const Pointers& pointers = engine_.input->pointers;
    return pointers[0].used ? -1 : areas_.under(pointers);  // 0x4ff580
}

bool LitbusLb::longDown() const {
    const Pointers& pointers = engine_.input->pointers;
    return pointers.down() && pointers[0].sincePress.elapsed(engine_.motion.now) >= kRestsMs;
}

bool LitbusLb::newly(Key key) const { return engine_.input->keys.isPressed(bit(key)); }

void LitbusLb::restartArrow(int frames) { arrowFrom_ = clock() + frames; }

// Back to the choice before, or one message back: a question first.
LitbusLb::After LitbusLb::askBack(bool wholeWay) {
    Script& s = script();
    Input& input = *engine_.input;
    Dialog& dialog = engine_.dialog();
    dialog.shadeAtOnce(engine_.style->pageShade);
    if (wholeWay) {
        dialog.reserved4234 = true;
        if ((engine_.style->jumpsTo & 2) != 0 && s.undoIsScenarioStart()) {
            const bool toStart = s.context().undoPending == 0 || s.undo.count < 1;
            dialog.ask(Dialog::kQuestion, dialog.fixedText(toStart ? FixedText::AskToChapterStart : FixedText::AskBackToChapter), -1, 0);
        } else {
            const auto& at = little_busters::kMazeAskJumpBack;
            dialog.ask(Dialog::kQuestion, exeTexts(*engine_.exe, {at[0], at[1], 0}), -1, 0);
        }
    } else {
        const auto& at = little_busters::kMazeAskRewind;
        dialog.ask(Dialog::kQuestion, exeTexts(*engine_.exe, {at[0], at[1], 0}), -1, 0);
    }
    if (input.keys.isPressedAlone(Action::JumpBackward))
        for (int i = 0; i < Pointers::kCount; ++i) input.pointers.use(i);  // 0x4ff1b0(-1)
    const float side = static_cast<float>(engine_.width);
    dialog.slideX = engine_.options->swipeReversed != 0 ? -side : side;
    playSystemSound(2);
    while (dialog.open()) Fiber::yield();
    if (dialog.answer != 1) return After::Loop;
    if (!wholeWay) {
        s.goBack(false);
        return After::Leave;
    }
    if (!s.jumpBack()) return After::Loop;
    engine_.sound->voice(0).stop(0);
    return After::Leave;
}

// A finger that rests goes on walking until it leaves, or slides from ahead to behind and back.
void LitbusLb::holdTouch() {
    const Pointers& pointers = engine_.input->pointers;
    const auto gone = [&] { return (!pointers.down() && !pointers.anyPress()) || pointers.flicksLeft() || pointers.flicksRight(); };
    if (touchForward_ != 0) {
        if (gone()) touchForward_ = 0;
        if (pointers.down() && area() == 3) {
            touchForward_ = 0;
            touchBack_ = 1;
        }
    }
    if (touchBack_ != 0) {
        if (gone()) touchBack_ = 0;
        if (pointers.down() && area() == 0) {
            touchForward_ = 1;
            touchBack_ = 0;
        }
    }
}

// True: a flick turns only once in 15 frames, and it is not over yet.
bool LitbusLb::flickWaits() {
    Pointers& pointers = engine_.input->pointers;
    const bool left = pointers.flicksLeft(), right = pointers.flicksRight();
    if (!left && !right) {
        if (pointers.anyPress() || pointers.tapped()) touched_ = area();
        return false;
    }
    if (way_ < 0) {
        way_ = left ? 1 : 3;
        flickedAt_ = clock();
        pointers.use(0);
        return false;
    }
    if (way_ != 1 && way_ != 3) return false;
    if (clock() - flickedAt_ > kTurnFrames) flickedAt_ = clock() - kTurnFrames;
    return clock() - flickedAt_ < kTurnFrames;
}

void LitbusLb::chooseWay() {
    Input& input = *engine_.input;
    Pointers& pointers = input.pointers;
    const auto toSide = [&](Key key, int touchedArea, int way) {
        if (!input.keys.isHeld(bit(key)) && !(pointers.tapped() && touched_ == touchedArea)) return false;
        if (newly(key)) input.hideCursor();
        way_ = way;
        bumpedForward_ = bumpedBack_ = bumps_ = touchForward_ = touchBack_ = 0;
        touched_ = -1;
        pointers.use(0);
        return true;
    };
    if (toSide(Key::Left, 1, 3) || toSide(Key::Right, 2, 1)) return;
    // Straight on, or back. After a wall only a new press goes on.
    const auto straight = [&](Key key, int touchedArea, int way, int bumped, int& touch) {
        const bool asked = input.keys.isHeld(bit(key)) || (((touchForward_ == 0 && longDown()) || pointers.anyPress()) && area() == touchedArea);
        if (!asked) return false;
        const bool again = bumped == 0 || newly(key) || (pointers.anyPress() && area() == touchedArea) ||
                           (touch == 0 && longDown() && area() == touchedArea && std::fabs(pointers.speedX()) < kStill &&
                            std::fabs(pointers.speedY()) < kStill);
        if (!again) return true;
        if (newly(key)) input.hideCursor();
        way_ = way;
        bumpedBack_ = 0;  // for both ways (exe)
        if (pointers.anyPress()) touch = touch == 0 ? 1 : std::max(touch, 2);
        return true;
    };
    if (straight(Key::Up, 0, 0, bumpedForward_, touchForward_)) return;
    straight(Key::Down, 3, 2, bumpedBack_, touchBack_);
}

void LitbusLb::openLog() {
    const Input& input = *engine_.input;
    if (!input.keys.isPressedAlone(Action::Log) && input.mouse.wheel >= 0 && !input.pointers.flicksDown()) return;
    if (engine_.tasks->anyTask(TaskRule::NoLog) || touchForward_ != 0 || touchBack_ != 0) return;
    playSystemSound(2);
    engine_.messageLog().open(false);
    while (engine_.messageLog().startedWithParents()) Fiber::yield();
}

// ---- one step

void LitbusLb::turn(int by) {
    playSound(kTurn);
    turned_.glide(by < 0 ? -kQuarter : kQuarter, kTurnFrames);
    while (isGliding(turned_)) {
        if (hurried()) turned_.speed = kHurriedTurn;
        Fiber::yield();
    }
    direction_ += by;
    if (direction_ < 0) direction_ = 3;
    if (direction_ > 3) direction_ = 0;
    setVariable(maze::kDirection, direction_);
    turned_.put(0.0f);
    recordOnly(kOwnView);
    lookOn();
}

void LitbusLb::bump(bool back) {
    const Key key = back ? Key::Down : Key::Up;
    int& touch = back ? touchBack_ : touchForward_;
    if (!(engine_.input->pointers.anyPress() && touch < 3) && !newly(key)) return;
    if (newly(key)) engine_.input->hideCursor();
    touch = 3;
    playSound(kBump);
    ++(back ? bumpedBack_ : bumpedForward_);
    ++bumps_;
    const int floor = variable(maze::kFloor);
    if ((floor == 5 && variable(0x166) != 0) || (floor == 8 && variable(0x151) != 0)) return;
    const int voice = maze::bumpVoice(bumps_, floor >= 9);
    if (voice < 0) return;
    SoundChannel::Request request;
    request.id = (floor < 9 ? tables().bumps : tables().bumpsDeep).at(static_cast<size_t>(voice));
    engine_.sound->voice(0).play(request);
}

// While the player still walks to a cell that doesn't stop him, he may say how it goes on from there. True: the next step begins.
bool LitbusLb::takesNext(bool back, int picture) {
    Input& input = *engine_.input;
    const Pointers& pointers = input.pointers;
    const Key key = back ? Key::Down : Key::Up;
    if (newly(key) || (pointers.firstPress() && area() == (back ? 3 : 0))) {
        if (back) {
            setVariable(maze::kSeen + numberAt(x_, y_), 1);
            bumpedBack_ = 0;
        } else {
            enter();
            recordOnly(picture);
            lookOn();
            bumpedForward_ = 0;
        }
        if (newly(key)) input.hideCursor();
        restartArrow(kStepFrames);
        bumps_ = 0;
        return true;
    }
    const bool tappedThere = pointers.tapped() && touched_ == 1;  // the left side in both tests (exe)
    int next = -1;
    if (input.keys.isHeld(bit(Key::Left)) || tappedThere || pointers.flicksRight()) next = 3;
    else if (input.keys.isHeld(bit(Key::Right)) || tappedThere || pointers.flicksLeft()) next = 1;
    if (next < 0) return false;
    if (!back) {
        enter();
        recordOnly(picture);
        lookOn();
    }
    if (newly(next == 3 ? Key::Left : Key::Right)) input.hideCursor();
    nextWay_ = next;
    (back ? bumpedBack_ : bumpedForward_) = 0;
    bumps_ = 0;
    return false;
}

void LitbusLb::walk(bool back) {
    for (Task* task : engine_.tasks->gameTasks())
        if (auto* smoke = dynamic_cast<LitbusBakuha*>(task)) smoke->fadeAway(20);  // 0x5cf730
    const int way = back ? (direction_ + 2) & 3 : direction_;
    restartArrow(kStepFrames);
    int picture = 0;
    for (;;) {
        const int x = x_ + maze::kStepX[static_cast<size_t>(way)], y = y_ + maze::kStepY[static_cast<size_t>(way)];
        picture = pictureAt(x, y, direction_);
        if ((view().stateAt(x_, y_) & 0x80 >> way) != 0 || (view().stateAt(x, y) & 1) == 0) return bump(back);
        playSound(((view().stateAt(x_, y_) | view().stateAt(x, y)) & 2) != 0 ? kStepAtStairs : kStep);
        x_ = x;
        y_ = y;
        atX_.glide(static_cast<float>(x_), kStepFrames);
        atY_.glide(static_cast<float>(y_), kStepFrames);
        bool again = false;
        while (nextWay_ < 0 && isGliding(atX_)) {
            if (hurried()) atX_.speed = atY_.speed = kHurriedStep;
            Fiber::yield();
            const Answer answer = whatIsAt(x_, y_, direction_);
            if (answer == kScene) continue;
            if (answer == kQuiet) stopsFor(answer);
            if ((again = takesNext(back, picture))) break;
        }
        if (!again) break;
    }
    answer_ = whatIsAt(x_, y_, direction_);
    if (answer_ == kNothing) {
        enter();
        recordOnly(picture);
        lookOn();
    } else if (stopsFor(answer_)) {
        step_ = 2;
    }
    (back ? bumpedBack_ : bumpedForward_) = 0;
    bumps_ = 0;
}

LitbusLb::After LitbusLb::stand() {
    Script& s = script();
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    Pointers& pointers = input.pointers;
    const auto rest = [&] {
        if (!pointers.down()) touched_ = -1;
        return After::Loop;
    };
    if (!hasFocus() || s.context().notAtEnd) {  // 0x5d8022
        restartArrow(kTurnFrames);
        return rest();
    }
    if (keys.isPressedAlone(Action::SystemMenu) || (pointers.flicksUp() && !keys.isHeld(~uint64_t{0})) || input.mouse.right.clicked()) {
        if (!engine_.systemMenu().startedWithParents()) engine_.systemMenu().start();
        return After::Loop;
    }
    if (keys.isPressedAlone(Action::QuickSave) && !pointers.down() && !engine_.tasks->anyTask(TaskRule::NoMenus)) {
        engine_.saveDataMan().quickSave();
        keys.use(keys.of(Action::QuickSave));
    }
    if (keys.isPressedAlone(Action::QuickLoad)) {
        if (!engine_.saveLoad().startedWithParents() && !engine_.tasks->anyTask(TaskRule::NoMenus)) {
            const bool there = engine_.saveDataMan().quickLoad() == 1;
            playSystemSound(there ? 2 : 5);
            if (there) engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
        }
        return After::Loop;
    }
    if (touched_ == -1) {
        if (pointers.pressed() && (touched_ = area()) != 0) touched_ = -1;
        if (touched_ == -1 && pointers.down() && (touched_ = area()) >= 0) touched_ = 0;
    }

    const int dragReversed = engine_.options->dragReversed;
    const bool flickBack = pointers.flickOverMessage() && (dragReversed == 0 ? pointers.flickX() < 0.0f : dragReversed == 1 && pointers.flickX() > 0.0f);
    if (!keys.isPressed(bits(Key::PadL1, Key::Z)) && pointers.rewindAmount(false) == 0.0f && !flickBack) {
        if (keys.isPressedAlone(Action::JumpBackward) && s.marks.mayBeSaved != 0 && s.undo.count > 0) return askBack(true);
    } else if (s.history.count > 0 && variable(kNoGoingBack) == 0) {
        return askBack(false);
    }

    holdTouch();
    if (flickWaits()) return After::Loop;
    if (nextWay_ >= 0) way_ = std::exchange(nextWay_, -1);
    chooseWay();
    if (way_ < 0) {
        openLog();
        return rest();
    }
    if (way_ == 3) turn(-1);
    else if (way_ == 1) turn(1);
    else walk(way_ == 2);
    touched_ = way_ = -1;
    restartArrow(kTurnFrames);
    return rest();
}

void LitbusLb::main() {
    begin();
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        script().marks.emptyTexts = 0;  // 0x5d7b11
        script().tellOthers();          // the fades ask at every step, 0x437d52
        readWayOn();
        if (step_ == 0) {
            lookOn();
            beginMusic();
            step_ = 1;
        }
        if (step_ == 1) {
            if (stand() == After::Leave) break;
        } else if (step_ == 2) {
            while (engine_.messageLog().startedWithParents()) Fiber::yield();
            if (answer_ == kQuiet) {
                enterForScene();
                setVariable(0x1f41, kOwnView);
                goOn();
                --step_;
            } else if (answer_ == kScene) {
                engine_.sound->voice(0).stop(0);
                script().pushUndo();
                script().pushHistory();
                enterForScene();
                engine_.images->framesStandStill = false;
                engine_.screen().showPicture(kOwnView, 0);
                Fiber::yield();
                forScene_ = true;
                break;
            }
        }
    }
    leave();
}

void LitbusLb::leave() {
    if (pictureAt(variable(maze::kX), variable(maze::kY), variable(maze::kDirection)) != 0xc6) {
        engine_.screen().forgetOldPicture();
        engine_.screen().keepOldPicture(true, false);
    }
    shown_ = false;
    engine_.images->framesStandStill = false;
    while (engine_.loader->emptying()) Fiber::yield();
    goOn();
    map_ = arrow_ = nullptr;
    answer_ = kNothing;
    if (forScene_) script().startReadingAhead();
    x_ = y_ = -1;
    script().marks.filmRuns = false;
    render_.release();
}

void LitbusLb::onEnd() {
    script().marks.filmRuns = false;
    map_ = arrow_ = frame_ = hearts_ = nullptr;
    answer_ = kNothing;
    x_ = y_ = -1;
    render_.release();
    engine_.images->framesStandStill = false;
}

}  // namespace nyan::luca
