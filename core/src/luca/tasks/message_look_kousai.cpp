// KOUSAI TOSHI's message window: KOUSAI_TOSHI.exe 0x1403a7df0 to 0x1403aa85a. tasks/message_look.hpp. Three pictures as wide as the
// screen on top of each other, of which the last one is another in English; no buttons of its own.
//
// Left out: what only Style::pageFadePicture uses, which this game's settings have off (0x14182aa7d): the window's one large picture
// (+0x2d4d8) or the white render in its place, its mask (+0x466b8, 0x1403a91b0) and the name's width for it (0x1403a98d0).

#include "message_look_common.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr EngineVar kVarNoWindow{30010};     // 1: neither window nor text are seen (+0x44320)
constexpr EngineVar kVarLineSpacing{30015};  // and the two behind it: by language; 0 = the style's
constexpr EngineVar kVarPageIndents{30004};  // the same: how many letters text over the screen is moved in; without one, the first's
constexpr EngineVar kVarCentred{26023};

// How far text over the screen is moved in, pixels, by language (0x14182a9f4, set in 0x140333710).
constexpr std::array<int, 3> kPageIndent{46, 0, 46};

constexpr int kBright = 5;  // MessageWin::pageMode, only in this exe: black outlines and a black sign, and the screen isn't darkened

class KousaiMessageLook final : public CommonMessageLook {
public:
    KousaiMessageLook(MessageWin& window, Engine& engine);

    void make() override;
    void applyTextOptions() override;
    int textX() override;
    int textY() override;
    int drawWindow(int x, int y) override;
    void readySign() override;
    void drawSign(int alpha, bool ends) override;
    void drawSignAlone() override;

private:
    // +0x43f0, +0x65a8 (0xf8ab, 0xf8ac; 0xf8ad, 0xf8ae on screens that aren't 1280 wide). MessageWin::window stands for the first: it has
    // the fades, and is itself only drawn below the screen. The exe opens the second and never uses it.
    std::array<Image, 2> boxes_;
    Image shade_, plate_;          // +0x35d90 (0xf8a6), +0x37f48 (0xf8aa): both follow the option windowTransparency
    Image frame_, frameEnglish_;   // +0x3a100 (0xf8a8), +0x3c2b8 (0xf8a9): on show unless that option is 0
    bool hidden_ = false;          // +0x44320
};

KousaiMessageLook::KousaiMessageLook(MessageWin& window, Engine& engine)
    : CommonMessageLook(window, engine), boxes_{Image(engine), Image(engine)}, shade_(engine), plate_(engine), frame_(engine), frameEnglish_(engine) {}

// KOUSAI_TOSHI.exe 0x1403a7df0.
void KousaiMessageLook::make() {
    const bool usual = win_.width == 0x500;
    for (int i = 0; i < 2; ++i) boxes_[static_cast<size_t>(i)].open((usual ? 0xf8ab : 0xf8ad) + i);
    shade_.open(0xf8a6);
    plate_.open(0xf8aa);
    frame_.open(0xf8a8);
    frameEnglish_.open(0xf8a9);
    for (Image* image : {&shade_, &plate_, &frame_, &frameEnglish_}) {
        lieInLayer(*image);
        image->show();
    }
    win_.window.refer(boxes_[0]);
    lieInLayer(win_.window);
    turning_.open(0xf862);
    turnAboutMiddle(turning_, 1);
    lieInLayer(turning_);
    atText_.open(0xf863, true);
    atText_.show();
    turnAboutMiddle(atText_);
    openArrows(usual ? 0xf86c : 0xf86d, usual ? 0xf86e : 0xf86f);
    engine_.images->effects->drawFaceMask(faceMask, win_.width, win_.height);
    faceMask.layer = &engine_.screen().layer(kWindowLayer);  // +0x45300, +0x4544a
}

