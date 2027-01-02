#pragma once

// The scenario (class cScript, Kanon.exe object 0x1414d0f50, vtable 0x14048df50; CARTAGRA.exe 0x14164e9a0): runs the script's
// commands, frame by frame, keeps the states to go back to, jumps forward, and reads ahead for the loader. What the
// commands do is ScriptCommands' business; the marks for skipping, rewinding and the auto mode are RunMarks.
//
// Addresses are Kanon.exe / CARTAGRA.exe where two stand; LUNARiA.exe and AIR.exe where they were looked up. Offsets are those of
// the task's object. private/docs/luca-trace/script.md 13, saves.md 6.6, tasks-state.md.

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/battle_words.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/little_busters_games.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

class Engine;
class Script;

// Where the exes' scripts differ beyond the context (ContextRules), the save's format (SlotFormat), the records (RecordForm: the
// centres of a scale) and the commands' operands (ScriptDialect). Whoever ports a function adds its differences here.
struct ScriptRules {
    // ---- LITBUS_WIN32.exe
    // Its commands (commands_litbus.cpp) and its frame (script_frame_litbus.cpp) take the place of the newer engines'.
    bool early = false;
    // DRAW and WIPE take what was asked for into the records. Not in LITBUS_WIN32.exe 0x5170b0: there MESSAGE, WAIT and
    // CLOSE_WINDOW do it (0x48e4f0).
    bool drawCommits = true;

    // ---- main() (script_loop.cpp). LITBUS_WIN32.exe 0x4ba740 has the older form of three things:
    // Skipping the way from the title into the story ends its sounds, too, and the story waits for the music's end.
    bool skippedStartEndsSounds = true;
    int startFadesMusic = 58;  // frames; 60 there
    // The end asks for a save once for each script (a variable and what the system data knows), and the script counts as
    // played from then on; else every time, and it counts once the pictures are gone.
    bool endAsksByScript = true;
    // Pictures that are plain black already go at once; else a black or white cover comes first, 30 frames long, whatever is there.
    bool endCoversOnlyPictures = true;

    // ---- the frame
    // The end of a jump tells the tasks (slot 59) before the DRAW, not after it. CARTAGRA.exe in 0x14025e6d0; the others don't.
    bool tasksFirstAfterJump = false;
    // The first step of a rebuild waits until every picture of the records is in memory, and it ends the screen's change
    // whenever one runs, not only one that opens. All but Kanon.exe: 0x14025e6d0, LUNARiA.exe 0x1401f68a0, AIR.exe 0x1401ff430.
    bool rebuildWaitsForPictures = false;
    // A start colour of 0 (what the title's entries give) raises no cover, and a skip does not finish the one there is.
    // CARTAGRA.exe alone, 0x14025ccc6 and 0x14025cf3e; it is not seen, for its title has gone black by then.
    bool colour0RaisesNoCover = false;

    // ---- commands
    // The state to save is prepared again at every message with the mark "wait", even if one is ready. CARTAGRA.exe,
    // [0x1417c18c3] == 0, and planetarian_SnowGlobe.exe, [0x141812833] == 0.
    bool preparesStateAgain = false;
    // In a jump MESSAGE prepares that state only while Context::running is off. CARTAGRA.exe and planetarian_SnowGlobe.exe, case 36.
    bool preparesOnlyWhenStopped = false;
    // MESSAGE keeps the prepared state's place in the block (ShownBlock::index of Script::toSave) up to date while an
    // undo step is kept ready. Not CARTAGRA.exe and planetarian_SnowGlobe.exe.
    bool preparedIndexFollows = true;
    // MESSAGE in a jump looks at the next command and puts its own text number back. CARTAGRA.exe and planetarian_SnowGlobe.exe;
    // in the others the message is written down with the number of the next text (exe slip).
    bool jumpKeepsTextNumber = false;
    // MESSAGE with the text a restored state already holds in front of its place empties that place in every language.
    // CARTAGRA.exe alone, up to 0x1401f23ca (0x140038c50); the others leave what is there.
    bool repeatedTextEmptiesPlace = false;
    // LOG_BEGIN drops its voice also while RunMarks::hurrying. All but Kanon.exe: 0x1400ed7f0, LUNARiA.exe 0x140095410, AIR.exe
    // 0x140095d40.
    bool lineDropsVoiceWhenHurrying = false;
    // A MESSAGE passed in a jump leaves this in variable 30020, the typing speed: -1 in CARTAGRA.exe and planetarian_SnowGlobe.exe.
    int32_t typingSpeedAfterJump = 0;
    // TASK: a task that keeps its operands is started once more when the wait is over (+0xbc5). CARTAGRA.exe alone.
    bool startsWaitedTaskAgain = false;
    // Variable 26044: the end writes the system data and asks for no save. CARTAGRA.exe alone, in 0x14025cb60.
    bool mayEndWithSystemData = false;

    // ---- showRecords() (script_state.cpp)
    // The screen's size where a record's picture lies at the right or lower edge (0x7ffd, 0x7ffc): numbers in the code of
    // Kanon.exe 0x140201740, 0x140201920. 1920 and 1080 in LUNARiA.exe 0x1401fea80, 0x1401fec60. CARTAGRA.exe 0x140266cc0,
    // 0x140266eb0 has 1280 and 720, although its screen is larger (exe slip).
    int32_t edgeWidth = 1280, edgeHeight = 720;
    // A move that skipping doesn't cut is looked for in the three slots of the script, each with its own place; else in slot 0
    // alone. CARTAGRA.exe 0x140260ce0.
    bool asksKeptMovesOfAllSlots = false;
    // A picture of this number that is shown stays as it is, like a background. CARTAGRA.exe alone (65005, 0x14026323c on).
    int32_t pictureThatStays = -1;
    // The places of a face that stays are asked for even if it is there already. CARTAGRA.exe, LUNARiA.exe 0x1401f8f90.
    bool facesAskPlaces = false;
    // A layer whose first motion is an endless swing of its scale starts it about the centre of the record; else about the
    // swing's own. CARTAGRA.exe alone.
    bool swingStartsAtRecordsCentre = false;

    // ---- script_state.cpp
    // goBack() for the scene does nothing when it already went back in this frame (the clock's counter is the same). All but
    // Kanon.exe: CARTAGRA.exe 0x140269de0, LUNARiA.exe 0x140201980, AIR.exe 0x14020a3d0.
    bool goesBackOncePerFrame = false;
    // While rewinding at a set speed runs (MessageWin::fastRewindFor), a state put back is not the end of going back either. All
    // but Kanon.exe: CARTAGRA.exe 0x14026bff0, LUNARiA.exe 0x140203890, AIR.exe 0x14020c5b0.
    bool fastRewindGoesOn = false;
    // restore(): a face that is only mirrored otherwise than before is shown anew, too. CARTAGRA.exe alone, 0x14026a720.
    bool restoreLooksAtFlip = false;
    // restore(): so many of the 32 layers have their timed shakes ended: 9 in Kanon.exe (0x140204e60) and CARTAGRA.exe
    // (0x14026b0dd), 10 in LUNARiA.exe (0x140202962) and AIR.exe (0x14020b62b), as many as the pictures have groups in the first
    // and the last two.
    int layersCalmed = 9;
    // The same layers' SHAKELIST ends, too. AIR.exe alone, 0x14020b590 on.
    bool restoreStopsShakeLists = false;

    // Skip mode's key and flick set the mark RunMarks::skipping instead of skipAsked: slot 22 takes that for the key held down, so
    // the text goes as with that. LUNARiA.exe (0x140589157: 0x1401cc356, 0x1401cc3cf, 0x1401f51cd, 0x140211171); it never sets
    // its skipAsked (0x140589156). Commands then run through only while skipKeyHeld, and the menus stay shut as long as the mode runs
    // (0x1401cad70, 0x1401f4ea0, 0x14020ebb0). LITBUS_WIN32.exe (0x8bbf58) has no other mark for it.
    bool skipModeRunsAtOnce = false;

    // showRecords() does its DRAW only while no jump runs. CARTAGRA.exe alone, 0x140266ae5.
    bool showsWithoutDrawInJump = false;

