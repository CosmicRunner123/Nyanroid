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
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kWhite = 65000;  // pictures of one colour, made by the engine
constexpr int kBlack = 65001;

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
    constexpr auto at = [](uint64_t address) { return ExeImage::kHere | address; };
    BootLogoRules rules;
    switch (game) {
        case LucaGame::Harmonia:
            // HarmoniaFHD.exe 0x1402db540, 0x1402dc1a0, 0x1402dc680; the files: 0x1402db100. What is said first is a picture.
            rules.logos = {{60047, 0, 540, 75, false, true},
                           {0, at(0x14047fe90), 120, 75},
                           {0, at(0x14047fec0), 120, 75},
                           {0, at(0x14047feb0), 120, 75},
                           {0, at(0x14047fea0), 120, 75, true, true}};
            rules.whiteIfSet = 12013;
            rules.files = {60047};
            rules.fileNames = {at(0x14047fea0), at(0x14047fe90), at(0x14047fec0), at(0x14047feb0)};
            rules.fadeIn = 75;
            rules.pauseUnits = 18;  // 0x14048c5f0
            rules.texts = {at(0x14047fbf0), at(0x14047fde0), at(0x14047fd10)};
            rules.textsShown = false;
            rules.languageKey = BootLogoRules::LanguageKey::WithText;
            rules.overStep = DrawStep::SceneOver;
            break;
        case LucaGame::Kanon:
        case LucaGame::Unknown:
            // Kanon.exe 0x1402f8d50, 0x1402f9440; the texts: 0x14001bd80.
            rules.logos = {{kWhite, 0, 600, 60}, {60026, 0, 120, 60}, {60027, 0, 120, 60}, {60025, 0, 120, 60}};
            rules.files = {60025, 60026, 60027};
            rules.texts = {0x140498350, 0x1404988b0, 0x140498670};
            rules.languageKey = BootLogoRules::LanguageKey::WithText;
            rules.overStep = DrawStep::SceneOver;
            break;
        case LucaGame::LittleBusters:
            // LITBUS_WIN32.exe 0x523ba0, 0x523f30; the files: 0x523ac0 (without the third). The words are last, on black.
            rules.logos = {{60010, 0, 120, 60}, {60011, 0, 120, 60}, {60012, 0, 120, 60}, {kBlack, 0, 600, 60, true, true, true}};
            rules.files = {60010, 60011, 60012};
            rules.texts = {0x79b368, 0x79b500, 0};
            rules.wideTexts = true;
            rules.textColour = 0xffffffff;  // the letters' own, 0x473c30
            rules.textWidth = 0x39c;
            rules.lineSpacing = 0xe;
            rules.languageKey = BootLogoRules::LanguageKey::WithText;
            rules.overStep = DrawStep::SceneOver;
            break;
        case LucaGame::SnowGlobe:
            // planetarian_SnowGlobe.exe 0x140300cb0, 0x140301760, 0x140301b80; the files: 0x140300b60; the texts: 0x14001e260. The words are
            // last, on white, and go to black. (Before the second logo it asks for system voice 0, which there never is, 0x14015dcf0.)
            rules.logos = {{0, at(0x1404a5040), 120, 60}, {60019, 0, 120, 60}, {60020, 0, 120, 60}, {60021, 0, 120, 60},
                           {kWhite, 0, 600, 60, true, true, true}};
            rules.files = {60019, 60020};
            rules.fileNames = {at(0x1404a5040)};
            rules.texts = {at(0x1404a4e10), at(0x1404a4da0), at(0x1404a4f80), at(0x1404a4ee0), at(0x1404a5050)};
            rules.keepsBeforeWords = true;
            rules.languageKey = BootLogoRules::LanguageKey::WithText;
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
        case LucaGame::KousaiToshi:
            // KOUSAI_TOSHI.exe 0x140343ac0, 0x140344130, 0x140344550; the files: 0x140343a60. It sets up three texts and never fills them.
            rules.logos = {{60292, 0, 600, 60}, {60252, 0, 120, 60}, {60253, 0, 120, 60}, {60254, 0, 120, 60}, {60250, 0, 120, 60}};
            rules.files = {60251, 60252, 60253, 60254, 25031};
            rules.takesInput = true;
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
      texts_{Text(engine), Text(engine), Text(engine), Text(engine), Text(engine)} {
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
        text.create(rules_.textWidth != 0 ? rules_.textWidth : width * 1155 / 1280, 20, 4000);
        text.baseSize = 28;
        text.baseSpacing = style.letterSpacing[i];
        text.lineSpacing = rules_.lineSpacing >= 0 ? rules_.lineSpacing : style.lineSpacing[i];
        text.baseColour = rules_.textColour;
        text.language = static_cast<int>(i);
    }
}

