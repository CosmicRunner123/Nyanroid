#include "nyan/luca/tasks/message_log.hpp"

// The message log's page (Kanon.exe 0x140032fa0 to 0x1400387b0, and its own part of the game's look, 0x14034ee30 to
// 0x140350600): see message_log.hpp. Addresses are Kanon.exe's unless another exe is named.
//
// Not checked in LOOPERS.exe and SummerPocketsRB.exe, whose code can't be read.

#include <algorithm>
#include <chrono>
#include <cmath>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"

namespace nyan::luca {

namespace {

// Pad B and Y, Escape, X and M (0x800400080000c000): they close the log.
constexpr uint64_t kCloseKeys = bits(Key::Cancel, Key::PadY, Key::Escape, Key::X, Key::M);
constexpr uint64_t kPadClose = bits(Key::Cancel, Key::PadY);                // 0xc000
constexpr uint64_t kPageDown = bits(Key::PadR1, Key::PageDown, Key::C);     // 0x8002000000800
constexpr uint64_t kPageUp = bits(Key::PadL1, Key::PageUp, Key::Z);         // 0x2001000000400
constexpr uint64_t kPlayKeys = bits(Key::Decide, Key::Space);               // 0x200002000
constexpr uint64_t kSticks = bits(Key::StickUp, Key::StickDown, Key::StickLeft, Key::StickRight);

constexpr int kSoundClose = 2, kSoundMove = 3, kSoundBack = 4;  // of SYSSE.PAK
constexpr int kHintPlay = 0, kHintBack = 1, kHintClose = 3;
constexpr int kBlackPicture = 0xfde9;  // Kanon.exe 0x140037b05: what the screen shows while the script goes back

constexpr float kLongPress = 80.0f;    // 0x1404a57a8, units
constexpr double kPulseOpen = 30.0;    // 0x1404a5578
constexpr double kPulseChosen = -15.0;  // 0x1404a59c0
constexpr double kPulsePlayed = 15.0;  // 0x1404a5540

Services& checked(Engine& engine) {
    if (!engine.tasks) fail("Luca System: the message log without a task list");
    return engine;
}

// Written out by the exe wherever a fader is set at once. CARTAGRA.exe also forgets a fall that waits.
template <typename T>
void putAt(Fader<T>& fader, T value, const MotionRules& rules) {
    fader.put(value);
    if (rules.newFadesDropKeep) fader.forgetFall();
}

// Kanon.exe 0x1400236f0 with 0 frames, and written out: off at once, unless it is rising with a delay still to wait.
template <typename T>
void offAtOnce(Fader<T>& fader) {
    if (!(fader.state == Fader<T>::Rising && fader.delay != 0.0f) && fader.state != Fader<T>::Off) fader.switchOff();
}

// A fader that is not in use: off, or rising with a delay still to wait (the reverse of the question above).
template <typename T>
bool idle(const Fader<T>& fader) {
    return fader.state == Fader<T>::Rising ? fader.delay != 0.0f : fader.state == Fader<T>::Off;
}

float larger(float a, float b) { return std::abs(a) <= std::abs(b) ? b : a; }

bool touching(const Pointer& p) { return p.down || p.tap || p.flick.x != 0.0f || p.flick.y != 0.0f; }

}  // namespace

// ---- The rules of each game ----

namespace {
void rulesOfKanon(MessageLogRules& r) {
    r.paperName = 0x14049fb70;
    r.barName = 0x14049fb58;
    r.speakerName = 0x14049fb88;
    r.pictureGroups = 8;
}
// AIR.exe 0x140034030 and 0x14034e590: Kanon.exe's but for the places and one more picture group.
void rulesOfAir(MessageLogRules& r) {
    r.boxColour = 0xffd28c28;   // 0x140033690
    r.paperName = 0x140497f40;
    r.barName = 0x140497f28;
    r.speakerName = 0x140497f58;
    r.pictureGroups = 9;
    r.chosenFrame = 0xd28c28;   // 0x14034f440
    r.jumpBox = 0xc8785f;
    r.soundingRim = 0xfffaf0e1; // 0x14034f000
    r.strip = {0xffebb4a0, 0xffebb4a0, 0xffe1a08c, 0xffe1a08c};  // 0x14034ef41 to 0x14034ef60
    r.barInStripColours = false;
    r.barPlain = 0xffc8785f;    // 0x14034ee10
    r.jumpBoxMindsDialog = true;
}
// LUNARiA.exe: INIT 0x140034690, START 0x140034850, slot 1 0x140034fa0, the page 0x14034d270 to 0x14034eaa7.
void rulesOfLunaria(MessageLogRules& r) {
    r.paperName = 0x14049d988;
    r.barName = 0x14049d9a0;
    r.speakerName = 0x140493298;
    r.boxColour = 0xffffc850, r.titleColour = 0xffffffff;
    r.marginAbove = false;
    r.languageWaitsForFlash = false;
    r.pictureGroups = 9;
    r.jumpBoxMindsDialog = true;
    MessageLogWidePage& w = r.wide.emplace();
    w.speakerX = -92;
    w.thumb = 0xffd7462d;
    w.hints.box = {0xffd7462d, 0xffd7462d};
    w.hints.over = w.hints.shine = {0xd7462d, 0xd7462d};
    w.hints.text = {0xffffffff, 0xffffffff, 0};
    w.hints.greyBox = {0x50d7462d, 0x50d7462d};
    w.hints.greyText = {0x28ffffff, 0x28ffffff, 0};
    w.strip = {0xff6e321e, 0xff5a1905};
    w.returnable = 0xff5a1905;
    w.others = 0xaf8478, w.othersAlpha = {0x87, 100};
    w.sounding = 0xffb9aa05;
    w.chosenMode = kModeNormal, w.chosen = 0xff46fffa, w.chosenLight = 0x46fffa;
    w.jumpBox = {0xffd7462d, 0xffd7462d, 0xffd7462d, 0xffd7462d};
    w.wordDown = 3, w.keyDown = 2, w.padDown = 1;
}
// LOOPERS.exe has another class for its log (cBackLog), whose code can't be read: it gets LUNARiA.exe's page (guess: the
// nearest in time, and a paper as dark as this one's needs light letters) with the own names of its pictures (Data). Not checked in
// LOOPERS.exe.
void rulesOfLoopers(MessageLogRules& r) {
    rulesOfLunaria(r);
    r.paperName = 0x14043cb38;
    r.barName = 0x14043cb20;
    r.speakerName = 0x14043aac0;
    r.speakerCell = 64;  // Data: the picture
    // guess: LUNARiA.exe's blue is this game's pink, black and green, as in its other pages. The hints' pink is that of the system
    // menu (fitted: the game's own manual).
    MessageLogWidePage& w = *r.wide;
    w.thumb = 0xff9600e6;
    w.hints.box = {0xff9600e6, 0xff9600e6};
    w.hints.over = w.hints.shine = {0x9600e6, 0x9600e6};
    w.hints.greyBox = {0x509600e6, 0x509600e6};
    w.strip = {0xff3c3c3c, 0xff141414};
    w.returnable = 0xff000000;
    w.others = 0x787878;
    w.chosen = 0xff5afac8, w.chosenLight = 0x5afac8;
    w.jumpBox = {0xff9600e6, 0xff9600e6, 0xff9600e6, 0xff9600e6};
}
// guess: Kanon.exe's page with the names this exe has (Data). Not checked in SummerPocketsRB.exe.
void rulesOfSummerPocketsRB(MessageLogRules& r) {
    r.paperName = 0x1406fed18;
    r.barName = 0x1406fed00;
    r.speakerName = 0x1406f31a8;
    r.speakerCell = 60;  // Data: the picture
}
// CARTAGRA.exe: INIT 0x14003d1c0, START 0x14003d380, slot 1 0x14003da90, the page 0x1403baac0 to 0x1403bc19e.
void rulesOfCartagra(MessageLogRules& r) {
    r.paperName = 0x14050fdb8;
    r.barName = 0x14050fda0;
    r.speakerName = 0x1405077b8;
    r.boxColour = 0xffffc850, r.titleColour = 0xffffffff;
    r.marginAbove = false;
    r.endsRunModesFirst = true;
    r.holdsFrames = false;  // 0x1403baac0 clears it
    r.glidesByTime = true;
    r.jumpBoxMindsDialog = true;
    MessageLogWidePage& w = r.wide.emplace();
    w.englishLineSpacing = 10;
    w.paperFillsScreen = true;
    w.speakerX = -94;
    w.speakerStill = 0xb2ffffff;
    w.thumb = 0xffc8b8b0;
    w.hints.shine = {0xffffff, 0xffffff};  // 0x140285420 with no colour at all
    w.hints.text = {0xffffffff, 0xffffffff, 0};
    w.hints.greyText = {0x28ffffff, 0x28ffffff, 0};
    w.hints.radius = 8;
    w.hintBox = {0, 5, 0, -9};  // 0x140519780
    w.hintsMayLeaveScreen = true;
    w.strip = {0x5a727272, 0x5a727272};
    w.linesEndAboveStrip = true;
    w.returnable = 0x26ffffff;
    w.others = 0xffffff, w.othersAlpha = {0x1e, 0x14};
    w.sounding = 0x66c88c3c, w.soundingAlone = true;
    w.chosenMode = kModeAdd, w.chosen = 0x8080766c, w.chosenLight = 0xffebe1;
    w.jumpBox = {0x80808080, 0x40808080, 0x80808080, 0x40808080};
    w.wordDown = 0, w.keyDown = 0, w.padDown = -2;
}
// HarmoniaFHD.exe: INIT 0x140032390, START 0x140032570, slot 1 0x140032cc0, main 0x140032d40, the page 0x140337c30 to 0x1403397f0. All
// but the page is Kanon.exe's.
void rulesOfHarmonia(MessageLogRules& r) {
    r.paperName = ExeImage::kHere | 0x140487408;
    r.barName = ExeImage::kHere | 0x140487430;
    r.speakerName = ExeImage::kHere | 0x140487420;
    r.boxColour = 0xffffc850, r.titleColour = 0xffffffff;
    r.marginAbove = false;
    r.languageWaitsForFlash = false;
    r.textShift = -61;
    r.touchX = 193, r.touchWidth = 1461;
    MessageLogWidePage& w = r.wide.emplace();
    w.chosenDesign = MessageLogWidePage::Chosen::Harmonia;
    w.speakerX = -90, w.speakerY = -9;
    w.speakerOther = 0x80ffffff;
    w.thumb = 0xffc39605;
    w.hints.box = {0xffc39605, 0xffc39605};
    w.hints.text = {0xffffffff, 0xffffffff, 0};
    w.hints.greyBox = {0xc39605, 0xc39605};
    w.hints.greyText = {0x28ffffff, 0x28ffffff, 0};
    w.playHintAtLeft = w.closeHintWidest = true;
    w.strip = {0xffa56414, 0xff965000};  // 0x140338b8f
    w.returnable = 0x8cc39605;  // 0x140338c50
    w.others = 0xc39605, w.othersAlpha = {0x87, 100};
    w.sounding = 0xffc39605;
}
// planetarian_SnowGlobe.exe: INIT 0x140034f60, START 0x140035130, slot 1 0x140035980, main 0x140035a10, the page 0x1403601f0 to
// 0x140361906. All but the page is AIR.exe's and LUNARiA.exe's.
void rulesOfSnowGlobe(MessageLogRules& r) {
    r.paperName = ExeImage::kHere | 0x1404ae950;
    r.barName = ExeImage::kHere | 0x1404ae968;
    r.speakerName = ExeImage::kHere | 0x1404a3e60;
    r.boxColour = 0xffffc850, r.titleColour = 0xffffffff;
    r.marginAbove = false;
    r.textShift = -4;
    MessageLogWidePage& w = r.wide.emplace();
    w.chosenDesign = MessageLogWidePage::Chosen::SnowGlobe;
    w.speakerCell = 40;
    w.speakerX = -60, w.speakerY = -4;
    w.thumb = 0xffe6a000, w.groove = 0xe1e1e1;
    w.hintColours = {0xffe6a000, 0xffa07800};
    w.hints.text = {0xffffffff, 0xffffffff, 0};
    w.hints.greyBox = {0xe6a000, 0xa07800};
    w.hints.greyText = {0x28ffffff, 0x28ffffff, 0};
    w.barShift = {0, 0, 0x40, 0, 0};  // 0x140360c38
    w.strip = {0xff795234, 0xff6f4834};
    w.returnable = 0x64de9068;  // 0x140360d10
    w.others = 0xde9068, w.othersAlpha = {0x64, 0x64};
    w.sounding = 0x78dea028;
}
// KOUSAI_TOSHI.exe: INIT 0x140068c50, START 0x140068e00, main 0x1400695e0, the page 0x1403a6bb0 to 0x1403a7deb. All but the page is
// CARTAGRA.exe's.
void rulesOfKousai(MessageLogRules& r) {
    rulesOfCartagra(r);
    r.wide.reset();
    r.topMargin = 90;
    r.paperName = ExeImage::kHere | 0x14050ed88;
    r.barName = r.speakerName = 0;
    MessageLogMarkedPage& m = r.marked.emplace();
    m.voiceNames = {ExeImage::kHere | 0x14050edd0, ExeImage::kHere | 0x14050ede8, ExeImage::kHere | 0x14050eda0};
    m.jumpNames = {ExeImage::kHere | 0x14050edb8, ExeImage::kHere | 0x14050ee00, ExeImage::kHere | 0x14050ee18};
    m.voiceX = -108, m.jumpX = -196, m.markY = -6;
    m.thumb = 0xfff4cc82;
    m.hints.box = {0x32000000, 0x32000000};
    m.hints.text = {0xffffffff, 0xffffffff, 0};
    m.hints.greyText = {0x28ffffff, 0x28ffffff, 0};
    m.frame = 0xffc49a00;
}
}  // namespace

MessageLogRules messageLogRulesFor(LucaGame game) {
    MessageLogRules r;
    switch (game) {
        case LucaGame::Harmonia: rulesOfHarmonia(r); break;
        case LucaGame::Kanon: rulesOfKanon(r); break;
        case LucaGame::SnowGlobe: rulesOfSnowGlobe(r); break;
        case LucaGame::Air: rulesOfAir(r); break;
        case LucaGame::KousaiToshi: rulesOfKousai(r); break;
        case LucaGame::Cartagra: rulesOfCartagra(r); break;
        case LucaGame::Lunaria: rulesOfLunaria(r); break;
        case LucaGame::Loopers: rulesOfLoopers(r); break;
        case LucaGame::SummerPocketsRB: rulesOfSummerPocketsRB(r); break;
        default: break;
    }
    return r;
}

// Kanon.exe 0x140032b60.
MessageLog::MessageLog(Engine& engine)
    : Task(*checked(engine).tasks),
      engine_(engine),
      text_(engine),
      entry_(engine),
      bar_(engine),
      speaker_{Image(engine), Image(engine)},
      speaker2_{Image(engine), Image(engine)},
      paper_(engine),
      hints_(engine),
      hints2_(engine),
      page_(engine) {
    pageRules_ = messageLogRulesFor(engine.game);
    holdsLoader = true;                     // +0xd9
    rule(TaskRule::MouseFlicks) = true;     // +0xdb6
    rule(TaskRule::KeepsAutoMode) = true;   // +0xdb8
    // (The exe also sets +0xdba, as in the system menu; nothing reads it.)
    holdsFrames_ = pageRules_.holdsFrames;  // +0x38b4
    touchX_ = touchWidth_ = -1;             // +0x38c0
    if (pageRules_.marked) marked_ = std::make_unique<Marked>(engine);
    guide_ = engine.style->guide;           // +0xc78 to +0xd30, Kanon.exe 0x1400c4690
}

// Kanon.exe 0x140032fa0 (0x140032900). The builder's stack goes with the fiber.
MessageLog::~MessageLog() = default;

int MessageLog::language() const {
    const int now = static_cast<int>(engine_.language);
    return now < languageCount(engine_.game) ? now : 0;
}

// Slot 11, Kanon.exe 0x140032fe0. (The exe also makes its thread's function, lock and stack size here, and sets +0x386c,
// +0x38c8 and +0x38cc to 16 and +0x3890 and +0x3a41 to 0, which nothing reads.)
void MessageLog::init() {
    at386c_ = 0x10;
    outside_ = false;
    titleColour_ = pageRules_.titleColour;
    boxColour_ = pageRules_.boxColour;
    const int margin = (width << 4) / 0x500;
    guide_.bottomMargin = margin;  // +0xd30
    // +0xd2c, which the game's style gives every task: prepareDraw() reads it. Kanon.exe and AIR.exe change it, too.
    topInset_ = pageRules_.marginAbove ? margin : engine_.style->taskD2c;
    markWidth_ = (width * 0xa8) / 0x500;
    textShift_ = pageRules_.textShift;
    touchX_ = pageRules_.touchX, touchWidth_ = pageRules_.touchWidth;
    topMargin_ = pageRules_.topMargin != 0 ? pageRules_.topMargin : (width * 7) / 0x500;
}

// Kanon.exe 0x140033130.
bool MessageLog::open(bool withKey) {
    if (state() == State::Started) {
        if (parent() != nullptr && !ignoresParent && !startedWithParents()) {
            // Started under a parent that is closed: it is left as it is.
        } else {
            end();
        }
    }
    if (engine_.script().history.count == -1) return false;  // 0x140b9f698
    withKey_ = withKey;
    start();
    return true;
}

// Slot 14, Kanon.exe 0x1400331a0.
void MessageLog::onStart() {
    Input& input = *engine_.input;
    const Style& style = *engine_.style;
    if (pageRules_.endsRunModesFirst) {  // CARTAGRA.exe 0x1400edda0
        const auto* active = dynamic_cast<const Task*>(tasks().active());
        if (active == nullptr || !active->skippingGoesOn) engine_.script().endRunModes();
    }
    topHeight_ = guide_.bottomMargin + guide_.lineHeight;
    if (input.keys.isPressed(bits(Key::Up, Key::PageUp))) input.hideCursor();
    at386c_ = 0x10;
    at3874_ = 0;
    linesReady_ = 0;
    pageDrawnHidden_ = false;
    slidesOut_ = false;
    takesInput = true;
    tasks().findActive();
    playing_ = -1;
    nextPlaying_ = -1;
    voices_.assign(0x10000, 0);     // 0x40000 bytes of the store +0x3a28 (0x50000), cleared below in the exe
    voiceGaps_.assign(0x10000, 0);  // 0x20000 bytes
    lines_ = Lines::None;
    textSize_ = style.textSize;
    textSpacing_ = style.letterSpacing;
    lineSpacing_ = style.lineSpacing;
    lineWidth_ = style.textWidth;
    gap_[static_cast<size_t>(language())] = 0;
    setUpPage();
    // 0x140162720 gives the text a store of its own for 100 characters a line here; Text keeps its lines itself.
    text_.onScroll = [this](Text& text, int scroll, int boxHeight, int) { drawBehindLines(text, scroll, boxHeight); };

    entry_.create(here(lineWidth_), 200, 0);
    entry_.height = text_.height;
    entry_.lineSpacing = text_.lineSpacing;
    entry_.nameBeside = text_.nameBeside;
    entry_.quoteIndent = text_.quoteIndent;
    entry_.nameInBrackets = text_.nameInBrackets;
    entry_.indent = text_.indent;
    entry_.nameWidth = text_.nameWidth;
    entry_.nameColumn = text_.nameColumn;
    entry_.nameGap = text_.nameGap;
    entry_.alphaColours = text_.alphaColours;
    entry_.skipWideSpaces = text_.skipWideSpaces;
    entry_.dropLowLines = text_.dropLowLines;
    // (0x1401628e0: the second text writes its characters into the first one's store.)
    entry_.maxTakenBack = text_.maxTakenBack;
    entry_.language = static_cast<int>(engine_.language);
    // (Kanon.exe 0x1400334d0 to 0x1400335a0 gives the second text the first one's four pictures of characters, each as a picture of
    // its own. Only their sizes matter: this text is laid out and never drawn.)
    entry_.icons = text_.icons;

    const Image& window = engine_.messageWin().window;
    windowShown_ = !(window.stateNow() == -1 || !window.visible ||
                     (window.alpha.state == Fader<int>::Rising && window.alpha.delay != 0.0f));
    // (+0xda4 = 1, which nothing is known to read.)
    dragFrom_ = -1.0f;
    glide_ = 0.0f;
    closeAreas_.unlink();
    areas_.unlink();
    {
        const int strip = ((guide_.down + guide_.lineHeight) * 3) / 2;
        closeAreas_.add(0, {static_cast<float>(-width), static_cast<float>(height - strip - style.guide.bottomMargin),
                            static_cast<float>(width * 2), static_cast<float>(strip)});
    }
    areas_.add(2, {0.0f, 0.0f, 40.0f, static_cast<float>(height)});
    closing_ = 0;
    noKeyAtStart_ = (input.keys.pressed & ~input.keys.used) == 0;
    wait_ = 0;
    barDrag_ = 0;
    pageY_ = 0;
    dragState_ = 0;
    putAt(closeSlide_, 0, engine_.motionRules);
    leaving_ = false;
    startsSaveData_ = false;
    linesReady_ = 0;

    // The exe's thread (0x14024cdf0 with the function INIT made, stack 0x20000, priority -2) begins here if the last one
    // has ended.
    if (!building()) {
        builder_.create(0x20000, [this] { buildLines(); });
    }
    scriptWaits = false;
    pageOpen_ = false;
    pageFade_.reset();
    pageAlpha_.reset();
    Pointers& pointers = input.pointers;
    pointers.use();
    input.keys.use(input.keys.held);
    if (!pageRules_.endsRunModesFirst) engine_.script().endRunModes();  // 0x140593b40 to 0x140583b17, 0x1400a1180, 0x140095770
    page_.release();                 // 0x140287c10 makes the render anew
    input.keys.use(input.keys.held & bit(Key::M));
}

// Slot 1, Kanon.exe 0x1400338f0: the key that changes the language works while nothing moves. The builder's frame is
// run from here, too.
void MessageLog::beforeFibers() {
    runBuilder();
    if (!hasFocus()) return;
    closeSlide_.look(engine_.motion, engine_.motionRules);
    if (static_cast<float>(closeSlide_.value()) != 0.0f) return;
    pageFade_.look(engine_.motion, engine_.motionRules);
    if (pageFade_.busy()) return;
    pageAlpha_.look(engine_.motion, engine_.motionRules);
    if (pageAlpha_.busy() || (pageRules_.languageWaitsForFlash && flashing_ != 0)) return;
    engine_.languageIndicator().nextLanguage();  // 0x14009fca0
}

// ---- the builder ------------------------------------------------------------------------------------------------------

// The exe's thread runs beside the game and lays out hundreds of entries within a frame or two. Here the builder gets a turn in
// every frame of the task, before the tasks run. fitted: of 8 ms at most, which keeps the frames short.
void MessageLog::runBuilder() {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(8);
    while (building()) {
        builder_.run();
        if (std::chrono::steady_clock::now() >= until) break;
    }
}

void MessageLog::builderPause() {
    if (Fiber::running() == &builder_) Fiber::yield();
}

// Kanon.exe 0x14003e100: waits for the thread's end. Here the builder is run to its end.
void MessageLog::joinBuilder() {
    while (building()) builder_.run();
}

// ---- small pieces of main() ---------------------------------------------------------------------------------------------

float MessageLog::lineAtY(float y) {
    const float pixels = text_.scrollPixels();
    const float line = text_.lineAt(static_cast<float>(here(gap_)) + ((pixels + y) - static_cast<float>(text_.y)));
    return static_cast<float>(static_cast<int>(line));
}

void MessageLog::chosenToEntryStart() {
    while (!rawLine(static_cast<int>(chosenLine_)).rubyFull) chosenLine_ = chosenLine_ - 1.0f;
}

bool MessageLog::chosenToEntryStartChecked() {
    while (!rawLine(static_cast<int>(chosenLine_)).rubyFull) {
        chosenLine_ = chosenLine_ - 1.0f;
        if (chosenLine_ < 0.0f) {
            chosenLine_ = 0.0f;
            return false;
        }
    }
    return true;
}

bool MessageLog::hintPressed(int id) { return hints_.pressed(id) || hints2_.pressed(id); }

void MessageLog::scrollThere(int frames) { text_.scroll.glide(scrollTo_, frames); }

bool MessageLog::pointerInLines(int left, int columnWidth) const {
    const Point at = engine_.input->pointers[0].position;
    return static_cast<float>(left) <= at.x && at.x < static_cast<float>(left + columnWidth) &&
           static_cast<float>(text_.y) <= at.y && at.y < static_cast<float>(text_.y + text_.height);
}

// Kanon.exe 0x140286b30: the pad's stick, up or down: 128 at most, nothing below 32, the rest of 96 as a part of `range`
// (Keys::stickYIn, the same function for every task that scrolls by the stick).
float MessageLog::stickScroll(int range, int) const { return engine_.input->keys.stickYIn(range); }

// ---- MAIN ---------------------------------------------------------------------------------------------------------------

// The first part of Kanon.exe 0x140033980 (to 0x140033fe0): the page waits for its first screen of lines and comes in.
// True: the player closed it meanwhile.
bool MessageLog::waitForPage() {
    Input& input = *engine_.input;
    const FrameClock& clock = *engine_.clock;

    // Until the builder has ended or the first screen of lines is laid out. (The exe asks the thread first, then the
    // lines; an ended thread ends the wait at once.)
    for (bool first = true;; first = false) {
        if (!building()) break;
        if (!first) Fiber::yield();
        // fitted: the exe shows the page while its thread is still at the entries further up. Until the thread has ended the
        // lines have no lasting places in the store, which in the exe is over before the page can be seen; here it is waited for.
        const bool ready = lines_ == Lines::PageReady && !building();
        chosenAt_ = clock.counter() - kPulseOpen;
        if (ready) break;
    }

    areas_.add({.id = 1, .box = [this] { return text_.barTouch(); }});  // 0x14003e190
    if (!withKey_) {
        putAt(pageFade_, height, engine_.motionRules);
        pageFade_.rise(12);
    } else {
        putAt(pageAlpha_, 0xff, engine_.motionRules);
        pageAlpha_.rise(16);
    }

    for (;;) {
        pageFade_.look(engine_.motion, engine_.motionRules);
        if (!pageFade_.busy()) {
            pageAlpha_.look(engine_.motion, engine_.motionRules);
            if (!pageAlpha_.busy() && !building()) return false;
        }
        pageAlpha_.look(engine_.motion, engine_.motionRules);
        const Point pointer = input.pointers[0].position;
        // While it fades in, the mouse chooses the entry it is over.
        if (pageAlpha_.busy() && input.device == Device::Mouse && static_cast<float>(touchX_) <= input.mouse.x &&
            input.mouse.x < static_cast<float>(touchWidth_ + touchX_) && static_cast<float>(text_.y) <= pointer.y &&
            pointer.y < static_cast<float>(text_.height + text_.y) && pointer.y < static_cast<float>(height - topHeight_)) {
            const float before = chosenLine_;
            chosenLine_ = lineAtY(input.mouse.y);
            if (0.0f <= chosenLine_) {
                chosenToEntryStart();
                if (static_cast<float>(static_cast<int>(before)) != chosenLine_) chosenAt_ = clock.counter() - kPulseChosen;
            }
        }
        if (input.keys.isPressed(kCloseKeys) || input.mouse.right.clicked()) {
            // 0x140037c9b: the fader that brings the page in is at its end at once.
            input.keys.use(input.keys.held & kCloseKeys);
            engine_.sound->system().play({.id = kSoundClose, .mode = -1});
            Fader<int>& fader = withKey_ ? pageAlpha_ : pageFade_;
            fader.look(engine_.motion, engine_.motionRules);
            fader.finish();
            return true;
        }
        chosenAt_ = clock.counter() - kPulseOpen;
        Fiber::yield();
    }
}

// Kanon.exe 0x140037d60 to the end of 0x140033980: the page goes, and the task ends.
void MessageLog::closeNow() {
    Input& input = *engine_.input;
    Pointer& p0 = input.pointers[0];
    input.keys.use(input.keys.held);  // (the exe ors the keys of two actions in first, which are among them)
    if (holdsFrames_) engine_.images->framesStandStill = false;
    leaving_ = true;
    if (p0.down && !p0.used) p0.used = true;
    if (0.0f <= playingLine_) engine_.sound->voice(0).stop(4);

    Fader<int>& cover = engine_.app().blackOver();  // 0x140522230
    cover.look(engine_.motion, engine_.motionRules);
    if (cover.value() == 0) {
        bool fades = false;
        if (closing_ == 0 && idle(pageFade_) && !slidesOut_) {
            pageAlpha_.fall(16, engine_.motionRules);
            fades = true;
        }
        if (!fades) {
            if (idle(pageFade_)) putAt(pageFade_, height, engine_.motionRules);
            pageFade_.fall(12, engine_.motionRules);
            offAtOnce(pageAlpha_);
        }
        for (;;) {
            pageFade_.look(engine_.motion, engine_.motionRules);
            if (!pageFade_.busy()) {
                pageAlpha_.look(engine_.motion, engine_.motionRules);
                if (!pageAlpha_.busy() && !building()) break;
            }
            Fiber::yield();
        }
    }

    end();
    input.pointers.use();
    if (startsSaveData_) {
        SaveDataMan& saves = engine_.saveDataMan();  // 0x141159750
        while (saves.startedWithParents()) Fiber::yield();
        saves.setMode(5);
        saves.start();
    }
    closing_ = 0;
    slidesOut_ = false;
    joinBuilder();
}

// Kanon.exe 0x140035b1f to 0x140037c95: the player said yes. The screen goes black in 20 frames and the music with it,
// the pictures are put back, and the script goes back so many entries.
void MessageLog::goBackToChosen() {
    Fader<int>& cover = engine_.app().blackOver();
    putAt(cover, 0xff, engine_.motionRules);
    cover.rise(20);
    engine_.sound->music().fadeOut(20);
    for (;;) {
        cover.look(engine_.motion, engine_.motionRules);
        if (!cover.busy()) break;
        Fiber::yield();
    }
    Screen& screen = engine_.screen();
    for (int group = 0; group < pageRules_.pictureGroups; ++group) screen.initPicture(group, -1);
    for (int i = 0; i < 0x20; ++i) {
        Layer& layer = screen.layer(i);
        const uint8_t stop = layer.asked.stop;
        if (layer.anythingAsked()) layer.clearAsked();
        layer.asked.stop = stop;
        layer.asked.init = true;
        layer.asked.x = kUnset;
        layer.asked.y = kUnset;
    }
    screen.showPicture(kBlackPicture, 0);
    engine_.messageWin().close(-1, false);
    engine_.selectWin().end();
    engine_.script().goBackFromLog(hasHistory_);
    engine_.script().marks.autoMode = 0;  // 0x140583b08
    offAtOnce(pageFade_);
    while (building()) Fiber::yield();
    joinBuilder();
}

// Slot 12, Kanon.exe 0x140033980.
void MessageLog::main() {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    Pointers& pointers = input.pointers;
    Pointer& p0 = pointers[0];
    const FrameClock& clock = *engine_.clock;
    SoundChannel& sounds = engine_.sound->system();
    const bool stickIsDirection = input.options().stickIsDirection;
    const uint64_t upKeys = bit(Key::Up) | (stickIsDirection ? bit(Key::StickUp) : 0);
    const uint64_t downKeys = bit(Key::Down) | (stickIsDirection ? bit(Key::StickDown) : 0);
    const auto offset = [this] { return Point{x(), y()}; };  // where 0x1402a6ea0 takes the running task to stand

    pageOpen_ = true;
    scriptWaits = true;
    builderAsked_ = 0;

    if (waitForPage()) {
        closeNow();
        return;
    }

    for (bool first = true;; first = false) {
        if (leaving_) break;
        if (!first) Fiber::yield();

        const int left = touchX_ < 0 ? text_.x - 0x1e : touchX_;
        const int columnWidth = touchWidth_ < 1 ? text_.width + 0x1e : touchWidth_;
        const int lang = language();
        const int gap = gap_[static_cast<size_t>(lang)], above = above_[static_cast<size_t>(lang)];
        if (holdsFrames_) engine_.images->framesStandStill = closing_ == 0;
        if (!pointers.down()) {
            if (barDrag_ != 0 && touching(p0)) p0.used = true;
            barDrag_ = 0;
        }

        // The voices of the entry that is being heard, one after the other.
        if (0.0f <= playingLine_ && -1 < playing_) {
            SoundChannel& voice = engine_.sound->voice(0);
            if (!voice.busy()) {
                const double since = voice.sinceEnd();
                const size_t now = static_cast<size_t>(playing_);
                if (static_cast<float>(voiceGaps_[now]) <= static_cast<float>(since)) {
                    playing_ = playing_ + 1;
                    if (voices_[now + 1] == 0) {
                        playingLine_ = -1.0f;
                        playing_ = -1;
                    } else {
                        voice.play({.id = voices_[now + 1], .mode = -1});
                    }
                }
            }
        }

        // The page is pushed up from its bottom edge: far or fast enough closes it, else it comes back.
        if (closing_ < 1) {
            if (closing_ < 0) {
                closeSlide_.stepOwn(engine_.motion, engine_.motionRules);
                if (!closeSlide_.busy()) {
                    closing_ = 0;
                    continue;
                }
            }
        } else {
            if (pointers.down()) putAt(closeSlide_, static_cast<int>(pointers.dragY()), engine_.motionRules);
            if (!pointers.down() && !(input.options().wheelTurnsPages && 0 < input.mouse.wheel) && !pointers.flicksUp()) {
                closeSlide_.look(engine_.motion, engine_.motionRules);
                const int pushed = closeSlide_.value();
                const float speed = p0.used ? 0.0f : larger(p0.mean.y, p0.movement.y);
                if ((pushed < height / -3 && !(!p0.used && 0.0f < speed)) || (!p0.used && speed < -10.0f)) {
                    sounds.play({.id = kSoundClose, .mode = -1});
                    break;
                }
                closeSlide_.look(engine_.motion, engine_.motionRules);
                closeSlide_.glide(0, (closeSlide_.value() * -0xc) / height, 0);
                closing_ = -1;
                if (touching(p0)) {
                    p0.usedFlick = true;
                    if (p0.down || p0.tap) p0.usedDragY = true;
                }
            }
        }

        if (!hasFocus()) continue;
        // Kanon.exe 0x140224fa0: every row of the task.
        hints_.update(barDrag_ == 0);
        hints2_.update(barDrag_ == 0);
        if (GuideButtons::anyBusy(engine_)) continue;

        if (wait_ != 0) wait_ = wait_ - 1;

        if (closing_ == 0) {
            if (keys.isPressed(kCloseKeys) || hints2_.pressed(kHintClose) || input.mouse.right.clicked()) {
                // 0x1400378fd
                if (keys.isPressed(kPadClose)) slidesOut_ = true;
                keys.use(keys.held & kCloseKeys);
                sounds.play({.id = kSoundClose, .mode = -1});
                offAtOnce(pageFade_);
                putAt(pageAlpha_, 0xff, engine_.motionRules);
                break;
            }

            // The line at the top: where the text stands, or where it scrolls to.
            float top = scrollNow();
            text_.scroll.look(engine_.motion, engine_.motionRules);
            if (text_.scroll.busy()) {
                if (!keys.isRepeated(upKeys) && !keys.isRepeated(downKeys)) continue;
                text_.scroll.look(engine_.motion, engine_.motionRules);
                top = text_.scroll.state == Fader<float>::Holding && text_.scroll.length != 0.0f ? text_.scroll.to : text_.scroll.held;
            }

            // The scroll bar: a press beside its thumb puts the text there, the thumb is dragged.
            if (!(0.0f <= dragFrom_) && closing_ == 0) {
                const int area = areas_.under(pointers, offset());
                if ((pointers.down() && area == 1) || barDrag_ != 0) {
                    glide_ = 0.0f;
                    // The bar's top and length as Text keeps them for the drawing (T +0x3e6, +0x3e8, 16 bits each): with
                    // ScrollBar::touchY 0 and a height of its own, as here, they are these.
                    const float barTop = static_cast<float>(static_cast<int>(static_cast<int16_t>(text_.barTouch().y)));
                    const float barLength = static_cast<float>(static_cast<int>(static_cast<int16_t>(text_.bar.height)));
                    const TouchAreas::Box thumb = text_.thumb();
                    float at = (p0.position.y - barTop) - thumb.height * 0.5f;
                    const int range = static_cast<int>(barLength - thumb.height);
                    const int bottom = text_.firstLineToFit(gap / 2 + above);
                    // Kanon.exe 0x1402a6a00: the pointer is on the thumb.
                    const bool onThumb = thumb.x + x() <= p0.position.x && p0.position.x < thumb.width + 0.0f + (thumb.x + x()) &&
                                         thumb.y + y() <= p0.position.y && p0.position.y < thumb.height + 0.0f + (thumb.y + y());
                    if (!onThumb && barDrag_ != 2) {
                        float part = 0.0f;
                        if (0.0f <= at) part = at;
                        const float whole = static_cast<float>(range);
                        at = whole;
                        if (part <= whole) at = part;
                        scrollTo_ = (at * static_cast<float>(bottom)) / whole;
                        barDrag_ = 1;
                    } else {
                        if (static_cast<unsigned>(barDrag_) < 2) {
                            barGrab_ = at;
                            float taken = at;
                            if (at < 0.0f) {
                                barGrab_ = 0.0f;
                                taken = 0.0f;
                            }
                            if (static_cast<float>(range) < taken) barGrab_ = static_cast<float>(range);
                            barFrom_ = scrollTo_;
                        }
                        const float end = static_cast<float>(bottom);
                        at = ((at - barGrab_) * end) / static_cast<float>(range) + barFrom_;
                        scrollTo_ = at;
                        if (at < 0.0f) {
                            scrollTo_ = 0.0f;
                            at = 0.0f;
                        }
                        if (end < at) scrollTo_ = end;
                        barDrag_ = 2;
                    }
                    scrollThere(0);
                }
            }
            if (barDrag_ != 0) continue;

            // ---- fingers: the page is taken at its bottom edge, the text is dragged, a flick upwards closes the page
            if (pointers.pressed()) {
                atBottom_ = top == static_cast<float>(bottomLine_);
                if (glide_ != 0.0f) {
                    glide_ = 0.0f;
                    if (p0.down || p0.tap) p0.usedTap = true;
                    if (touching(p0)) p0.usedPress = true;
                }
            }
            if (pointers.pressed() && closeAreas_.under(pointers, offset()) == 0) closing_ = 1;

            bool flickCloses = false;
            if (input.device != Device::Mouse || input.options().mouseGestures) {
                bool asksFlick;
                if (dragFrom_ == -2.0f && !pointers.down()) dragFrom_ = -1.0f;
                if (dragFrom_ == -1.0f && pointers.down() &&
                    std::abs(larger(p0.mean.x, p0.movement.x)) < std::abs(larger(p0.mean.y, p0.movement.y))) {
                    // It moves up or down.
                    if (closing_ == 0) {
                        if (pointerInLines(left, columnWidth)) {
                            dragFrom_ = scrollTo_;
                            dragPixels_ = text_.scrollPixels();
                        }
                        asksFlick = closing_ != 0 || atBottom_;
                    } else {
                        asksFlick = true;
                    }
                } else {
                    asksFlick = closing_ != 0 || atBottom_;
                }
                if (asksFlick && pointers.flicksUp() && dragState_ != 2) {
                    sounds.play({.id = kSoundClose, .mode = -1});
                    putAt(pageFade_, height, engine_.motionRules);
                    offAtOnce(pageAlpha_);
                    flickCloses = true;
                } else if (0.0f <= dragFrom_) {
                    if (!pointers.down() || closing_ != 0 || keys.isHeld(upKeys) || keys.isHeld(downKeys)) {
                        if (0.0f <= dragFrom_) {
                            dragFrom_ = -1.0f;
                            dragState_ = 0;
                        }
                    } else {
                        const float before = scrollNow();
                        text_.scrollTo(dragPixels_ - static_cast<float>(static_cast<int>(pointers.dragY())));
                        scrollTo_ = scrollNow();
                        if (scrollTo_ < 0.0f) {
                            scrollTo_ = 0.0f;
                            scrollThere(0);
                        }
                        if (static_cast<float>(bottomLine_) <= scrollTo_) {
                            scrollTo_ = static_cast<float>(bottomLine_);
                            scrollThere(0);
                        }
                        glide_ = -(p0.used ? 0.0f : larger(p0.mean.y, p0.movement.y));
                        if (pointers.steady()) {
                            const float dragged = !p0.down || p0.usedDragY ? 0.0f : p0.drag.y;
                            if (60.0f < std::abs(dragged)) {
                                dragState_ = 1;
                                if (touching(p0)) p0.usedPress = true;
                            }
                        }
                        if (dragState_ != 0 && scrollNow() != before) dragState_ = 2;
                    }
                }
            }
            if (flickCloses) break;

            // ---- going back to the chosen entry: a long press on it, pad X, Enter, the hint, a tap on its box, a double click
            const auto longPress = [&] {
                return !(p0.stillFor < kLongPress || p0.used || p0.usedLongPress ||
                         (input.device == Device::Mouse && !input.options().mouseGestures));
            };
            // (Where the pointer has rested for 80 units the exe writes a line to the developers' console, 0x1400a1180.)
            bool back = closing_ == 0 && dragState_ == 0 && longPress();
            if (!back) {
                back = ((keys.held & ~(kSticks | bit(Key::PadX))) == 0 && keys.isPressed(bit(Key::PadX))) ||
                       keys.codePressed(Keys::kCodeEnter) || hintPressed(kHintBack) ||
                       (pointers.tapped() && (pointerInChosenBox() || pointerOnJumpMark())) ||
                       (input.mouse.left.doubleClicked && !input.mouse.left.used && !input.mouse.lastWasRight);
            }
            if (back) {
                if (hasHistory_ != 0 && chosenCanBeReturnedTo() && pointers.tapped() && pointerInChosenBox())
                    sounds.play({.id = kSoundBack, .mode = -1});
                hasHistory_ = 0;
                pointed_ = 0;
                bool found = false;
                if (longPress()) {
                    if (pointerInLines(left, columnWidth)) {
                        if (touching(p0)) p0.usedLongPress = true;
                        pointed_ = 1;
                        chosenLine_ = lineAtY(p0.position.y);
                        if (0.0f <= chosenLine_) {
                            chosenToEntryStart();
                            found = true;
                        }
                    }
                } else {
                    // The chosen entry has to be on the screen (0x140039150 without the scrolling, written out).
                    int below = static_cast<int>(scrollTo_);
                    float lineY = static_cast<float>(text_.lineTop(below));
                    const float bottom = static_cast<float>(text_.height + text_.y);
                    if ((static_cast<float>(text_.lineHeight(rawLine(below))) + lineY) - 1.0f < bottom) {
                        do {
                            lineY = lineY + static_cast<float>(text_.lineHeight(rawLine(below)));
                            ++below;
                            if (text_.lineCount <= below) {
                                below = text_.lineCount - 1;
                                break;
                            }
                        } while ((static_cast<float>(text_.lineHeight(rawLine(below))) + lineY) - 1.0f < bottom);
                    }
                    const int chosenEnd = entryEnd(static_cast<int>(chosenLine_));
                    const int chosenTop = text_.lineTop(static_cast<int>(chosenLine_));
                    found = chosenTop <= text_.height + text_.y && 0.0f <= chosenLine_ && static_cast<int>(top) <= chosenEnd &&
                            chosenLine_ <= static_cast<float>(below);
                }
                if (found) hasHistory_ = text_.lineUser(static_cast<int>(chosenLine_), 1);

                if (hasHistory_ == 0 || !chosenCanBeReturnedTo()) {
                    keys.use(keys.held & bit(Key::Decide));
                } else {
                    bool asks = true;
                    if (pointers.tapped() && pointerOnJumpMark()) builderAsked_ = 1;  // the mark shows it
                    if (pointers.tapped() && pointerInChosenBox()) {
                        // The entry's box shows the tap first: the drawing counts it down (0x14034fe60).
                        builderAsked_ = 1;
                        do Fiber::yield();
                        while (0 < builderAsked_);
                    } else if (input.mouse.left.doubleClicked && !input.mouse.left.used && !input.mouse.lastWasRight) {
                        if (!pointerInLines(left, columnWidth)) {
                            asks = false;
                        } else {
                            sounds.play({.id = kSoundBack, .mode = -1});
                            flashing_ = 0x13;
                            do {
                                Fiber::yield();
                                flashing_ = flashing_ - 1;
                            } while (flashing_ != 0);
                        }
                    } else if (!hints_.pressed(kHintBack)) {
                        sounds.play({.id = kSoundBack, .mode = -1});
                        flashing_ = 0x13;
                        do {
                            Fiber::yield();
                            flashing_ = flashing_ - 1;
                        } while (flashing_ != 0);
                    }
                    if (!asks) continue;

                    Dialog& dialog = engine_.dialog();
                    dialog.shadeAtOnce(engine_.style->pageShade);
                    dialog.ask(Dialog::kQuestion, dialog.fixedText(FixedText::AskJumpToMessage), -1, 0);
                    while (dialog.open()) Fiber::yield();
                    if (dialog.answer == 1) {
                        goBackToChosen();
                        break;
                    }
                }
                builderAsked_ = 0;
            }

            // ---- the chosen entry's voice: Enter, space, pad A, the hint
            if (((keys.held & ~(kSticks | kPlayKeys)) == 0 && keys.isPressed(kPlayKeys)) || hintPressed(kHintPlay)) playChosen(top);

            // ---- another entry, another page, the stick, the wheel
            mouseOn_ = 0;
            if ((keys.held & ~keys.used & kPageDown) == 0 && keys.isRepeated(upKeys)) {
                chooseAbove(top);
            } else if ((keys.repeated & ~keys.used & kPageUp) != 0 && !pointers.down()) {
                glide_ = 0.0f;
                if (scrollTo_ != 0.0f) {
                    if (keys.isHeld(bit(Key::PageUp))) input.hideCursor();
                    sounds.play({.id = kSoundMove, .mode = -1});
                    scrollTo_ = scrollTo_ - 12.0f;
                    float whole = 0.0f;
                    std::modf(scrollTo_, &whole);
                    if (whole != 0.0f) scrollTo_ = static_cast<float>(static_cast<int>(scrollTo_) + 1);
                    if (scrollTo_ < 0.0f) scrollTo_ = 0.0f;
                    scrollThere(0);
                }
            } else if (keys.isRepeated(downKeys)) {
                chooseBelow();
            } else if (input.mouse.wheel < 1 || scrollTo_ != static_cast<float>(bottomLine_)) {
                if ((keys.held & ~(kSticks | kPageDown)) == 0 && keys.isRepeated(kPageDown) && !pointers.down()) {
                    glide_ = 0.0f;
                    if (scrollTo_ < static_cast<float>(bottomLine_)) {
                        if (keys.isHeld(bit(Key::PageDown))) input.hideCursor();
                        sounds.play({.id = kSoundMove, .mode = -1});
                        scrollTo_ = scrollTo_ + 11.0f;
                        float whole = 0.0f;
                        std::modf(scrollTo_, &whole);
                        if (whole != 0.0f) scrollTo_ = static_cast<float>(static_cast<int>(scrollTo_));
                        if (static_cast<float>(bottomLine_) < scrollTo_) scrollTo_ = static_cast<float>(bottomLine_);
                        scrollThere(0);
                    }
                } else {
                    const int range = (height * 0x2e) / 0x220;
                    if (!stickIsDirection && !keys.stickYUsed && stickScroll(range, 0) != 0.0f) {
                        glide_ = 0.0f;
                        const float by = keys.stickYUsed ? 0.0f : stickScroll(range, 0);
                        text_.scrollTo(static_cast<float>(static_cast<int>(text_.scrollPixels()) + static_cast<int>(by)));
                        scrollTo_ = scrollNow();
                        if (scrollTo_ < 0.0f) {
                            scrollTo_ = 0.0f;
                            scrollThere(0);
                        }
                        if (static_cast<float>(bottomLine_) <= scrollTo_) {
                            scrollTo_ = static_cast<float>(bottomLine_);
                            scrollThere(0);
                        }
                    } else if (input.mouse.wheel != 0) {
                        glide_ = 0.0f;
                        scrollTo_ = static_cast<float>(input.mouse.wheel) + top;
                        if (scrollTo_ < 0.0f) {
                            scrollTo_ = 0.0f;
                            scrollThere(0);
                        }
                        if (static_cast<float>(bottomLine_) <= scrollTo_) scrollTo_ = static_cast<float>(bottomLine_);
                        scrollThere(0);
                    }
                }
            } else {
                glide_ = 0.0f;
            }

            followMouse(left, columnWidth);

            // A press on an entry chooses it.
            if (pointers.anyPress() && areas_.under(pointers, offset()) == -1 && !hints_.held() && !hints2_.held() &&
                static_cast<float>(left) <= p0.position.x && p0.position.x < static_cast<float>(markWidth_ + columnWidth + left) &&
                static_cast<float>((text_.y - above) + gap) <= p0.position.y &&
                p0.position.y < static_cast<float>(above + text_.y + text_.height) &&
                p0.position.y < static_cast<float>(height - topHeight_)) {
                const float line = lineAtY(p0.position.y);
                if (-1 < static_cast<int>(line)) {
                    chosenLine_ = line;
                    if (0.0f <= chosenLine_) {
                        chosenToEntryStartChecked();
                        chosenAt_ = clock.counter() - kPulseChosen;
                    }
                }
            }
        }

        // 0x140037209, also while the page is pushed up: a tap on an entry or on its speaker's mark plays its voice.
        if (pointers.tapped() && ((static_cast<float>(left) <= p0.position.x && p0.position.x < static_cast<float>(columnWidth + left) &&
                                   p0.position.y < static_cast<float>(height - topHeight_)) ||
                                  pointerOnMark())) {
            const int line = static_cast<int>(lineAtY(p0.position.y));
            const int voice = -1 < line && line < text_.lineCount && !text_.ring().empty() ? kFirstVoice - numberedLine(line).user[0] : 0;
            if (0 < voice) {
                nextPlaying_ = voice;
                playing_ = voice;
                if (playingLine_ < 0.0f) {
                    for (int i = 0; i < SoundPlayer::kVoices; ++i) engine_.sound->voice(i).fadeOutStop(8);
                }
                engine_.sound->voice(0).play({.id = voices_[static_cast<size_t>(playing_)], .mode = -1});
                chosenLine_ = static_cast<float>(line);
                playingLine_ = static_cast<float>(line);
                if (0.0f <= chosenLine_) {
                    chosenToEntryStartChecked();
                    chosenAt_ = clock.counter() - kPulseChosen;
                }
            }
        }
        // A finger that rests on the chosen entry keeps its light from pulsing.
        if (pointers.down() && areas_.under(pointers, offset()) == -1 && !hints_.held() && !hints2_.held() &&
            static_cast<float>(left) <= p0.position.x && p0.position.x < static_cast<float>(columnWidth + left) &&
            p0.position.y < static_cast<float>(height - topHeight_)) {
            int line = static_cast<int>(lineAtY(p0.position.y));
            for (int64_t i = line; !rawLine(line).rubyFull;) {
                --line;
                --i;
                if (i < 0) {
                    line = 0;
                    break;
                }
            }
            if (chosenLine_ == static_cast<float>(line)) chosenAt_ = clock.counter() - kPulseChosen;
        }

        // The text goes on by itself after a drag, slower with every frame.
        if (dragFrom_ == -1.0f) {
            const bool byTime = pageRules_.glidesByTime;
            const double slower = byTime ? (clock.unitsPerFrame() * 1280.0) / static_cast<double>(width)
                                         : (static_cast<double>(width) * clock.unitsPerFrame()) / 1280.0;
            float speed = glide_;
            if (0.0f < speed) {
                int by;
                if (byTime) {
                    const float most = static_cast<float>((height * 80) / 720);
                    by = static_cast<int>(static_cast<double>(std::min(most, speed)) * clock.unitsPerFrame());
                } else {
                    by = static_cast<int>(std::min(static_cast<float>((height * 0x2e) / 0x220), speed));
                }
                text_.scrollTo(static_cast<float>(static_cast<int>(text_.scrollPixels()) + by));
                scrollTo_ = scrollNow();
                if (0.0f <= scrollTo_) {
                    speed = glide_;
                } else {
                    scrollTo_ = 0.0f;
                    scrollThere(0);
                    speed = 0.0f;
                    glide_ = 0.0f;
                }
                if (static_cast<float>(bottomLine_) <= scrollTo_) {
                    scrollTo_ = static_cast<float>(bottomLine_);
                    scrollThere(0);
                    speed = 0.0f;
                    glide_ = 0.0f;
                }
                speed = static_cast<float>(static_cast<double>(speed) - slower);
                glide_ = speed;
                if (0.0f <= speed) continue;
                glide_ = 0.0f;
                speed = 0.0f;
            }
            if (speed < 0.0f) {
                float by;
                if (byTime) {
                    // Upwards the time is in the limit only, not in the speed: CARTAGRA.exe 0x1400415fd, as it stands.
                    const double most = ((clock.unitsPerFrame() * -80.0) * static_cast<double>(height)) / 720.0;
                    by = static_cast<double>(speed) < most ? static_cast<float>(most) : speed;
                } else {
                    by = std::max(static_cast<float>((height * -0x2e) / 0x220), speed);
                }
                text_.scrollTo(static_cast<float>(static_cast<int>(text_.scrollPixels()) + static_cast<int>(by)));
                scrollTo_ = scrollNow();
                if (scrollTo_ < 0.0f) {
                    scrollTo_ = 0.0f;
                    scrollThere(0);
                    glide_ = 0.0f;
                }
                if (static_cast<float>(bottomLine_) <= scrollTo_) {
                    scrollTo_ = static_cast<float>(bottomLine_);
                    scrollThere(0);
                    glide_ = 0.0f;
                }
                scrollThere(0);
                glide_ = static_cast<float>(slower + static_cast<double>(glide_));
                if (0.0f < glide_) glide_ = 0.0f;
            }
        }
    }

    closeNow();
}

// Kanon.exe 0x1402a6ac0 with the box at +0x1084c.
bool MessageLog::pointerInChosenBox() const {
    const std::array<int32_t, 4>& box = chosenBoxes_[0];
    const Point at = engine_.input->pointers[0].position;
    float left = static_cast<float>(box[0]) - 0.0f, top = static_cast<float>(box[1]) - 0.0f;
    if (const FiberTask* task = engine_.tasks->current()) {
        left = left + task->x();
        top = top + task->y();
    }
    return !(at.x < left || static_cast<float>(box[2]) + 0.0f + left <= at.x || at.y < top) &&
           at.y < static_cast<float>(box[3]) + 0.0f + top;
}

// Kanon.exe 0x140035d6a: the chosen entry's voice, if the entry is on the screen. `top`: the line at the top.
void MessageLog::playChosen(float top) {
    int below = static_cast<int>(scrollTo_);
    float lineY = static_cast<float>(text_.lineTop(below));
    const float bottom = static_cast<float>(text_.height + text_.y);
    if ((static_cast<float>(text_.lineHeight(rawLine(below))) + lineY) - 1.0f < bottom) {
        do {
            lineY = lineY + static_cast<float>(text_.lineHeight(rawLine(below)));
            ++below;
            if (text_.lineCount <= below) break;
        } while ((static_cast<float>(text_.lineHeight(rawLine(below))) + lineY) - 1.0f < bottom);
    }
    const int chosenEnd = entryEnd(static_cast<int>(chosenLine_));
    const int chosenTop = text_.lineTop(static_cast<int>(chosenLine_));
    if (!(chosenTop <= text_.height + text_.y && 0.0f <= chosenLine_ && static_cast<int>(top) <= chosenEnd &&
          chosenLine_ <= static_cast<float>(below)))
        return;
    const int voice = kFirstVoice - text_.lineUser(static_cast<int>(chosenLine_), 0);
    if (0 < voice) {
        nextPlaying_ = voice;
        playing_ = voice;
        if (playingLine_ < 0.0f) engine_.scriptSounds().stopVoices();  // 0x14009b640
        engine_.sound->voice(0).play({.id = voices_[static_cast<size_t>(playing_)], .mode = -1});
        engine_.input->pointers.use();
        playingLine_ = chosenLine_;
        chosenAt_ = engine_.clock->counter() - kPulsePlayed;
    }
}

// Kanon.exe 0x140035fc2 to 0x1400362b4 and 0x140036cb1: the up key chooses the entry above the chosen one, or the last
// one on the screen if the chosen one is not there, and scrolls to it in 8 frames.
bool MessageLog::chooseAbove(float top) {
    const float before = chosenLine_;
    const int topLine = static_cast<int>(scrollTo_);
    glide_ = 0.0f;
    const int spacing = text_.lineSpacing;
    float whole = 0.0f;
    const float part = std::modf(scrollTo_, &whole);
    float lineY = -part * static_cast<float>(text_.lineHeight(rawLine(topLine)) + spacing);
    int lastSeen = topLine;
    if (topLine + 1 < text_.lineCount) {
        const float boxHeight = static_cast<float>(text_.height);
        for (int i = topLine;;) {
            lastSeen = i;
            if (boxHeight <= (static_cast<float>(text_.lineHeight(rawLine(i))) + lineY) - 1.0f) break;
            lineY = lineY + static_cast<float>(text_.lineHeight(rawLine(i)) + spacing);
            lastSeen = ++i;
            if (!(i + 1 < text_.lineCount)) break;
        }
    }
    float chosen = chosenLine_;
    int last = lastSeen - 1;
    if ((static_cast<float>(text_.lineHeight(rawLine(lastSeen))) + lineY) - 1.0f < static_cast<float>(text_.height)) last = lastSeen;
    if (chosen < 0.0f || chosen < static_cast<float>(static_cast<int>(top)) || static_cast<float>(last) < chosen) {
        while (0 < last && !rawLine(last).rubyFull) --last;  // (the exe has no end to this but the entry's first line)
        chosenLine_ = static_cast<float>(last);
    } else {
        chosen = chosen - 1.0f;
        chosenLine_ = chosen;
        if (chosen < 0.0f) chosenLine_ = chosen = 0.0f;
        while (!rawLine(static_cast<int>(chosen)).rubyFull) {
            chosen = chosen - 1.0f;
            chosenLine_ = chosen;
            if (chosen < 0.0f) {
                chosenLine_ = chosen = 0.0f;
                break;
            }
        }
        if (!(top <= chosen)) {
            text_.scroll.glide(chosenLine_, keyFrames());
            scrollTo_ = chosenLine_;
        }
    }
    chosenAt_ = engine_.clock->counter() - kPulseChosen;
    if (before == chosenLine_) return false;
    engine_.sound->system().play({.id = kSoundMove, .mode = -1});
    engine_.input->hideCursor();
    return true;
}

// Kanon.exe 0x1400363ea to 0x140036cb1: the down key chooses the entry below, or the first one on the screen, and scrolls
// in 8 frames until its last line is on the screen.
bool MessageLog::chooseBelow() {
    const auto [above, half] = roomBelow();
    const int spacing = text_.lineSpacing;
    const int topLine = static_cast<int>(scrollTo_);
    glide_ = 0.0f;
    const float before = chosenLine_;
    float lineY = static_cast<float>(text_.lineTop(topLine));
    const int count = text_.lineCount;
    int lastSeen = topLine;
    if (topLine + 1 < count) {
        const float bottom = static_cast<float>(text_.height + text_.y);
        for (int i = topLine;;) {
            lastSeen = i;
            if (bottom <= static_cast<float>(text_.lineHeight(rawLine(i))) + lineY + above + half) break;
            lineY = lineY + static_cast<float>(text_.lineHeight(rawLine(i)) + spacing);
            lastSeen = ++i;
            if (!(i + 1 < count)) break;
        }
    }
    const float chosen = chosenLine_;
    float now;
    if (chosen < 0.0f || chosen < static_cast<float>(static_cast<int>(scrollTo_)) || static_cast<float>(lastSeen) < chosen) {
        chosenLine_ = static_cast<float>(static_cast<int>(scrollTo_));
        float whole = 0.0f;
        if (std::modf(scrollTo_, &whole) != 0.0f) chosenLine_ = chosenLine_ + 1.0f;
        now = chosenLine_;
        while (now + 1.0f < static_cast<float>(text_.lineCount)) {
            if (rawLine(static_cast<int>(now)).rubyFull) break;
            now = now + 1.0f;
            chosenLine_ = now;
        }
    } else {
        // Up to the last entry that is laid out.
        const int ready = linesReady_;
        now = chosenLine_ + 1.0f;
        chosenLine_ = now;
        bool found = false;
        while (now < static_cast<float>(ready)) {
            if (rawLine(static_cast<int>(now)).rubyFull) {
                found = true;
                break;
            }
            now = now + 1.0f;
            chosenLine_ = now;
        }
        if (!found) chosenLine_ = now = chosen;
    }

    const int chosenEnd = entryEnd(static_cast<int>(now));
    if (lastSeen <= chosenEnd) {
        const int lines = static_cast<int>(text_.ring().size());
        bool fits = false;
        do {
            int line = static_cast<int>(scrollTo_);
            float whole = 0.0f;
            const float part = std::modf(scrollTo_, &whole);
            float y = -part * static_cast<float>(text_.lineHeight(rawLine(line)) + spacing);
            const float boxHeight = static_cast<float>(text_.height);
            // (The exe goes on until a line reaches the bottom, whatever stands behind the last one.)
            while (line < lines && !(boxHeight <= static_cast<float>(text_.lineHeight(rawLine(line))) + y + above + half)) {
                y = y + static_cast<float>(text_.lineHeight(rawLine(line)) + spacing);
                ++line;
            }
            if (boxHeight <= static_cast<float>(text_.lineHeight(rawLine(line))) + y + above + half) --line;
            if (chosenEnd <= line) {
                fits = true;
                break;
            }
            std::modf(scrollTo_, &whole);
            scrollTo_ = whole + 1.0f;
        } while (scrollTo_ <= static_cast<float>(bottomLine_));
        if (!fits) scrollTo_ = static_cast<float>(bottomLine_);
        float whole = 0.0f;
        if (std::modf(scrollTo_, &whole) != 0.0f) scrollTo_ = static_cast<float>(static_cast<int>(scrollTo_) + 1);
        text_.scroll.look(engine_.motion, engine_.motionRules);
        if (!text_.scroll.busy() || text_.scroll.to != static_cast<float>(bottomLine_)) scrollThere(keyFrames());
    }
    chosenAt_ = engine_.clock->counter() - kPulseChosen;
    if (before == chosenLine_) return false;
    engine_.sound->system().play({.id = kSoundMove, .mode = -1});
    engine_.input->hideCursor();
    return true;
}

// Kanon.exe 0x140036d14 to 0x140036f8a: the mouse chooses the entry it is over, and `mouseOn_` says what of it.
void MessageLog::followMouse(int left, int columnWidth) {
    const Input& input = *engine_.input;
    if (input.device != Device::Mouse) return;
    const int lang = language();
    const int gap = gap_[static_cast<size_t>(lang)], above = above_[static_cast<size_t>(lang)];
    const float mx = input.mouse.x, my = input.mouse.y;
    const bool overLines = !(static_cast<float>(markWidth_ + columnWidth + left) <= mx) && !(my < static_cast<float>((gap - above) + text_.y)) &&
                           !(static_cast<float>(above + text_.y + text_.height) <= my) && !(static_cast<float>(height - topHeight_) <= my);
    if (!overLines && !pointerOnMark()) return;

    const float pixels = text_.scrollPixels();
    const float line = text_.lineAt(((pixels + my) - static_cast<float>(text_.y)) + static_cast<float>(gap));
    chosenLine_ = static_cast<float>(static_cast<int>(line));
    if (!(0.0f <= chosenLine_)) return;
    chosenToEntryStart();
    chosenAt_ = engine_.clock->counter() - kPulseChosen;
    if (static_cast<float>(left) <= mx || pointerOnMark() || pointerOnJumpMark()) {
        mouseOn_ = 2;
        const bool onText = !(mx < static_cast<float>(left) || static_cast<float>(columnWidth + left) <= mx) &&
                            !(my < static_cast<float>((gap - above) + text_.y)) && !(static_cast<float>(above + text_.y + text_.height) <= my);
        if (onText || pointerOnMark() || pointerOnJumpMark()) mouseOn_ = 1;
    }
}

// ---- drawing ------------------------------------------------------------------------------------------------------------

// Slot 3, Kanon.exe 0x140038270: where the page and its text stand in this frame. (The exe locks the lines against its
// builder thread here and in afterCapture(); the builder is a fiber here.)
void MessageLog::prepareDraw() {
    pageY_ = 0;
    pageFade_.stepOwn(engine_.motion, engine_.motionRules);
    pageAlpha_.look(engine_.motion, engine_.motionRules);
    if (pageAlpha_.value() == 0 && !pageAlpha_.busy()) {
        pageFade_.look(engine_.motion, engine_.motionRules);
        if (pageFade_.busy()) pageY_ = pageFade_.value() - height;
        if (idle(pageFade_)) pageY_ = -height;
    }
    if (closing_ != 0) {
        closeSlide_.look(engine_.motion, engine_.motionRules);
        const int pushed = closeSlide_.value();
        pageY_ = pageY_ + (pushed < 1 ? pushed : 0);
    }
    text_.x = (((width - text_.width) + text_.indent) / 2 + textShift_) - text_.indent;
    text_.y = topMargin_ + pageY_ + topInset_;
    if (building()) {
        // While lines are added, each gets its place and the text stays at its end.
        int y = 0;
        for (int i = 0; i < text_.lineCount; ++i) {
            TextLine& line = text_.lines_[static_cast<size_t>(i)];
            line.y = y;
            y = y + text_.lineHeight(line) + text_.lineSpacing;
        }
        const int lang = language();
        const int bottom = text_.firstLineToFit(gap_[static_cast<size_t>(lang)] / 2 + above_[static_cast<size_t>(lang)]);
        text_.bar.firstLine = bottom;
        bottomLine_ = bottom;
        scrollTo_ = static_cast<float>(bottom);
        scrollThere(0);  // the fader's slot 8 (+0x40) with scrollTo_
    }
    pageAlpha_.look(engine_.motion, engine_.motionRules);
    if (pageAlpha_.busy() && closing_ == 0) engine_.app().captureAsked = 2;  // 0x140593b4e
    if (marked_) keepScene();
}

// Slot 17, Kanon.exe 0x140038590: while the page fades, it is drawn over the scene's picture into one of its own.
void MessageLog::afterCapture() {
    pageAlpha_.look(engine_.motion, engine_.motionRules);
    if (!pageAlpha_.busy()) return;
    page_.begin(true);
    engine_.app().sceneCapture.drawPlain();  // 0x140113cd0 of 0x141046190
    drawPage();
    page_.end(true);  // 0x1402715f0 and what follows it: the picture's motion at rest
}

// Slot 18, Kanon.exe 0x140038710.
void MessageLog::draw(DrawStep step) {
    if (step != DrawStep::Menu || !pageOpen_ || pageDrawnHidden_ || !(x() < static_cast<float>(width))) return;
    pageAlpha_.look(engine_.motion, engine_.motionRules);
    if (pageAlpha_.busy()) {
        pageAlpha_.look(engine_.motion, engine_.motionRules);
        page_.drawPlain(pageAlpha_.value());
    } else {
        drawPage();
    }
}

// The names stand in the player's exe, with the screen's width in one of them.
void MessageLog::openNamed(Image& image, uint64_t name) {
    if (name == 0 || !engine_.exe || !identifyExe(*engine_.exe).knownBuild) return;
    std::string file = engine_.exe->string(name);
    if (const size_t at = file.find("%d"); at != std::string::npos) file.replace(at, 2, std::to_string(width));
    if (const std::optional<int> id = engine_.files->find(FileKind::Images, file)) image.open(*id);
}

// Kanon.exe 0x14034ee30, AIR.exe 0x14034e590: the page's pictures, its text and its hints.
void MessageLog::setUpPage() {
    if (pageRules_.wide) return setUpWidePage(*pageRules_.wide);
    if (pageRules_.marked) return setUpMarkedPage(*pageRules_.marked);
    const Style& style = *engine_.style;
    lineSpacing_ = {style.lineSpacing[0], style.lineSpacing[1], style.lineSpacing[0]};
    above_[0] = (width * 10) / 0x500;
    gap_[0] = (width * 6) / 0x500;
    above_[1] = (width * 9) / 0x500;
    gap_[1] = (width * 10) / 0x500;
    above_[2] = above_[0];
    gap_[2] = gap_[0];

    openNamed(paper_, pageRules_.paperName);
    openNamed(bar_, pageRules_.barName);
    // (Kanon.exe 0x14034f04a to 0x14034f13d: until they are read, four pictures get the texture keeper of the fonts, 0x1415b2370,
    // which has no limit. Our textures have one keeper.)
    const int cell = pageRules_.speakerCell, back = cell * -3 / 2, up = cell / -10;
    for (std::array<Image, 2>* pair : {&speaker_, &speaker2_}) {
        openNamed((*pair)[0], pageRules_.speakerName);
        (*pair)[0].setSource(0.0f, 0.0f, static_cast<float>(cell), static_cast<float>(cell));
        (*pair)[0].setPlace2(back, up);
        openNamed((*pair)[1], pageRules_.speakerName);
        (*pair)[1].setCells(cell, cell, 0, 5, 120);  // 0x1401235e0, written out in the exe
        (*pair)[1].setPlace2(back, up);
    }

    // The text is told to show 16 lines, which has no effect on the box, whose height is set. Kanon.exe 0x14034f546, AIR.exe
    // 0x14034eb3d, LUNARiA.exe 0x14034da09, CARTAGRA.exe 0x1403bb1bc.
    setUpLines(at386c_);
    const int textHeight = (((height - topHeight_) - topMargin_) - guide_.bottomMargin) - style.guide.bottomMargin;
    text_.height = textHeight;
    text_.bar.height = textHeight + style.guide.bottomMargin + 5;
    text_.bar.y = -5;
    text_.bar.thumb = 0xffd29600;
    text_.rubyOverhang = style.rubySize;
    addHints();
    textShift_ = -16;
}

void MessageLog::setUpLines(int visibleLines) {
    const Style& style = *engine_.style;
    textSize_ = style.textSize;          // 0x141640420
    textSpacing_ = style.letterSpacing;  // 0x14164042c
    lineWidth_ = style.textWidth;        // 0x141640444
    text_.create(here(lineWidth_), 3000, 0, visibleLines);
    text_.nameBeside = true;
    text_.quoteIndent = false;
    text_.nameInBrackets = false;
    // T +0x2de: both headers have the byte, as the names' gap and as the bar's place at the screen's edge.
    text_.nameGap = true;
    text_.bar.atScreenEdge = true;
    text_.alphaColours = true;
    text_.dropLowLines = 2;
    text_.bar.groove = 0x505050;
    text_.maxTakenBack = language() != 0 ? here(textSize_) * 0xc : 0;
    text_.afterMark = style.afterMark;
    skipsBlankLines_ = true;
    text_.bar.shown = 2;
    text_.bar.x = 0;
    text_.bar.touchX = 4.0f;
    text_.bar.touchY = 0.0f;
}

void MessageLog::addHints() {
    hints_.setUp(GuideButtons::kLeft, true);
    hints2_.setUp(GuideButtons::kRight);
    GuideButtons& playRow = pageRules_.wide && pageRules_.wide->playHintAtLeft ? hints_ : hints2_;
    if (pageRules_.marked && engine_.exe && identifyExe(*engine_.exe).knownBuild) {
        // KOUSAI_TOSHI.exe 0x1403a6bb0 puts what the chosen entry can do at the left.
        hints2_.add(kHintClose, uint64_t{0x4000}, fixedText(*engine_.exe, FixedText::HintClose), 0, -1);
        hints_.add(kHintBack, uint64_t{0x1000}, fixedText(*engine_.exe, FixedText::HintJump), kSoundBack, -1);
        hints_.add(kHintPlay, uint64_t{0x2000}, fixedText(*engine_.exe, FixedText::HintPlayVoice));
    } else if (engine_.exe && identifyExe(*engine_.exe).knownBuild) {
        hints2_.add(kHintClose, uint64_t{0x4000}, fixedText(*engine_.exe, FixedText::HintClose), 0, -1);
        playRow.add(kHintPlay, uint64_t{0x2000}, fixedText(*engine_.exe, FixedText::HintPlayVoice));
    } else {
        hints2_.add(kHintClose, uint64_t{0x4000}, GuideButtons::Texts{}, 0, -1);
        playRow.add(kHintPlay, uint64_t{0x2000}, GuideButtons::Texts{});
    }
}

// Kanon.exe 0x14034f810: the page as it stands.
void MessageLog::drawPage() {
    if (pageFade_.stepOwn(engine_.motion, engine_.motionRules) == 0) {
        if (pageAlpha_.stepOwn(engine_.motion, engine_.motionRules) == 0) return;
    }
    if (!pageOpen_) return;
    if (pageRules_.wide) return drawWidePage(*pageRules_.wide);
    if (marked_) return drawMarkedPage();
    Canvas& canvas = *engine_.canvas;
    paper_.setPlace(0, pageY_);
    paper_.drawRect();
    canvas.clipRect(0, 0, width, (height - guide_.bottomMargin) + pageY_);
    if (text_.queued) text_.layoutQueued();  // T +0x3f0, 0x140171b10
    // (T +0x3ac to +0x3b8, the text's box, are emptied here: drawBox() begins with that.)
    text_.scroll.stepOwn(engine_.motion, engine_.motionRules);
    text_.drawBox(0xff, true);

    const Style& style = *engine_.style;
    const int y = ((height - topHeight_) + style.guide.bottomMargin) + pageY_;
    const std::array<uint32_t, 4>& gold = pageRules_.strip;
    canvas.fillRectAtTask(0.0f, static_cast<float>(y), static_cast<float>(width), static_cast<float>(style.guide.lineHeight), gold, 1);
    const int room = style.guide.lineHeight - bar_.canvasHeight();  // 0x1401108c0
    bar_.setPlace((width - bar_.canvasWidth()) / 2, y + room / 2);
    if (pageRules_.barInStripColours) {
        bar_.drawRect(gold);
    } else {
        // AIR.exe 0x14034ee10 hands this colour to the function that takes an alpha; the number goes on as it is.
        bar_.drawPlain(static_cast<int>(pageRules_.barPlain));
    }
    drawHints();
    canvas.clipShape(0, 0, 0, 0, 0);
}

// Kanon.exe 0x14034fa20.
void MessageLog::drawEntryBox(int x, int y, int boxWidth, int boxHeight, int kind, int read) {
    if ((kind & ~4) == 0) return;
    if (pageRules_.wide) return drawWideEntryBox(*pageRules_.wide, x, y, boxWidth, boxHeight, kind, read);
    Parts& parts = *engine_.parts;
    const float left = static_cast<float>(x - 4), top = static_cast<float>(y - 2);
    const float w = static_cast<float>(boxWidth + 8), h = static_cast<float>(boxHeight - 3);
    const auto ring = [&] {
        parts.frame(8, static_cast<float>(x - 2), static_cast<float>(y), static_cast<float>(boxWidth + 6), static_cast<float>(boxHeight - 5), 3,
                    0xfff2eee8);
    };
    parts.frame(8, left, top, w, h, 4, 0x28000000);
    if (read != 1 && kind == 2) {
        parts.frame(8, left, top, w, h, 1, 0xffffffff);
        ring();
        return;
    }
    const uint32_t colour = read == 1 ? 0xffffffff : static_cast<uint32_t>(kind == 1 ? 100 : 0x87) << 24 | 0xffffff;
    parts.frame(8, left, top, w, h, 1, colour);
    ring();
    if (kind != 3) return;
    parts.frame(8, left, top, static_cast<float>(boxWidth + 10), static_cast<float>(boxHeight - 1), 1, pageRules_.soundingRim);
}

bool MessageLog::mouseOnJumpBox(bool mindsDialog) const {
    const Input& input = *engine_.input;
    const Point mouse{input.mouse.x, input.mouse.y};
    float left = static_cast<float>(chosenBoxes_[0][0]) - 0.0f, top = static_cast<float>(chosenBoxes_[0][1]) - 0.0f;
    if (const FiberTask* task = engine_.tasks->current()) {
        left = left + task->x();
        top = top + task->y();
    }
    const bool over = !(mouse.x < left || static_cast<float>(chosenBoxes_[0][2]) + 0.0f + left <= mouse.x || mouse.y < top) &&
                      mouse.y < static_cast<float>(chosenBoxes_[0][3]) + 0.0f + top;
    if (!over || static_cast<float>(here(above_) + text_.y + text_.height) <= mouse.y) return false;
    // CARTAGRA.exe, LUNARiA.exe, AIR.exe 0x14034f440 (at 0x14034f78e's jumps): nor while a dialog runs (0x1400c55a0 of the
    // dialog, AIR.exe's 0x1400c5c20) or the chosen frame flickers (text +0x150).
    return !(mindsDialog && (engine_.dialog().startedWithParents() || flashing_ != 0));
}

int MessageLog::jumpBoxShine() {
    int shine = 0xff;
    if (builderAsked_ == 1) {
        builderAsked_ = 2;
        tapFlash_ = 12.0;
    }
    if (builderAsked_ == 2 && tapFlash_ != 0.0) {
        const double was = tapFlash_;
        tapFlash_ = was - engine_.clock->units();
        shine = static_cast<int>(static_cast<float>(static_cast<int>(was) & 4) * 0.25f * 127.0f + 128.0f);
        if (tapFlash_ <= 0.0) builderAsked_ = -1;
    }
    return std::min(shine, 0xff);
}

// Kanon.exe 0x14034fe60: the chosen entry's box and, right of it, the box that goes back to the entry.
void MessageLog::drawChosenBox(int x, int y, int boxWidth, int boxHeight, int, int, int, int alpha, bool canReturn) {
    if (pageRules_.wide) return drawWideChosenBox(*pageRules_.wide, x, y, boxWidth, boxHeight, alpha, canReturn);
    Parts& parts = *engine_.parts;
    const Input& input = *engine_.input;
    if ((input.device == Device::Mouse && mouseOn_ != 0) || 0xff < alpha) alpha = 0xff;
    parts.frame(8, static_cast<float>(x - 4), static_cast<float>(y), static_cast<float>(boxWidth + 10), static_cast<float>(boxHeight - 3), 8,
                static_cast<uint32_t>(alpha) << 24 | pageRules_.chosenFrame);

    const TextFont* font = engine_.fonts->find(0x19);
    const LanguageStrings& words = engine_.dialog().fixedText(FixedText::HintJump);  // 0x1410365b0
    const std::u16string& word = words[static_cast<size_t>(language())];
    const Parts::Cell key = Parts::keyCell({289, 1, 31, 22}, engine_.width), keyBase = Parts::keyCell({25, 1, 31, 22}, engine_.width);
    // 0x140521930, 0x140521f98
    const int keyWidth = key.width + 8;
    const int wordWidth = font ? engine_.fonts->width(*font, 25.0f, word) : 0;
    const int inner = wordWidth + keyWidth;
    const int textLeft = (x - 4) + 0x14 + (boxWidth + 10);
    const int textTop = y + 8;
    chosenBoxes_[0] = {textLeft - 0xc, textTop - 4, inner + 0x18, 0x21};

    const float bx = static_cast<float>(textLeft - 0xc), by = static_cast<float>(textTop - 4), bw = static_cast<float>(inner + 0x18);
    const uint32_t dim = 0x7f000000 | pageRules_.jumpBox, full = 0xff000000 | pageRules_.jumpBox;
    bool lit;
    if (!canReturn) {
        parts.frame(4, bx, by, bw, 33.0f, 1, std::array<uint32_t, 4>{dim, dim, dim, dim}, 1);
        lit = builderAsked_ != 0;
    } else {
        parts.frame(4, bx, by, bw, 33.0f, 1, std::array<uint32_t, 4>{full, full, full, full}, 1);
        lit = mouseOnJumpBox(pageRules_.jumpBoxMindsDialog) || builderAsked_ != 0;
    }
    if (lit) {
        const int shine = jumpBoxShine();
        parts.frame(4, bx, by, bw, 33.0f, 9, static_cast<uint32_t>(shine) << 24 | 0xffffff);
    }

    const int wordAlpha = canReturn ? 0xff : 0x80;
    if (font)
        engine_.fonts->draw(*font, static_cast<float>(textLeft + keyWidth), static_cast<float>(textTop), 25.0f,
                            static_cast<uint32_t>(wordAlpha) << 24 | 0xffffff, word);
    if (!parts.padPresent()) {
        // The keyboard's sheet: the key's blank, then its letter. (The exe draws another blank first if the cell is as wide
        // as that one, 22, which it never is.)
        parts.key(1, guide_.icons, keyBase, static_cast<float>(textLeft), static_cast<float>(textTop + 2), wordAlpha);
        parts.key(1, guide_.icons, key, static_cast<float>(textLeft), static_cast<float>(textTop + 2), wordAlpha);
    } else {
        // 0x1403503aa: the picture whose number stands at 0x140bfb734, the pad's X (AIR.exe 0x140c07fac, the same).
        parts.padKey(bit(Key::PadX), static_cast<float>(textLeft), static_cast<float>(textTop - 2), wordAlpha);
    }
}

}  // namespace nyan::luca
