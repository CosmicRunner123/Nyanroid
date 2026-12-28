// The message windows of Kanon (Kanon.exe 0x1403505e0 to 0x140354000) and AIR (AIR.exe 0x14034fb80 to 0x140353f60): a plate that goes by
// the speaker's name, with four buttons beside the text. tasks/message_look.hpp.
//
// Pictures: the numbers from 0xfa00 on are the engine's own, of the pictures the exe brings along.

#include "message_look_common.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

// The buttons beside the text, in their order.
enum Button { kMenu = 0, kSkip = 1, kAuto = 2, kVoice = 3 };

constexpr int kSwitchSound = 4;

constexpr EngineVar kVarNoButtons{26019};

// Speakers whose names stand on another plate than the usual one, because they are long or because of the plate's picture: where the
// exe has the names. In another build they lie elsewhere, and the plate is the usual one.
struct PlateNames {
    std::vector<uint64_t> second, third, fourth;
};

PlateNames plateNamesFor(LucaGame game) {
    if (game == LucaGame::Kanon) return {{0x14049fbb8, 0x14049fba8, 0x14049fbd8, 0x14049fbc8}, {0x14049fbe8}, {}};
    if (game == LucaGame::Air)
        return {{0x140497f88, 0x140497f70, 0x140497fb8, 0x140497fa0, 0x140497fe0, 0x140497fd0, 0x140498008, 0x140497ff8, 0x140498028,
             0x140498018, 0x140498048, 0x140498038, 0x140498068, 0x140498058, 0x140498090, 0x140498078, 0x1404980b0, 0x1404980a0,
             0x1404980d8, 0x1404980c0, 0x140498100, 0x1404980f0, 0x140498120},
            {0x140498110, 0x140498148, 0x140498130, 0x140498170, 0x140498158, 0x1404981a8, 0x140498188},
            {0x1404981d8, 0x1404981c0}};
    return {};
}

// Pictures and places. The numbers given here are Kanon.exe's and AIR.exe's, whose screens are 1280 wide.
struct PlateLayout {
    int plates = 0xfa63, sign = 0xfa62, signAtText = 0xfa2f, sheet = 0xfa55;
    int buttonX = 0x460, buttonY = 0x220, buttonW = 0x78, buttonH = 0x28, sheetX = 0xa0;
    float buttonsW = 140.0f, buttonsTop = 544.0f, lastH = 60.0f;
    float textX = 190.0f;
    int textDown = 0x44 - 3 + 20;
    int signX = 0x420, signY = 0x290, signHalf = 0x14;
    int signCells = 0;        // the sign is an animation of so many cells of its height
    // The window is not a plate but put together, as LUNARiA.exe's: from this picture without a name, from the next one with one.
    int box = 0;
};

PlateLayout plateLayoutFor(LucaGame game) {
    PlateLayout r;
    if (game != LucaGame::SummerPocketsRB) return r;
    // Not checked in SummerPocketsRB.exe, whose code can't be read. Data: the pictures, among them the same sheet of buttons as
    // Kanon.exe's, half as large again, and the picture of a window that the exe itself has put into a save.
    r.plates = 64107, r.sign = 64000, r.signAtText = 64049, r.sheet = 64093;
    r.buttonW = 180, r.buttonH = 60, r.sheetX = 240;
    r.buttonsW = 210.0f, r.lastH = 90.0f;           // guess: Kanon.exe's, half as large again
    r.buttonX = 1740, r.buttonY = 837;              // fitted: PC screenshots, to the pixel
    r.buttonsTop = 837.0f;
    r.textX = 0.0f, r.textDown = 0;                 // Style::windowX and windowY are the whole of it
    r.signX = 1642, r.signY = 995, r.signHalf = 36;  // fitted: PC screenshots, to the pixel
    r.signCells = 24;                               // Data: the picture
    r.box = 64114;                                  // fitted: PC screenshots; the plates are never seen
    return r;
}

// The window's tint in SummerPocketsRB.exe; Options::own[0] chooses it. fitted: PC screenshots, the first, to the last digit. guess:
// the other two, which go by their names alone.
constexpr std::array<uint32_t, 3> kWindowTints{0xaa9100, 0x50230a, 0x000000};  // blue, green, red

