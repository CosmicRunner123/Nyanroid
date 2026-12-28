// CARTAGRA's message window: CARTAGRA.exe 0x1403bc1a0 to 0x1403c1b10. tasks/message_look.hpp. One picture as wide as the screen that is
// fainter at its left end; behind a text that the script puts somewhere else a soft box; two lists of buttons, of which the option
// shortcutMenu picks one (MessageWin::bar, tasks/message_buttons.hpp).
//
// The box 0x1403be7a0 is only the window's mask with Style::pageFadePicture, which this game's settings have off. Left out: the picture
// 0xf833 (+0x3af70), which is opened and never drawn, and the white render +0x36bb0 that stands in for a missing picture of the window
// (the port fails then).

#include "message_look_common.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/manual.hpp"
#include "nyan/luca/tasks/message_buttons.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

// The names of the window's pictures, where CARTAGRA.exe has them; the first of Options::own picks one. The last two are its pages
// of text for the second, in Japanese and in the other languages.
constexpr std::array<uint64_t, 2> kWindowNames{0x14050fdd0, 0x14050fde8};
constexpr std::array<uint64_t, 2> kPageNames{0x14050fe10, 0x14050fdf8};

constexpr int32_t kVarVerticalPage = 4;       // not 0: Japanese text over the whole screen is written from top to bottom
constexpr EngineVar kVarLineSpacing{30015};    // and the two behind it: by language; 0 = the style's
constexpr EngineVar kVarCentred{26023};
constexpr int32_t kVarTextX = 8001;           // by language, as the three behind it: the script puts the text there instead
constexpr int32_t kVarTextY = 8004;
constexpr int32_t kVarPageX = 8007;           // by language: how much text over the screen is moved
constexpr int32_t kVarPageY = 8010;
constexpr int32_t kMiddle = 0x7ffb;           // for the first two: in the middle of the screen

constexpr int kDrops = 8;  // of the sign "go on"
constexpr int kBoxHeight = 256;  // of the render the box is drawn into

// A colour as the box has it: with its alpha times 255 / 255.
uint32_t clamped(uint32_t color) { return std::min(((color >> 24) * 0xff) / 0xff, 0xffu) << 24 | (color & 0xffffff); }

class CartagraMessageLook final : public CommonMessageLook {
public:
    CartagraMessageLook(MessageWin& window, Engine& engine);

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
    size_t windowKind() const;
    bool textHasOwnPlace() const { return ownX_[language()] != 0 || ownY_[language()] != 0; }
    void settleOwnPlace();
    void drawButtons();
    int tabWidth();
    void drawBox(int tab);

    std::array<Image, 2> windows_;  // +0x2e7d0, +0x308c8
    std::array<Image, 2> pages_;    // +0x329c0, +0x34ab8
    // +0x42e8, +0x63e0 (0xf889, 0xf88a; 0xf88b, 0xf88c on screens that aren't 1280 wide): the box without and with a tab. MessageWin::window
    // stands for the first: it has the fades, and is itself only drawn below the screen, or with nothing to see.
    std::array<Image, 2> boxes_;
    RenderPicture boxMask_;         // +0x643f8
    int maskTab_ = -1, maskLanguage_ = -1;  // 0x1405a1ad4, 0x1405a1ad8: what it was drawn for
    Image frame_;                   // +0x3d068 (0xf9b0): the box behind a text with a place of its own
    Image dropPicture_;             // +0x38e78 (0xf82c)
    std::array<ImageRef, kDrops> drops_;  // +0x3f168
    int dropsShown_ = -1;           // +0x3f160: this drop comes in now, kDrops = all go; -1 = the sign isn't ready
    std::array<int, 3> top_{};      // +0x29148, by language: the window's, or that of the text over the screen
    std::array<int32_t, 3> ownX_{}, ownY_{};    // +0x666c4, +0x666d0
    std::array<int32_t, 3> pageX_{}, pageY_{};  // +0x666dc, +0x666e8
    bool vertical_ = false;         // +0x666f5
};

