#pragma once

// The scenario's picture (class cScreen, Kanon.exe object 0x1412aa1a0, CARTAGRA.exe 0x1413fa220): 32 layers, the pictures of the
// script's groups, and the change from one picture to the next. The commands put what they want into the pictures and layers
// as something that is "asked for"; a DRAW or WIPE lets it come true, all at once or behind an effect.
//
// The old picture, the one that is being wiped away, is a second set of the same pictures and layers. How the old gives way to
// the new is class Transition's (picture_effects.hpp).
//
// Addresses are Kanon.exe / CARTAGRA.exe where two stand. Offsets are those of the task's object, Kanon.exe's first.
// private/docs/luca-trace/screen.md 15, 16 and 21, tasks-state.md.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;
class EvScroll;

// Where the exes' screens differ beyond ImageRules, MotionRules and EffectRules. The defaults are Kanon.exe's. Whoever ports a
// function adds its differences here.
struct ScreenRules {
    // Groups of ten pictures each. The next group are the faces of the message window, the one after it the twenty extra pictures:
    // 8 and 9 in Kanon.exe and CARTAGRA.exe, 9 and 10 in LUNARiA.exe and AIR.exe. The faces of Summer Pockets are 7 (Data: its table of
    // groups and all its scripts); that its extra pictures are 8 is a guess.
    int groups = 8;
    int perGroup = 10;  // as RecordForm::perGroup
    // SCALE of a layer: the zoom waits for the next DRAW; else it starts at once. CARTAGRA.exe and its relatives ([0x1417c18d1] = 0, in
    // 0x140256310).
    bool layerScaleWaits = false;
    // Films among the pictures go on behind the film player when variable 30025 is set. CARTAGRA.exe and its relatives, the end of 0x14024d440.
    bool filmsGoOnByVariable = false;
    // Drifting snow and the like (0x141663b50, class cSnow) ends when a new picture begins. CARTAGRA.exe and its relatives.
    bool endsSnow = false;
    // ---- screen.cpp (part one)
    // The groups whose pictures are in the lists beside group 0, in the lists' order: each exe's table of numbers next to its
    // table of group names (Kanon.exe 0x14049fea0, CARTAGRA.exe 0x140510180, LUNARiA.exe 0x14049db10, AIR.exe 0x140498470). The
    // last group, the mask pictures, is in the list and never drawn by itself.
    std::vector<int> listed = {1, 3, 4, 5, 6, 7};
    // Image::above of a listed picture is its group, 4 counting as 5, on both sides (CARTAGRA.exe 0x1403c1b10); else 0.
    bool aboveIsGroup = false;
    // ... or the group's number as it is: 1 on the new side alone, 2 on both. planetarian_SnowGlobe.exe 0x1403661f0, HarmoniaFHD.exe
    // 0x14033c190.
    int aboveIsPlainGroup = 0;
    // A picture that gives way to another keeps its sepia level (+0xf6b): Kanon.exe 0x1401e7340, LUNARiA.exe 0x1401e4930, AIR.exe
    // 0x1401ecd70. CARTAGRA.exe 0x14024c260 doesn't.
    bool keepsSepia = true;
    // The picture (group * 10 + index) that is only shown while the game's own option says so, -1 = none: Kanon.exe's date
    // (+0x226da0 = the picture at +0xde530, option 0x140521830; 0x140354110, 0x1401e8410). The other three have no such thing.
    int optionalPicture = 50;
    // load(): a picture of the EVENTCG archives that is larger than the screen is given to EvScroll. Kanon.exe 0x140355680,
    // AIR.exe 0x140355780; CARTAGRA.exe 0x1403c34a0 and LUNARiA.exe 0x140352c30 leave it alone.
    bool eventPicturesScroll = true;
    // load(), CARTAGRA.exe 0x1403c34a0: a picture of these groups gets its number in the group as its order (4 and 5).
    std::vector<int> orderedByNumber;
    // load(), CARTAGRA.exe 0x1403c34a0: the second part of the place of an EVENTCG picture gets half the screen's width as x.
    bool eventPicturesMiddle = false;
    // load(), CARTAGRA.exe 0x1403c34a0: a picture whose name begins with one of a list gets the number of the longest as the x
    // of the second part of its place. The list is written out in the exe's set-up (35 names, 0x1403c3151 to 0x1403c3476, into the map
    // 0x14187cfd0) and read from the player's exe.
    bool placesByName = false;
    // load(), KOUSAI_TOSHI.exe 0x1403b5af0: a picture of group 1, or of the archive CHARCG, begins at the middle of the width and at
    // this y; any other one with an anchor in the screen's middle. 0: not so.
    float figuresY = 0.0f;
    // load(), HarmoniaFHD.exe 0x14033d710: a picture whose name begins with the word at figureWord, or that is no IMAGEUPDATE and has an
    // anchor, begins in the screen's middle. Then those whose name begins with "CG", any letter and "_SI" get the x of the first
    // of `wideNames` that theirs begins with, in 1280ths of the width, else 0. While the scenario runs the pictures 10001 to
    // 11999 have their anchor in the middle of their width.
    uint64_t figureWord = 0;
    std::vector<std::pair<uint64_t, int>> wideNames;
    // load(), planetarian_SnowGlobe.exe 0x1403677b0: this picture always runs through the steps at `flickers` (0x140367bd0), and an event
    // picture is not scrolled if its name begins with the word at stillEvents or variable 2 is set.
    int flickering = 0;
    uint64_t flickers = 0, stillEvents = 0;
    // load(), LUNARiA.exe 0x140352c30: the second part of the place of a picture of this group gets half the screen's width as
    // x (and 0 as y when a picture was loaded). -1: no group.
    int middleGroup = -1;
    // The same place of any other picture with an anchor (Image::centreX, centreY [0]) gets the screen's middle.
    bool anchoredMiddle = false;
    // ---- screen_draw.cpp (part two)
    // The old picture also moves on while variable 26046 is set, as with 26032. CARTAGRA.exe 0x140253580, 0x140252f20.
    bool oldMovesBySecondVariable = false;
    // ---- screen_requests.cpp
    // MOVE of a layer is cut short by skipping when its kind has not bit 0x20 (CARTAGRA.exe 0x1402567a0); else when the kind is
    // below 10 (Kanon.exe 0x1401f1de0, LUNARiA.exe 0x1401ef050, AIR.exe 0x1401f7860).
    bool layerMoveKeptByBit = false;
    // CUSTOMMOVE's reset operand: the picture is dropped when its movement is over. LUNARiA.exe 0x1402e4bd0 doesn't hand it on.
    bool customMoveDrops = true;
    // WIPE's edge goes into the transition's second number, from which the effect takes the edge's width; Kanon.exe 0x1401f16d0 has
    // 0x40 there, which nothing reads. CARTAGRA.exe 0x140256080, LUNARiA.exe 0x1401ee940, AIR.exe 0x1401f7150 (their last operand).
    bool wipeTakesEdge = false;
    // The commands act as in LITBUS_WIN32.exe (screen_requests_litbus.cpp), the transitions have its numbers and lengths
    // (screen_litbus.cpp).
    bool early = false;
};
// Our number of a kind of LITBUS_WIN32.exe's DRAW (10000 and on).
int transitionOfEarlyKind(int kind);

