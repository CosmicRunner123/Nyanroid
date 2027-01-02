// The message windows of Harmonia (HarmoniaFHD.exe 0x140339800 to 0x14033bf55) and planetarian: Snow Globe (planetarian_SnowGlobe.exe
// 0x140361910 to 0x140365ed7): one picture as wide as the screen. planetarian has four words beside the text that can be chosen.
// tasks/message_look.hpp.
//
// Left out: what only Style::pageFadePicture uses, which both games' settings have off (0x14160ae05, 0x1418106a5): the window's one large
// picture or the white render in its place, and its mask, a box put together from pieces (0x14033ac30, 0x1403642e0).

#include "message_look_common.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/language_list.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/stage.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

// ---- Harmonia ------------------------------------------------------------------------------------------------------------------

class HarmoniaMessageLook final : public CommonMessageLook {
public:
    HarmoniaMessageLook(MessageWin& window, Engine& engine);

    void make() override;
    int textX() override;
    int textY() override;
    void prepareDraw() override;
    int drawWindow(int x, int y) override;
    void readySign() override;
    void drawSign(int alpha, bool ends) override;
    void drawSignAlone() override;

private:
    // +0x3900 (0xfa74), +0x5670, +0x73e0 (0xfa8b): the window, the one for a message with a name and the one for text over the screen. The
    // exe never opens the second.
    std::array<Image, 3> windows_;
    int shownName_ = -1, shownLanguage_ = -1, shownMode_ = -1;  // 0x140559cf0, 0x140559ce4, 0x140559ce8: what the picture was chosen for
};

HarmoniaMessageLook::HarmoniaMessageLook(MessageWin& window, Engine& engine)
    : CommonMessageLook(window, engine), windows_{Image(engine), Image(engine), Image(engine)} {}

// HarmoniaFHD.exe 0x140339800. (It makes no mask for faces.)
void HarmoniaMessageLook::make() {
    windows_[0].open(0xfa74);
    windows_[2].open(0xfa8b);
    win_.window.refer(windows_[0]);
    lieInLayer(win_.window);
    turning_.open(0xfa3c);
    lieInLayer(turning_);
    atText_.open(0xfa3d, true);
    atText_.show();
    turnAboutMiddle(atText_);
    const bool usual = win_.width == 0x500;
    openArrows(usual ? 0xfa3f : 0xfa40, usual ? 0xfa41 : 0xfa42);
}

// HarmoniaFHD.exe 0x14033a290.
int HarmoniaMessageLook::textX() {
    const Style& style = *engine_.style;
    const size_t l = tableLanguage();
    if (win_.pageMode != 0)
        return (win_.width - style.pageTextWidth[l]) / 2 - (style.letterSpacing[l] + style.textSize[l]) / 2 - (language() == 1 ? 10 : 15);
    return static_cast<int>(static_cast<float>(style.windowX[l]) + engine_.screen().layer(kWindowLayer).shakeX() - 2.0f);
}

// HarmoniaFHD.exe 0x14033a370.
int HarmoniaMessageLook::textY() {
    const Style& style = *engine_.style;
    if (win_.pageMode == 1) return (win_.height - win_.texts[static_cast<int>(language())].height) / 2;
    if (win_.pageMode == 2) return (win_.height - style.textSize[0]) / 2;
    const float y = static_cast<float>(style.windowY[language()]) + engine_.screen().layer(kWindowLayer).shakeY();
    return static_cast<int>(language() == 1 ? y - 6.0f + 22.0f : y);
}

// HarmoniaFHD.exe 0x14033a440.
void HarmoniaMessageLook::prepareDraw() {
    ImageRef& window = win_.window;
    window.setPlace(0, engine_.style->windowTop[tableLanguage()]);
    window.prepareDraw();
    // +0x24814: what English text with more lines than fit is cut to.
    const Text& english = win_.texts[1];
    win_.clips[1] = {static_cast<float>(textX() + win_.placeX), static_cast<float>(textY() + win_.placeY - english.lineSpacing / 2), static_cast<float>(english.width),
                     static_cast<float>(english.lineSpacing * 3 / 2 + english.height)};
    if (!windowOnShow()) return;
    const TextLine& line = win_.names[language()];
    const int name = line.forcedWidth != 0 ? line.forcedWidth : line.width, now = static_cast<int>(engine_.language);
    if (name != shownName_ || now != shownLanguage_ || win_.pageMode != shownMode_)
        window.follow(name != 0 ? windows_[1] : win_.pageMode == 0 ? windows_[0] : windows_[2]);
    shownName_ = name, shownLanguage_ = now, shownMode_ = win_.pageMode;
}

