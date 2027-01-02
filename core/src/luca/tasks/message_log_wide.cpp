// The message log's page in CARTAGRA.exe, LUNARiA.exe, HarmoniaFHD.exe and planetarian_SnowGlobe.exe: MessageLogRules::wide, see
// message_log.hpp. The addresses are these exes'.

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

constexpr int kHintClose = 3;
constexpr int kJumpHeight = 0x33;   // of the box with the word that goes back
constexpr int kJumpFont = 0x23;
constexpr float kJumpSize = 35.0f;  // 0x1405184f0, 0x1404a2a88

}  // namespace

// CARTAGRA.exe 0x1403baac0, LUNARiA.exe 0x14034d270, HarmoniaFHD.exe 0x140337c30, planetarian_SnowGlobe.exe 0x1403601f0. (The marks' pictures are tinted for a moment, 0xffffebe1, and white again
// before anything is drawn. The switch of their faders' tables: see setUpPage().)
void MessageLog::setUpWidePage(const MessageLogWidePage& page) {
    const Style& style = *engine_.style;
    const int spacing = width == 0x500 ? 0x10 : 0x1a;
    lineSpacing_.fill(spacing);
    lineSpacing_[1] = page.englishLineSpacing != 0 ? page.englishLineSpacing : (width * 0xb) / 0x500;
    above_.fill((width * 10) / 0x500);
    above_[1] = (width * 9) / 0x500;
    gap_.fill((width * 6) / 0x500);
    gap_[1] = (width * 10) / 0x500;

    openNamed(paper_, pageRules_.paperName);
    if (page.paperFillsScreen) paper_.setSize(width, height);
    openNamed(bar_, pageRules_.barName);
    const int cell = page.speakerCell;
    for (std::array<Image, 2>* pair : {&speaker_, &speaker2_}) {
        const bool chosen = pair == &speaker2_;
        Image& still = (*pair)[0];
        openNamed(still, pageRules_.speakerName);
        still.setSource(0.0f, 0.0f, static_cast<float>(cell), static_cast<float>(cell));
        still.setPlace2(page.speakerX, page.speakerY);
        still.color.fill(chosen || page.speakerOther == 0xffffffff ? page.speakerStill : page.speakerOther);
        Image& moving = (*pair)[1];
        openNamed(moving, pageRules_.speakerName);
        moving.setCells(cell, cell, 0, 5, 120);
        moving.setPlace2(page.speakerX, page.speakerY);
        moving.color.fill(chosen ? 0xffffffff : page.speakerOther);
    }

    setUpLines(at386c_);  // CARTAGRA.exe 0x1403bb1bc: see setUpLines()'s other call
    text_.height = text_.bar.height = (topMargin_ * -2 - topHeight_) + height;
    text_.bar.radius = width == 0x500 ? 4 : 6;
    text_.bar.shine = 0x50;
    text_.bar.thumb = page.thumb;
    text_.bar.groove = page.groove;
    text_.rubyOverhang = style.rubySize - 8;

    addHints();
    for (GuideButtons* row : {&hints_, &hints2_}) {
        if (page.hintColours[0] != 0) {
            row->setColours(page.hintColours[0], page.hintColours[1]);
            row->setTextColours(page.hints.text, page.hints.greyBox, page.hints.greyText);
        } else {
            row->setLook(page.hints);
        }
        row->boxChange = page.hintBox;
        if (page.hintsMayLeaveScreen) row->mayLeaveScreen = true;
    }
    if (page.closeHintWidest) {  // HarmoniaFHD.exe 0x140338676 to 0x14033894c
        const auto texts = engine_.dialog().fixedText(FixedText::HintClose);
        int widest = 0;
        for (int l = 0; l < languageCount(engine_.game); ++l) {
            const int size = engine_.style->guide.size[static_cast<size_t>(l)];
            if (const TextFont* font = engine_.fonts->find(size, l))
                widest = std::max(widest, size + engine_.fonts->width(*font, static_cast<float>(size), texts[static_cast<size_t>(l)], l));
        }
        std::array<int, kMostLanguages> widths{};
        widths.fill(widest);
        hints2_.setWidths(kHintClose, widths);
    }
}