// What rests on LOOPERS.exe and SummerPocketsRB.exe is a guess: they get LUNARiA.exe's and CARTAGRA.exe's.
ScreenRules screenRulesFor(LucaGame game);

class Screen : public Task {
public:
    static constexpr int kBlack = 65001, kWhite = 65000;  // pictures of one colour
    static constexpr int kExtras = 20;

    // How the old picture is kept: 0x140b9d6b0.
    enum OldSide : int32_t {
        kNone = 0,
        kStill = -1,        // a still picture in capture()
        kStillAsked = -2,   // the same, to be made again when something is asked of the old side
        kStillInPhase = -3,  // drawn in DrawStep phase 5
        kMoving = 2,        // drawn anew in every frame
    };

    explicit Screen(Engine& engine);
    ~Screen() override;

    const ScreenRules& rules() const { return rules_; }
    int facesGroup() const { return rules_.groups; }
    int perGroup() const { return rules_.perGroup; }
    int extrasGroup() const { return rules_.groups + 1; }

    // ---- pictures and layers. A place that isn't there: nyan::Error.
    Image& picture(int group, int index);     // +0x80f70 / +0x80ee8, group * 10 + index; extras +0x129030 / +0x13a618
    Image& oldPicture(int group, int index);  // +0x150398 / +0x165a78
    Layer& layer(int index);                  // [+0x80f68] / [+0x80ee0]
    Layer& oldLayer(int index);               // [+0x150390] / [+0x165a70]
    ImageList& list() { return list_; }       // +0x21f8f8 / +0x24a740
    ImageList& oldList() { return oldList_; }  // +0x21fb50 / +0x24a998
    // Both draw this task inside the picture from now on, once each (0x14015e330, which the task's START calls).
    void addTaskDrawer(FiberTask& task) { list_.add(taskNode(task)), oldList_.add(taskNode(task)); }

