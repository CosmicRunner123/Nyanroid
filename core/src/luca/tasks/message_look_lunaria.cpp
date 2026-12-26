// LUNARiA's message window: LUNARiA.exe 0x14034eab0 to 0x140351700. tasks/message_look.hpp. A box cut from one picture, with a tab as
// wide as the speaker's name; no buttons.

#include "message_look_common.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string_view>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kBoxHeight = 256;  // of the render the box is drawn into

// The speakers whose tab is always as wide as this, whatever their names' width: where LUNARiA.exe has the names. In another build they
// lie elsewhere, and every name has its own width.
struct FixedTab {
    uint64_t name;
    int width;
};
constexpr FixedTab kFixedTabs[] = {{0x14049d9b8, 0x13b}, {0x14049d9f0, 0x13b}, {0x14049d9e0, 0x123}, {0x14049da18, 0x1ac}, {0x14049da08, 0x1ac}};
constexpr uint64_t kWindowPicture = 0x14049d9d0;  // the name of the whole window's picture

// A corner colour with its alpha times `alpha` / 255.
uint32_t faded(uint32_t color, int alpha) {
    return std::min(((color >> 24) * static_cast<uint32_t>(alpha)) / 0xff, 0xffu) << 24 | (color & 0xffffff);
}

class LunariaMessageLook final : public CommonMessageLook {
public:
    LunariaMessageLook(MessageWin& window, Engine& engine);

    void make() override;
    int textX() override;
    int textY() override;
    void prepareDraw() override;
    int drawWindow(int x, int y) override;
    void readySign() override;
    void drawSign(int alpha, bool ends) override;
    void drawSignAlone() override;

private:
    void drawWhite();
    int tabWidth();
    void drawBox(int x, int y, int tab, int alpha, bool intoRender);

    Image windowPicture_;          // +0x2a8a8
    RenderPicture white_;          // +0x2c8e0: stands in for windowPicture_ if the game has no such picture
    std::array<Image, 2> boxes_;   // +0x3b40, +0x5b78 (0xfa6d, 0xfa6e; 0xfa6f, 0xfa70 on screens that aren't 1280 wide): without and with a tab
    RenderPicture boxMask_;        // +0x3a788
    int maskTab_ = -1, maskLanguage_ = -1;  // 0x140575ad4, 0x140575ad8: what it was drawn for
};

LunariaMessageLook::LunariaMessageLook(MessageWin& window, Engine& engine)
    : CommonMessageLook(window, engine), windowPicture_(engine), white_(engine), boxes_{Image(engine), Image(engine)}, boxMask_(engine, engine.width, kBoxHeight) {}

// LUNARiA.exe 0x14034eab0.
void LunariaMessageLook::make() {
    // The picture is only shown with Style::pageFadePicture, which this game doesn't have.
    if (engine_.style->pageFadePicture) {
        if (!engine_.exe || !identifyExe(*engine_.exe).knownBuild) fail("Luca System: the message window's picture can't be looked up in this build of LUNARiA.exe");
        const std::optional<int> id = engine_.files->find(FileKind::Images, engine_.exe->string(kWindowPicture));
        if (id && *id >= 0) windowPicture_.open(*id);
        if (windowPicture_.stateNow() == -1) drawWhite();
    }
    const bool usual = win_.width == 0x500;
    for (int i = 0; i < 2; ++i) boxes_[static_cast<size_t>(i)].open((usual ? 0xfa6d : 0xfa6f) + i);
    win_.window.refer(boxes_[0]);
    lieInLayer(win_.window);
    turning_.open(0xfa35);
    turnAboutMiddle(turning_, 1);
    lieInLayer(turning_);
    atText_.open(0xfa36, true);
    atText_.show();
    openArrows(usual ? 0xfa38 : 0xfa39, usual ? 0xfa3a : 0xfa3b);
    engine_.images->effects->drawFaceMask(faceMask, win_.width, win_.height);
}

// In LUNARiA.exe 0x14034eab0, at 0x14034eb90: a render of the design size, all white.
void LunariaMessageLook::drawWhite() {
    white_.resize(0, 0);
    white_.begin();
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(win_.width), static_cast<float>(win_.height), 0xffffffff, kModeNormal);
    white_.end();
}

// LUNARiA.exe 0x14034f800.
int LunariaMessageLook::textX() {
    const Style& style = *engine_.style;
    if (win_.pageMode != 0) {
        const size_t l = tableLanguage();
        return (win_.width - style.pageTextWidth[l]) / 2 - (style.letterSpacing[l] + style.textSize[l]) / 2;
    }
    return static_cast<int>(engine_.screen().layer(kWindowLayer).shakeX() + static_cast<float>(style.windowX[language()]));
}