    // ---- script_state2.cpp
    // restore() ends the script's waits for pictures' frames and for time, too (+0x31e0, +0x3208). CARTAGRA.exe alone, 0x14026a720; in
    // the others such a wait goes on after the state was put back.
    bool restoreEndsAllWaits = false;
    // A jump forward begins with both counts of waiting frames (ScriptWaits::frames, pictureFrames) at 0. LUNARiA.exe alone,
    // the end of 0x1402059e0.
    bool jumpEndsWaits = false;
    // The look for the next text stops at a TASK command it has seen before; what it remembers: false: the last such command
    // alone (its task and the script's line); true: for every task the script and the place of its last command, and only
    // commands behind a text count. CARTAGRA.exe 0x14026c9b0 (the tasks' +0xd58, +0xd5c).
    bool looksRememberEachTask = false;

    // ---- script_show2.cpp
    // Finding a state's place again takes the texts of messages by the numbers the state has (ShownBlock::textsRead of them), is
    // done when all are found, and passes messages while a choice is open. All but Kanon.exe: CARTAGRA.exe 0x1401ea6a0,
    // LUNARiA.exe 0x140186180, AIR.exe 0x14018b730. Kanon.exe gathers the texts of the blocks as they come.
    bool findsTextsByNumber = false;
    // The same, with a state that has no text: the first MESSAGE ends the search, and the place stays as it is. LUNARiA.exe
    // and AIR.exe; CARTAGRA.exe tests for it.
    bool noTextEndsSearch = false;

    // ---- commands_flow.cpp
    // While the list of endings runs, SELECT answers with SystemData::chosenBeforeEnd() and shows nothing. CARTAGRA.exe alone,
    // 0x1401f469c.
    bool endingsAnswerChoices = false;
    // FFSTOP 4 that ends a jump marks the jump as ended at an unread text (Script::jumpEndedAtUnread). CARTAGRA.exe and
    // planetarian_SnowGlobe.exe (0x1416abd64).
    bool skipStopMarksUnread = false;
    // FFSTOP waits until the screen's change is over. KOUSAI_TOSHI.exe alone, its case 52.
    bool skipStopWaitsForScreen = false;
    // MESSAGE that waits for the voice before it turns a run mode that is on into RunMarks::kToNextWait. planetarian_SnowGlobe.exe
    // alone, its case 36.
    bool voiceWaitRunsToNextWait = false;
    // The same wait ends with "the next message whole", whatever the text on show does. HarmoniaFHD.exe alone, 0x14018d105 on.
    bool nextWholeEndsVoiceWait = false;
    // While only voiced lines are wanted, a message with a voice ends the run mode and is shown as if it ended its block, without
    // the line breaks it begins with; and a message that ends its block sets the gap between two voices back. All but HarmoniaFHD.exe.
    bool onlyVoicedEndBlocks = true;
    bool blockEndResetsVoiceGap = true;
    // WAIT for so many frames ends RunMarks::kFinish when only the block's end follows the text, as WAIT_COUNT does.
    // HarmoniaFHD.exe alone, its case 72 (0x1401d7400).
    bool waitEndsFinishing = false;
    // LOG_BEGIN takes no notice of the mark "cont": the line begins as any other, and its text goes into the prepared state only
    // behind the first place. KOUSAI_TOSHI.exe alone, its case 43.
    bool logLinesAllBegin = false;
    // VOICE without an id and without a time waits while the fastest rewinding runs or its key is held. CARTAGRA.exe alone.
    bool voiceWaitsForFastRewind = false;
    // LOG_END that waits for rewinding to end, with nothing to go back to: the swipe and the keys for the fastest rewinding are
    // used up. All but Kanon.exe (CARTAGRA.exe case 45 of 0x1401ee3f0).
    bool lineEndUsesRewindInput = false;

    // ---- DRAW: Kanon.exe 0x140198630, CARTAGRA.exe 0x1401f9180, LUNARiA.exe 0x140194610, AIR.exe 0x140199cd0
    // It hands the sepia colours to the screen every time, not only changed ones. CARTAGRA.exe and LUNARiA.exe.
    bool alwaysSetsSepia = false;
    // It takes 30 frames when a picture of group 1 goes and the background stays. Kanon.exe and AIR.exe; a DRAW of so many frames
    // keeps them: 6 in AIR.exe, none (-1) in Kanon.exe.
    bool slowWhenPicturesGo = false;
    int32_t slowExceptFrames = -1;
    // It puts the date on the scene, a picture of its own whose name is in the exe: Kanon.exe on picture 5, 0 by variables 1 and
    // 6001, AIR.exe on picture 6, 0 by variables 70 and 6003.
    // LITBUS_WIN32.exe on picture 4, 0 by variables 1, 6002 and 6003.
    enum class DatePicture { None, Kanon, Air, LittleBusters };
    DatePicture datePicture = DatePicture::None;

    // ---- the commands of pictures and layers (commands_scene.cpp)
    // `task::name.isRunning` says whether that task runs. CARTAGRA.exe in 0x1402031f0; SummerPocketsRB.exe has the text, too.
    bool taskValuesKnowRunning = false;
    // IMAGELOAD leaves the place of the record's second slot as "not given" instead of 0. CARTAGRA.exe: its start (0x140355d30)
    // clears the second of three switches (0x1417c18d9; Kanon.exe 0x141642775) that 0x1401f7730 asks.
    bool loadKeepsSecondPlace = false;
    // IMAGELOAD, IMAGEUPDATE: the record of a picture with this id says "no picture". LUNARiA.exe 0x1402e0aa0 has the id of a picture
    // there, which so is gone when a save is loaded; the others 0 (Kanon.exe's std::function 0x140572878).
    int recordsNoPicture = 0;
    // COLORLEVEL: red, green and blue above 255 count as 255 for the picture, as the amount does in all of them. CARTAGRA.exe
    // alone (0x1401fed60); in the others what is too much of one goes into the next.
    bool levelStopsAtFull = false;
    // The colour COLORLEVEL gives a picture: amount, blue, green, red from the top byte down. Kanon.exe 0x14019e8c0.
    uint32_t levelColour(int amount, int r, int g, int b) const;
    // MOVE_SKIP ends behind its two operands. CARTAGRA.exe; the others run on into ARC's case (Kanon.exe 0x14018f96c).
    bool moveSkipEnds = false;
    // QUAKE: amount and vibration are f32 in the script's pixels and a slot is its last operand. CARTAGRA.exe (0x1401fe410) and
    // planetarian_SnowGlobe.exe.
    bool quakeHasSlot = false;
    // SHAKE without its `now` waits until the screen's change is over. CARTAGRA.exe 0x1401f0291 only asks whether a jump runs and does
    // nothing with the answer.
    bool shakeWaitsForScreen = true;
    // SHAKELIST does nothing at all while Script::maySkipScene(false), and one that begins doesn't vibrate then.
    // AIR.exe alone, its case 65 (0x1400957e0) and 0x1401530c0; the others' lists ask maySkipScene() for the vibration only.
    bool shakeListNotWhenSkipping = false;
    // WIPE has a fifth operand, the width of the mask's soft edge, -1 when left out: case 75 in all but Kanon.exe (Summer Pockets'
    // scripts have it: Data).
    bool wipeHasEdge = false;
    // CUSTOMMOVE: the pictures of this group go on as they are when the next picture comes (Image::asked.updating).
    // Kanon.exe, CARTAGRA.exe, LUNARiA.exe 1; AIR.exe 2 (its case 92).
    int customMoveGroup = 1;
    // CUSTOMMOVE goes by LUNARiA.exe's list (0x1402e4bd0) and its data has 8 bytes.
    bool customMoveList = false;
    // It goes by KOUSAI_TOSHI.exe's (0x140337aa0), its data has 16 bytes, and a picture has two slots for it.
    bool customMoveTwice = false;

