// The message window of LOOPERS.exe, whose code is encrypted on disk and was not read: not checked in LOOPERS.exe.
//   Data:   the pictures: three plates of 1920 x 350 (plain, with a tab for the name, with the tab and a place for a face at the left),
//           each with a white outline of the same shape, the two signs, the arrows; the options' row for the outline's colour.
//   fitted: the text's place, from the inside of the plates (style.cpp).
//   guess:  the rest is LUNARiA.exe's (message_look_lunaria.cpp), the nearest exe in time. It has no buttons beside the text; there is no
//           picture for any here.

#include <algorithm>
#include <array>
#include <memory>

#include "message_look_common.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

// Numbers in the archive of the shared pictures.
constexpr int kPlates = 63542;  // three pairs: the plate and its outline
constexpr int kFaceMask = 63538;     // black where the text's box is
constexpr int kOutlineOnFace = 63541;  // the part of the outline that the third plate leaves out
constexpr int kSign = 63506, kSignAtText = 63509, kSkipArrows = 63515, kRewindArrows = 63517;
constexpr std::array<int, 4> kAutoMark{63510, 63507, 63511, 63508};  // the arrows and the word, green; the same in pink
constexpr int kPlateHeight = 350;
// Data: the two colours of the game's option pictures. guess: that the outline has just these.
constexpr std::array<uint32_t, 2> kOutlines{0xd20082, 0xc8fa5a};

class LoopersMessageLook final : public CommonMessageLook {
public:
    LoopersMessageLook(MessageWin& window, Engine& engine) : CommonMessageLook(window, engine) {
        for (auto& picture : pictures_) picture = std::make_unique<Image>(engine);
    }

    void make() override {
        for (size_t i = 0; i < pictures_.size(); ++i) pictures_[i]->open(kPlates + static_cast<int>(i));
        win_.window.refer(*pictures_[0]);
        lieInLayer(win_.window);
        for (size_t i = 1; i < pictures_.size(); i += 2) pictures_[i]->show();
        turning_.open(kSign);
        turnAboutMiddle(turning_);
        lieInLayer(turning_);
        atText_.open(kSignAtText, true);
        atText_.show();
        openArrows(kSkipArrows, kRewindArrows);
        for (size_t i = 0; i < autoMark_.size(); ++i) {
            autoMark_[i] = std::make_unique<Image>(engine_);
            autoMark_[i]->open(kAutoMark[i]);
            autoMark_[i]->show();
        }
        // guess: which picture is the mask (the pictures' names say so), and that the face is not cut off elsewhere.
        Image mask(engine_);
        mask.open(kFaceMask);
        mask.show();
        faceMask.resize(win_.width, win_.height);
        faceMask.begin();
        mask.drawPlain(0xff);
        faceMask.end();
        onFace_ = std::make_unique<Image>(engine_);
        onFace_->open(kOutlineOnFace);
        onFace_->show();
    }

    int textX() override {
        const Style& style = *engine_.style;
        if (win_.pageMode != 0) {
            const size_t l = tableLanguage();
            return (win_.width - style.pageTextWidth[l]) / 2 - (style.letterSpacing[l] + style.textSize[l]) / 2;
        }
        return static_cast<int>(engine_.screen().layer(kWindowLayer).shakeX() + static_cast<float>(style.windowX[language()]));
    }

    int textY() override {
        if (win_.pageMode != 0) return (win_.height - win_.texts[static_cast<int>(language())].height) / 2;
        return static_cast<int>(engine_.screen().layer(kWindowLayer).shakeY() + static_cast<float>(engine_.style->windowY[language()]));
    }