CartagraMessageLook::CartagraMessageLook(MessageWin& window, Engine& engine)
    : CommonMessageLook(window, engine),
      windows_{Image(engine), Image(engine)},
      pages_{Image(engine), Image(engine)},
      boxes_{Image(engine), Image(engine)},
      boxMask_(engine, engine.width, kBoxHeight),
      frame_(engine),
      dropPicture_(engine),
      drops_{ImageRef(engine), ImageRef(engine), ImageRef(engine), ImageRef(engine), ImageRef(engine), ImageRef(engine), ImageRef(engine),
             ImageRef(engine)} {}

// CARTAGRA.exe 0x1403bc1a0.
void CartagraMessageLook::make() {
    if (!engine_.exe || !identifyExe(*engine_.exe).knownBuild) fail("Luca System: the message window's pictures can't be looked up in this build of CARTAGRA.exe");
    const auto open = [this](Image& image, uint64_t name) {
        const std::optional<int> id = engine_.files->find(FileKind::Images, engine_.exe->string(name));
        if (!id || *id < 0) fail("Luca System: a picture of the message window is missing");
        image.open(*id);
    };
    for (size_t i = 0; i < 2; ++i) open(windows_[i], kWindowNames[i]), open(pages_[i], kPageNames[i]);
    frame_.open(0xf9b0);
    const bool usual = win_.width == 0x500;
    for (int i = 0; i < 2; ++i) boxes_[static_cast<size_t>(i)].open((usual ? 0xf889 : 0xf88b) + i);
    win_.window.refer(boxes_[0]);
    lieInLayer(win_.window);

    dropPicture_.open(0xf82c);
    for (size_t i = 0; i < drops_.size(); ++i) {
        ImageRef& drop = drops_[i];
        drop.refer(dropPicture_);
        drop.setSource(static_cast<float>(70 * i), 0.0f, 70.0f, 73.0f);
        drop.setSize(87, 91);
        lieInLayer(drop);
    }
    dropsShown_ = -1;

    openArrows(usual ? 0xf852 : 0xf853, usual ? 0xf854 : 0xf855);
    engine_.images->effects->drawFaceMask(faceMask, win_.width, win_.height);
    // This game's faces' mask lies in the window's layer as the window does (+0x63048, +0x63192; the box's own mask doesn't).
    faceMask.layer = &engine_.screen().layer(kWindowLayer);
    if (win_.bar) win_.bar->make();  // 0x1403bf790
    // The pages the window can open are its children, too.
    engine_.tasks->add(engine_.saveLoad(), "task::SaveLoad");
    engine_.tasks->add(engine_.optionsMenu(), "task::Options");
    engine_.tasks->add(engine_.manual(), "task::Manual");
}