// LUNARiA.exe 0x14034f8a0.
int LunariaMessageLook::textY() {
    if (win_.pageMode != 0) return (win_.height - win_.texts[static_cast<int>(language())].height) / 2;
    return static_cast<int>(engine_.screen().layer(kWindowLayer).shakeY() + static_cast<float>(engine_.style->windowY[language()]));
}

// LUNARiA.exe 0x14034fdf0: 0 = no tab.
int LunariaMessageLook::tabWidth() {
    const int least = (win_.width * 0xb4) / 0x500;
    const TextLine& name = win_.names[language()];
    int width = name.forcedWidth != 0 ? name.forcedWidth : name.width;
    const std::u16string text = win_.texts[static_cast<int>(language())].lineText(name);
    if (engine_.exe && identifyExe(*engine_.exe).knownBuild) {
        for (const FixedTab& tab : kFixedTabs)
            if (sameWord(text, engine_.exe->string(tab.name))) return std::max(tab.width, least);
    }
    if (width < 1) return width;
    return std::max(width, least);
}

// LUNARiA.exe 0x14034f920: with Style::pageFadePicture the window is a part of one large picture, and the box is its mask.
void LunariaMessageLook::prepareDraw() {
    if (!engine_.style->pageFadePicture) return;
    ImageRef& window = win_.window;
    if (windowPicture_.stateNow() == -1) {
        if (!white_.filled()) drawWhite();  // the device's pictures were lost
        window.follow(white_);
    } else {
        window.follow(windowPicture_);
    }
    const int height = engine_.style->nameFromBottom[tableLanguage()];
    window.setSource(0.0f, static_cast<float>(win_.height - height), static_cast<float>(win_.width), static_cast<float>(height));
    window.prepareDraw();
    if (!windowOnShow()) return;
    const int tab = tabWidth(), language = static_cast<int>(engine_.language);
    if (tab != maskTab_ || language != maskLanguage_ || !boxMask_.filled()) {
        boxMask_.begin();
        engine_.canvas->fillRectAtTask(0.0f, 0.0f, 1280.0f, 256.0f, 0xff000000, kModeNormal);
        drawBox(0, 0, tab, 0xff, true);
        boxMask_.end();
    }
    maskLanguage_ = language;
    maskTab_ = tab;
    boxMask_.setPosition(0.0f, window.drawY());
}

// LUNARiA.exe 0x14034fb30.
int LunariaMessageLook::drawWindow(int x, int y) {
    ImageRef& window = win_.window;
    const int opaque = engine_.options->windowTransparency;
    if (win_.pageMode != 0) {
        window.setPlace(0, win_.height);
        window.draw(0xff);
        const int alpha = windowAlpha();
        if (win_.pageMode < 1 || win_.pageMode > 4 || win_.pageMode == 2) return alpha;
        const int shade = std::min((std::min(opaque, 0xf0) * alpha) / 0xff, 0xff);
        engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(win_.width), static_cast<float>(win_.height), static_cast<uint32_t>(shade) << 24, kModeNormal);
        return alpha;
    }
    const int alpha = windowAlpha();
    if (!engine_.style->pageFadePicture) {
        drawBox(x, y, tabWidth(), (alpha * opaque) / 0xff, false);
        return alpha;
    }
    window.setColor((alpha * opaque) / 0xff, 0xff, 0xff, 0xff);
    window.mask = nullptr;
    window.maskRender = &boxMask_;
    window.maskIndex = 0;
    window.maskKind = 3;
    window.maskIsTask = false;
    window.setPlace(x, y);
    window.draw(0xff);
    return alpha;
}