// CARTAGRA.exe 0x1403bb540, LUNARiA.exe 0x14034ddf0, HarmoniaFHD.exe 0x140338a50, planetarian_SnowGlobe.exe 0x140360af0; the questions at their beginning are drawPage()'s.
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
    bar_.setPlace((width - bar_.canvasWidth()) / 2 + here(page.barShift), y + (row - bar_.canvasHeight()) / 2);
    const uint32_t tint = ShortcutMenuMinimum::mixed(page.strip[0], 0x32ffffff);  // 0x1400294a0, 0x140177490
    bar_.drawRect({tint, tint, tint, tint});
    drawHints();
}

// CARTAGRA.exe 0x1403bb710, LUNARiA.exe 0x14034dfe0, HarmoniaFHD.exe 0x140338c50, planetarian_SnowGlobe.exe 0x140360d10.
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
    if (page.chosenDesign == MessageLogWidePage::Chosen::Harmonia) return drawHarmoniaChosenBox(x, y, boxWidth, boxHeight, alpha, canReturn);
    if (page.chosenDesign == MessageLogWidePage::Chosen::SnowGlobe) return drawSnowGlobeChosenBox(x, y, boxWidth, boxHeight, alpha, canReturn);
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

// HarmoniaFHD.exe 0x140338f00: the ring pulses, the box that goes back is there in any case, dimmed if one can't.
void MessageLog::drawHarmoniaChosenBox(int x, int y, int boxWidth, int boxHeight, int alpha, bool canReturn) {
    Parts& parts = *engine_.parts;
    const bool mouse = engine_.input->device == Device::Mouse;
    if ((mouse && mouseOn_ != 0) || 0xff < alpha) alpha = 0xff;
    const float left = static_cast<float>(x - 4), top = static_cast<float>(y + 1);
    const float w = static_cast<float>(boxWidth + 8), h = static_cast<float>(boxHeight - 2);
    parts.frame(8, left, top, w, h, 3, static_cast<uint32_t>(alpha) << 24 | 0xffd755);

    const int size = here(guide_.size);  // +0xcd4
    const TextFont* font = engine_.fonts->find(size);
    const LanguageStrings& words = engine_.dialog().fixedText(FixedText::HintJump);  // 0x14100c450
    const std::u16string& word = words[static_cast<size_t>(languageWithText(words, static_cast<int>(engine_.language)))];
    const Parts::Cell key = Parts::keyCell({289, 1, 31, 22}, engine_.width), keyBase = Parts::keyCell({25, 1, 31, 22}, engine_.width);
    // 0x140507920, 0x140507f88
    const int keyWidth = key.width + 8;
    const int inner = (font ? engine_.fonts->width(*font, static_cast<float>(size), word) : 0) + keyWidth;
    const int textX = (x - 4) + boxWidth + 0x1d;
    chosenBoxes_[0] = {textX - 0xc, y + 7, inner + 0x18, guide_.lineHeight};
    const float bx = static_cast<float>(textX - 0xc), by = static_cast<float>(y + 7), bw = static_cast<float>(inner + 0x18);
    const float bh = static_cast<float>(guide_.lineHeight);
    const uint32_t bright = canReturn ? 0x80ffd755 : 0x40ffd755, dark = canReturn ? 0x40ffd755 : 0x20ffd755;
    parts.frame(0, bx, by, bw, bh, 1, std::array<uint32_t, 4>{bright, dark, bright, dark});
    if ((canReturn && mouseOnJumpBox(pageRules_.jumpBoxMindsDialog)) || builderAsked_ != 0)
        parts.frame(0, bx, by, bw, bh, 9, static_cast<uint32_t>(jumpBoxShine()) << 24 | 0xffffff);

    const int textY = (guide_.lineHeight - size) / 2 + y + 7;
    const int wordAlpha = canReturn ? 0xff : 0x80;
    if (font)
        engine_.fonts->draw(*font, static_cast<float>(textX + keyWidth), static_cast<float>(textY), static_cast<float>(size),
                            static_cast<uint32_t>(wordAlpha) << 24 | 0xffffff, word);
    if (!parts.padPresent()) {
        // The key's blank, then its letter. (Another blank, 22 wide, is only for a cell as wide as that.)
        parts.key(1, guide_.icons, keyBase, static_cast<float>(textX), static_cast<float>(textY + 3), wordAlpha);
        parts.key(1, guide_.icons, key, static_cast<float>(textX), static_cast<float>(textY + 3), wordAlpha);
    } else {
        parts.padKey(bit(Key::PadX), static_cast<float>(textX), static_cast<float>(textY + 3), wordAlpha);
    }
    if (!mouse || mouseOn_ == 1)
        parts.frameWithMode(kModeAdd, 8, left, top, w, h, 9, static_cast<uint32_t>(std::min((alpha * 0x78) / 0xff, 0xff)) << 24 | 0xffebe1);
}