// CARTAGRA.exe 0x1403bce10.
void CartagraMessageLook::applyTextOptions() {
    Script& script = engine_.script();
    const Style& style = *engine_.style;
    Text& first = win_.texts[0];
    vertical_ = script.variable(kVarVerticalPage) != 0;
    for (int i = 0; i < 3; ++i) {
        const size_t l = static_cast<size_t>(i);
        Text& text = win_.texts[i];
        text.emptyLineHeight = 0;
        text.baseSize = style.textSize[l];
        text.baseSpacing = style.letterSpacing[l];
        text.rubySize = style.rubySize;
        text.rubyPitch = style.rubyPitch;
        text.rubyHeight = style.rubyHeight;
        text.afterMark = static_cast<int8_t>(style.afterMark);
        if (win_.pageMode == 0) {
            text.rubyOverhang = (style.rubySize * 70) / 100;
            top_[l] = style.windowTop[l];
            text.indentAfterQuote = style.messageFlag[l];
            text.nameBeside = style.nameInOwnLine;
            text.separateName = true;
            text.width = style.textWidth[l];
            text.height = text.fullHeight = (style.textSize[l] + style.lineSpacing[l]) * style.textLines[l];
            text.lineSpacing = style.lineSpacing[l];
            text.family = 0;
            if (const int32_t own = script.variable(kVarLineSpacing + i); own != 0) text.lineSpacing = own;
            text.indent = text.nameWidth = 0;
            text.dropLeadingSpaces = true;
            text.setShadow(0, 0, 0);
            text.centred = script.variable(kVarCentred) != 0;
            continue;
        }
        text.rubyOverhang = style.rubySize;
        text.nameBeside = style.pageNameInOwnLine;
        text.separateName = false;
        text.lineSpacing = style.pageLineSpacing[l];
        text.height = text.fullHeight = style.pageTextHeight[l];
        text.indent = 0;
        text.nameWidth = first.baseSize + first.baseSpacing;
        text.width = style.pageTextWidth[l];
        first.family = 1;
        text.dropLeadingSpaces = false;
        text.fullHeight = text.height;
        top_[l] = (win_.height - text.height) / 2;
        if (text.height < text.textHeight() && text.lineSpacing < 1) text.lineSpacing = 1;
        if (win_.pageMode == 4) {
            const int left = textX();
            text.width = (win_.width - (text.indent + left)) - textX();
        }
    }
    for (int i = 0; i < 3; ++i) {
        const size_t l = static_cast<size_t>(i);
        // Of the first two the exe keeps the low 16 bits, without a sign.
        ownX_[l] = static_cast<uint16_t>(script.variable(kVarTextX + i));
        ownY_[l] = static_cast<uint16_t>(script.variable(kVarTextY + i));
        pageX_[l] = script.variable(kVarPageX + i);
        pageY_[l] = script.variable(kVarPageY + i);
    }

    // The game's system fonts: for a text with a place of its own, and for vertical text all the way.
    const FontStore& fonts = *engine_.fonts;
    const TextFont* const japanese = fonts.systemFont(44);
    const TextFont* const english = fonts.systemFont(42);
    const TextFont* const chinese = fonts.systemFont(44, true) ? fonts.systemFont(44, true) : japanese;
    const bool page = win_.pageMode != 0 && vertical_;
    const std::array<const TextFont*, 3> own{japanese, english, chinese};
    for (int i = 0; i < 3; ++i) {
        const size_t l = static_cast<size_t>(i);
        Text& text = win_.texts[i];
        text.verticalFont = text.rubyFont = nullptr;
        text.font = page || ownX_[l] != 0 || ownY_[l] != 0 ? own[l] : nullptr;
        if (!page) continue;
        if (i == 0) text.verticalFont = fonts.verticalSystemFont();
        if (!text.font) fail("Luca System: CARTAGRA's system fonts are missing");
        text.size = text.baseSize = text.font->size;
    }

    first.maxTakenBack = 0;
    win_.texts[1].maxTakenBack = style.textSize[1] * 12;
    win_.texts[1].wrappedAlign = 0;
    const float top = static_cast<float>(style.windowTop[tableLanguage()]);
    win_.areaBoxes[0] = {0.0f, 0.0f, static_cast<float>(win_.width), top};
    for (size_t i : {size_t{1}, size_t{2}}) win_.areaBoxes[i].y = top, win_.areaBoxes[i].height = static_cast<float>(win_.height) - top;
    win_.window.followsSkipping = true;
    if (win_.bar) win_.bar->windowLaidOut();
}

// The first of Options::own. (The exe takes any number that stands in config.dat.)
size_t CartagraMessageLook::windowKind() const {
    const std::vector<int>& own = engine_.options->own;
    return !own.empty() && own[0] == 1 ? 1 : 0;
}

// In 0x1403bd630 and wherever the two are used: "in the middle" becomes a number, once the text is there.
void CartagraMessageLook::settleOwnPlace() {
    const size_t l = language();
    Text& text = win_.texts[static_cast<int>(l)];
    if (ownX_[l] == kMiddle) ownX_[l] = (win_.width - text.widest) / 2;
    if (ownY_[l] == kMiddle) ownY_[l] = (win_.height - text.textHeight()) / 2;
}

// CARTAGRA.exe 0x1403bd630. (0x1417c1a00 is Style::windowX.)
int CartagraMessageLook::textX() {
    const Style& style = *engine_.style;
    const size_t l = language();
    if (win_.pageMode != 0) {
        const Text& first = win_.texts[0];
        if (l == 0) return win_.width + (pageX_[0] - (first.lineSpacing + (first.baseSize + first.lineSpacing) * -20 + win_.width) / 2);
        return (pageX_[l] + (win_.width - style.pageTextWidth[2]) / 2) - (style.textSize[2] + style.letterSpacing[2]) / 2;
    }
    settleOwnPlace();
    if (!textHasOwnPlace()) return static_cast<int>(engine_.screen().layer(kWindowLayer).shakeX() + static_cast<float>(style.windowX[l]));
    return ownX_[l];
}