// LUNARiA.exe 0x14034ffd0: three rows of pieces, of which one stretches with the tab and one with the screen's width. The lowest row
// goes from the box's first colour to its third. Into a render it stands at its top, on the screen at the window's place.
void LunariaMessageLook::drawBox(int x, int y, int tab, int alpha, bool intoRender) {
    const Style& style = *engine_.style;
    Image& box = boxes_[tab != 0 ? 1 : 0];
    const int width = win_.width, stripHeight = style.nameFromBottom[tableLanguage()];
    const float stretched = static_cast<float>((tab != 0 ? tab + 0x16 + win_.texts[0].baseSize : 0) - 0x24);
    // English letters are smaller, and the tab begins as much lower.
    const int lower = 8 + (language() == 1 ? style.textSize[0] - style.textSize[1] : 0);
    x += style.windowX[language()] - 0xd5;
    if (!intoRender) y += win_.height - stripHeight;
    y += lower;
    const uint32_t top = faded(style.box[0], alpha), bottom = faded(style.box[2], alpha);

    const auto put = [&](int at, int u, int v, int w, int h) {
        box.setPlace(at, y);
        box.setSource(static_cast<float>(u), static_cast<float>(v), static_cast<float>(w), static_cast<float>(h));
    };
    const auto draw = [&] { box.drawRect({top, top, top, top}); };
    const auto after = [&](int at) { return static_cast<int>(static_cast<float>(at) + box.width); };

    const int tabHeight = 0x28 - lower;
    put(x, 0, 0, 0xbd, tabHeight);
    draw();
    int at = after(x);
    put(at, 0xbd, 0, 0xc3, tabHeight);
    if (box.width < stretched) box.width = stretched;
    draw();
    at = after(at);
    put(at, 0x180, 0, 100, tabHeight);
    draw();
    at = after(at);
    put(at, 0x1e4, 0, 7, tabHeight);
    box.width = static_cast<float>(width - at);
    draw();
    y += tabHeight;

    put(x, 0, 0x28, 0xbd, 0x31);
    draw();
    at = after(x);
    put(at, 0xbd, 0x28, 0xc3, 0x31);
    if (box.width < stretched) box.width = stretched;
    draw();
    at = after(at);
    put(at, 0x180, 0x28, 100, 0x31);
    draw();
    at = after(at);
    put(at, 0x1e4, 0x28, 7, 0x31);
    box.width = static_cast<float>(width - at - 0x87);
    draw();
    at = after(at);
    put(at, 0x1eb, 0x28, 0x5a, 0x31);
    box.width = static_cast<float>(width - at - 0x2d);
    draw();
    y += 0x31;

    const auto drawLowest = [&] {
        box.height = static_cast<float>(stripHeight - 0x59);
        box.drawRect({top, top, bottom, bottom});
    };
    put(x, 0, 0x59, 0xbd, 0x14);
    drawLowest();
    at = after(x);
    put(at, 0xbd, 0x59, 0x12e, 0x14);
    box.width = static_cast<float>(width - at - 0x87);
    drawLowest();
    at = after(at);
    put(at, 0x1eb, 0x59, 0x5a, 0x14);
    box.width = static_cast<float>(width - at - 0x2d);
    drawLowest();
}

// LUNARiA.exe 0x140350d90.
void LunariaMessageLook::readySign() {
    win_.signSince = engine_.clock->counter() - 0.0;
    turning_.show(engine_.script().mayShorten() ? 0 : 15);
    turning_.setCells(0x23, 0x23, 0, 0x17, 100);
    atText_.show(engine_.script().mayShorten() ? 0 : 15);
    atText_.setCells(0x20, 0x1a, 0, 7, 100);
    atText_.setPlace3(4.0f, 22.0f);
}

// LUNARiA.exe 0x140350e80. Unlike the other exes' it also looks at `ends` for the window beside the picture.
void LunariaMessageLook::drawSign(int alpha, bool ends) {
    if (!signsMayShow()) return;
    const Text& text = win_.texts[static_cast<int>(language())];
    if (win_.pageMode != 0 && text.lineCount != 0) {
        if (ends) {
            turning_.setPlace(text.width - 0x10 + textX(), text.height + textY() - 0x20);
            turning_.draw(alpha);
        } else {
            putAtLine(text, text.lineCount, 0);
            drawWaiting(alpha);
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
        turning_.setPlace(text.width - 0xd + textX(), (text.height - text.lineSpacing) + textY() - 0x22);
        turning_.draw(alpha);
    } else {
        putAtLine(text, text.lineCount, 0);
        drawWaiting(alpha);
    }
}

// In LogVoice's slot 18, LUNARiA.exe 0x1401b8190.
void LunariaMessageLook::drawSignAlone() {
    turning_.setPlace((static_cast<float>(win_.width) - turning_.width) - 16.0f, (static_cast<float>(win_.height) - turning_.height) - 16.0f);
    turning_.draw(0xff);
}

}  // namespace

std::unique_ptr<MessageLook> lunariaMessageLook(MessageWin& window, Engine& engine) { return std::make_unique<LunariaMessageLook>(window, engine); }

}  // namespace nyan::luca