// The box: how far it begins left of the text, where it ends and over what width it fades there. fitted: PC screenshots, to the pixel.
constexpr int kBoxLeft = 0xd5, kBoxRight = 1784, kBoxFade = 84;

class PlateMessageLook final : public CommonMessageLook {
public:
    PlateMessageLook(MessageWin& window, Engine& engine);

    void make() override;
    int textX() override;
    int textY() override;
    int drawWindow(int x, int y) override;
    void readySign() override;
    void drawSign(int alpha, bool ends) override;
    void drawSignAlone() override { drawTurning(0xff); }

private:
    void makeButtons();
    void buttonFrame(ItemSelect::Item& item);
    void drawButton(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    Image& plate(const TextLine& name, const std::u16string& text);
    void drawBox(int x, int y, int tab, uint32_t colour);
    void drawTurning(int alpha);
    // Kanon.exe +0x38e8, +0x56c8, +0x74a8, +0x9288 (pictures 0xfa63 to 0xfa66), AIR.exe +0x3b28 on, one more: the window without a
    // name, with one, and with other plates.
    std::vector<std::unique_ptr<Image>> plates_;
    std::array<Image, 2> boxes_;  // PlateLayout::box
    ImageList buttonPictures_;    // +0x3dde8
    PlateLayout at_;
    // "Menu" and "voice again" were chosen: they stay lit while the menu is open and the voice speaks. Kanon.exe +0x3e040, +0x3e044 (its
    // buttons set them by their addresses, 0x141155690 and 0x141155694), AIR.exe +0x42750, +0x42754.
    bool menuAsked_ = false, voiceAsked_ = false;
};

PlateMessageLook::PlateMessageLook(MessageWin& window, Engine& engine) : CommonMessageLook(window, engine), boxes_{Image(engine), Image(engine)}, buttonPictures_(engine), at_(plateLayoutFor(engine.game)) {
    for (int i = 0; i < rules_.plates; ++i) plates_.push_back(std::make_unique<Image>(engine));
}

// Kanon.exe 0x1403505e0, AIR.exe 0x14034fb80 and 0x140353260 (the buttons). Left out, all only in Kanon.exe: three more pictures that are opened and never drawn (0xfa28 at +0x3bfb0, 0xfa2b at +0x36610, 0xfa2c
// at +0x383f0, 0xfa2d at +0x3a1d0: the buttons' words, which the exe places and doesn't draw), a render nobody uses (+0x40028) and
// five small rectangles in three globals (0x1416e3850) that nothing reads.
void PlateMessageLook::make() {
    // Only the middle of the window is the message's own place in Kanon.exe: beside it a finger that rests doesn't start the auto mode.
    // Nothing sets the box's sides again.
    if (rules_.beside != 0) {
        win_.areaBoxes[1].x = static_cast<float>(rules_.beside);
        win_.areaBoxes[1].width = static_cast<float>(win_.width - rules_.beside * 2);
    }
    for (size_t i = 0; i < plates_.size(); ++i) plates_[i]->open(at_.plates + static_cast<int>(i));
    if (at_.box != 0)
        for (int i = 0; i < 2; ++i) boxes_[static_cast<size_t>(i)].open(at_.box + i);
    win_.window.refer(at_.box != 0 ? boxes_[0] : *plates_[0]);
    lieInLayer(win_.window);
    turning_.open(at_.sign);
    turnAboutMiddle(turning_);
    if (at_.signCells != 0) turning_.setCentre(static_cast<float>(at_.signHalf), static_cast<float>(at_.signHalf));  // of a cell, not of the sheet
    lieInLayer(turning_);
    atText_.open(at_.signAtText, true);
    atText_.show();
    turnAboutMiddle(atText_);
    const bool usual = win_.width == 0x500;
    if (engine_.game == LucaGame::SummerPocketsRB)
        openArrows(64053, 64055);  // Data: the same two pictures
    else
        openArrows(usual ? 0xfa31 : 0xfa32, usual ? 0xfa33 : 0xfa34);

    engine_.images->effects->drawFaceMask(faceMask, win_.width, win_.height);

    // The two pages the window can open are its children, too.
    engine_.tasks->add(engine_.saveLoad(), "task::SaveLoad");
    engine_.tasks->add(engine_.optionsMenu(), "task::Options");
    makeButtons();
    win_.buttons.start();
}

// The end of 0x1403505e0: four buttons under each other at the right of the text, 120 x 40. Each has its row in the picture and the
// three looks beside each other, from 160 on. (The page's own function before the drawing, 0x140353e40, does nothing.)
void PlateMessageLook::makeButtons() {
    const Image* const sheet = buttonPictures_.open(at_.sheet);
    ItemSelect::Page& page = win_.buttons.addPage();
    win_.buttonAreas.add({.id = 0, .box = [this] { return TouchAreas::Box{static_cast<float>(at_.buttonX), at_.buttonsTop, at_.buttonsW, 500.0f}; }});  // +0x27bf8
    for (int i = 0; i < 4; ++i) {
        const int16_t row = static_cast<int16_t>(at_.buttonH * i);
        const auto cut = [this, row](int look) {
            return ItemSelect::Cut{static_cast<int16_t>(at_.sheetX * look), row, static_cast<int16_t>(at_.buttonW), static_cast<int16_t>(at_.buttonH)};
        };
        ItemSelect::Item& item = page.add(at_.buttonX, at_.buttonY + at_.buttonH * i, sheet, cut(1), sheet, cut(2), sheet, cut(3));
        item.touchX = item.touchY = 0.0f;
        item.touchW = at_.buttonsW;
        item.touchH = item.index == 3 ? at_.lastH : static_cast<float>(at_.buttonH);
        item.circle = {};
        item.alpha.put(0xff);
        item.greyAlpha.put(0x99);
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawButton(one, cursor); };
    }
    for (ItemSelect::Item& item : page.items) item.onFrame = [this](ItemSelect::Item& one) { buttonFrame(one); };