    // ---- run_marks.cpp
    // What LITBUS_WIN32.exe does otherwise (0x42eac0, 0x42ec10, 0x42ee90, 0x42ef60, 0x42f070). Skipping goes on over the options
    // menu, the log and while Ctrl means something else; the run modes are for texts alone, so that they
    // neither skip a scene nor count as hurrying; the menu doesn't keep the player from going back; what begins an unread line
    // or a swipe doesn't end skip mode, which is not there yet.
    bool menusStopSkipping = true;
    bool runModesSkipScene = true;
    bool menuStopsGoingBack = true;
    // Ctrl held doesn't let an unread line be skipped while a task (TaskRule::NoSkipping) or variable 26013 forbids skipping:
    // Script::lineRead(). Nor does a held skip key count then: frameStartSecond(). CARTAGRA.exe 0x140267170, 0x14025bff0, AIR.exe
    // 0x1402079c0, 0x1401fce90; Kanon.exe and LUNARiA.exe don't ask.
    bool forbiddenSkipStopsCtrl = false;
    // While skipping at a set speed runs, the commands run through behind a task of the game's own, too (maySkipCommands() with
    // MessageWin::maySkipFastest()). CARTAGRA.exe alone, 0x1400ed390.
    bool setSpeedSkipsBehindTasks = false;
    // The key held for the fastest rewinding begins it as the other rewind keys do (rewindBegins()). CARTAGRA.exe 0x1400ed640
    // and planetarian_SnowGlobe.exe 0x14009b7b0.
    bool fastestKeyBeginsRewind = false;
    // "The next message whole" during a script's wait looks at what follows the text on show: RunMarks::kToNextWait or
    // kPastOneWait unless the block ends. CARTAGRA.exe 0x1400ed880 and planetarian_SnowGlobe.exe 0x14009b9f0.
    bool nextWholeKnowsWaits = false;
    // A line that may not be skipped ends the switched-on fastest skipping as it ends skip mode. CARTAGRA.exe alone, 0x1400ed880.
    bool unreadLineEndsFastestSkip = false;
};
// LOOPERS.exe gets LUNARiA.exe's and SummerPocketsRB.exe CARTAGRA.exe's: guesses, their code can't be read.
ScriptRules scriptRulesFor(LucaGame game);
// HarmoniaFHD.exe's EF_001010: the pictures of a number, the plain one and the one behind it. 0x1402da990
std::pair<int, int> harmoniaPictures(Engine& engine, int number);

// Kanon.exe 0x14015a960, CARTAGRA.exe 0x1401b76c0, LUNARiA.exe 0x140155a70, AIR.exe 0x14015b4e0: a text of the main context's
// script was read. As ReadFlags::isRead(), but -2 stands for the main context's text number and -1, which that is in a script
// that has not reached a text yet, for the text 0.
bool mainTextRead(const ScriptVm& main, int32_t number = -2);

// What the player, the message window and the script have asked for: skipping, rewinding, the auto mode. The menus' keys and
// the text's end go by these marks. Global variables in the exes, set in many places; framework.md 6.7 has who does what.
// The window hidden by the player (0x140593b2c) is ImageWorld::lookingAtCg.
struct RunMarks {
    // 0x140bf6818 / 0x140c3c278: how the texts run by themselves. Set with Script::setRunMode() where the exe calls 0x14008bdc0.
    enum : int32_t {
        kNone = 0,
        kNextWhole = 1,     // the next message is shown whole and ended at once; K: a wait inside the block ends it
        kFinish = 2,        // the text on show is finished
        kUntilMessage = 3,  // until the next message begins: the skip key was let go
        kToNextWait = 4,    // CARTAGRA.exe only: K's 1
        kPastOneWait = 5,   // CARTAGRA.exe only: past one wait, then 4
    };
    int32_t runMode = kNone;

    int32_t autoMode = 0;         // 0x140583b08 / 0x1405c1de4
    bool skipAsked = false;       // 0x140583b15 / 0x1405b1d86: skip mode is asked for
    // 0x140583b16 / 0x1405b1dac: skip mode runs, the window has taken it over (LUNARiA.exe 0x140589157: at once)
    bool skipping = false;
    bool fastestSkip = false;     // - / 0x1405b1d85 (U 0x140589154, A 0x14057d594): skip mode at a set speed. Kanon.exe has none
    bool skipsAll = false;        // 0x140583b14 / 0x1405b1d87: even where skipping is not allowed. Only ever cleared in Kanon.exe
    bool alwaysSkips = false;     // 0x140583b17 / 0x1405b1dad: the same
    int32_t rewindMode = 0;       // 0x140593b50 / 0x1405c1ddc: 1 asked for, 2 it runs
    // - / 0x1405c1db0 (U 0x140599164, A 0x14058d5a4): 1 asked for, 2 it runs, as rewindMode. Kanon.exe has none: 0.
    int32_t fastestRewind = 0;
    bool skipKeyHeld = false;     // 0x140593b40 / 0x1405b1dae
    int32_t swipe = 0;            // 0x140593b34 / 0x1405c1dc0: 1 first step of skipping, 2 going on; -1, -2 rewinding
    int32_t swipeStep = 0;        // 0x140593b30 / 0x1405c1dc4: one step per frame
    float skipSwipe = 0.0f;       // 0x140f5e7f8 / 0x140fe0318: how far, 0 to 1, in this frame
    float rewindSwipe = 0.0f;     // 0x140f60298 / 0x140fe0918

    int32_t finishText = 0;       // 0x140583b10 / 0x1405c1dec: a step of a swipe or of a fast mode: the text ends at once
    int32_t goOnAnswer = 0;       // 0x140593b38 / 0x1405c1dc8: 1 a WAIT that the player may end runs, 2 he has ended it
    int32_t emptyTexts = 0;       // 0x140593b3c / 0x1405c1dcc: pass over empty texts up to the next message; 2 = seen at the sign
    int32_t scopeSkipped = 0;     // 0x140593b24 / 0x1405c1db4: 1 the player skips a SKIP_SCOPE, 2 it began while a run mode was on
    int32_t windowBusy = 0;       // 0x140593b48 / 0x1405c1dd8: a message is being built: auto mode and swipes wait; -1
    // 0x140593b43 / 0x1405c1dd4 (U 0x140599183, A 0x14058d5cc): a film or an end roll has the screen: the message window behind
    // it takes no input and draws nothing.
    bool filmRuns = false;
    bool holdsReadingAhead = false;  // LITBUS_WIN32.exe 0x8bbf75 (Kanon.exe 0x140593b4c, which nothing writes there): no files for later

    // Worked out once a frame by Script::updateRunMarks().
    bool lineMayBeSkipped = false;  // 0x140583aaf / 0x1405b1d84: it was read before, or the options allow it
    bool hurrying = false;          // 0x141044118 / 0x1410f7d38 (U 0x141097818, A 0x14109bed8): Script::hurries(), for the sound thread, too
    bool canGoBack = false;         // 0x140bd23a8 / 0x140c3a07a

    // 0x140507e0c / 0x140585a3c: a save may be made at this place.
    int32_t mayBeSaved = 1;

    // What Script::stopSkipping() clears. The auto mode stays, and so do swipeStep, scopeSkipped and windowBusy.
    void stop();
    // The choices begin (SelectWin's slot 14): only the modes end. (Kanon.exe has no fastest ones.)
    void choicesBegin(bool keepsFastestSkip);
};

// A ring of states: the history (one per message) and the undo steps (one before each choice). In the exe one block of slots of
// the same size; here the states as they are.
struct StateRing {
    explicit StateRing(int size) : slots(static_cast<size_t>(size)) {}

    std::vector<SavedState> slots;
    int place = 0;  // the newest
    int count = 0;

    int size() const { return static_cast<int>(slots.size()); }
    SavedState& newest() { return slots[static_cast<size_t>(place)]; }
    // The one `back` steps before the newest.
    SavedState& before(int back) { return slots[static_cast<size_t>((place - back % size() + size()) % size())]; }
    // Room for one more; the oldest goes when it is full.
    SavedState& push() {
        place = place + 1 < size() ? place + 1 : 0;
        count = count + 1 < size() ? count + 1 : size();
        return newest();
    }
    // Forgets the newest (its bytes stay where they are).
    void drop() {
        if (count == 0) return;
        place = place > 0 ? place - 1 : size() - 1;
        --count;
    }
    void clear() { count = 0; }
};