    // ==== screen.cpp =====================================================================================================
    // Who writes what (round 4b, by address): screen.cpp has Kanon.exe 0x1401e7200 to 0x1401eb260 (slots 3, 11, 16, 41),
    // setUpPictures() and load(). Everything from 0x1401eb260 to 0x1401f6080 is in screen_draw.cpp (slots 18 to 25, 53, 55, the old
    // side, the questions, the lists' nodes, scene()) and screen_requests.cpp (startDraw(), startWipe() and "what the commands ask for").


    void init() override;            // slot 11, 0x1401e7200 / 0x14024c120
    void prepareDraw() override;     // slot 3, 0x1401e8410 / 0x14024d440: the transition's fader; a DRAW that waited
    void afterScene() override;      // slot 20, 0x1401edc30 / 0x140252a00: the CG on show counts as seen
    void onEnd() override;           // slot 25, 0x1401edc80 / 0x140252a50
    bool onOpen() override;          // slot 41, 0x1401e7340 / 0x14024c260: one change of the picture, by `step`
    bool onContinue() override { return true; }  // slot 42, 0x1401e8400: once open the screen stays, and is drawn
    bool rebuild() override;         // slot 53, 0x1401efc10 / 0x140254670
    void onJump() override;          // slot 55, 0x1401efc40 / 0x1402546a0
    // The groups, orders and links the pictures of this game start with, of both sides. 0x140354110 / 0x1403c1b10.
    void setUpPictures();

    // One picture in place of everything else, faded in in so many frames (0 = at once). 0x1401edcf0 / 0x140252ac0.
    void showPicture(int picture, int frames);
    // One picture changes at once, without a DRAW.
    void takeChangeAt(int group, int index) { takeChange(static_cast<size_t>(group * perGroup() + index)); }
    // A DRAW for what is asked for now. goOn: text windows are not told. 0x1401f1100 / 0x140255ab0.
    void startDraw(int frames, int param, int kind, int a, int b, bool goOn);
    // A WIPE with a mask picture. edge: WIPE's fifth operand, how wide the mask's soft edge is, -1 = none given.
    // 0x1401f16d0 / 0x140256080.
    void startWipe(int mask, int param, int frames, int kind, int edge);
    // The transition is over: the old side is empty. 0x1401ee860 / 0x140253670.
    void endTransition();
    // A picture that is still being faded in is there at the next step. 0x1401ef7e0 / 0x140254260.
    void endOpening();
    // What is shown becomes the old side; not while there is one. toCapture: a still picture of it if it can be one.
    // 0x1401ee160 / 0x140252f20.
    void keepOldPicture(bool keepOld, bool toCapture);
    void forgetOldPicture() { transition.oldSide = kNone; }

