#include "nyan/luca/tasks/boot_logo.hpp"

#include <algorithm>
#include <optional>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kWhite = 65000;  // pictures of one colour, made by the engine
constexpr int kBlack = 65001;
constexpr uint32_t kBlackText = 0xff000000;

// What the exe's own formatting makes of "%s" and "%d".
std::string filledIn(std::string text, const std::string& word, int number) {
    const auto put = [&text](const char* mark, const std::string& what) {
        const size_t at = text.find(mark);
        if (at != std::string::npos) text.replace(at, 2, what);
    };
    put("%s", word);
    put("%d", std::to_string(number));
    return text;
}

}  // namespace

BootLogoRules bootLogoRulesFor(LucaGame game) {
    BootLogoRules rules;
    switch (game) {
        case LucaGame::Kanon:
        case LucaGame::LittleBusters:  // still to come: the values of LITBUS_WIN32.exe
        case LucaGame::Unknown:
            // Kanon.exe 0x1402f8d50, 0x1402f9440; the texts: 0x14001bd80.
            rules.logos = {{kWhite, 0, 600, 60}, {60026, 0, 120, 60}, {60027, 0, 120, 60}, {60025, 0, 120, 60}};
            rules.files = {60025, 60026, 60027};
            rules.texts = {0x140498350, 0x1404988b0, 0x140498670};
            rules.languageKey = BootLogoRules::LanguageKey::WithText;
            rules.overStep = DrawStep::SceneOver;
            break;
        case LucaGame::Air:
            // AIR.exe 0x1402f7d90, 0x1402f8410; the texts: 0x14001c200.
            rules.logos = {{kWhite, 0, 600, 60}, {60029, 0, 120, 60}, {60030, 0, 120, 60}, {60028, 0, 120, 60}};
            rules.files = {60028, 60029, 60030};
            rules.texts = {0x140490710, 0x140490c70, 0x140490a30};
            rules.languageKey = BootLogoRules::LanguageKey::WithText;
            break;
        case LucaGame::Lunaria:
            // LUNARiA.exe 0x1402f2940, 0x1402f2f90. What is said first is a picture, one for each language. (It sets up the
            // three texts, too, and never fills them.)
            rules.logos = {{60051, 0, 600, 75}, {60037, 0, 120, 75}, {60038, 0, 120, 75}, {60039, 0, 120, 75}, {60036, 0, 120, 75}};
            rules.files = {60036, 60037, 60038, 60039};
            rules.fileNames = {0x140495d40, 0x140495d30};
            rules.fadeIn = 75;
            rules.pauseUnits = 18;
            rules.languageKey = BootLogoRules::LanguageKey::WithInput;
            break;
        case LucaGame::Cartagra:
            // CARTAGRA.exe 0x14035c880, 0x14035d200; the word: 0x14035c280.
            rules.logos = {{0, 0x140508758, 120, 60}, {0, 0x140508780, 120, 60}, {0, 0x140508770, 120, 120}};
            rules.nameWord = 0x140508764;
            rules.files = {60001, 60002};
            rules.fileNames = {0x140508758, 0x140508780};
            rules.overlay = 60002;
            break;
        case LucaGame::Loopers:
            // guess: LUNARiA.exe's order and times without the words before them, which its archives don't have. Not checked
            // in LOOPERS.exe, whose list of files (0x1402b2760) has one picture more.
            rules.logos = {{60042, 0, 120, 75}, {60043, 0, 120, 75}, {60044, 0, 120, 75}, {60041, 0, 120, 75}};
            rules.files = {60041, 60042, 60043, 60044};
            rules.fadeIn = 75;
            rules.pauseUnits = 18;
            break;
        case LucaGame::SummerPocketsRB:
            // guess: Kanon.exe's order and times. The exe has the three texts (Data), and its archives have the same makers'
            // logos. Not checked in SummerPocketsRB.exe; its MAIN (0x140351920) is longer than Kanon.exe's.
            rules.logos = {{kWhite, 0, 600, 60}, {60068, 0, 120, 60}, {60071, 0, 120, 60}, {60067, 0, 120, 60}};
            rules.files = {60067, 60068, 60071};
            rules.fileNames = {0x1406f6b80, 0x1406f6b70};
            rules.nameWord = 0x1406f68e8;
            rules.texts = {0x1406f6580, 0x1406f6240, 0x1406f68f0};
            rules.languageKey = BootLogoRules::LanguageKey::WithText;
            break;
    }
    return rules;
}