// What the engine does for the script machine: every command it has no code for, and the values behind variables 24001 to
// 26000. Made before the machine and the tasks, it looks for them only when it is called.
//
// A command's operands wait in context.operands(). To wait it calls context.repeat() or clears running and notAtEnd; see script.md
// 13.5. Functions with parameters are those that other parts call, too; they get what the script says, in the script's pixels.
// A task of the game that stands for a film (class cMovieTask, CARTAGRA.exe): MOVIE with one of its names starts it instead.
class FilmTask {
public:
    virtual ~FilmTask() = default;
    // Notes the name (+0xdf8) and the picture that is shown afterwards (+0xe20; 0 = black, kBlackPicture) and starts the task,
    // unless Script::runsQuietly(). Kanon.exe 0x14008c190.
    virtual void playFilm(const std::string& name, int32_t picture) = 0;
    // The player has ended it: +0xe24, CARTAGRA.exe +0xd9c | Movies.
    virtual bool filmStopped() const { return false; }
    // The files the film will need, for the walk ahead (Script::askForCommand). Slot 84 of LUNARiA.exe's cEndRoll (0x140358e70),
    // the only one that names any; empty in AIR.exe (84) and CARTAGRA.exe (85), and Kanon.exe has no such task.
    virtual void listFilmFiles(FileList& /*files*/, const std::string& /*name*/) {}
};

class ScriptCommands : public ScriptHost {
public:
    explicit ScriptCommands(Engine& engine);
    ~ScriptCommands() override;

    // ==== commands_flow.cpp ==============================================================================================

    // The rest of 0x14018de40 / 0x1401ee3f0 (U 0x140189c80, A 0x14018f3b0): the game's own commands first, then the switch over 26
    // to 134. Every command but SE clears SoundRecords::picked.
    void command(ScriptVm& vm) override;
    bool commandAnywhere(ScriptVm& vm) override;  // commands_litbus.cpp
    // 0x14018b810 / 0x1401ec030, cases 24, 25 and 28; the start of 0x14018de40 for the END in a jump.
    void jumpPoint(ScriptVm& vm) override;
    bool atEnd(ScriptVm& vm) override;
    void scriptForTask(ScriptVm& vm, const std::string& task, int action, const std::u16string& script) override;
    void print(ScriptVm& vm, const std::u16string& text) override;
    void dialog(ScriptVm& vm, int kind, const std::u16string& text) override;
    void log(const std::string& line) override;
    void textLeft(ScriptVm& vm) override;      // 0x140189ec0 / 0x1401ea620
    void scriptBegins(ScriptVm& vm) override;  // in 0x14019ee50 / 0x1401ff290
    void readFlagsReset() override;
    bool runningThrough() override;            // 0x140095c60 / 0x1400edd80
    bool jumping() override;
    // 0x1402f4090 / 0x140357a70 (U 0x1402df970, A 0x1402f3dd0), by GameValueRules.
    int32_t gameValue(ScriptVm& vm, int32_t number) override;
    void setGameValue(ScriptVm& vm, int32_t number, int32_t value) override;
    void taskValuesReset(ScriptVm& vm) override;
    std::optional<int32_t> call(ScriptVm& vm, std::u16string_view name, const std::vector<int32_t>& arguments) override;
    std::optional<int32_t> taskValue(ScriptVm& vm, std::u16string_view task) override;

    // The game's own commands: 0x1402f8800 / 0x14035bcd0 (U 0x1402e4b40, A 0x1402f7520 with HAIKEI_SET). False: it is none.
    bool ownCommand(Context& c);
    bool harmoniaCommand(Context& c);  // HarmoniaFHD.exe 0x1402d9ad0

    // The commands, by their number in the script (script.md 13.10; sound.md for the sounds). Cases of the big switch.
    void startupBegins(Context& c);        // 26
    void startupEnds(Context& c);          // 27; 0x1402f60b0
    void message(Context& c);              // 36
    void messageClear(Context& c);         // 37
    void messageWait(Context& c);          // 38
    void messageMarkRead(Context& c);      // 39 MESSAGE_AR_SET
    void select(Context& c);               // 40
    void closeWindow(Context& c);          // 41
    void fadeWindow(Context& c);           // 42
    void logBegin(Context& c);             // 43
    void logBreak(Context& c);             // 44
    void logEnd(Context& c);               // 45
    void voice(Context& c);                // 46
    void voiceStop(Context& c);            // 47
    void waitCount(Context& c);            // 48
    void waitTime(Context& c);             // 49
    void waitTextFeed(Context& c);         // 50
    void counterWait(Context& c);          // 51
    void skipStop(Context& c);             // 52 FFSTOP
    void sound(Context& c);                // 107 to 118 and 127 to 129: ScriptSounds does them, with prepareSounds()
    void movie(Context& c);                // 119; 0x1402d2230 / 0x1403354d0
    void setCgFlag(Context& c);            // 120; 0x14015a810 / 0x1401b7560
    void ex(Context& c);                   // 121
    void trophy(Context& c);               // 122
    void setMusicFlag(Context& c);         // 123; 0x14015aa20 / 0x1401b77e0
    void task(Context& c);                 // 124
    void charVolume(Context& c);           // 130
    void sceneReplayEnd(Context& c);       // 131
    void saveThumbnail(Context& c);        // 132
    void prefetchTexture(Context& c);      // 133
    void closePreloadedFile(Context& c);   // 134
    void clearUndoInfo(Context& c);        // 135, CARTAGRA.exe alone

    // The part of a text's end that MESSAGE, SELECT, LOG_BEGIN and their tasks share is Context::endBlock().
    // The tasks that take a film's place, by the films' names; they enter themselves in their INIT (CARTAGRA.exe 0x1403c80f0).
    // Kanon.exe 0x140f637e0, CARTAGRA.exe 0x140fff390. Empty but in CARTAGRA.exe.
    std::vector<std::pair<std::string, FilmTask*>> filmTasks;
    FilmTask* filmTask(const std::string& name) const;  // 0x140079100
    // CARTAGRA.exe at a script's end: the item the player took at this choice (or the last one) is kept in the system data.
    void noteLastChoice(std::optional<int32_t> choice);
    void endJumpHere(Context& c);     // in 24 and 25, 0x14018d84c
    void ownCounterSet(Context& c);   // LOOPERS.exe's COUNTER_SET and COUNTER_WAIT
    void ownCounterWait(Context& c);
    // The character volumes in use go back into their set and another set's become them. In 0x14018de40 (130), 0x14019ee50 and
    // 0x140186480 | wanted by SavedState::read (StateWorld::volumeSetChanges).
    void changeVolumeSet(int32_t from, int32_t to);
    // What ScriptSounds asks about skipping and jumping, for this moment. In every sound command of the big switch.
    void prepareSounds(Context& c);

    // ==== commands_scene.cpp (screen.md 14, the operands in screen-commands.md) ==========================================
    // What is kept in the context's records, and what the Screen gets while no jump runs and Context::recordsOnly is off. `group`:
    // below 0 a layer, else ten pictures each: see ScreenRules::groups for the faces' and the extra pictures'.

    // A command of 53 to 106 with its operands. False: it is none of them.
    bool sceneCommand(Context& c);

    static constexpr int kNotGivenPlace = -32768;  // x, y of IMAGELOAD