    const auto switchSound = [this] { engine_.sound->system().play({.id = kSwitchSound, .mode = -1}); };
    page.items[kMenu].mayDecide = [this](ItemSelect::Item&) {  // 0x140353d70
        engine_.script().marks.skipAsked = false;
        engine_.systemMenu().start();
        menuAsked_ = true;
        return false;
    };
    page.items[kSkip].mayDecide = [this, switchSound](ItemSelect::Item&) {  // 0x140353d00
        switchSound();
        engine_.script().marks.skipAsked = !engine_.script().marks.skipAsked;
        return false;
    };
    page.items[kAuto].mayDecide = [this, switchSound](ItemSelect::Item&) {  // 0x140353c30
        switchSound();
        RunMarks& marks = engine_.script().marks;
        if (marks.autoMode == 0) {
            marks.autoMode = 1;
            win_.autoSince = engine_.clock->counter() - 0.0;
        } else {
            marks.autoMode = 0;
        }
        return false;
    };
    page.items[kVoice].mayDecide = [this](ItemSelect::Item&) {  // 0x140353bb0
        engine_.sound->voice(0).play({.id = engine_.script().context().voice, .mode = -1});
        voiceAsked_ = true;
        return false;
    };
    page.playSound = [this](ItemSelect::Item&, int sound) { engine_.sound->system().play({.id = sound, .mode = -1}); };  // 0x140353b40
}

// Kanon.exe 0x140351d70, AIR.exe 0x140353ab0: which buttons work in this frame.
void PlateMessageLook::buttonFrame(ItemSelect::Item& item) {
    Script& script = engine_.script();
    const RunMarks& marks = script.marks;
    if (script.restoringOrLoaded() || !win_.textOnShow) lineRead_ = script.lineRead();
    if (script.rewindRequest < 3 && marks.rewindMode == 0) {
        if (item.index == kSkip) {
            item.usable = (!commandsRunThrough() || marks.skipAsked) && (engine_.options->skipAll == 1 || lineRead_);
        } else if (item.index != kVoice) {
            if (!marks.skipAsked) item.usable = !commandsRunThrough();
        } else if (win_.textOnShow) {
            item.usable = !commandsRunThrough() && script.context().voice != 0;
        } else if (script.mayShorten() || engine_.selectWin().startedWithParents()) {
            item.usable = false;
        }
    } else {
        item.usable = false;
    }
    if (script.variable(kVarNoButtons) != 0) item.usable = false;
    item.hidden = engine_.options->shortcutMenu == 0;
}