// In 0x14023daa0, behind its calls of the window and the arrows. (Vertical text is as high as its lines are long.)
int CartagraMessageLook::textY() {
    const size_t l = language();
    if (win_.pageMode != 0) return l == 0 ? (win_.height - engine_.style->pageTextWidth[0]) / 2 + pageY_[0] : (win_.height - win_.texts[2].height) / 2 + pageY_[l];
    settleOwnPlace();
    if (textHasOwnPlace()) return ownY_[l];
    return static_cast<int>(engine_.screen().layer(kWindowLayer).shakeY() + static_cast<float>(top_[tableLanguage()] + 0x1c) + static_cast<float>(l == 1 ? -7 : 0));
}

// In 0x1403bd790: 0 = no tab. (It also fetches the name's letters and does nothing with them.)
int CartagraMessageLook::tabWidth() {
    const TextLine& name = win_.names[language()];
    if (name.glyphs == 0) return 0;
    const int width = name.forcedWidth != 0 ? name.forcedWidth : name.width;
    const int least = (win_.width * 0xb4) / 0x500;
    return width > 0 && width < least ? least : width;
}

// CARTAGRA.exe 0x1403be7a0: three rows of pieces, of which one stretches with the tab and one with the screen's width; the lowest goes
// from the box's first colour to its third. It is also given a place and an alpha, and doesn't look at them.
void CartagraMessageLook::drawBox(int tab) {
    const Style& style = *engine_.style;
    Image& box = boxes_[tab != 0 ? 1 : 0];
    const float stretched = static_cast<float>((tab != 0 ? tab + 0x16 + win_.texts[0].baseSize : 0) - 0x24);
    // English letters are smaller, and the tab begins as much lower.
    const int lower = (language() == 1 ? style.textSize[0] - style.textSize[1] : 0) + 8;
    const uint32_t top = clamped(style.box[0]), bottom = clamped(style.box[2]);
    constexpr int kLeft = -0xd5;

    const auto put = [&](int x, int y, int u, int v, int w, int h) {
        box.setPlace(x, y);
        box.setSource(static_cast<float>(u), static_cast<float>(v), static_cast<float>(w), static_cast<float>(h));
    };
    const auto after = [&](int x) { return static_cast<int>(static_cast<float>(x) + box.width); };
    const auto row = [&](int y, int v, int h) {
        const auto draw = [&] { box.drawRect({top, top, top, top}); };
        put(kLeft, y, 0, v, 0xbd, h);
        draw();
        int x = after(kLeft);
        put(x, y, 0xbd, v, 0xc3, h);
        if (box.width < stretched) box.width = stretched;
        draw();
        x = after(x);
        put(x, y, 0x180, v, 100, h);
        draw();
        x = after(x);
        put(x, y, 0x1e4, v, 7, h);
        box.width = static_cast<float>(win_.width - x);
        draw();
    };
    int y = lower - 0x74;
    row(y, 0, 0x28 - lower);
    y += 0x28 - lower;
    row(y, 0x28, 0x31);
    y += 0x31;

    const float height = static_cast<float>(style.nameFromBottom[tableLanguage()] + 0x1b);
    put(kLeft, y, 0, 0x59, 0xbd, 0x14);
    box.height = height;
    box.drawRect({top, top, bottom, bottom});
    const int x = after(kLeft);
    put(x, y, 0xbd, 0x59, 0x12e, 0x14);
    box.width = static_cast<float>(win_.width - x);
    box.height = height;
    box.drawRect({top, top, bottom, bottom});
}