// HarmoniaFHD.exe 0x14033a8b0.
int HarmoniaMessageLook::drawWindow(int, int) {
    ImageRef& window = win_.window;
    const bool page = win_.pageMode != 0;
    if (page) window.setPlace(0, 0);
    const int alpha = windowAlpha();
    if (!page || win_.pageMode == 1 || win_.pageMode == 3 || win_.pageMode == 4) {
        window.setColor(std::min(engine_.options->windowTransparency, 0xff), 0xff, 0xff, 0xff);
        window.draw(0xff);
    }
    return alpha;
}

// HarmoniaFHD.exe 0x14033b8a0.
void HarmoniaMessageLook::readySign() {
    win_.signSince = engine_.clock->counter() - 0.0;
    turning_.show(engine_.script().mayShorten() ? 0 : 15);
    turning_.setCells(0x2d, 0x2d, 0, 8, 0x42);
    atText_.show(engine_.script().mayShorten() ? 0 : 15);
    atText_.setCells(0x30, 0x27, 0, 7, 100);
    atText_.setPlace3(4.0f, 6.0f);
}

// HarmoniaFHD.exe 0x14033b990.
void HarmoniaMessageLook::drawSign(int alpha, bool ends) {
    if (!signsMayShow()) return;
    const Text& text = win_.texts[static_cast<int>(language())];
    const bool page = win_.pageMode != 0 && text.lineCount != 0;
    if (!page) {
        if (win_.moreLines) {
            putAtLine(text, win_.linesPerPage[tableLanguage()], 0);
            atText_.draw(alpha);
            return;
        }
        if (drawMoreBelow(text, alpha)) return;
    }
    if (ends) {
        if (page) turning_.setPlace(0x6bd, language() == 1 ? 0x391 : 0x36b);
        else turning_.setPlace(0x684, 0x3d4);
        turning_.draw(alpha);
        return;
    }
    putAtLine(text, text.lineCount, 0, page && language() == 1 ? -1 : 0);
    drawWaiting(alpha);
}

// In LogVoice's slot 17, HarmoniaFHD.exe 0x1401b5e00.
void HarmoniaMessageLook::drawSignAlone() {
    turning_.setPlace((static_cast<float>(win_.width) - turning_.width) - 24.0f, (static_cast<float>(win_.height) - turning_.height) - 24.0f);
    turning_.draw(0xff);
}

// ---- planetarian ---------------------------------------------------------------------------------------------------------------

constexpr EngineVar kVarNoButtons{26019};
constexpr EngineVar kVarPlain{6001};  // kPlain: no window and its text with an outline in the middle
constexpr int32_t kPlain = 11;

constexpr int kSwitchSound = 4;

enum Button { kMenu = 0, kSkip = 1, kAuto = 2, kVoice = 3 };

// planetarian_SnowGlobe.exe 0x140361910, at 0x1403620bc: the word and how far down it stands.
struct Word {
    uint64_t text;
    int y;
};
constexpr std::array<Word, 4> kWords{{{0x1404ae9c4, 0x22e}, {0x1404a7184, 0x255}, {0x1404ab550, 0x27c}, {0x1404a73ac, 0x2a3}}};
constexpr int kWordX = 0x491, kWordW = 0x78, kWordH = 0x22, kWordSize = 22;
constexpr uint32_t kWordColour = 0xbed7b4b4, kLight = 0xffffff, kSpeakerShade = 0x19000000, kSpeakerGlow = 0xc8ffff;

// Where the exe has the names of its pictures.
constexpr uint64_t kWindowName = 0x1404ae980, kWindowWithWordsName = 0x1404ae9b0, kSpeakerName = 0x1404a3e60, kSpeakerGlowName = 0x1404ae990;

class SnowGlobeMessageLook final : public CommonMessageLook {
public:
    SnowGlobeMessageLook(MessageWin& window, Engine& engine);

