// The message log's page in CARTAGRA.exe and LUNARiA.exe: MessageLogRules::wide, see message_log.hpp. The addresses are
// CARTAGRA.exe's and LUNARiA.exe's.

#include <algorithm>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/shortcut_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kSpeakerCell = 64;
constexpr int kJumpHeight = 0x33;   // of the box with the word that goes back
constexpr int kJumpFont = 0x23;
constexpr float kJumpSize = 35.0f;  // 0x1405184f0, 0x1404a2a88

}  // namespace

// CARTAGRA.exe 0x1403baac0, LUNARiA.exe 0x14034d270. (The marks' pictures are tinted for a moment, 0xffffebe1, and white again
// before anything is drawn. The switch of their faders' tables: see setUpPage().)
void MessageLog::setUpWidePage(const MessageLogWidePage& page) {
    const Style& style = *engine_.style;
    const int spacing = width == 0x500 ? 0x10 : 0x1a;
    lineSpacing_ = {spacing, page.englishLineSpacing != 0 ? page.englishLineSpacing : (width * 0xb) / 0x500, spacing};
    above_ = {(width * 10) / 0x500, (width * 9) / 0x500, (width * 10) / 0x500};
    gap_ = {(width * 6) / 0x500, (width * 10) / 0x500, (width * 6) / 0x500};

    openNamed(paper_, pageRules_.paperName);
    if (page.paperFillsScreen) paper_.setSize(width, height);
    openNamed(bar_, pageRules_.barName);
    for (std::array<Image, 2>* pair : {&speaker_, &speaker2_}) {
        Image& still = (*pair)[0];
        openNamed(still, pageRules_.speakerName);
        still.setSource(0.0f, 0.0f, static_cast<float>(kSpeakerCell), static_cast<float>(kSpeakerCell));
        still.setPlace2(page.speakerX, -8);
        still.color.fill(page.speakerStill);
        Image& moving = (*pair)[1];
        openNamed(moving, pageRules_.speakerName);
        moving.setCells(kSpeakerCell, kSpeakerCell, 0, 5, 120);
        moving.setPlace2(page.speakerX, -8);
        moving.color.fill(0xffffffff);
    }

    setUpLines(at386c_);  // CARTAGRA.exe 0x1403bb1bc: see setUpLines()'s other call
    text_.height = text_.bar.height = (topMargin_ * -2 - topHeight_) + height;
    text_.bar.radius = width == 0x500 ? 4 : 6;
    text_.bar.shine = 0x50;
    text_.bar.thumb = page.thumb;
    text_.rubyOverhang = style.rubySize - 8;

    addHints();
    for (GuideButtons* row : {&hints_, &hints2_}) {
        row->setLook(page.hints);
        row->boxChange = page.hintBox;
        if (page.hintsMayLeaveScreen) row->mayLeaveScreen = true;
    }
}

// CARTAGRA.exe 0x1403bb540, LUNARiA.exe 0x14034ddf0; the questions at their beginning are drawPage()'s.
void MessageLog::drawWidePage(const MessageLogWidePage& page) {
    Canvas& canvas = *engine_.canvas;
    paper_.setPlace(0, pageY_);
    paper_.drawRect();
    // (LUNARiA.exe takes the row's height from the game's style, CARTAGRA.exe from the task's copy: the same number.)
    const int row = guide_.lineHeight;
    canvas.clipRect(0, 0, width, page.linesEndAboveStrip ? height - 2 + (pageY_ - topHeight_) : (pageY_ - row) + height);
    // CARTAGRA.exe 0x1401cf080, LUNARiA.exe 0x14016c8b0: the text steps its scrolling itself, once a frame, as in drawPage().
    if (text_.queued) text_.layoutQueued();
    text_.scroll.stepOwn(engine_.motion, engine_.motionRules);
    text_.drawBox(0xff, true);
    canvas.clipShape(0, 0, 0, 0, 0);

    const int y = (pageY_ - topHeight_) + height;
    canvas.fillRectAtTask(0.0f, static_cast<float>(y), static_cast<float>(width), static_cast<float>(row),
                          std::array<uint32_t, 4>{page.strip[0], page.strip[0], page.strip[1], page.strip[1]}, kModeNormal);
    bar_.setPlace((width - bar_.canvasWidth()) / 2, y + (row - bar_.canvasHeight()) / 2);
    const uint32_t tint = ShortcutMenuMinimum::mixed(page.strip[0], 0x32ffffff);  // 0x1400294a0, 0x140177490
    bar_.drawRect({tint, tint, tint, tint});
    drawHints();
}