    void initPictures(Context& c, int group, int index);  // 53; 0x140197f60 / 0x1401f8ba0. group kUnset: everything
    void stopMoves(Context& c, int group, int index, int kind);  // 54; 0x14019a930 / 0x1401fb010
    // 55; 0x140196b50 / 0x1401f7730. False: the picture's file is not there yet.
    bool loadPicture(Context& c, int group, int index, int picture, int layer, int flip, float x, float y, int order, bool keepPlace);
    // 56; 0x140197a20 / 0x1401f8600. NaN and kUnset: as it is.
    bool updatePicture(Context& c, int group, int index, int picture, int layer, int flip, float x, float y, int order,
                       bool onlyIfShown);
    void arc(Context& c, int group, int index, int frames, int from, int to, float radiusX, float radiusY, int mode);  // 57; 0x140199c80 / 0x1401fa3c0
    void move(Context& c, int group, int index, int slot, int kind, int frames, float x, float y, int delay, bool atOnce = false);  // 58; 0x140199590 / 0x1401f9ce0
    void finishMove(Context& c, int group, int index);  // 59 MOVE_SKIP; in the switch
    void rotate(Context& c, int group, int index, int frames, int x, int y, int z);  // 60; 0x14019aae0 / 0x1401fb190
    void pend(Context& c, int group, int index, int frames, int count, int x, int y, int z, int keep);  // 61; 0x14019ae40 / 0x1401fb4f0
    void fade(Context& c, int group, int index, int alpha, int frames, int keep, int turns, int delay, int drop, int easing);  // 62; 0x1401984e0 / 0x1401f9030
    void scale(Context& c, int group, int index, int frames, float x, float y, int thereAndBack, int mode, int centreX,
               int centreY, int delay, int easing, int live, int centreMode);  // 63; 0x140198f10 / 0x1401f9690
    // 64; 0x14019a3a0 / 0x1401faaf0. now: during a transition, too; last: the next command isn't a SHAKE of the same picture.
    void shake(Context& c, int group, int index, int length, int swings, int x, int y, int now, float vibration, int wave,
               int delay, bool last, int slot);
    void shakeList(Context& c, int group, int index, bool forEver, int list, int vibration);  // 65; 0x14019a840 / 0x1401faf20
    void base(Context& c, int group, int index, int x, int y);  // 66; 0x14019cd10 / 0x1401fd140
    void moveForEver(Context& c, int group, int index, int frames, float x, float y, int delay);  // 67 MCMOVE; 0x14019af10 / 0x1401fb5c0
    void arcForEver(Context& c, int group, int index, int frames, int from, int to, float radiusX, float radiusY, int pause);  // 68 MCARC; 0x14019b2f0 / 0x1401fb990
    void rotateForEver(Context& c, int group, int index, int frames);  // 69 MCROT; 0x14019b500 / 0x1401fbba0
    void shakeForEver(Context& c, int group, int index, int length, int swings, int x, int y, int pause, float vibration,
                      int wave);  // 70 MCSHAKE; 0x14019a590 / 0x1401fac70
    void fadeForEver(Context& c, int group, int index, int frames, int from, int to, int pause, int flag);  // 71 MCFADE; 0x14019bb40 / 0x1401fc1f0
    void wait(Context& c);          // 72; in the switch
    void waitSkippable(Context& c);  // 73 WAIT_BSKIP
    void draw(Context& c);          // 74, with its operands
    void wipe(Context& c);          // 75
    // Commits the records and starts the change of the picture; mask below 0: DRAW, else WIPE. 0x140198630 / 0x1401f9180
    // (U 0x140194610, A 0x140199cd0). DRAW as other parts call it: draw(c, 0, 0, -1, -1, -1, -1, false).
    void draw(Context& c, int frames, int param, int kind, int a, int b, int mask, bool goOn);
    void scissor(Context& c, int group, int index, int x, int y, int width, int height, int frames);  // 79; 0x14019c050 / 0x1401fc720
    void delay(Context& c, int group, int index, int frames);  // 80; 0x14019b900 / 0x1401fbfa0
    void raster(Context& c, int group, int index, int on, int amplitude, int length, int period);  // 81; 0x14019b9a0 / 0x1401fc050
    void tone(Context& c, int group, int index, float r, float g, float b);  // 82; 0x14019bf70 / 0x1401fc630
    // 83 SCALECOSSIN; for ever, or up to a limit (a layer, live only): 0x14019cf60, 0x14019d0a0 / 0x1401fd330, 0x1401fd480. periods:
    // y in the low 8 bits, x above; a, b, d, e: scales in hundredths.
    void swing(Context& c, int group, int index, int periods, int a, int b, int d, int e, int sine);
    void swingLimited(Context& c, int group, int index, int limit, int periods, int a, int b, int d, int e, int sine);
    void blendMode(Context& c, int group, int index, int mode);  // 84; 0x14019d140 / 0x1401fd540
    void layerSize(Context& c, int group, int index, int width, int height);  // 85; 0x14019cdc0 / 0x1401fd1f0
    void spline(Context& c, int group, int index, int forEver, int path);  // 86; 0x14019bd80 / 0x1401fc440
    void display(Context& c, int group, int index, bool on);  // 87; 0x14019d1a0 / 0x1401fd5a0
    void mask(Context& c, int group, int index, int maskGroup, int kind);  // 88; 0x14019d980 / 0x1401fddc0
    void sepia(Context& c, int group, int index, int level);  // 90; 0x14019da40 / 0x1401fde80
    // 92; 0x1402f8890 / 0x14035bd60 (U 0x1402e4bd0, A 0x1402f78c0). rebuilding: Script::showRecords() asks, not the script.
    void customMove(Context& c, int group, int index, int id, int64_t data, bool reset, bool rebuilding, int slot, std::array<int32_t, 3> more = {});
    void swapPictures(Context& c, int group1, int index1, int group2, int index2);  // 93; in the switch
    void saturation(Context& c, int group, int index, float level);  // 96; 0x14019e510 / 0x1401fe9a0
    void contrast(Context& c, int group, int index, float level);  // 97; 0x14019e5e0 / 0x1401fea70
    void priority(Context& c, int group, int index, int order);  // 98; 0x14019e6b0 / 0x1401feb40
    void source(Context& c, int group, int index, float x, float y, float width, float height);  // 99 UVWH; 0x14019e710 / 0x1401feba0
    void followsScroll(Context& c, int group, int index, bool on);  // 100 EVSCROLL; 0x14019e840 / 0x1401fece0
    void colourLevel(Context& c, int group, int index, int amount, int r, int g, int b);  // 101; 0x14019e8c0 / 0x1401fed60
    void negative(Context& c, int group, int index, int on);  // 102; 0x14019e9a0 / 0x1401fee50
    void toneCurve(Context& c, int group, int index, int number);  // 103; 0x14019eaa0 / 0x1401fef50
    void quake(Context& c, int group, int index, int type, int frames, float amount, int direction, int runs, int fadeRuns,
               float vibration, int slot);  // 106; 0x14019dff0 / 0x1401fe410

    void secondPlace(Context& c, int group, int index, int x, int y);  // MOVE2 of LITBUS_WIN32.exe, 0x48e8a0
    // What the commands above are in LITBUS_WIN32.exe (ScreenRules::early): commands_scene_litbus.cpp.
    struct EarlyScene;

    const ScriptRules& rules() const { return rules_; }

    // ==== commands_litbus.cpp: what LITBUS_WIN32.exe alone has ===========================================================

    // Its games. Whoever has a real one puts it here before the first frame.
    std::unique_ptr<LittleBustersGames> games;
    BattleWords battleWords;  // BTFUNC 0 and 1; the page Status has them read when the engine starts

private:
    // The whole of its switch, for command() (ScriptRules::earlyCommands), and its parts.
    void earlyCommand(Context& c);
    bool earlySceneCommand(Context& c);
    bool earlyGameCommand(Context& c);
    void earlyBackground(Context& c);
    void earlyDraw(Context& c);
    void earlyWait(Context& c);
    void earlyMessage(Context& c);
    void earlySelect(Context& c);
    void endJumpAtChoice(Context& c);
    void earlyCloseWindow(Context& c);
    void earlyLog(Context& c);
    void earlyLogEnd(Context& c);
    void earlyVoice(Context& c);
    void earlySkipStop(Context& c);
    void earlySound(Context& c);
    void earlyEffect(Context& c);
    void earlyStopEffect(int channel, int32_t frames);
    void earlyMovie(Context& c);

    Script& script() const;
    std::optional<int32_t> mazeCell(ScriptVm& vm);
    // MESSAGE's parts, see commands_flow.cpp.
    bool messageMayBegin(Context& c, const ShownText& text, int32_t& voice, int32_t& sounding);
    void messageBegins(Context& c, ShownText& text, const MessageMarks& before, int32_t voice, int32_t sounding);
    void messageInJump(Context& c, const ShownText& text, int32_t voice);
    bool preparesState(const Context& c) const;
    void padRumble(float strength, int frames, int loops, int pause, int delay);  // VIB_PLAY's 0x140286cb0
    void padRumbleStop();                                              // 0x140286dc0

    Engine& engine_;
    ScriptRules rules_;
    int perGroup() const;  // pictures in a group
    std::set<int> unreadMoves_;  // those that were logged: customMove()

    // TEXTURE_PREFETCH's list, 0x1410b5ac0; empty between two such commands.
    struct Prefetched {
        int picture = 0;
        TextureRef texture;
        bool done = false;
    };
    std::vector<Prefetched> prefetched_;
};

class Script : public Task {
public:
    // The machine's host has to be `commands`. Kanon.exe 0x1401f5e80, CARTAGRA.exe 0x14025aa00.
    Script(Engine& engine, ScriptCommands& commands);
    ~Script() override;