    void make() override;
    void applyTextOptions() override;
    int textX() override;
    int textY() override;
    void prepareDraw() override;
    int drawWindow(int x, int y) override;
    void readySign() override;
    void drawSign(int alpha, bool ends) override;
    void drawSignAlone() override;

private:
    void openNamed(Image& image, uint64_t name);
    void makeWords();
    void wordFrame(ItemSelect::Item& item);
    void drawWord(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    void drawSpeaker(Image& image, const ItemSelect::Item& item, uint32_t colour, int strength);
    void putBehindText(const Text& text, int below);
    void drawBehindText(int alpha, bool lineEnds);

    std::array<Image, 2> windows_;  // +0x2eba0, +0x30df0: the window without and with the words, Options::shortcutMenu
    Image arrowGlow_;               // +0x39900 (0xfa58): over CommonMessageLook::atText_, +0x376b0 (0xfa57)
    Image pageMark_;                // +0x3bb50 (0xfa97)
    Image speaks_, silent_, speakerGlow_;  // +0x50c28, +0x52e78, +0x550c8
    bool menuAsked_ = false, voiceAsked_ = false;  // +0x43e38, +0x43e3c
};

SnowGlobeMessageLook::SnowGlobeMessageLook(MessageWin& window, Engine& engine)
    : CommonMessageLook(window, engine), windows_{Image(engine), Image(engine)}, arrowGlow_(engine), pageMark_(engine), speaks_(engine), silent_(engine), speakerGlow_(engine) {}

void SnowGlobeMessageLook::openNamed(Image& image, uint64_t name) {
    if (!engine_.exe || !identifyExe(*engine_.exe).knownBuild) fail("Luca System: the message window's pictures can't be looked up in this build of planetarian_SnowGlobe.exe");
    const std::optional<int> id = engine_.files->find(FileKind::Images, engine_.exe->string(engine_.exe->here(name)));
    if (id && *id >= 0) image.open(*id);
}

// planetarian_SnowGlobe.exe 0x140361910. Left out: the two pictures of the box (0xfa6b, 0xfa6c), which only the mask needs.
void SnowGlobeMessageLook::make() {
    openNamed(windows_[0], kWindowName);
    openNamed(windows_[1], kWindowWithWordsName);
    win_.window.refer(windows_[0]);
    lieInLayer(win_.window);
    turning_.open(0xfa26);
    turnAboutMiddle(turning_, 1);
    lieInLayer(turning_);
    atText_.open(0xfa57);
    atText_.show();
    arrowGlow_.open(0xfa58);
    arrowGlow_.show();
    pageMark_.open(0xfa97);
    pageMark_.height -= 1.0f;
    pageMark_.show();
    const bool usual = win_.width == 0x500;
    openArrows(usual ? 0xfa2a : 0xfa2b, usual ? 0xfa2c : 0xfa2d);
    engine_.images->effects->drawFaceMask(faceMask, win_.width, win_.height);
    openNamed(speaks_, kSpeakerName);
    speaks_.setCells(0x28, 0x28, 0, 5, 0x78);
    speaks_.show();
    openNamed(silent_, kSpeakerName);
    silent_.setSource(200.0f, 0.0f, 40.0f, 40.0f);
    silent_.show();
    openNamed(speakerGlow_, kSpeakerGlowName);
    makeWords();
    win_.buttons.start();
}

void SnowGlobeMessageLook::makeWords() {
    ItemSelect::Page& page = win_.buttons.addPage();
    win_.buttonAreas.add({.id = 0, .box = [] { return TouchAreas::Box{1120.0f, 544.0f, 140.0f, 500.0f}; }});  // +0x2eb88
    for (const Word& word : kWords) {
        ItemSelect::Item& item = page.add(kWordX, word.y, nullptr, {0, 0, kWordW, kWordH});
        ItemSelect::Caption& caption = item.caption;
        caption.clear();
        caption.text[0] = utf8ToUtf16(engine_.exe->string(engine_.exe->here(word.text)));
        caption.size.fill(kWordSize);
        caption.colour = kWordColour;
        caption.style = 3;
        caption.backColour = 0xff000000;
        caption.alignX = -1;
        caption.left = 0x20;
        caption.shiftX = caption.shiftY = 0;
        item.alpha.put(0xff);
        item.greyAlpha.put(0x50);
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawWord(one, cursor); };
    }
    for (ItemSelect::Item& item : page.items) item.onFrame = [this](ItemSelect::Item& one) { wordFrame(one); };