// planetarian_SnowGlobe.exe 0x140361030: the box that goes back, if one can, then a ring and a light over the entry.
void MessageLog::drawSnowGlobeChosenBox(int x, int y, int boxWidth, int boxHeight, int alpha, bool canReturn) {
    constexpr int kFont = 0x16;
    constexpr float kSize = 22.0f, kHigh = 32.0f;  // 0x1404b322c, 0x1404b3254
    Parts& parts = *engine_.parts;
    const bool mouse = engine_.input->device == Device::Mouse;
    if (mouse && mouseOn_ != 0) alpha = 0xff;
    const float left = static_cast<float>(x - 4), top = static_cast<float>(y + 1);
    const float w = static_cast<float>(boxWidth + 8), h = static_cast<float>(boxHeight - 2);

    const TextFont* font = engine_.fonts->find(kFont);
    const LanguageStrings& words = engine_.dialog().fixedText(FixedText::HintJump);  // 0x14111da70
    const std::u16string& word = words[static_cast<size_t>(languageWithText(words, static_cast<int>(engine_.language)))];
    const Parts::Cell key = Parts::keyCell({289, 1, 31, 22}, engine_.width), keyBase = Parts::keyCell({25, 1, 31, 22}, engine_.width);
    // 0x1405326b0, 0x140532d38
    const int keyWidth = key.width + 8;
    const int inner = (font ? engine_.fonts->width(*font, kSize, word) : 0) + keyWidth;
    const int boxX = x + 4 + boxWidth, lineY = y + 6 + (boxHeight - 0x22) / 2;
    chosenBoxes_[0] = {boxX, lineY - 5, inner + 0xe, 0x20};
    if (canReturn) {
        const float bx = static_cast<float>(boxX), by = static_cast<float>(lineY - 5), bw = static_cast<float>(inner + 0xe);
        const bool lit = mouseOnJumpBox(pageRules_.jumpBoxMindsDialog) || builderAsked_ != 0;
        parts.frame(0, bx, by, bw, kHigh, 5, lit ? 0xffffffffu : 0xff000000u);
        parts.frame(0, bx, by, bw, kHigh, 1, std::array<uint32_t, 4>{0xffe6a000, 0xffe6a000, 0xffa07800, 0xffa07800});
        if (lit) parts.frame(0, bx, by, bw, kHigh, 9, static_cast<uint32_t>(jumpBoxShine()) << 24 | 0xffebe1);
        const int spoken = static_cast<int>(engine_.language);
        const int textX = boxX + 7, textY = lineY - (spoken == 1 || spoken == 2 ? 2 : 0);  // English and French stand higher
        if (font) engine_.fonts->draw(*font, static_cast<float>(textX + keyWidth), static_cast<float>(textY), kSize, 0xffffffff, word);
        if (!parts.padPresent()) {
            parts.key(1, guide_.icons, keyBase, static_cast<float>(textX), static_cast<float>(textY), 0xb2);
            parts.key(1, guide_.icons, key, static_cast<float>(textX), static_cast<float>(textY), 0xff);
        } else {
            const Parts::Shift shift = parts.padKeyShift(bit(Key::PadX));  // 0x14005a3b0
            parts.padKey(bit(Key::PadX), static_cast<float>(textX) + static_cast<float>(shift.x),
                         static_cast<float>(lineY - 2) + static_cast<float>(shift.y), 0xff);
        }
    }
    parts.frame(8, left, top, w, h, 8, 0x80e6a000);
    if (!mouse || mouseOn_ == 1)
        parts.frameWithMode(kModeAdd, 8, left, top, w, h, 9, static_cast<uint32_t>(std::min((alpha * 0x78) / 0xff, 0xff)) << 24 | 0xffebe1);
}

}  // namespace nyan::luca