    ScriptCommands& commands() const { return commands_; }
    const ScriptRules& rules() const { return commands_.rules(); }

    // ---- the contexts
    Context mainContext;    // +0xe68 / +0xde0: the scenario's own
    Context readAhead;      // +0x3408 / +0x32e8: runs ahead of it and asks for files
    Context beforeRestore;  // +0x59a8 / +0x57f0: the main one before the last state was put back
    Context look;           // +0x7f48 / +0x7cf8 (0x1414d8e98): for every other look ahead, and for reading a state
    Context toSave;         // +0xa500 / +0xa218: what the next save and history entry hold, with stateReady
    Context pendingState;   // +0xcaa0 / +0xc720: the context of the undo step that is kept ready
    Context beforeJump;     // +0xf0d8 / +0xecc0: the main one when a jump began

    RunMarks marks;
    Timer sinceInput;       // 0x140f396a0: for the auto mode that begins by itself

    // ==== script_frame.cpp ===============================================================================================

    void beforeFibers() override;      // slot 1, 0x1401f9560 / 0x14025e590: frame(), unless a jump runs
    void afterFibers() override;       // slot 15, 0x1401f9600 / 0x14025e630: frame(), if one does
    void afterFibersAll() override;
    void frameStartSecond() override;  // slot 22, 0x1401f70a0 / 0x14025bff0: the skip key
    // One frame of the script: jumps, rebuilds, waits, then its commands. 0x1401f96a0 / 0x14025e6d0 (U 0x1401f68a0, A 0x1401ff430).
    void frame();
    // Commands until one stops the script. 0x1401fb4b0 / 0x140260420.
    void runCommands();
    // The body of the fiber they run in: 0x14020a510 / 0x140270160.
    void commandFiber();
    // A dialog is open that stops the script (its kind isn't 5 or 7). 0x1401f5d00.
    bool dialogStops();
    // The end of a jump, state by state (the first part of frame()). True: the frame goes on.
    bool endJump();

    // ==== script_frame_litbus.cpp: the same for LITBUS_WIN32.exe (ScriptRules::early) =====================================

    void earlyFrame();             // 0x4bb800
    void earlyRunCommands();       // 0x4bc4d0
    bool earlyEndJump();           // in 0x4bb800
    void earlyFrameStartSecond();  // slot 17, 0x4ba180

    // script_ahead_litbus.cpp
    bool earlyPassGame(Context& walker, bool forFiles);  // 0x517340
    bool earlyAskForCommand(Context& walker);            // 0x5172c0 and in 0x490e80
    void earlyAskForVoices(const Context& from);         // 0x490570
    void earlyFindNextText(Context& walker, int32_t& number, int32_t& script);  // 0x4c11a0
    void earlyFindBlockEnd();                            // 0x4c1310

    // ==== script_loop.cpp ================================================================================================

    void init() override;            // slot 11, 0x1401f60c0 / 0x14025ac70: ScriptMachine::boot(), the variables' first values
    void main() override;            // slot 12, 0x1401f7c00 / 0x14025cb60 (U 0x1401f4ea0, A 0x1401fd9d0): one scenario after the other
    void afterAllInits() override;   // slot 13, 0x1401f6f10 / 0x14025be60
    void onStart() override;         // slot 14, 0x1401f79d0 / 0x14025c940
    void afterSceneAll() override;   // slot 24, 0x1401fb960 / 0x140260830: reads ahead
    void onEnd() override;           // slot 25, 0x1401f9410 / 0x14025e490

    // Begins script `number` at `place`; -1: with the state that was read from a save. fromBeginning: nothing stays of the last
    // scene; else only the music's record is reset. 0x1401f7410 / 0x14025c2e0.
    void startAt(int number, int place, bool fromBeginning);
    // For the tools: told of every command the scenario is about to run. Not in the exes.
    std::function<void(const Context&)> watched;
    // The script goes on after a choice or a task that filled the screen. 0x140201b00 / 0x140267090.
    void goOn();

    // Reading ahead for the loader starts again at the script's place. 0x1402083e0 / 0x14026dcd0.
    void startReadingAhead();
    // The same; forgetRequests: what was asked for is no longer wanted. 0x140208460 / 0x14026dd60.
    void startReadingAhead(bool forgetRequests);
    void startReadingAhead(const Context& from, bool forgetRequests);  // from another place: LITBUS_WIN32.exe 0x4c1640
    void readAheadAnew();       // from the script's place, after a choice
    void readAheadSome();       // 1.5 ms of it. 0x1402084e0, 0x140208570 / 0x14026ddf0, 0x14026de80
    void readHistoryAhead();    // the pictures and music of the messages before this one. 0x140206ac0 / 0x14026c1b0
    void mayReadHistoryAhead(bool always);  // 0x140206a90 / 0x14026c180
    // What one command will need is asked for. False: the walk stops here. 0x1401a1380 / 0x1402026d0.
    bool askForCommand(Context& walker);
    // A choice is taken as the player did the last time. 0x1401a2560 / 0x140202fa0.
    // forFiles: the walk asks for files (LITBUS_WIN32.exe alone makes a difference).
    bool passChoice(Context& walker, bool forFiles = true);
    // The voices of the next messages. 0x14019eb00 / 0x1401fefc0.
    void askForVoices(const Context& from);

    // Which text comes next, from where `walker` stands. 0x1402072a0 / 0x14026c9b0.
    void findNextText(Context& walker, int32_t& number, int32_t& script);
    void findNextText();  // from the main context, into nextNumber and nextScript. 0x140207250 / 0x14026c960
    // The text with which the message block on show ends: blockEndNumber, blockEndScript. 0x1402079f0 / 0x14026d1e0.
    void findBlockEnd();
    bool lineRead();   // it may be skipped: 0x140201bd0 / 0x140267170
    bool blockRead();  // the question of a jump: 0x140201c20 / 0x140267200
    // "Next choice" would stop at once: a choice comes before anything a jump passes. 0x1402081c0 / 0x14026dab0.
    bool choiceComesFirst();
    bool movieComesNext();  // 0x1401dde30 / 0x140242ea0

    // `_select_count` of SCRIPT.PAK, read by init(): for a group's number the place of its first count among all counts (0xff: the
    // file doesn't name it), 0x140b9def0, and how many counts there are, 0x140b9dee4. No game has the file.
    std::vector<uint8_t> choiceGroupPlaces;
    int32_t choiceGroups = 0;

    // ==== script_state.cpp ===============================================================================================

    // Finds the place of a state again, by its text number, in a script that may have changed. onlyIfChanged: nothing is done
    // when the script is still the same. False: the script is not in memory yet. 0x140189fc0 / 0x1401ea6a0.
    bool findPlace(Context& c, const Context* before = nullptr, bool onlyIfChanged = false);

