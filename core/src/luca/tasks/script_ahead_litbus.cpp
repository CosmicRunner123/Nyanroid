// The looks ahead of LITBUS_WIN32.exe where they are not the newer engines' (script_ahead.cpp, script_state2.cpp). Its fights and
// small games are commands of the script, not tasks, and end the looks like a task that takes the screen; it remembers neither
// commands nor jumps it has passed. Addresses are LITBUS_WIN32.exe's.

#include <array>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/tasks/little_busters_games.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

bool is(int command, Op op) { return command == static_cast<int>(op); }

// 0x5174a0: what comes behind these is not told by the script.
bool endsLooks(int command) { return is(command, Op::BATTLE) || is(command, Op::PT) || is(command, Op::GM); }

constexpr int kDemoEnd = 998;
constexpr std::array<int, 2> kChoiceSounds = {0x314fb, 0x314fd};  // SelectWin's: it ticks; the time is over

}  // namespace

// 0x517340, asked first by 0x491200. True: the walk ends here, its command read.
bool Script::earlyPassGame(Context& walker, bool forFiles) {
    const int command = walker.command();
    if (is(command, Op::EX)) {
        const OperandReader operands = walker.operands();
        if (walker.operands().i16() == kDemoEnd && engine_.titleMenu().demo) {
            TitleMenu& title = engine_.titleMenu();
            title.queueFiles();
            for (FiberTask* child : title.children()) child->queueFiles();
            return true;
        }
        walker.operands() = operands;
        return false;
    }
    if (is(command, Op::BATTLE)) return !forFiles || commands_.games->battleAhead(walker);  // 0x5173f6
    if (is(command, Op::PT)) {
        std::array<int32_t, 3> values{};
        for (int32_t& value : values) value = walker.value();
        return commands_.games->partyAhead(walker, values[0], values[1], values[2]);
    }
    return false;
}

// 0x5172c0 and what 0x490e80 has beside the newer engines' list: MESSAGE's face. True: it was one of these.
bool Script::earlyAskForCommand(Context& walker) {
    Loader& loader = *engine_.loader;
    OperandReader& in = walker.operands();
    switch (static_cast<Op>(walker.command())) {
        case Op::SELECT:
            for (const int sound : kChoiceSounds) loader.queue(FileKind::Effects, sound);
            return true;
        case Op::KOEP: {
            in.i16();
            const int32_t id = in.i32();
            if (id <= 0) return true;
            const std::optional<FileKind> kind = engine_.files->soundKind(id);
            if (kind && engine_.files->length(*kind, id) > 0) loader.queue(*kind, id);
            return true;
        }
        case Op::MESSAGE: {
            const int32_t voice = in.i16();
            if (walker.voicesToPass != 0 && voice != 0) --walker.voicesToPass;
            walker.readTexts();
            in.messageMarks();
            int32_t face = in.i16();
            if (face < 0) face = walker.read(-face);
            if (face > 0) loader.queue(FileKind::Images, face);
            return true;
        }
        case Op::SCALE: case Op::IMAGEUPDATE: return true;  // 0x4911c0: they tell nothing about files
        default: return false;
    }
}

// 0x490570.
void Script::earlyAskForVoices(const Context& from) {
    Context walker = Context::light(from);
    int voices = 0, silent = 0;
    while (walker.started) {
        walker.fetch();
        if (walker.runOwn() || passChoice(walker, false)) continue;
        const int command = walker.command();
        if (is(command, Op::MESSAGE) || is(command, Op::LOG_BEGIN)) {
            const int32_t voice = walker.operands().i16();
            if (voice != 0) {
                const std::optional<FileKind> kind = engine_.files->soundKind(voice);
                if (kind && engine_.files->length(*kind, voice) > 0) engine_.loader->queue(*kind, voice);
                if (++voices == 2) return;
                silent = 0;
            } else if (is(command, Op::MESSAGE) && ++silent == 10) {
                return;
            }
        }
        if (is(command, Op::SELECT) || (is(command, Op::EX) && walker.operands().i16() == 4)) return;
    }
}

// 0x4c11a0.
void Script::earlyFindNextText(Context& walker, int32_t& number, int32_t& script) {
    while (walker.fetch() != ScriptInstruction::kEnd && walker.read(kVarNoLookAhead) == 0) {
        const int command = walker.command();
        if (is(command, Op::SELECT)) {
            number = walker.textNumber;
            script = walker.scriptNumber();
            if (number == -1) {
                number = mainContext.textNumber;
                script = mainContext.scriptNumber();
            }
            return;
        }
        if (is(command, Op::END)) {
            number = script = -1;
            return;
        }
        if (walker.textPending) {
            number = walker.textNumber;
            script = walker.scriptNumber();
            return;
        }
        if (walker.runOwn()) continue;
        if (endsLooks(command)) return;
        if (is(command, Op::TASK)) {
            if (const Task* const task = askedTask(walker); task && task->stopsLooks) return;
        }
    }
}

// 0x4c1640.
void Script::startReadingAhead(const Context& from, bool forgetRequests) {
    readAheadRestarted = true;  // 0x9c4c80
    if (forgetRequests) engine_.loader->cancel();
    readAhead = from;
    readAhead.notAtEnd = readAhead.started = true;
    readAheadHeld = false;
    readAhead.voicesToPass = mayShorten() ? 0 : 3;
    readAhead.choice.passed = 0;
    readAhead.choice.lastPassed = {-1, -1, -1};
    readAheadIsNew = true;
    rewindRequest = 0;
}

// 0x4c1310: up to the first MESSAGE or LOG_BEGIN, whether it goes on or not.
void Script::earlyFindBlockEnd() {
    look.copyLight(mainContext);
    while (look.fetch() != ScriptInstruction::kEnd && look.read(kVarNoLookAhead) == 0) {
        const int command = look.command();
        const bool noted = look.textPending || is(command, Op::SELECT);
        if (noted) {
            blockEndNumber = look.textNumber;
            blockEndScript = look.scriptNumber();
            if (is(command, Op::SELECT) || is(command, Op::MESSAGE) || is(command, Op::LOG_BEGIN)) return;
        } else {
            if (look.runOwn()) continue;
            if (endsLooks(command)) return;
        }
        if (is(command, Op::TASK)) {
            if (const Task* const task = askedTask(look); task && task->stopsLooks) return;
        }
    }
}

}  // namespace nyan::luca