    page.items[kMenu].mayDecide = [this](ItemSelect::Item&) {  // 0x140365eb0
        engine_.script().marks.skipAsked = false;
        engine_.systemMenu().start();
        menuAsked_ = true;
        return false;
    };
    page.items[kSkip].mayDecide = [this](ItemSelect::Item&) {  // 0x140365e40
        engine_.sound->system().play({.id = kSwitchSound, .mode = -1});
        engine_.script().marks.skipAsked = !engine_.script().marks.skipAsked;
        return false;
    };
    page.items[kAuto].mayDecide = [this](ItemSelect::Item&) {  // 0x140365d70
        engine_.sound->system().play({.id = kSwitchSound, .mode = -1});
        RunMarks& marks = engine_.script().marks;
        if (marks.autoMode == 0) {
            marks.autoMode = 1;
            win_.autoSince = engine_.clock->counter() - 0.0;
        } else {
            marks.autoMode = 0;
        }
        return false;
    };
    page.items[kVoice].mayDecide = [this](ItemSelect::Item&) {  // 0x140365cf0
        engine_.sound->voice(0).play({.id = engine_.script().context().voice, .mode = -1});
        voiceAsked_ = true;
        return false;
    };
    page.playSound = [this](ItemSelect::Item&, int sound) { engine_.sound->system().play({.id = sound, .mode = -1}); };  // 0x140365c80
}

// planetarian_SnowGlobe.exe 0x140363460: which words can be chosen in this frame.
void SnowGlobeMessageLook::wordFrame(ItemSelect::Item& item) {
    Script& script = engine_.script();
    const RunMarks& marks = script.marks;
    if (script.restoringOrLoaded() || !win_.textOnShow) lineRead_ = script.lineRead();
    // Skipping or going back at a set speed counts from its first step on, and then not while the first is slower than that.
    const double first = skipStepMs(0.0, engine_.options->skipSpeed, skipCurveFor(engine_.game));
    bool runs = commandsRunThrough() || first < win_.fastSkipFor || first < win_.fastRewindFor;
    if (win_.fastSkipFor > 0.0 && win_.fastSkipFor < first) runs = false;
    if (script.rewindRequest < 3 && marks.rewindMode == 0) {
        if (item.index == kSkip) item.usable = (!runs || marks.skipAsked) && (engine_.options->skipAll == 1 || lineRead_);
        else if (item.index != kVoice) {
            if (!marks.skipAsked) item.usable = !runs;
        } else if (win_.textOnShow) {
            item.usable = script.context().voice != 0 && !runs;
        } else if (script.mayShorten() || runs) {
            item.usable = false;
        }
    } else {
        item.usable = false;
    }
    if (script.variable(kVarNoButtons) != 0) item.usable = false;
    item.hidden = engine_.options->shortcutMenu == 0;
}

// planetarian_SnowGlobe.exe 0x140362be0. Beside the voice's word stands a loudspeaker. The other words have pictures, too, and lit ones for
// what is switched on (+0x43e48 to +0x4e9d8), but the exe never opens them.
void SnowGlobeMessageLook::drawWord(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const RunMarks& marks = engine_.script().marks;
    item.hidden = engine_.options->shortcutMenu == 0;
    const bool decided = (cursor.waits != 0.0f || win_.buttons.decided != 0) && item.index == cursor.item;
    if (decided) win_.buttons.glow(cursor);
    const bool pointed = item.touched && !commandsRunThrough() && engine_.script().rewindRequest < 3 && marks.rewindMode == 0 && !win_.window.fades();
    if (voiceAsked_ && !engine_.sound->voice(0).busy()) voiceAsked_ = false;
    if (!engine_.systemMenu().startedWithParents()) menuAsked_ = false;

    ItemSelect::Caption& caption = item.caption;
    const uint32_t usual = caption.colour;
    const auto drawn = [&] { return (item.usable ? item.alpha : item.greyAlpha).now(engine_) * item.page->drawnAlpha / 0xff; };  // 0x140064950
    const int strength = drawn() * 0xbe / 0xff;
    if (item.index != kMenu || !menuAsked_) {
        if ((pointed || decided) && !item.hidden && item.usable) {
            const int light = std::min(decided ? win_.buttons.glow(cursor) : drawn(), 0xff);
            caption.colour = LanguageList::over(caption.colour, static_cast<uint32_t>(light) << 24 | kLight);
        }
        if (item.index == kVoice) {
            uint32_t colour = LanguageList::over(caption.colour, kSpeakerShade);
            if (!engine_.sound->voice(0).busy()) {
                drawSpeaker(silent_, item, colour, strength);
            } else {
                if (voiceAsked_) {
                    speakerGlow_.setPlace(static_cast<int>(item.x) - 7, static_cast<int>(item.y));
                    const uint32_t glow = static_cast<uint32_t>(std::clamp(strength * 0x80 / 0xff, 0, 0xff)) << 24 | kSpeakerGlow;
                    speakerGlow_.drawRect({glow, glow, glow, glow});
                    colour = 0xffffffff;
                }
                drawSpeaker(speaks_, item, colour, strength);
            }
        }
    }
    win_.buttons.drawItemText(item);
    caption.colour = usual;
}