// Kanon.exe 0x140351770, AIR.exe 0x140353810. (Two clocks it keeps for the buttons "skip" and "auto", +0x3dd98 and +0x3dda8, are read by nothing else.)
void PlateMessageLook::drawButton(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const RunMarks& marks = engine_.script().marks;
    const auto strength = [&] { return (item.usable ? item.alpha : item.greyAlpha).now(engine_) * item.page->drawnAlpha / 0xff; };  // 0x140062070
    item.hidden = engine_.options->shortcutMenu == 0;
    // What is switched on is lit.
    if (item.index == kSkip && marks.skipAsked) {
        item.over->drawRect();
        return;
    }
    if (item.index == kAuto && marks.autoMode == 1) {
        item.over->drawPlain(strength());
        return;
    }
    const bool decided = (cursor.waits != 0.0f || win_.buttons.decided != 0) && item.index == cursor.item;
    if (decided) win_.buttons.glow(cursor);
    if (!engine_.sound->voice(0).busy()) voiceAsked_ = false;
    if (!engine_.systemMenu().startedWithParents()) menuAsked_ = false;
    if ((item.index == kVoice && voiceAsked_) || (item.index == kMenu && menuAsked_)) {
        item.normal->drawPlain(strength());
        item.over->drawPlain(strength());
        return;
    }
    const bool pointed = item.touched && !commandsRunThrough() && engine_.script().rewindRequest < 3 && marks.rewindMode == 0 && !win_.window.fades();
    if (!(pointed || decided) || item.hidden || !item.usable) {
        item.normal->drawPlain(strength());
        return;
    }
    const int light = decided ? win_.buttons.glow(cursor) : strength();
    item.normal->drawPlain(strength());
    (decided ? item.over : item.pressed)->drawPlain(light);
}

// Kanon.exe 0x1403525d0, AIR.exe 0x1403507f0.
int PlateMessageLook::textX() {
    const Style& style = *engine_.style;
    if (win_.pageMode != 0) {
        const size_t l = tableLanguage();
        return (win_.width - style.pageTextWidth[l]) / 2 - (style.letterSpacing[l] + style.textSize[l]) / 2;
    }
    const Layer& layer = engine_.screen().layer(kWindowLayer);
    return static_cast<int>(static_cast<float>(style.windowX[language()]) + layer.shake[0].x + 0.0f + layer.shake[1].x + at_.textX);
}

// Kanon.exe 0x140352670, AIR.exe 0x1403508a0.
int PlateMessageLook::textY() {
    const Layer& layer = engine_.screen().layer(kWindowLayer);
    const float y = static_cast<float>(engine_.style->windowY[language()]) + layer.shakeY();
    if (win_.pageMode != 0) return static_cast<int>(y + 68.0f - 13.0f + 8.0f);
    return static_cast<int>(y + static_cast<float>(at_.textDown));
}

// At the start of 0x140352700 and of AIR.exe 0x140350940: the window's picture goes by the speaker's name.
Image& PlateMessageLook::plate(const TextLine& name, const std::u16string& text) {
    if ((name.forcedWidth != 0 ? name.forcedWidth : name.width) == 0) return *plates_[0];
    if (engine_.exe && identifyExe(*engine_.exe).knownBuild) {
        const PlateNames names = plateNamesFor(engine_.game);
        const auto isOne = [&](const std::vector<uint64_t>& list) {
            return std::any_of(list.begin(), list.end(), [&](uint64_t at) { return sameWord(text, engine_.exe->string(at)); });
        };
        if (isOne(names.second)) return *plates_[2];
        if (isOne(names.third)) return *plates_[3];
        if (isOne(names.fourth)) return *plates_[4];
    }
    return *plates_[1];
}