    // Puts a picture that is asked for into its place, with everything else asked of it. False: its file is still being read.
    // 0x140355680 / 0x1403c34a0.
    bool load(Image& image);
    void placeByWords(Image& image);
    // A picture's file: is it in memory (a picture without one counts as there); asks for it; asks for it when nothing else is
    // wanted. 0x1401edff0 / 0x140252db0, 0x1401ee0e0 / 0x140252ea0, 0x1401ee070.
    bool fileThere(int picture);
    bool askForPicture(int picture);
    bool queuePicture(int picture);

    // ---- questions
    // A transition or its files are under way: what WAIT and the commands wait for. 0x140060910 / 0x1400b10b0.
    bool busy();
    // The new picture has begun to appear (or nothing is under way): the old one has been kept. 0x14005bf30 / 0x1400ac810.
    bool takenOver() const;
    // Something moves that WAIT waits for; group or index below 0: anywhere. flag: see WAIT. 0x1401ef830 / 0x1402542b0.
    bool stillMoves(int group, int index, int flag);
    bool anythingPending();       // is anything asked for: 0x1401f1030 / 0x1402559f0
    bool drawChangesPictures();   // a DRAW now would change pictures, not only move them: 0x1401f0ec0
    bool oldSideMoves();          // 0x1401ee790
    // The picture that covers the whole screen: its number, or 0. 0x1401ee980; of the old side 0x1401eefa0.
    int coveringPicture();
    int oldCoveringPicture();
    // Nothing but black is shown. 0x1401ef260; of the old side 0x1401ef520.
    bool onlyBlack();
    bool oldOnlyBlack();