// Left out: a second cover, black, for a colour (+0x1184) that nothing in any exe ever sets (+0x1060), and the number +0x1198,
// whose file onEnd() would let go of and which nothing sets either.
BootLogo::BootLogo(Engine& engine)
    : Task(*engine.tasks), engine_(engine), rules_(bootLogoRulesFor(engine.game)), list_(engine),
      texts_{Text(engine), Text(engine), Text(engine)} {
    if (!engine.exe || !identifyExe(*engine.exe).knownBuild) {
        // Another build has its texts elsewhere: the logos come without them.
        rules_.texts = {};
        rules_.fileNames.clear();
        std::erase_if(rules_.logos, [](const BootLogoRules::Logo& logo) { return logo.name != 0; });
    }
}

// CARTAGRA.exe's names have a word in them and the task's width, LUNARiA.exe's only the width.
std::string BootLogo::nameOf(uint64_t address) const {
    const std::string word = rules_.nameWord != 0 ? engine_.exe->string(rules_.nameWord) : std::string();
    return filledIn(engine_.exe->string(address), word, width);
}

void BootLogo::listFiles(FileList& files) {
    for (const uint64_t name : rules_.fileNames) {
        if (const std::optional<int> id = engine_.files->find(FileKind::Images, nameOf(name))) files.add(FileKind::Images, *id);
    }
    for (const int id : rules_.files) files.add(FileKind::Images, id);
}

void BootLogo::onStart() {
    skip_ = Skip::No;
    // (+0x1054 = 0, which nobody reads.)
}

void BootLogo::beforeFibers() {
    if (rules_.languageKey == BootLogoRules::LanguageKey::WithInput && hasFocus()) engine_.languageIndicator().nextLanguage();
}

bool BootLogo::screenOpening() const {
    const Task& screen = engine_.screen();
    return screen.startedWithParents() && screen.usesPhases && screen.phase() == Phase::Open;
}

// ---- MAIN -----------------------------------------------------------------------------------------------------------

void BootLogo::prepareTexts() {
    const Style& style = *engine_.style;
    const size_t languages = texts_.size();
    for (size_t i = 0; i < languages; ++i) {
        Text& text = texts_[i];
        text.create(width * 1155 / 1280, 20, 4000);
        text.baseSize = 28;
        text.baseSpacing = style.letterSpacing[i];
        text.lineSpacing = style.lineSpacing[i];
        text.baseColour = kBlackText;
        text.language = static_cast<int>(i);
    }
}

void BootLogo::fillTexts() {
    std::array<std::u16string, 3> words;
    for (size_t i = 0; i < words.size(); ++i) words[i] = utf8ToUtf16(engine_.exe->string(rules_.texts[i]));
    for (size_t i = 0; i < words.size(); ++i) {
        texts_[i].setRawText(words[static_cast<size_t>(languageWithText(words, static_cast<int>(i)))]);
    }
}

// Until the picture that was asked for has come.
void BootLogo::waitForScreen() {
    while (screenOpening()) {
        if (skip_ == Skip::Now) engine_.screen().endOpening();
        Fiber::yield();
    }
}

void BootLogo::waitUnits(int units) {
    const FrameClock& clock = *engine_.clock;
    until_ = clock.counter() + units;
    while (clock.counter() - until_ < 0.0 && skip_ != Skip::Now) Fiber::yield();
}