// Kanon.exe 0x140352700, AIR.exe 0x140350940.
int PlateMessageLook::drawWindow(int x, int y) {
    const Style& style = *engine_.style;
    ImageRef& window = win_.window;
    const size_t l = language();
    Text& text = win_.texts[static_cast<int>(l)];
    const TextLine& name = win_.names[l];
    if (at_.box == 0) window.follow(plate(name, text.lineText(name)));

    int alpha = 0, buttons = 0;
    const int opaque = engine_.options->windowTransparency;
    if (win_.pageMode != 0) {
        window.setPlace(0, win_.height);
        window.draw(0xff);
        alpha = windowAlpha();
        const int shade = std::min((std::min(opaque, 0xf0) * alpha) / 0xff, 0xff);
        engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(win_.width), static_cast<float>(win_.height), static_cast<uint32_t>(shade) << 24, kModeNormal);
        buttons = alpha;
    } else {
        window.setPlace(x, (win_.height - style.nameFromBottom[tableLanguage()]) + y);
        alpha = windowAlpha();
        if (at_.box != 0) {
            const std::vector<int>& own = engine_.options->own;
            const uint32_t tint = kWindowTints[own.empty() ? 0 : static_cast<size_t>(std::clamp(own[0], 0, static_cast<int>(kWindowTints.size()) - 1))];
            const int strength = std::clamp(alpha * opaque / 0xff, 0, 0xff);
            drawBox(x, y, name.forcedWidth != 0 ? name.forcedWidth : name.width, static_cast<uint32_t>(strength) << 24 | tint);
        } else {
            window.setColor(opaque, 0xff, 0xff, 0xff);  // written out: below 0 the alpha stays
            window.draw(0xff);
        }
        buttons = window.alpha.value();
    }
    if (win_.choiceNext || win_.staysOpen) buttons = 0xff;
    win_.buttons.draw(buttons);
    // The text's shadow is reddish if texts that were read have a colour.
    if (win_.startedWithParents() && win_.textOnShow && win_.pageMode == 0)
        text.setShadow(engine_.options->readTexts == 2 ? 0x1e : 0, 0, 0);
    return alpha;
}

// SummerPocketsRB.exe, whose code can't be read. LUNARiA.exe 0x14034ffd0 with the pieces of this picture, which has no right end: it
// fades by its colours there. `tab`: how wide the name is, 0 = there is none.
void PlateMessageLook::drawBox(int x, int y, int tab, uint32_t colour) {
    const Style& style = *engine_.style;
    Image& box = boxes_[tab != 0 ? 1 : 0];
    const int strip = style.nameFromBottom[tableLanguage()], left = x + style.windowX[language()] - kBoxLeft;
    const uint32_t none = colour & 0xffffff;
    y += win_.height - strip;
    const auto put = [&](int at, int u, int v, int w, int h, float width, float height, bool ends = false) {
        box.setPlace(at, y);
        box.setSource(static_cast<float>(u), static_cast<float>(v), static_cast<float>(w), static_cast<float>(h));
        box.width = width, box.height = height;
        const uint32_t right = ends ? none : colour;
        box.drawRect({colour, right, colour, right});
    };
    // Its first row holds the tab alone, the second one the lower part of the tab and the upper edge of the box, the third one the rest.
    if (tab != 0) tab = std::max(tab, win_.width * 0xb4 / 0x500) + 0x16 + win_.texts[0].baseSize - 0x24;
    const float middle = std::max(static_cast<float>(tab), 195.0f);
    const int end = left + 0xbd + static_cast<int>(middle);
    // English letters are smaller, and the tab begins as much lower.
    const int lower = 8 + (language() == 1 ? style.textSize[0] - style.textSize[1] : 0), rise = 0x28 - lower;
    if (tab != 0) {
        y += lower;
        put(left, 0, 0, 0xbd, rise, 189.0f, static_cast<float>(rise));
        put(left + 0xbd, 0xbd, 0, 0xc3, rise, middle, static_cast<float>(rise));
        put(end, 0x180, 0, 100, rise, 100.0f, static_cast<float>(rise));
        y -= lower;
    }
    y += 0x28;
    const int right = kBoxRight - kBoxFade;
    put(left, 0, 0x28, 0xbd, 0x31, 189.0f, 49.0f);
    put(left + 0xbd, 0xbd, 0x28, 0xc3, 0x31, middle, 49.0f);
    put(end, 0x180, 0x28, 100, 0x31, 100.0f, 49.0f);
    put(end + 100, 0x1e4, 0x28, 7, 0x31, static_cast<float>(right - end - 100), 49.0f);
    put(right, 0x1e4, 0x28, 7, 0x31, static_cast<float>(kBoxFade), 49.0f, true);
    y += 0x31;
    const float rest = static_cast<float>(win_.height - y);
    put(left, 0, 0x59, 0xbd, 0x14, 189.0f, rest);
    put(left + 0xbd, 0xbd, 0x59, 0x12e, 0x14, static_cast<float>(right - left - 0xbd), rest);
    put(right, 0x1e4, 0x59, 7, 0x14, static_cast<float>(kBoxFade), rest, true);
}