    // The state a save made now would hold: a copy of the context, and what the tasks keep. 0x140201d00 / 0x140267440.
    void prepareState();                 // (U 0x1401ff040, A 0x140207b30)
    void dropPreparedState() {           // 0x140202ad0 / 0x140268230 (U 0x1401ffe10, A 0x140208850)
        tasksToSave.clear();
        stateReady = false;
    }
    void pushHistory();                  // 0x140202af0 / 0x140268250 (U 0x1401ffe30, A 0x140208870)
    void writeHistory(SaveWriter& out);  // 0x140203460 / 0x140268bf0 (U 0x1402007d0, A 0x140209210)
    void readHistory(SaveReader& in);    // 0x140203680 / 0x140268e10 (U 0x1402009f0, A 0x140209430)
    // The state of this place is kept ready for the next undo step. 0x140203ea0 / 0x140269620.
    void keepUndoState();
    void pushUndo();                     // 0x140203f90 / 0x140269710
    void writeUndo(SaveWriter& out);     // 0x140204150 / 0x140269920 (U 0x1402014c0, A 0x140209f10)
    void readUndo(SaveReader& in);       // 0x1402043d0 / 0x140269bb0 (U 0x140201740, A 0x14020a1a0)
    // One message back. stateOnly: the context alone. False: there was none. 0x140204610 / 0x140269de0.
    bool goBack(bool stateOnly);
    void goBackFromLog(int entries);     // 0x140204900 / 0x14026a120
    // The last of `count` history entries that are taken off, nullptr = there was none; undo steps go with them. The pointer is
    // good until the next push. 0x140204c90 / 0x14026a530.
    SavedState* takeHistory(int count);
    // Puts a state back: sounds, tasks, and what of the screen has to be made again. 0x140204e60 / 0x14026a720.
    void restore(const SavedState& state, bool findItsPlace);
    void restoreUndo(int steps = 1);     // 0x140205f40 / 0x14026b6d0; more than one: LUNARiA.exe 0x140202fa0 alone
    void dropUndo();                     // the newest, if saving is allowed here: 0x140206250
    bool undoIsScenarioStart();          // 0x1402062a0 / 0x14026b970
    bool mayJumpBack();                  // "previous choice": 0x1402063e0 / 0x14026bad0
    bool undoWaitsForJumpPoint();        // 0x140206540 / 0x14026bc40
    void undoBecomesPending();           // 0x1402066d0 / 0x14026bde0
    void endRestore();                   // 0x1402068c0 / 0x14026bff0
    void endJumpBack();                  // 0x140207130 / 0x14026c820
    // Entry i of the history, 0 = the oldest; the one behind the newest is the main context, if it runs (else false).
    // 0x140207170 / 0x14026c860.
    bool readHistoryEntry(Context& into, int i);
    int historyCount() const { return history.count + 1; }  // with the main context: 0x140207240 / 0x14026c950
    bool anyUndo() const { return undo.count > 0; }     // 0x140201cf0 / 0x1402672d0
    // CARTAGRA.exe 0x1402672e0: walks the whole history. In Kanon.exe a part of 0x140095770.
    bool somethingToGoBackTo();
    // Jumps forward over so many choices (or what variable 30003 says). 0x1402089d0 / 0x14026e2e0.
    void earlyCompare(const Context& old, bool musicDiffers);  // the second half of restore() in LITBUS_WIN32.exe, 0x4c02c0
    void startJump(int count);
    bool jumpBack();                     // to the last choice. 0x140208cb0 / 0x14026e5c0
    // Makes the screen from the main context's records: everything, or the faces alone. False: a file is not there yet.
    // 0x1401fbe30 / 0x140260ce0 (U 0x1401f8f90, A 0x140201bb0), with 0x140201650, 0x140201740, 0x140201920 / 0x140266b80,
    // 0x140266cc0, 0x140266eb0.
    bool showRecords(bool everything);
    bool showEarlyRecords();  // LITBUS_WIN32.exe 0x4bc830: script_show_litbus.cpp
    // showRecords in two files. script_state.cpp has showRecords itself: it asks for the files, puts the layers back (to
    // 0x1401fd4a0), drops the pictures that show something else, and of each picture does what comes before its scale: the
    // question "does it already do what the record says", the picture, the layer, the positions, the size, the order and the
    // alpha (0x1401fd4a8 to 0x1401fe838). Then it calls, in this order, the three of script_show2.cpp:
    //   showPictureRest(g, i)  0x1401fe838 to 0x1401ffa5a: one picture with a known id from the test in front of the scale on
    //                          (centre mode, scale, motions 5 and 6 ... the 'scrolls' mark); it finds everything in the
    //                          picture and its record, no local value of the first part is needed
    //   showMotions(everything) 0x1401ffac0 to 0x200c..: the third loop over the pictures (groups 0..8, or the last alone)
    //   showLayerMotions()     the layers once more, the apply of every layer with something asked, the DRAW of 0 frames;
    //                          only called with 'everything'
    // The steps of the first part, in the exe's order (all inside 0x1401fbe30).
    bool askForRecordFiles(int group);
    void showLayerRecord(int index);
    void dropOtherPicture(int group, int index);
    void showPictureRecord(int group, int index);
    void decidePictureStays(int group, int index);
    bool alphaGoesToRecord(int group, int index);
    void showPictureRest(int group, int index);
    void showLayerCustom(int index, const LayerRecord& record);
    void showMotions(bool everything);
    void showLayerMotions();
    // A picture's position of a slot from its record, asked of the picture: 0x140201650 (U 0x1401fe960, A 0x1402073e0).
    void askPosition(int group, int index, int slot);
    // A picture's record goes back to its start; while a jump runs the tasks that hang on that picture are told (their slot 76), so
    // that they don't come back behind the jump. Kanon.exe 0x140181510, CARTAGRA.exe 0x1401e1ce0, LUNARiA.exe 0x14017d5a0, AIR.exe
    // 0x140182d90.
    void resetRecord(PictureRecord& record);
    // The record's x / y in screen pixels, as the picture of that place counts them: 0x140201740, 0x140201920.
    int recordX(int group, int index, int x);
    int recordY(int group, int index, int y);
    // The pictures of the records are in memory; those that aren't are asked for. 0x1401fbbe0 / 0x140260a90.
    bool askForPictures(const Context& c);
    // Both rings are empty; jumpedBack, restoredFromLog and the context's historySinceUndo are off (SceneStage::forgetWaysBack).
    void forgetWaysBack();

    // ==== run_marks.cpp: skipping, rewinding, the auto mode (framework.md 6.7, sound.md 7) =================================

    // "Go on" was asked for: keys, a tap, a swipe. 0x140094cc0 / 0x1400ecc20.
    bool goOnAsked();
    bool mayShorten();        // skipA: 0x140094f70 / 0x1400ece30
    bool maySkipScene(bool runModes);
    bool maySkipScene() { return maySkipScene(true); }      // skipB: 0x140095210 / 0x1400ed1c0
    bool maySkipCommands();   // skipC: 0x1400953d0 / 0x1400ed390
    // `mindTasks`: not while a task forbids it (TaskRule::NoRewinding); only LITBUS_WIN32.exe 0x42ed00 can be asked without.
    bool rewindBegins(bool mindTasks = true);  // 0x1400955d0 / 0x1400ed640
    bool rewindGoesOn();      // 0x140095700 / 0x1400ed780
    void updateRunMarks();    // once a frame: 0x140095770 / 0x1400ed880
    bool hurries();           // skips or rewinds right now, for RunMarks::hurrying: 0x140095b00 / 0x1400edbd0
    // The line on show may be skipped and is being skipped. 0x140095af0 / 0x1400edbc0.
    bool skipsLine() { return marks.lineMayBeSkipped && mayShorten(); }
    bool restoringOrLoaded() const { return restoring || fromSave; }        // 0x140095bf0 / 0x1400edd10, 0x14005bf10
    bool mayGoBack();         // 0x140095c10 / 0x1400edd30
    bool jumping() const { return jumpState >= 1 && jumpState <= 5; }        // 0x140095c50 / 0x1400edd70
    // A jump runs or ends (jumpState above 0), or the message window has asked for a quiet run (its +0x2128). 0x140095c60 /
    // 0x1400edd80.
    bool runsQuietly();
    void askSkipMode();       // the key or the flick for skip mode: skipAsked, or at once skipping (ScriptRules::skipModeRunsAtOnce)
    void stopSkipping();      // every kind of it: 0x140095c80 / 0x1400edda0
    void stopSkippingForPage();  // the same, unless Task::skippingGoesOn of the task that has the input. CARTAGRA.exe 0x1400ede10
    // 1 from 0: all tasks get onSkipAsked(); 0 from 1: noteRunModeOver(). Not while variable 26013 forbids it. 0x14008bdc0 /
    // 0x1400e2c90.
    void setRunMode(int mode);
    void noteRunModeOver();   // 0x1400a1180: a line for the log
    // The end of the system menu's frames (0x140315270): run mode, skipping, rewinding and their marks go back, the auto mode stays.
    void endRunModes();
    // What other parts ask the script's global variables and the functions above for, whenever they need it, the port keeps in one place
    // for the frame: engine.motion (MotionFrame), ScriptSounds' SoundMoment, and ImageWorld's cutsFullLayers, scriptWidth and
    // scriptHeight (variables 26034, 30001, 30002). After updateRunMarks(), and when a jump or a restore begins or ends.
    void tellOthers();

    // ==== wanted by others ===============================================================================================