// KOUSAI_TOSHI.exe 0x1403a8b40.
void KousaiMessageLook::applyTextOptions() {
    Script& script = engine_.script();
    const Style& style = *engine_.style;
    Text& first = win_.texts[0];
    hidden_ = script.variable(kVarNoWindow) == 1;
    for (int i = 0; i < 3; ++i) {
        const size_t l = static_cast<size_t>(i);
        Text& text = win_.texts[i];
        text.emptyLineHeight = 0;
        text.rubySize = style.rubySize;
        text.rubyPitch = style.rubyPitch;
        text.rubyHeight = style.rubyHeight;
        text.afterMark = static_cast<int8_t>(style.afterMark);
        text.indentAfterQuote = style.messageFlag[l];
        if (win_.pageMode == 0) {
            text.nameBeside = style.nameInOwnLine;
            text.separateName = true;
            text.baseSize = style.textSize[l];
            text.baseSpacing = style.letterSpacing[l];
            text.rubyOverhang = (style.rubySize * 70) / 100;
            text.width = style.textWidth[l];
            text.height = text.fullHeight = (style.lineSpacing[l] + style.textSize[l]) * style.textLines[l];
            text.lineSpacing = style.lineSpacing[l];
            if (const int32_t own = script.variable(kVarLineSpacing + i); own != 0) text.lineSpacing = own;
            text.indent = text.nameWidth = 0;
            text.setShadow(0, 0, 0);
            text.centred = script.variable(kVarCentred) != 0;
            continue;
        }
        text.nameBeside = style.pageNameInOwnLine;
        text.separateName = false;
        text.baseSize = style.pageTextSize[l];
        text.baseSpacing = style.pageLetterSpacing[l];
        text.rubyOverhang = style.rubySize;
        text.lineSpacing = style.pageLineSpacing[l];
        text.height = text.fullHeight = style.pageTextHeight[l];
        text.indent = text.nameWidth = kPageIndent[l];
        text.width = style.pageTextWidth[l];
        if (const int32_t own = script.variable(kVarPageIndents + i); own != 0) {
            if (own > 0) text.indent = text.nameWidth = (text.baseSize + text.baseSpacing) * own;
        } else if (const int32_t all = script.variable(kVarPageIndents); all > 0) {
            text.indent = text.nameWidth = (first.baseSpacing + first.baseSize) * all;
        }
        if (text.height < text.textHeight() && text.lineSpacing < 1) text.lineSpacing = 1;
        if (win_.pageMode == 4) text.width = (win_.width - textX()) - (text.indent + textX());
        if (win_.pageMode == kBright) text.setStyle(Text::kOutline, 0xff000000);
        else text.setShadow(0, 0, 0);
    }
    first.maxTakenBack = 0;
    win_.texts[1].maxTakenBack = style.textSize[1] * 12;
    win_.texts[1].wrappedAlign = 0;

    const float top = static_cast<float>(style.windowTop[tableLanguage()]);
    win_.areaBoxes[0] = {0.0f, 0.0f, static_cast<float>(win_.width), top};
    for (size_t i : {size_t{1}, size_t{2}}) win_.areaBoxes[i].y = top, win_.areaBoxes[i].height = static_cast<float>(win_.height) - top;
    win_.window.followsSkipping = true;
    if (script.context().shown.index < 2) win_.pageRestored = script.restoringOrLoaded();
    lineRead_ = script.lineRead();
}

// KOUSAI_TOSHI.exe 0x1403a90a0.
int KousaiMessageLook::textX() {
    const Style& style = *engine_.style;
    if (win_.pageMode != 0) {
        const size_t l = tableLanguage();
        return (win_.width - style.pageTextWidth[l]) / 2 - (style.letterSpacing[l] + style.textSize[l]) / 2;
    }
    return static_cast<int>(engine_.screen().layer(kWindowLayer).shakeX() + static_cast<float>(style.windowX[language()]));
}

// KOUSAI_TOSHI.exe 0x1403a9140.
int KousaiMessageLook::textY() {
    if (hidden_) return win_.height * 2;
    if (win_.pageMode != 0) return 0x88;
    return static_cast<int>(engine_.screen().layer(kWindowLayer).shakeY() + static_cast<float>(engine_.style->windowY[language()]));
}