void BootLogo::fillTexts() {
    std::array<std::u16string, kMostLanguages> words;
    for (size_t i = 0; i < words.size(); ++i) {
        const uint64_t at = rules_.texts[i];
        if (at != 0) words[i] = utf8ToUtf16(rules_.wideTexts ? engine_.exe->wideString(at) : engine_.exe->string(at));
    }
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
    blackCover_ = logo.toBlack;
    if (rules_.whiteIfSet != 0 && &logo == &rules_.logos.back()) blackCover_ = engine_.script().variable(rules_.whiteIfSet) == 0;
    if (logo.says && rules_.texts[0] != 0) {
        if (rules_.keepsBeforeWords) {
            screen.forgetOldPicture();
            screen.keepOldPicture(true, false);
        }
        fillTexts();
    }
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
    screen.showPicture(blackCover_ ? kBlack : kWhite, logo.fadeOut);
    for (Text& text : texts_) text.clear();
    waitForScreen();
    if (rules_.pauseUnits != 0 && logo.pauses) waitUnits(rules_.pauseUnits);
    skip_ = Skip::No;
    const bool waits = cover_.state == Fader<int>::Rising && cover_.delay != 0.0f;
    if (!waits && cover_.state != Fader<int>::Off) cover_.switchOff();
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
    if (rules_.takesInput || rules_.languageKey == BootLogoRules::LanguageKey::WithInput) {
        takesInput = true;
        tasks().findActive();
    }
    // (Here, CARTAGRA.exe at the end, the exe waits until its thread has loaded what App's MAIN has waited for already,
    // 0x141048a90 = 3.)
    if (words && !rules_.keepsBeforeWords) {
        screen.forgetOldPicture();
        screen.keepOldPicture(true, false);
        if (std::none_of(rules_.logos.begin(), rules_.logos.end(), [](const BootLogoRules::Logo& logo) { return logo.says; })) fillTexts();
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
        if (cover_.state == Fader<int>::Off || (cover_.state == Fader<int>::Rising && cover_.delay != 0.0f)) {
            cover_.put(255);
            cover_.rise(8, engine_.motionRules);
        }
    }
    if (held) {
        cover_.look(engine_.motion, engine_.motionRules);
        cover_.finish();
    }
    cover_.stepOwn(engine_.motion, engine_.motionRules);
    if (skip_ == Skip::Asked && !cover_.busy()) {
        skip_ = Skip::Now;
        engine_.screen().endOpening();
    }
}

void BootLogo::draw(DrawStep step) {
    if (step == DrawStep::Scene) {
        if (overlay_) overlay_->draw(255);
        if (rules_.texts[0] == 0 || !rules_.textsShown) return;
        Text& text = texts_[static_cast<size_t>(engine_.language)];
        text.y = (height - text.textHeight()) / 2;
        text.x = (width - text.widest) / 2;
        text.draw(255);
    } else if (step == rules_.overStep) {
        list_.draw();
        if (cover_.stepOwn(engine_.motion, engine_.motionRules) != 0) {
            const uint32_t alpha = static_cast<uint32_t>(std::min(cover_.value(), 255));
            engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), alpha << 24 | (blackCover_ ? 0u : 0xffffffu),
                                           kModeNormal);
        }
    }
}

void BootLogo::onEnd() { engine_.screen().showPicture(kBlack, 0); }

}  // namespace nyan::luca