    // A picture counts as seen in the gallery, if it is one of the gallery's. 0x140078df0 / 0x1400cf7c0 (files.md: "mark seen") |
    // Movie, for the picture a film leaves.
    void markCgSeen(int picture);
    Context& context() { return mainContext; }                              // 0x1414d1db8
    int32_t variable(int32_t number);                                // of the main context: 0x14015e280, 0x1401055e0
    void setVariable(int32_t number, int32_t value);                 // 0x140105a70
    int32_t variable(EngineVar variable);
    void setVariable(EngineVar variable, int32_t value);
    // Back over so many jump points; 0: the state that is kept ready counts as one more, and it goes back to that (nothing
    // happens if there is none). False: there is nothing to go back to. LUNARiA.exe 0x140205ce0 | ChapterSelect.
    bool jumpBack(int steps);
    void noteInput();                                                // sinceInput = now
    // The task a TASK command names with its first operand, which is read here; nullptr = none. Keeps its number in
    // Context::taskNumber. 0x1401ae4e0 / 0x14020ee60 | MessageWin.
    Task* askedTask(ScriptVm& vm);
    // A save is about to be loaded: its state is read into `look` (0x140186480 with the content and 1, 1), fromSave and the
    // byte behind it become 1 (0x1414db449 = 0x101), and the pictures of its records are asked for (0x1401fbbe0 with what the
    // reader gave and `look`). In Kanon.exe 0x1401cae30, CARTAGRA.exe 0x14022d630 | SaveLoad.
    void lookAtSave(ByteSpan content);
    // Gives a place in Context::taskValues to a task's variable: the exe's 0x140b9ded4 / 0x140be10f4 grows by 4. For INITs, in
    // the exe's order, or the states of the original don't fit. CARTAGRA.exe 0x1403cc9d0.
    size_t newTaskValue() { return taskValueCount++; }
    size_t taskValueCount = 0;
    // The names of those values, for `task::name` and TASKSCRVAR: the task's name, a dot and the value's. The task that owns one enters
    // it (CARTAGRA.exe 0x1403ccb40, LUNARiA.exe 0x14035c230).
    std::vector<std::pair<std::string, size_t>> taskValueNames;  // 0x1414e2600 / 0x14165fbd0
    std::optional<size_t> namedTaskValue(std::string_view name) const;  // 0x1401a8310, 0x1401a8df0 / 0x140207ad0, 0x1402087d0

    // ---- for commands_flow.cpp
    // 0x140507dd4: variable 30001 at STARTUP_BETGIN, to see whether the part up to STARTUP_END changes it. -1 until onStart()
    // (0x1401f79d0) writes it; while it is -1, STARTUP_BETGIN leaves it alone.
    int32_t widthAtStartup = -1;
    // `_char_volume`: a row per set, a quarter dB per character. The games' own (0x1410b5a60 / 0x1411ba960) and the player's
    // (0x1410b5a90 / 0x1411ba990), filled by init(); CHAR_VOLUME changes the set. The set in use: the copy of the game's own
    // (0x140508ab8) and the player's (0x140515638, the options' +0x978), which the sounds go by
    // (SoundSettings::characterQuarterDb).
    std::vector<std::vector<int8_t>> gameVolumeSets, playerVolumeSets;
    std::vector<int32_t> gameQuarterDb, playerQuarterDb;

    // ==== fields =========================================================================================================

    Fiber fiber;                       // +0xdf8 / +0xd70: runs the commands, 0x80000 bytes of stack

    // ---- the ways back (saves.md 6.6)
    StateRing history;                 // +0xa4e8, +0xa4f0, 0x140b9f698 / +0xa200, +0xa208, 0x140be28b8: 500
    double wentBackAt = 0.0;           // - / 0x14189db80: the clock's counter when goBack() last ran (goesBackOncePerFrame)
    StateRing undo;                    // 0x140b9f688, +0xa4f4, 0x140b9deec / 0x140be2890.., +0xa20c, 0x140be110c: 30 or 100
    SavedState pending;                // 0x140b9f690: the next undo step; Context::undoPending says whether there is one
    // The size of a slot, for the exe's own log and for what a state may be at most. 0x140b9dee0 / 0x140be1100.
    size_t slotSize = 0;
    // What the tasks keep, for the state that toSave holds; good while stateReady. +0xf040 / +0xec28.
    Bytes tasksToSave;
    bool stateReady = false;           // +0xa4fd / +0xa215
    double restoredAt = 0.0;           // +0x33f0 / +0x32d0: FrameClock::counter() at the last restore or rebuild

    // ---- a state is being put back
    bool restoring = false;            // +0xf07d / +0xec65: nothing is waited for
    bool restoredFromLog = false;      // +0xf07c / +0xec64
    bool jumpedBack = false;           // +0xa4f8 / +0xa210 (0x1414db448): to the last choice, until it is shown
    bool fromSave = false;             // +0xa4f9 / +0xa211 (0x1414db449): MAIN has not come past it yet
    bool rebuildsFromSave = false;     // +0xa4fa / +0xa212: what fromSave was
    bool placeToFind = false;          // +0xa4fc / +0xa214
    // `step` (Task): -1 when restore() has started the task (Kanon.exe 0x140204e60); 1 lets it read ahead while it opens.
    int32_t rebuildStep = 0;           // +0xf08c / +0xec74: 1 tasks and records, 2 the screen, 3 the music; 0 none
    bool showsFacesAgain = false;      // +0xf090 / +0xec78: the faces' records are to be shown once more
    bool waitForScreen = false;        // +0xa4fe / +0xa216: once, before the first command
    int32_t rewindRequest = 0;         // +0xf080 / +0xec68: 1 going on, 2 held, 3 one message back
    bool readsHistoryAhead = false;    // +0xf084 / +0xec6c: for the message log
    int32_t historyPlace = 0;          // +0xf088 / +0xec70: how far that is, from the newest down

    // ---- the beginning of a scenario
    int32_t openingFade = 0;           // +0xf070 / +0xec58: 1, 2
    // +0xf074 / +0xec5c (0x1414dffc4): the picture the next scenario begins with: 65000 white, 65001 black.
    int32_t startColour = 65001;
    int32_t openingAsked = 0;          // +0xf078 / +0xec60 (0x1414dffc8)
    // +0xf0b8 / +0xeca0 (0x1414e0008): variables 26021 and 26028 of the next start: 1 only voiced lines, 2 all lines.
    int32_t linesOnly = 0;

    // ---- the frame
    bool ranCommands = false;          // +0xf094 / +0xec7c
    bool waitedBefore = false;         // +0xf095 / +0xec7d: `waiting` one frame ago
    int32_t waiting = 0;               // +0xf098 / +0xec80 (0x1414dffe8): for time or a sound; 2: a WAIT with the picture at rest
    int32_t lastNumber = -1;           // +0xf09c / +0xec84: the text last seen, -1 = none
    int32_t lastScript = -1;           // +0xf0a0 / +0xec88
    int32_t nextNumber = -1;           // +0xf0a4 / +0xec8c: the text that comes next; -1 none, -2, -3: see findNextText()
    int32_t nextScript = -1;           // +0xf0a8 / +0xec90
    int32_t blockEndNumber = -1;       // +0xf0ac / +0xec94
    int32_t blockEndScript = -1;       // +0xf0b0 / +0xec98

    // ---- reading ahead
    bool waitForReadAhead = false;     // +0xf0bc / +0xeca4
    bool readAheadIsNew = false;       // +0xf0bd / +0xeca5
    // +0x352b / +0x340b, a mark of the context readAhead: the walk has stopped at a full queue, until there is room again.
    bool readAheadHeld = false;
    // 0x140bd23aa: it started again and waits until the archives' threads are idle.
    bool readAheadRestarted = false;

    // ---- a jump forward
    // +0xf0c0 / +0xeca8 (0x1414e0010): 0 none, 1 runs through the script, 2 to 7 and -1 ending, -2 over; see frame().
    int32_t jumpState = 0;
    int32_t jumpsLeft = 0;             // +0xf0c8 / +0xecb0: choices or jump points still to pass
    int32_t jumpTexts = 0;             // +0xf0cc / +0xecb4: set to 0 only
    bool jumpBrokenOff = false;        // +0xf0d0 / +0xecb8: by the player
    bool jumpEndedAtUnread = false;    // +0xf0d4 / +0xecbc
    bool jumpJustEnded = false;        // +0xf0d5 / +0xecbd

private:
    Engine& engine_;
    ScriptCommands& commands_;
};

}  // namespace nyan::luca