void SnowGlobeMessageLook::drawSpeaker(Image& image, const ItemSelect::Item& item, uint32_t colour, int strength) {
    image.setPlace(static_cast<int>(item.x) - 7, static_cast<int>(item.y));
    image.setColor(std::min(static_cast<int>(colour >> 24) * strength / 0xff, 0xff), colour & 0xff, colour >> 8 & 0xff, colour >> 16 & 0xff);
    image.draw(0xff);
}

// planetarian_SnowGlobe.exe 0x140363640: as the others' (LookRules), but for text without a window.
void SnowGlobeMessageLook::applyTextOptions() {
    CommonMessageLook::applyTextOptions();
    if (win_.pageMode != 0) return;
    const bool plain = engine_.script().variable(kVarPlain) == kPlain;
    for (int i = 0; i < languageCount(engine_.game); ++i) {
        win_.texts[i].centred = plain;
        if (plain) win_.texts[i].setStyle(Text::kOutline, 0xff000000, 0);
    }
}

// planetarian_SnowGlobe.exe 0x140363ce0.
int SnowGlobeMessageLook::textX() {
    const Style& style = *engine_.style;
    const size_t l = tableLanguage();
    if (win_.pageMode != 0) return (win_.width - style.pageTextWidth[l]) / 2 - (style.letterSpacing[l] + style.textSize[l]) / 2;
    return static_cast<int>(engine_.screen().layer(kWindowLayer).shakeX() + static_cast<float>(style.windowX[l]));
}

// planetarian_SnowGlobe.exe 0x140363d80.
int SnowGlobeMessageLook::textY() {
    if (win_.pageMode != 0) return (win_.height - win_.texts[static_cast<int>(language())].height) / 2;
    return static_cast<int>(engine_.screen().layer(kWindowLayer).shakeY() + static_cast<float>(engine_.style->windowY[language()]));
}

// planetarian_SnowGlobe.exe 0x140363df0.
void SnowGlobeMessageLook::prepareDraw() { win_.window.follow(windows_[engine_.options->shortcutMenu == 0 ? 0 : 1]); }

// planetarian_SnowGlobe.exe 0x1403640b0. The picture is drawn black.
int SnowGlobeMessageLook::drawWindow(int, int) {
    ImageRef& window = win_.window;
    const int opaque = engine_.options->windowTransparency;
    if (win_.pageMode != 0) {
        window.setPlace(0, win_.height);
        window.draw(0xff);
        const int alpha = windowAlpha();
        if (win_.pageMode == 1 || win_.pageMode == 3 || win_.pageMode == 4) {
            const int shade = std::min((std::min(opaque, 0xf0) * alpha) / 0xff, 0xff);
            engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(win_.width), static_cast<float>(win_.height), static_cast<uint32_t>(shade) << 24, kModeNormal);
        }
        return alpha;
    }
    const int alpha = windowAlpha();
    const bool smaller = language() == 1 || language() == 2;  // English and French
    window.setPlace(0, (win_.height - static_cast<int>(window.height)) - (smaller ? 5 : 0) + 0xc);
    window.setColor(engine_.script().variable(kVarPlain) == kPlain ? 0 : std::min(opaque, 0xff), 0, 0, 0);
    window.draw(0xff);
    win_.buttons.draw(win_.choiceNext || win_.staysOpen ? 0xff : window.alpha.value());
    return alpha;
}

// planetarian_SnowGlobe.exe 0x140364ee0.
void SnowGlobeMessageLook::readySign() {
    win_.signSince = engine_.clock->counter() - 0.0;
    for (Image* sign : {&turning_, &atText_, &arrowGlow_, &pageMark_}) sign->show(engine_.script().mayShorten() ? 0 : 15);
}