// Kanon.exe 0x140353570, AIR.exe 0x140352c40.
void PlateMessageLook::readySign() {
    win_.signSince = engine_.clock->counter() - 0.0;
    turning_.show(engine_.script().mayShorten() ? 0 : 15);
    if (at_.signCells != 0) {
        turning_.setCells(at_.signHalf * 2, at_.signHalf * 2, 0, at_.signCells - 1, 100);  // guess: LUNARiA.exe's time, whose sign has as many
    } else if (!rules_.signTurns) {
        // It floats up and down instead, 2 pixels in 120 frames, again and again. One that does so already goes on.
        turning_.setSource(0.0f, 0.0f, 46.0f, 38.0f);
        Arc& arc = turning_.arc[0];
        if (!arc.forEver || arc.frames != 120 || arc.from != 90.0f || arc.to != 450.0f || arc.radiusX != 0.0f || arc.radiusY != 2.0f || arc.pause != 0.0f) {
            arc = {};
            arc.forEver = true;
            arc.frames = 120;
            arc.from = 90.0f, arc.to = 450.0f;
            arc.radiusY = 2.0f;
        }
        arc.elapsed = 0.0f;
        arc.stopAtStart = 0;
    }
    atText_.show(engine_.script().mayShorten() ? 0 : 15);
    atText_.setCells(0x30, 0x30, 0, 7, 100);
    atText_.setPlace3(0.0f, -8.0f);
}

// Kanon.exe 0x140353620, AIR.exe 0x140352df0.
void PlateMessageLook::drawSign(int alpha, bool ends) {
    if (!signsMayShow()) return;
    const Style& style = *engine_.style;
    const Text& text = win_.texts[static_cast<int>(language())];
    if (win_.pageMode != 0 && text.lineCount != 0) {
        if (ends) {
            const Text& first = win_.texts[0];
            turning_.setPlace(first.width + 0x16 + (win_.width - style.pageTextWidth[0]) / 2, style.windowY[0] - 0x21 + first.height);
            turning_.draw(alpha);
            return;
        }
        putAtLine(text, text.lineCount, 0);
        drawWaiting(alpha);
        return;
    }
    if (win_.moreLines) {
        putAtLine(text, win_.linesPerPage[tableLanguage()], 8);
        atText_.draw(alpha);
        return;
    }
    if (!drawMoreBelow(text, alpha)) drawTurning(alpha);
}

// The end of the two, and written out in LogVoice's slot 18 (0x1401bb170, AIR.exe 0x1401bfe40) with 0xff. Kanon's sign turns: a step of
// 15 degrees every 15 units.
void PlateMessageLook::drawTurning(int alpha) {
    turning_.setPlace(at_.signX, at_.signY);
    turning_.setPlace2(at_.signHalf, at_.signHalf);
    // (Kanon.exe has one centre; where there is one for each language it is the current one's.)
    turning_.centreX[turning_.centreIndex()] = turning_.centreY[turning_.centreIndex()] = static_cast<float>(at_.signHalf);
    if (rules_.signTurns) {
        const int since = static_cast<int>(engine_.clock->counter() - win_.signSince) % 0x168;
        turning_.turn[2].angle = static_cast<float>(static_cast<int>(((static_cast<float>(since) / 360.0f) * 360.0f) / 15.0f)) * 15.0f + 1.5f;
    }
    turning_.draw(alpha);
}

}  // namespace

std::unique_ptr<MessageLook> kanonMessageLook(MessageWin& window, Engine& engine) { return std::make_unique<PlateMessageLook>(window, engine); }
std::unique_ptr<MessageLook> airMessageLook(MessageWin& window, Engine& engine) { return std::make_unique<PlateMessageLook>(window, engine); }

}  // namespace nyan::luca
