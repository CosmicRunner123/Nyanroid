// The message log's page in KOUSAI_TOSHI.exe: MessageLogRules::marked, see message_log.hpp. The addresses are this exe's.

#include <algorithm>
#include <cstdint>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/message_log.hpp"

namespace nyan::luca {

MessageLog::Marked::Marked(Engine& engine) : glow(engine), jump{Image(engine), Image(engine), Image(engine)}, scene(engine) {}

// 0x1403a6bb0. (The name of the bar's picture at the bottom is no longer there: the exe places that picture and draws it, but nothing has
// opened it.)
void MessageLog::setUpMarkedPage(const MessageLogMarkedPage& page) {
    const int spacing = width == 0x500 ? 0x10 : 0x1a;
    lineSpacing_ = {spacing, (width * 0xb) / 0x500, spacing};
    above_ = {(width * 10) / 0x500, (width * 9) / 0x500, (width * 10) / 0x500};
    gap_ = {(width * 6) / 0x500, (width * 10) / 0x500, (width * 6) / 0x500};

    openNamed(paper_, pageRules_.paperName);
    for (size_t i = 0; i < 2; ++i) {
        for (Image* mark : {&speaker_[i], &speaker2_[i]}) {
            openNamed(*mark, page.voiceNames[i]);
            mark->setPlace2(page.voiceX, page.markY);
            mark->color.fill(0xffffffff);
        }
    }
    openNamed(marked_->glow, page.voiceNames[2]);
    marked_->glow.setPlace2(page.voiceX, page.markY);
    marked_->glow.color.fill(0x00ffffff);
    for (size_t i = 0; i < 3; ++i) {
        Image& mark = marked_->jump[i];
        openNamed(mark, page.jumpNames[i]);
        mark.setPlace2(page.jumpX, page.markY);
        mark.color.fill(0xffffffff);
    }

    setUpLines(at386c_);
    text_.height = text_.bar.height = (topMargin_ * -2 - topHeight_) + height;
    text_.bar.width = 0x10;
    text_.bar.radius = width == 0x500 ? 4 : 2;
    text_.bar.shine = 0x50;
    text_.bar.thumb = page.thumb;
    text_.bar.shown = 1;
    text_.bar.x = -15;
    text_.rubyOverhang = engine_.style->rubySize - 8;

    addHints();
    for (GuideButtons* row : {&hints_, &hints2_}) row->setLook(page.hints);
    textShift_ = 131;
    marked_->since = engine_.clock->now();
    marked_->scene.resize(0, 0);
}

// 0x1403a77b0, after the page has its place for the frame: the picture below the message window, without what lies behind the scene.
void MessageLog::keepScene() {
    pageFade_.look(engine_.motion, engine_.motionRules);
    pageAlpha_.look(engine_.motion, engine_.motionRules);
    if (!pageFade_.busy() && pageAlpha_.busy()) return;  // 0x1403a77f6: drawn if the first is in use or the second is not
    marked_->scene.begin(true);
    tasks().draw(DrawStep::Backdrop);
    for (int step = static_cast<int>(DrawStep::Scene); step <= static_cast<int>(DrawStep::SceneTop); ++step) tasks().draw(static_cast<DrawStep>(step));
    marked_->scene.end(true);
}

// 0x1403a79a0; the questions at its beginning are drawPage()'s.
void MessageLog::drawMarkedPage() {
    Canvas& canvas = *engine_.canvas;
    marked_->scene.setSource(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(pageY_ + height));
    marked_->scene.drawPlain();
    paper_.setPlace(0, pageY_);
    paper_.drawRect();
    canvas.clipRect(0, topMargin_ - 9, width, height - 15 + ((pageY_ - topMargin_) - engine_.style->guide.lineHeight));
    if (text_.queued) text_.layoutQueued();
    text_.scroll.stepOwn(engine_.motion, engine_.motionRules);
    text_.drawBox(0xff, true);
    canvas.clipShape(0, 0, 0, 0, 0);
    drawHints();
}

bool MessageLog::pointerOnJumpMark() const { return marked_ && pointerOn(marked_->places); }

namespace {

constexpr int kChosenMark = -2;  // a line's voice: the choice the player made, as in message_log_lines.cpp
// 0x1402c2150: the mouse is on a picture, as it stands now.
bool mouseOn(const Input& input, const Image& picture) {
    const float left = picture.drawX(), top = picture.drawY();
    const float x = input.mouse.x, y = input.mouse.y;
    return left <= x && x < static_cast<float>(static_cast<int>(picture.width)) + left && top <= y &&
           y < static_cast<float>(static_cast<int>(picture.height)) + top;
}
}  // namespace

// In 0x14006f1f0: the mark that goes back to an entry the history has.
void MessageLog::drawJumpMark(const Text& text, int line, int y, bool lit) {
    std::array<Image, 3>& marks = marked_->jump;
    marks[0].setPlace(text.x, y);
    marks[1].setPlace(text.x, y);
    const int number = line >= 0 && line < text.lineCount ? text_.lineUser(line, 1) : 0;
    if (number == 0) return;
    (lit && mouseOn(*engine_.input, marks[1]) ? marks[1] : marks[0]).drawRect();
    addMark(marked_->places, marked_->count, marks[0]);
    if (hasHistory_ != 0 && builderAsked_ != 0 && number == hasHistory_) {
        marks[2].setPlace(text.x, y);
        marks[2].drawRect();
    }
}

// 0x14006f1f0, the text's onScroll, in place of drawBehindLines(): see there.
void MessageLog::drawMarkedLines(Text& text, int scroll, int boxHeight) {
    const Input& input = *engine_.input;
    markCount_ = 0, marks_ = {};
    marked_->count = 0, marked_->places = {};
    outside_ = false;

    const std::vector<TextLine>& lines = text.ring();
    const auto raw = [&lines](int at) -> const TextLine& {
        static const TextLine none;
        return at >= 0 && static_cast<size_t>(at) < lines.size() ? lines[static_cast<size_t>(at)] : none;
    };
    const auto place = [&text](int number) {
        int at = text.ringStart + number;
        while (text.maxLines <= at) at -= text.maxLines;
        return at;
    };
    const int above = here(above_), gap = here(gap_), spacing = text.lineSpacing;
    const float end = static_cast<float>(text.y + 0x10 + boxHeight);
    int number = scroll, at = place(scroll);
    float y = static_cast<float>(lines.empty() ? 0 : topOf(text, raw(at)));
    bool first = true, chosenDrawn = false;
    while (y <= end && number != text.lineCount) {
        int entryFirst = at;
        while (entryFirst > 0 && !raw(entryFirst).rubyFull) --entryFirst;

        int entryHeight = 0;
        bool sounds = false, chosen = false;
        for (int k = entryFirst;;) {
            const TextLine& l = raw(k);
            entryHeight += text.lineHeight(l) + spacing;
            if (text.glyphs(l) != nullptr) {
                sounds = sounds || static_cast<float>(k) == playingLine_;
                chosen = chosen || static_cast<float>(k) == chosenLine_;
            }
            ++k;
            if (!(k - text.ringStart < text.lineCount && !raw(k).rubyFull)) break;
        }

        const TextLine& line = raw(at);
        const int voice = line.user[0];
        const bool begins = first || line.rubyFull;
        int high = (entryHeight - spacing) + above * 2;
        int top = static_cast<int>(y);
        // With the mouse above the hints only while it is on the lines or a mark.
        const bool mouseElsewhere = input.device == Device::Mouse && input.mouse.y < static_cast<float>(height - topHeight_) && mouseOn_ != 1;
        const bool lit = chosen && !mouseElsewhere;

        if (voice <= kFirstVoice) {
            if (begins) {
                high -= gap;
                const TextLine& head = raw(entryFirst);
                int headTop = lines.empty() ? 0 : topOf(text, raw(entryFirst < text.maxLines ? entryFirst : entryFirst - text.maxLines));
                top = (gap - above) + headTop;
                const bool speaks = voice < kFirstVoice;
                if (speaks && head.rubyFull && !text.nameBeside && head.glyphs > 0) {
                    if (const TextGlyph* glyphs = text.glyphs(head)) {
                        for (int g = 0; g < head.glyphs; ++g) {
                            if (glyphs[g].ruby != 0) {
                                headTop += engine_.style->rubySize;
                                break;
                            }
                        }
                    }
                }
                const int markY = gap + headTop;
                const bool busy = engine_.sound->voice(0).busy();
                const double now = engine_.clock->now();
                if (!busy) marked_->since = now;
                if (speaks) {
                    const size_t next = static_cast<size_t>(playing_ + 1);
                    const bool goesOn = sounds && (busy || (playing_ + 1 >= 0 && next < voices_.size() && voices_[next] != 0));
                    for (Image* mark : {&speaker2_[0], &speaker_[0], &speaker_[1]}) mark->setPlace(text.x, markY);
                    (!lit ? speaker_[0] : mouseOn(input, speaker_[1]) ? speaker_[1] : speaker2_[0]).drawRect();
                    if (goesOn) {
                        // The glow comes and goes in 1.6 seconds.
                        const int since = static_cast<int>(now - marked_->since) % 1600;
                        const auto square = [](int64_t value) { return static_cast<int>(value * value * 0xff / 640000); };
                        int alpha = 0xff;
                        if (since >= 0 && since < 800) alpha = square(since - 800);
                        if (since >= 800) alpha = 0xff - square(since - 1600);
                        marked_->glow.color.fill(static_cast<uint32_t>(std::min(alpha, 0xff)) << 24 | 0xffffff);
                        marked_->glow.setPlace(text.x, markY);
                        marked_->glow.draw(0xff);
                    }
                    addMark(speaker_[goesOn ? 1 : 0]);
                }
                drawJumpMark(text, at, markY, lit);
            }
        } else if (voice == kChosenMark) {
            if (begins) {
                high -= gap;
                top = (gap - above) + text.lineTop(entryFirst - text.ringStart);
            }
        } else {
            top = (1 - above) + text.lineTop(entryFirst - text.ringStart);
            if (begins) {
                top += gap;
                high -= gap;
                drawJumpMark(text, at, static_cast<int>(y), lit);
            }
        }

        if (chosen && !chosenDrawn) {
            chosenBoxes_ = {};
            findChosenHistory(scroll);
            // 0x1403a7b90: a line around the entry, 4 wide.
            const uint32_t colour = pageRules_.marked->frame;
            const float left = static_cast<float>(text.x - above - 4), up = static_cast<float>(top + 1);
            const float w = static_cast<float>(text.width + 0x10 + above * 2), h = static_cast<float>(high);
            Parts& parts = *engine_.parts;
            parts.frame(0, left, up, w + 8.0f, 4.0f, 1, colour);
            parts.frame(0, left, up + 4.0f, 4.0f, h - 10.0f, 1, colour);
            parts.frame(0, left, up + h - 6.0f, w + 8.0f, 4.0f, 1, colour);
            parts.frame(0, left + w + 4.0f, up + 4.0f, 4.0f, h - 10.0f, 1, colour);
            outside_ = true;
            chosenDrawn = true;
        }

        y += static_cast<float>(text.lineHeight(raw(at)) + spacing);
        first = false;
        at = place(++number);
    }
}

}  // namespace nyan::luca