// The signs behind the last line that has letters, or at the start of the next one if there is no room. The same in two places of
// planetarian_SnowGlobe.exe 0x140364f80.
void SnowGlobeMessageLook::putBehindText(const Text& text, int below) {
    for (int line = below - 1; line >= 0; --line) {
        const TextLine& at = text.ring()[static_cast<size_t>(line)];
        if (at.glyphs == 0 || (at.forcedWidth == 0 && at.width == 0)) continue;
        const int top = static_cast<int>(static_cast<float>(static_cast<int>(at.top) + at.y)), end = text.lineEnd(line);
        if (win_.width < end + text.baseSize) {
            for (Image* sign : {&atText_, &arrowGlow_, &pageMark_}) sign->setPlace(text.x, top + text.lineSpacing + text.baseSize);
            return;
        }
        for (Image* sign : {&atText_, &arrowGlow_}) sign->setPlace(end, top - atText_.canvasHeight() + text.baseSize + 2);
        pageMark_.setPlace(end, top + (text.baseSize - pageMark_.canvasHeight()) / 2);
        return;
    }
}

// `lineEnds`: the arrow and its shine, else the other mark.
void SnowGlobeMessageLook::drawBehindText(int alpha, bool lineEnds) {
    const auto wave = [&](float most, float least) {
        const float at = std::cos(static_cast<float>(((engine_.clock->counter() - win_.signSince + 40.0) * 3.1415927410125732) / 30.0));
        return static_cast<int>((at * most * static_cast<float>(alpha)) / 255.0f + least);
    };
    if (!lineEnds) {
        pageMark_.draw(wave(127.0f, 128.0f));
        return;
    }
    atText_.draw(wave(95.0f, 160.0f));
    arrowGlow_.params.mode = kModeAdd;
    arrowGlow_.draw(wave(24.0f, 24.0f));
}

// planetarian_SnowGlobe.exe 0x140364f80.
void SnowGlobeMessageLook::drawSign(int alpha, bool ends) {
    if (!signsMayShow()) return;
    const Text& text = win_.texts[static_cast<int>(language())];
    if (win_.pageMode != 0 && text.lineCount != 0) {
        if (ends) {
            turning_.setPlace(text.width - 0x10 + textX(), text.height + textY() - 0x20);
            turning_.draw(alpha);
            return;
        }
        for (int line = text.lineCount - 1; line >= 0; --line) {
            const TextLine& at = text.ring()[static_cast<size_t>(line)];
            if (at.glyphs == 0 || (at.forcedWidth == 0 && at.width == 0)) continue;
            const int top = static_cast<int>(static_cast<float>(static_cast<int>(at.top) + at.y)), end = text.lineEnd(line);
            if (win_.width < end + text.baseSize) atText_.setPlace(text.x, top + text.lineSpacing + text.baseSize + 8);
            else atText_.setPlace(end + 3, top + 8);
            break;
        }
        drawWaiting(alpha);
        return;
    }
    if (win_.moreLines) {
        putBehindText(text, win_.linesPerPage[tableLanguage()]);
        drawBehindText(alpha, true);
        return;
    }
    if (drawMoreBelow(text, alpha)) return;
    if (!ends) {
        putBehindText(text, text.lineCount);
        drawBehindText(alpha, text.newLine != 0);
        return;
    }
    turning_.setPlace(text.width - 0xd + textX(), (text.height - text.lineSpacing) + textY() - 0x22);
    const float angle = static_cast<float>(std::fmod(((engine_.clock->counter() - win_.value24db8) * 90.0) / 60.0, 360.0));
    turning_.turn[2].angle = angle;
    turning_.draw(alpha);
}

// In LogVoice's slot 18, planetarian_SnowGlobe.exe 0x1401c6120.
void SnowGlobeMessageLook::drawSignAlone() {
    turning_.setPlace((static_cast<float>(win_.width) - turning_.width) - 16.0f, (static_cast<float>(win_.height) - turning_.height) - 16.0f);
    turning_.draw(0xff);
}

}  // namespace

std::unique_ptr<MessageLook> harmoniaMessageLook(MessageWin& window, Engine& engine) { return std::make_unique<HarmoniaMessageLook>(window, engine); }
std::unique_ptr<MessageLook> snowGlobeMessageLook(MessageWin& window, Engine& engine) { return std::make_unique<SnowGlobeMessageLook>(window, engine); }

}  // namespace nyan::luca