// CARTAGRA.exe 0x1403bb710, LUNARiA.exe 0x14034dfe0.
void MessageLog::drawWideEntryBox(const MessageLogWidePage& page, int x, int y, int boxWidth, int boxHeight, int kind, int read) {
    const float left = static_cast<float>(x - 4), top = static_cast<float>(y + 1);
    const float w = static_cast<float>(boxWidth + 8), h = static_cast<float>(boxHeight - 2);
    Parts& parts = *engine_.parts;
    parts.frame(8, left, top, w, h, 4, 0x28000000);
    if (read != 1)
        parts.frame(8, left, top, w, h, 1, static_cast<uint32_t>(page.othersAlpha[kind == 1 ? 1 : 0]) << 24 | page.others);
    else if (kind != 3 || !page.soundingAlone)
        parts.frame(8, left, top, w, h, 1, page.returnable);
    if (kind == 3) parts.frame(8, left, top, w, h, 1, page.sounding);
}

// CARTAGRA.exe 0x1403bb9e0, LUNARiA.exe 0x14034e290: a ring, the box that goes back to the entry right of it, if one can, and a
// light over the entry.
void MessageLog::drawWideChosenBox(const MessageLogWidePage& page, int x, int y, int boxWidth, int boxHeight, int alpha, bool canReturn) {
    Parts& parts = *engine_.parts;
    const bool mouse = engine_.input->device == Device::Mouse;
    if (mouse && mouseOn_ != 0) alpha = 0xff;
    x -= 4, y += 1, boxWidth += 8, boxHeight -= 2;
    const float left = static_cast<float>(x), top = static_cast<float>(y), w = static_cast<float>(boxWidth), h = static_cast<float>(boxHeight);
    parts.frameWithMode(page.chosenMode, 8, left, top, w, h, 8, page.chosen);

    const TextFont* font = engine_.fonts->find(kJumpFont);
    const LanguageStrings& words = engine_.dialog().fixedText(FixedText::HintJump);
    const std::u16string& word = words[static_cast<size_t>(languageWithText(words, static_cast<int>(engine_.language)))];
    const Parts::Cell key = Parts::keyCell({289, 1, 31, 22}, engine_.width), keyBase = Parts::keyCell({25, 1, 31, 22}, engine_.width);
    // 0x14059f690, 0x14059fd18; 0x1405235d0, 0x140523c58
    const int keyWidth = key.width + 8;
    const int inner = (font ? engine_.fonts->width(*font, kJumpSize, word) : 0) + keyWidth;
    const int boxX = x + boxWidth, boxY = y + (boxHeight - kJumpHeight) / 2;
    chosenBoxes_[0] = {boxX, boxY, inner + 0x28, kJumpHeight};

    if (canReturn) {
        const float bx = static_cast<float>(boxX), by = static_cast<float>(boxY), bw = static_cast<float>(inner + 0x28);
        parts.frame(0, bx, by, bw, static_cast<float>(kJumpHeight), 1, page.jumpBox);
        if (mouseOnJumpBox(pageRules_.jumpBoxMindsDialog) || builderAsked_ != 0)
            parts.frame(0, bx, by, bw, static_cast<float>(kJumpHeight), 9, static_cast<uint32_t>(jumpBoxShine()) << 24 | 0xffebe1);
        const int textX = boxX + 0x14, textY = boxY + 8;
        if (font)
            engine_.fonts->draw(*font, static_cast<float>(keyWidth + textX), static_cast<float>(textY + page.wordDown), kJumpSize, 0xffffffff, word);
        if (!parts.padPresent()) {
            // The key's blank, then its letter. (Another blank, 22 wide, is only for a cell as wide as that.)
            parts.key(1, guide_.icons, keyBase, static_cast<float>(textX), static_cast<float>(textY + page.keyDown), 0xff);
            parts.key(1, guide_.icons, key, static_cast<float>(textX), static_cast<float>(textY + page.keyDown), 0xff);
        } else {
            // The pad's X (its number at CARTAGRA.exe 0x140c45b6c, LUNARiA.exe 0x140c029bc). (The exe asks how far a picture of one key stands off, CARTAGRA.exe 0x1400aa180,
            // LUNARiA.exe 0x140057bd0, but that key's never does. On a screen 1280 wide both exes draw it 2 higher.)
            const int down = width == 0x500 ? -2 : page.padDown;
            parts.padKey(bit(Key::PadX), static_cast<float>(textX), static_cast<float>(textY + down), 0xff);
        }
    }

    if (!mouse || mouseOn_ == 1)
        parts.frameWithMode(page.chosenMode, 8, left, top, w, h, 9, static_cast<uint32_t>(std::min((alpha * 0x78) / 0xff, 0xff)) << 24 | page.chosenLight);
}

}  // namespace nyan::luca