// CARTAGRA.exe 0x1403bd790. With Style::pageFadePicture the window is a part of one large picture, and the box is its mask. Then the
// sign "go on": its drops come one after the other, and go all together.
void CartagraMessageLook::prepareDraw() {
    if (engine_.style->pageFadePicture) {
        ImageRef& window = win_.window;
        window.follow(windows_[windowKind()]);
        const int height = engine_.style->nameFromBottom[tableLanguage()];
        window.setSource(0.0f, static_cast<float>(win_.height - height), static_cast<float>(win_.width), static_cast<float>(height));
        window.prepareDraw();
        if (windowOnShow()) {
            const int tab = tabWidth(), language = static_cast<int>(engine_.language);
            // (The exe doesn't ask whether the render was lost; its device keeps them.)
            if (tab != maskTab_ || language != maskLanguage_ || !boxMask_.filled()) {
                boxMask_.begin();
                engine_.canvas->fillRectAtTask(0.0f, 0.0f, 1280.0f, 256.0f, 0xff000000, kModeNormal);
                drawBox(tab);
                boxMask_.end();
            }
            maskLanguage_ = language;
            maskTab_ = tab;
            boxMask_.setPosition(0.0f, window.drawY());
        }
    }
    if (dropsShown_ < 0) return;
    // This one has no fade that runs (one that is over has no length any more).
    const auto still = [](ImageRef& drop) { return drop.stateNow() == -1 || drop.alpha.edgeLength == 0.0f || !drop.visible; };
    if (dropsShown_ >= kDrops) {
        if (still(drops_[0])) readySign();
        return;
    }
    if (!still(drops_[static_cast<size_t>(dropsShown_)])) return;
    if (++dropsShown_ < kDrops) {
        ImageRef& next = drops_[static_cast<size_t>(dropsShown_)];
        next.show(10);
        return;
    }
    for (ImageRef& drop : drops_) {
        drop.alpha.delay = 40.0f;
        drop.fadeOut(30);
    }
}

// CARTAGRA.exe 0x1403bdfd0. (The window's own place across, +0x2913c, only ever gets 0.)
int CartagraMessageLook::drawWindow(int x, int y) {
    ImageRef& window = win_.window;
    const int opaque = engine_.options->windowTransparency;
    y += top_[tableLanguage()];
    if (win_.pageMode != 0) {
        window.setPlace(0, win_.height);
        window.draw(0xff);
        const int alpha = windowAlpha();
        if (win_.pageMode == 1 || win_.pageMode == 3 || win_.pageMode == 4) {
            const int shade = (std::min(opaque, 0xf0) * alpha) / 0xff;
            if (windowKind() == 0)
                engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(win_.width), static_cast<float>(win_.height),
                                               static_cast<uint32_t>(std::min(shade, 0xff)) << 24, kModeNormal);
            else
                pages_[language() != 0 ? 1 : 0].drawPlain(shade);
        }
        drawButtons();
        return alpha;
    }
    const int alpha = windowAlpha();
    const size_t l = language();
    if (engine_.style->pageFadePicture) {
        window.setColor((alpha * opaque) / 0xff, 0xff, 0xff, 0xff);  // written out: below 0 the alpha stays
        window.mask = nullptr;
        window.maskRender = &boxMask_;
        window.maskIndex = 0;
        window.maskKind = 3;
        window.maskIsTask = false;
        window.setPlace(x, y);
        window.draw(0xff);
        return alpha;
    }
    if (textHasOwnPlace()) {
        // A soft box around the text, which stands still while the window shakes; the window itself has nothing to see.
        const int faded = window.alpha.value();
        const Text& text = win_.texts[static_cast<int>(l)];
        const uint32_t shade = static_cast<uint32_t>(std::min((faded * opaque) / 0xff, 0xff));
        engine_.parts->frameOf(frame_.textures[0], static_cast<float>(ownX_[l] - 0x1e), static_cast<float>(ownY_[l] - 0x1e),
                               static_cast<float>(text.widest + 0x3c), static_cast<float>(text.textHeight() + 0x3c), shade << 24);
        window.draw(0);
        drawButtons();
        return faded;
    }
    // Three pieces beside each other: up to the text it comes in, and the last 400 pixels are one of their own.
    const auto strength = [&](int part) { return static_cast<uint32_t>(std::min((((opaque * part) / 0xff) * alpha) / 0xff, 0xff)) << 24 | 0xffffff; };
    const uint32_t atTop = strength(0x96), atBottom = strength(0xbe), full = strength(0xff);
    Image& picture = windows_[windowKind()];
    const float first = static_cast<float>(textX() - 0x14), last = static_cast<float>(win_.width - 400);
    const float height = static_cast<float>(static_cast<int>(picture.height));
    picture.prepare();
    // CARTAGRA.exe 0x14022f7d0: a part of the picture beside where the whole one would stand.
    const auto piece = [&](float from, float to, const std::array<uint32_t, 4>& corners) {
        const float top = picture.drawY() + static_cast<float>(y), left = picture.drawX() + from;
        engine_.canvas->drawRect(picture.params, left, top, to - from, height, from, 0.0f, to - from, height, corners);
    };
    piece(0.0f, first, {atTop, full, atBottom, full});
    piece(first, last, {full, full, full, full});
    piece(last, static_cast<float>(win_.width), {full, full, full, full});
    drawButtons();
    return alpha;
}