// KOUSAI_TOSHI.exe 0x1403a9470.
int KousaiMessageLook::drawWindow(int x, int y) {
    const int opaque = engine_.options->windowTransparency;
    if (win_.pageMode != 0) {
        win_.window.setPlace(0, win_.height);
        win_.window.draw(0xff);
        const int alpha = windowAlpha();
        if (win_.pageMode == 1 || win_.pageMode == 3 || win_.pageMode == 4) {
            const int shade = (std::min(opaque, 0xf0) * alpha) / 0xff;
            engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(win_.width), static_cast<float>(win_.height),
                                           static_cast<uint32_t>(shade) << 24, kModeNormal);
        }
        return alpha;
    }
    if (hidden_) return 0;
    const int alpha = windowAlpha();
    Image& frame = engine_.language == Language::English ? frameEnglish_ : frame_;
    // All three stand on the first one's height.
    const float top = static_cast<float>(win_.height - static_cast<int>(shade_.height)) + static_cast<float>(y);
    for (Image* image : {&shade_, &plate_, &frame}) image->setPlace(static_cast<float>(x), top);
    if (opaque > 0x10) {
        shade_.draw((alpha * opaque) / 0xff);
        plate_.draw((alpha * opaque) / 0xff);
    }
    if (opaque > 0) frame.draw(alpha);
    return alpha;
}

// KOUSAI_TOSHI.exe 0x1403aa070.
void KousaiMessageLook::readySign() {
    win_.signSince = engine_.clock->counter() - 0.0;
    turning_.show(engine_.script().mayShorten() ? 0 : 15);
    turning_.setCells(60, 60, 0, 50, 33);
    atText_.show(engine_.script().mayShorten() ? 0 : 15);
    atText_.setCells(50, 50, 0, 21, 50);
    atText_.setPlace3(8.0f, static_cast<float>((win_.texts[static_cast<int>(language())].baseSize - 50) / 2));
}

// KOUSAI_TOSHI.exe 0x1403aa170: as LUNARiA.exe's (0x140350e80), but the sign at a block's end has fixed places.
void KousaiMessageLook::drawSign(int alpha, bool ends) {
    if (!signsMayShow()) return;
    const Text& text = win_.texts[static_cast<int>(language())];
    const auto atEnd = [&](int x, int y, int shade) {
        turning_.setColor(0xff, shade, shade, shade);
        turning_.setPlace(x, y);
        turning_.draw(alpha);
    };
    if (win_.pageMode != 0 && text.lineCount != 0) {
        if (!ends) {
            putAtLine(text, text.lineCount, 0);
            drawWaiting(alpha);
        } else if (win_.pageMode == kBright) {
            atEnd(0x6cd, 0x3ea, 0);
        } else {
            atEnd(0x6a7, 0x3a4, 0xff);
        }
        return;
    }
    if (win_.moreLines) {
        putAtLine(text, win_.linesPerPage[tableLanguage()], 0);
        atText_.draw(alpha);
        return;
    }
    if (drawMoreBelow(text, alpha)) return;
    if (ends) {
        atEnd(0x6cc, 0x3e0, 0xff);
    } else {
        putAtLine(text, text.lineCount, 0);
        drawWaiting(alpha);
    }
}

// In LogVoice's slot 18, KOUSAI_TOSHI.exe 0x140200840.
void KousaiMessageLook::drawSignAlone() {
    turning_.setColor(0xff, 0xff, 0xff, 0xff);
    turning_.setPlace((static_cast<float>(win_.width) - turning_.width) - 16.0f, (static_cast<float>(win_.height) - turning_.height) - 16.0f);
    turning_.draw(0xff);
}

}  // namespace

std::unique_ptr<MessageLook> kousaiMessageLook(MessageWin& window, Engine& engine) { return std::make_unique<KousaiMessageLook>(window, engine); }

}  // namespace nyan::luca