    // ---- what the commands ask for, in screen pixels. group below 0: a layer, extrasGroup(): one of the extra pictures; index
    // below 0 where "all" is said in screen-commands.md. While a transition runs most reach the old side, too.
    // kUnset (image_layer.hpp): as it is.
    void initPicture(int group, int index);  // 0x1401f0770
    // IMAGELOAD: true = the file is there. 0x1401f02c0.
    bool loadPicture(int group, int index, int picture, int layer, int flip, int x, int y, int order);
    bool updatePicture(int group, int index, int picture, int layer, int flip, int x, int y, int order);  // 0x1401f04e0
    void fade(int group, int index, int alpha, int frames, int keep, int turns, int delay, int drop, int easing);  // 0x1401f0bc0 / 0x1402556d0
    void scale(int group, int index, int frames, float x, float y, int thereAndBack, int mode, int centreX, int centreY,
               int delay, int easing, bool live, int centreMode);  // 0x1401f1950 / 0x140256310
    // `atOnce`: a picture's move starts without the next DRAW. KOUSAI_TOSHI.exe 0x14022c830, from MOVE's last operand.
    void move(int group, int index, int slot, int kind, int frames, int x, int y, int delay, bool atOnce = false);  // 0x1401f1de0 / 0x1402567a0
    void arc(int group, int index, int frames, int from, int to, float radiusX, float radiusY, int mode);  // 0x1401f2180 / 0x140256b70
    // last: with a transition under way it starts at once, unless another SHAKE for this picture follows. 0x1401f24b0 / 0x140256ea0
    void shake(int group, int index, int length, int swings, float x, float y, int now, float vibration, int wave, int delay,
               bool last, int slot);
    void quake(int group, int index, int type, int frames, float amount, int direction, int runs, int fadeRuns, float vibration,
               int slot);  // 0x1401f29e0 / 0x1402573d0
    void shakeList(int group, int index, bool forEver, int list, int vibration);  // 0x1401f2b90 / 0x140257570
    void arcForEver(int group, int index, int frames, int from, int to, float radiusX, float radiusY, int slot, int pause);  // 0x1401f2ca0 / 0x1402577f0
    void shakeForEver(int group, int index, int length, int swings, float x, float y, int pause, float vibration, int wave, int slot);  // 0x1401f2ff0 / 0x140257b40
    void endShakeForEver(int group, int index, int slot);           // 0x1401f3230 / 0x140257d80
    void stopMoves(int group, int index, int kind);                 // 0x1401f32c0 / 0x140257e10
    void rotate(int group, int index, int frames, int x, int y, int z);  // 0x1401f3980 / 0x140258550
    void pend(int group, int index, int frames, int count, int x, int y, int z, int keep);  // 0x1401f4140 / 0x140258d80
    void rotateForEver(int group, int index, int frames);           // 0x1401f4780 / 0x1402593a0
    void tone(int group, int index, float r, float g, float b);     // 0x1401f4a60 / 0x140259630
    void scissor(int group, int index, int x, int y, int width, int height, int frames);  // 0x1401f4d50 / 0x140259910
    void display(int group, int index, bool on);                    // 0x1401f53b0 / 0x140259eb0
    void mask(int group, int index, int maskGroup, int kind);       // 0x1401f5670 / 0x14025a130
    void sepia(int group, int index, int level);                    // 0x1401f56d0 / 0x14025a190
    void customMove(int group, int index, int id, int64_t data, bool reset, bool rebuilding, int slot, bool waited = false,
                    std::array<int32_t, 3> more = {});  // 0x1401f5720 / 0x14025a1e0
    // Commands that act on the pictures themselves in the other exes, and MOVE2: LITBUS_WIN32.exe alone (ScreenRules::early).
    void secondPlace(int group, int index, int x, int y);                                    // 0x4b7b70
    void moveForEver(int group, int index, int frames, int x, int y, int pause);             // 0x4b82d0
    void fadeForEver(int group, int index, int frames, int from, int to, int pause);         // 0x4b94e0
    void swingForEver(int index, int periods, int from, int to, int sine);                   // 0x4b9700
    void pendEarly(int index, int frames, int count, int x, int y, int z, bool keep);        // 0x4b90c0
    void fullQuakeNow(int percent, int frames, int runs, int centreX, int centreY, float vibration);  // in HarmoniaFHD.exe 0x1402d9ad0
    void fullQuake(int percent, int frames, int runs, int centreX, int centreY);             // in 0x5164a0
    // For the next change of the picture. Nothing of it is seen before that.
    void askSepiaTone(const SepiaTone& tone) { sepiaAsked = true, nextSepia = tone; }  // LUNARiA.exe 0x1401ed5d0, CARTAGRA.exe 0x140254d20

    // ==== screen_draw.cpp ================================================================================================

    void renderTextures() override;             // slot 16, 0x1401e8930 / 0x14024d900
    void draw(DrawStep step) override;          // slot 18, 0x1401eb260 / 0x14024ff80
    void drawForCapture(DrawStep step) override;  // slot 19, 0x1401edc10 / 0x1402529e0
    // The lists hold three nodes that aren't pictures: the tasks that draw themselves into the scene, now and as they were in a
    // render, and one task's. 0x1401e6fa0, 0x1401e7080, 0x1401e7140 / 0x14024bec0, 0x14024bfa0, 0x14024c060.
    std::unique_ptr<DrawNode> tasksNode();
    std::unique_ptr<DrawNode> renderedTasksNode();
    std::unique_ptr<DrawNode> taskNode(FiberTask& task);
    // What Transition draws the two sides with.
    TransitionScene scene();
    // The render in which the old screen, or the screen under a page that covers it, is kept: 0x1410441f0. Its stamp() tells whose
    // picture it is.
    RenderPicture& capture() { return wipe().capture(); }
    Transition& wipe();  // there from init() on
    // The transition's passed, length and value as the fader has them now (+0x21fe18, +0x21fe1c, 0x14003e730).
    void readFader();
    // 0x14107e15e: a started task has TaskRule::OldPictureMoves or leaves with the old picture (Task::afterWipe).
    bool tasksMoveOldSide();