// CARTAGRA.exe 0x1403bf710, and written out twice in 0x1403bdfd0. The buttons go with the window, even one that hasn't begun to come,
// unless a choice has its place. (The exe asks for one mark more, +0x2e7b4, which nothing sets. Written out, it doesn't ask whether the
// buttons are switched off, and draws what lies in front of its two lists: a slip, not kept.)
void CartagraMessageLook::drawButtons() {
    if (win_.bar) win_.bar->draw(win_.choiceNext || win_.staysOpen ? 0xff : win_.window.alpha.value());
}

// CARTAGRA.exe 0x1403bf2e0.
void CartagraMessageLook::readySign() {
    dropsShown_ = 0;
    win_.signSince = engine_.clock->counter() - 0.0;
    for (ImageRef& drop : drops_) {
        if (!drop.visible) continue;
        if (drop.leavesAtEnd) drop.drop();
        else drop.hide();
    }
    drops_[0].show(10);
}

// CARTAGRA.exe 0x1403bf4a0. It doesn't ask what comes next. Behind text over the screen the sign stands at the last line, else at the
// window's corner; a text with a place of its own has none.
void CartagraMessageLook::drawSign(int alpha, bool) {
    if (!signsMayShow()) return;
    const size_t l = language();
    const Text& text = win_.texts[static_cast<int>(l)];
    if (win_.pageMode != 0 && text.lineCount != 0) {
        for (ImageRef& drop : drops_) {
            for (int line = text.lineCount - 1; line >= 0; --line) {
                const TextLine& at = text.ring()[static_cast<size_t>(line)];
                if (at.glyphs == 0 || (at.forcedWidth == 0 && at.width == 0)) continue;
                if (l == 0) {  // it is vertical: below the column's end, and one column further to the left
                    const Text& first = win_.texts[0];
                    int x = at.x;
                    if (at.family == 1) x -= at.y;
                    drop.setPlace(((x - first.lineSpacing) - first.baseSize) - 0x14, first.width - 0x27 + first.y);
                } else {
                    int x = 0;
                    if (at.glyphs != 0) x = at.forcedWidth != 0 ? at.forcedWidth : at.width;
                    int left = at.x;
                    if (at.family == 1) left -= at.y;
                    drop.setPlace(x + left, text.lineTop(line) - 0x18);
                }
                break;
            }
            drop.draw(alpha);
        }
        return;
    }
    if (textHasOwnPlace()) return;
    for (ImageRef& drop : drops_) {
        drop.setPlace(0x5cb, 0x3e1);
        drop.draw(0xff);
    }
}

// In LogVoice's slot 18, CARTAGRA.exe 0x14021c9f0: not the drops but the sheet they are cut from, in the screen's corner. (Nothing shows
// that picture, so an image that has to be shown before it is drawn stays away: slip of the exe.)
void CartagraMessageLook::drawSignAlone() {
    dropPicture_.setPlace((static_cast<float>(win_.width) - dropPicture_.width) - 16.0f, (static_cast<float>(win_.height) - dropPicture_.height) - 16.0f);
    dropPicture_.draw(0xff);
}

}  // namespace

std::unique_ptr<MessageLook> cartagraMessageLook(MessageWin& window, Engine& engine) { return std::make_unique<CartagraMessageLook>(window, engine); }

}  // namespace nyan::luca