// Kanon.exe 0x1402f9440, CARTAGRA.exe 0x14035d200, LUNARiA.exe 0x1402f2f90, AIR.exe 0x1402f8410. (It can show a second
// picture right after the first, in 90 frames; no exe has one.)
void BootLogo::show(const BootLogoRules::Logo& logo) {
    Screen& screen = engine_.screen();
    shows_ = true;
    int picture = logo.picture;
    if (logo.name != 0) picture = engine_.files->find(FileKind::Images, nameOf(logo.name)).value_or(-1);
    if (picture > 0) {
        if (skip_ == Skip::Now) {
            screen.showPicture(picture, 8);
            skip_ = Skip::No;
        } else {
            screen.showPicture(picture, rules_.fadeIn);
        }
    }
    waitForScreen();
    waitUnits(logo.holdUnits);

    screen.forgetOldPicture();
    screen.keepOldPicture(true, false);
    screen.showPicture(kWhite, logo.fadeOut);
    for (Text& text : texts_) text.clear();
    waitForScreen();
    if (rules_.pauseUnits != 0) waitUnits(rules_.pauseUnits);
    skip_ = Skip::No;
    const bool waits = white_.state == Fader<int>::Rising && white_.delay != 0.0f;
    if (!waits && white_.state != Fader<int>::Off) white_.switchOff();
}

void BootLogo::main() {
    Screen& screen = engine_.screen();
    TitleMenu& title = engine_.titleMenu();
    title.queueFiles();
    for (FiberTask* page : title.children()) page->queueFiles();

    const bool words = rules_.texts[0] != 0;
    if (words) prepareTexts();
    if (rules_.overlay != 0) {
        if (Image* image = list_.open(rules_.overlay)) overlay_ = list_.track(*image);
    }
    screen.wipeKeepsLength = true;
    screen.asksOnce = false;
    if (rules_.languageKey == BootLogoRules::LanguageKey::WithInput) {
        takesInput = true;
        tasks().findActive();
    }
    // (Here, CARTAGRA.exe at the end, the exe waits until its thread has loaded what App's MAIN has waited for already,
    // 0x141048a90 = 3.)
    if (words) {
        screen.forgetOldPicture();
        screen.keepOldPicture(true, false);
        fillTexts();
    }
    for (const BootLogoRules::Logo& logo : rules_.logos) show(logo);
    // (CARTAGRA.exe before its last logo and LUNARiA.exe here fade out the system voices, and CARTAGRA.exe plays sound 0 with
    // them. No voice has been played by then, and there is no sound 0.)
    screen.wipeKeepsLength = false;
    screen.asksOnce = true;
}

// ---- each frame -----------------------------------------------------------------------------------------------------

// The player can have it shorter: white covers the logo, and under it the next one takes its place at once.
void BootLogo::afterFibers() {
    if (rules_.languageKey == BootLogoRules::LanguageKey::WithText && texts_[0].glyphTotal > 0 && texts_[1].glyphTotal > 0) {
        engine_.languageIndicator().nextLanguage();
    }
    const Input& input = *engine_.input;
    const bool held = input.keys.isHeld(bit(Key::Ctrl));
    const bool asked = input.keys.isPressed(bits(Key::Decide, Key::Cancel, Key::X)) || input.pointers.tapped() || held;
    if (asked && shows_) {
        skip_ = Skip::Asked;
        if (white_.state == Fader<int>::Off || (white_.state == Fader<int>::Rising && white_.delay != 0.0f)) {
            white_.put(255);
            white_.rise(8, engine_.motionRules);
        }
    }
    if (held) {
        white_.look(engine_.motion, engine_.motionRules);
        white_.finish();
    }
    white_.stepOwn(engine_.motion, engine_.motionRules);
    if (skip_ == Skip::Asked && !white_.busy()) {
        skip_ = Skip::Now;
        engine_.screen().endOpening();
    }
}

void BootLogo::draw(DrawStep step) {
    if (step == DrawStep::Scene) {
        if (overlay_) overlay_->draw(255);
        if (rules_.texts[0] == 0) return;
        Text& text = texts_[static_cast<size_t>(engine_.language)];
        text.y = (height - text.textHeight()) / 2;
        text.x = (width - text.widest) / 2;
        text.draw(255);
    } else if (step == rules_.overStep) {
        list_.draw();
        if (white_.stepOwn(engine_.motion, engine_.motionRules) != 0) {
            const uint32_t alpha = static_cast<uint32_t>(std::min(white_.value(), 255));
            engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), alpha << 24 | 0xffffff,
                                           kModeNormal);
        }
    }
}

void BootLogo::onEnd() { engine_.screen().showPicture(kBlack, 0); }

}  // namespace nyan::luca