    // ==== wanted by others ===============================================================================================

    // The picture is one of the backgrounds and CGs. Wanted by CARTAGRA.exe's Snow (0x1401ebd40), which asks it of the records.
    bool isBackgroundPicture(int number) const { return isBackground(number); }

    // The scenario's picture that is larger than the screen, and how it is looked at (+0x221c40 / +0x24cd98, 0x1414cbde0). A task of
    // its own, made in init().
    EvScroll& evScroll();
    // Its task is started, and its parents too (0x1400c5c20 of 0x1414cbde0, written out in 0x1401d6c00): the large picture is
    // being looked at. Wanted by MessageWin, which has no header of EvScroll to ask itself.
    bool evScrollStarted();
    // SATURATION and CONTRAST of a layer (group below 0) or a picture, for the next DRAW: clamp((s16)(int)(v * 128), 0, 255) and
    // clamp((s16)(int)(v * 127 + 128), 0, 255). 0x1401f5a90, 0x1401f5b30 (screen_requests.cpp) | ScriptCommands.
    void saturation(int group, int index, float level);
    void contrast(int group, int index, float level);
    // The picture lies in the first archive whose name begins so ("BGCG": the exe's group 2), and is there. 0x1400cea60
    // (screen.cpp) | Script::showRecords.
    bool inFirstArchive(std::string_view prefix, int id) const;
    // Called when a new picture begins to appear, until the scenario ends (+0x222db0, 0x1414ccf50).
    void whenPictureOpens(std::function<void()> call) { opened.push_back(std::move(call)); }

    // ==== fields =========================================================================================================

    // The change that runs: kind +0xdfc / +0xd74, param1 and param2 +0xe00, +0xe04 / +0xd78, +0xd7c, and what draws it.
    TransitionState transition;
    Fader<float> fader;               // +0x21fda8 / ...: 0 to 1 in `frames`; the state's passed, length and value are its
    // `step` (Task) is of onOpen(): 0 waits for files, 1 loads, 2 the transition runs
    int32_t frames = 0;               // +0xdf8 / +0xd70
    // +0xe08 / +0xd80 (a byte there). onOpen() gives it to the fader as its easing (+0x5c of cFadeCore), not as a delay; every
    // writer in Kanon.exe and CARTAGRA.exe makes it 0.
    int32_t delay = 0;
    bool goOn = false;                // +0xe10 / +0xd88: DRAW's last operand
    int32_t countdown = 0;            // +0xe14: 2 to 0 after a transition; at 0 the CG is marked as seen
    bool updates = false;             // +0x21fe39: an IMAGEUPDATE is part of it
    bool echoesTurned = false;        // LITBUS_WIN32.exe +0xa6c: kind 27 has captured the new picture
    bool endNow = false;              // +0x21fe50 / +0x24ac90 (0x1414c9ff0): the transition ends at the next step
    bool wipeKeepsLength = false;     // +0x21fe51 / +0x24ac91: skipping doesn't shorten it
    // CARTAGRA.exe +0x24ac93, LUNARiA.exe +0x268b2b, AIR.exe +0x26747b: a film is on, onOpen() doesn't wait for files that other
    // parts have asked for. Kanon.exe has no such byte.
    bool filmIsOn = false;
    // +0x222d8c / +0x24de2c (AIR.exe +0x26a5f4), the global 0x1414ccf2c: ImageWorld::framesStandStill.
    // 0x140573f94: the time step (the counter, truncated) in which onOpen() last told the tasks that the picture is shown.
    int32_t toldAt = -1;
    // CARTAGRA.exe 0x141663b50: the snow that is falling (class cSnow puts itself here); a new picture ends it.
    std::vector<FiberTask*> snow;