    int drawWindow(int x, int y) override {
        ImageRef& window = win_.window;
        const int opaque = engine_.options->windowTransparency;
        if (win_.pageMode != 0) {
            window.setPlace(0, win_.height);
            window.draw(0xff);
            const int alpha = windowAlpha();
            const int shade = std::min((std::min(opaque, 0xf0) * alpha) / 0xff, 0xff);
            engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(win_.width), static_cast<float>(win_.height),
                                           static_cast<uint32_t>(shade) << 24, kModeNormal);
            return alpha;
        }
        const size_t kind = plate();
        window.follow(*pictures_[kind * 2]);
        window.setPlace(x, win_.height - kPlateHeight + y);
        const int alpha = windowAlpha();
        window.setColor(opaque, 0xff, 0xff, 0xff);
        window.draw(0xff);
        Image& around = *pictures_[kind * 2 + 1];
        colourOutline(around);
        around.setPlace(static_cast<int>(window.drawX()), static_cast<int>(window.drawY()));
        around.drawPlain(alpha);
        return alpha;
    }

    void drawOnFaces(int alpha) override {
        if (plate() != 2 || !onFace_) return;
        colourOutline(*onFace_);
        onFace_->setPlace(static_cast<int>(win_.window.drawX()), static_cast<int>(win_.window.drawY()));
        onFace_->drawPlain(alpha);
    }

    void readySign() override {
        win_.signSince = engine_.clock->counter() - 0.0;
        turning_.show(engine_.script().mayShorten() ? 0 : 15);
        turning_.setCells(50, 24, 0, 62, 50);  // Data: a line that is drawn and goes again, 63 cells, twelve in a row. guess: the time of each
        // fitted: it has the other of the two colours in the game's own manual.
        colour(turning_, kOutlines[outline() == 0 ? 1 : 0]);
        atText_.show(engine_.script().mayShorten() ? 0 : 15);
        atText_.setCells(48, 48, 0, 7, 100);  // Data: eight cells
        atText_.setPlace3(0.0f, -8.0f);       // guess: Kanon.exe's, whose picture is as large
    }

    void drawSign(int alpha, bool ends) override {
        if (!signsMayShow()) return;
        const Text& text = win_.texts[static_cast<int>(language())];
        if (win_.pageMode != 0 && text.lineCount != 0) {
            if (ends) {
                turning_.setPlace(text.width + textX(), text.height + textY() - 0x30);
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
            drawTurning(alpha);
        } else {
            putAtLine(text, text.lineCount, 0);
            drawWaiting(alpha);
        }
    }

    void drawSignAlone() override { drawTurning(0xff); }

    // Data: the mark in the game's own manual, two arrows that go round and the word beside them, green; the pictures of both, also in
    // pink. guess: it stands where the sign "go on" does, which isn't shown then, and has its colour.
    bool drawAutoMark() override {
        const size_t colour = outline() == 0 ? 0 : 1;
        for (size_t i = 0; i < 2; ++i) {
            Image& part = *autoMark_[colour * 2 + i];
            part.setPlace(1616 + static_cast<int>(i) * 58, 980);
            part.drawPlain(0xff);
        }
        return true;
    }

private:
    // 0 without a name, 1 with one, 2 with a face beside the text.
    size_t plate() const {
        for (int i = 0; i < 10; ++i)
            if (engine_.screen().picture(engine_.screen().facesGroup(), i).hasPicture()) return 2;
        const TextLine& name = win_.names[language()];
        return (name.forcedWidth != 0 ? name.forcedWidth : name.width) > 0 ? 1 : 0;
    }
    size_t outline() const {
        const std::vector<int>& own = engine_.options->own;
        return !own.empty() && own[0] == 1 ? 1 : 0;
    }
    static void colour(Image& image, uint32_t rgb) {
        image.setColor(0xff, static_cast<int>(rgb >> 16), static_cast<int>(rgb >> 8 & 0xff), static_cast<int>(rgb & 0xff));
    }
    void colourOutline(Image& picture) { colour(picture, kOutlines[outline()]); }
    // fitted, to within 3: a message in the game's own manual.
    void drawTurning(int alpha) {
        turning_.setPlace(1685, 993);
        turning_.draw(alpha);
    }

    std::array<std::unique_ptr<Image>, 6> pictures_;
    std::unique_ptr<Image> onFace_;
    std::array<std::unique_ptr<Image>, 4> autoMark_;
};

}  // namespace

std::unique_ptr<MessageLook> loopersMessageLook(MessageWin& window, Engine& engine) { return std::make_unique<LoopersMessageLook>(window, engine); }

}  // namespace nyan::luca