    // ---- the mask of a WIPE
    std::array<std::vector<Image*>, 2> maskPictures{};  // the pictures of the group of masks, the new side's and the old one's: Image::maskItems
    int32_t maskPicture = 0;          // +0x21fe54 / +0x24ac94
    // +0x21fe58 / +0x24ac98; its mode is transition.ruleMode.
    std::unique_ptr<Image> maskImage;

    // ---- a DRAW for prepareDraw() to start when the transition ends. Nothing in Kanon.exe sets it.
    struct WaitingDraw {
        bool there = false;           // +0x226d88
        int32_t frames = 0;           // +0x226d8c on: startDraw()'s
        int32_t param = 0, kind = -1, a = -1, b = -1;
        bool goOn = false;
    };
    WaitingDraw waitingDraw;

    // ---- sepia colours for the next DRAW
    bool sepiaAsked = false;          // +0x222e40 (0x1414ccfe0)
    SepiaTone nextSepia;              // +0x222e44 on

    // The pictures of both sides when the transition began, one 16-bit number for each picture of the groups (80, or 90 in
    // LUNARiA.exe and AIR.exe): +0x21f7b8, +0x21f858.
    std::vector<int32_t> newNumbers, oldNumbers;
    FileList files;                   // +0x222d30: what fileThere() and the others ask with
    std::vector<std::function<void()>> opened;
    int32_t tasksHiddenAt = -1;       // 0x140573f90: the frame (FrameClock::counter()) keepOldPicture() last hid the leaving tasks in

private:
    std::vector<std::unique_ptr<Image>>& side(bool old) { return old ? oldPictures_ : pictures_; }
    // screen_draw.cpp
    void listPicture(int number);
    bool isBackground(int number) const;
    bool covers(Image& image, int group);
    bool onlyBlackOf(bool old);
    // screen_requests.cpp
    int askedChange(int least, bool byGroup);
    void askForAskedPictures();
    void letGoOfAsked(const Image& image);
    void countAsSeen(int picture);
    void takeChange(size_t number);
    // screen_requests_litbus.cpp
    void startDrawEarly(int inFrames, int kind, int a, int b);
    void initPictureEarly(int group, int index);
    bool loadPictureEarly(int group, int index, int number, int layerIndex, int flip, int x, int y, bool update);
    void fadeEarly(int group, int index, int alpha, int inFrames, int keep, int ways);
    void moveEarly(int group, int index, int kind, int inFrames, int x, int y);
    void arcEarly(int group, int index, int inFrames, int from, int to, float radiusX, float radiusY, int mode);
    void shakeEarly(int group, int index, int length, int swings, float x, float y, int now);
    void shakeListEarly(int group, int index, bool forEver, int list);
    void rotateEarly(int group, int index, int inFrames, int x, int y, int z);
    void rotateForEverEarly(int group, int index, int inFrames);
    void toneEarly(int group, int index, int r, int g, int b);
    void scissorEarly(int index, int x, int y, int width, int height);
    void beginOpening();
    void callOpened();
    void applyFaces();

    Engine& engine_;
    ScreenRules rules_;
    std::unique_ptr<EvScroll> evScroll_;
    std::unique_ptr<Transition> wipe_;
    // The groups, then the faces, then the extras. Made before the lists and gone after them.
    std::vector<std::unique_ptr<Image>> pictures_, oldPictures_;
    Image* optional_ = nullptr;       // +0x226da0: ScreenRules::optionalPicture
    // ScreenRules::placesByName: names in small letters and their x (CARTAGRA.exe 0x14187cfd0).
    std::vector<std::pair<std::string, int>> placesByName_;
    std::vector<Image::ListKey> flickers_;  // ScreenRules::flickers
    void readPlacesByName();
    ImageList list_, oldList_;
};

}  // namespace nyan::luca
