// The message log of LITBUS_WIN32.exe (task::cBackLog). Addresses are LITBUS_WIN32.exe's. tasks/early_message_log.hpp.
//
// What Kanon.exe took over from it stands in message_log.cpp and message_log_lines.cpp: the slides (slot 2, 0x496180), the end
// (slot 20, 0x497340), the walk over the history (0x497400), the keys that go to the next message.

#include "nyan/luca/tasks/early_message_log.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/early_message_win.hpp"
#include "nyan/luca/tasks/early_select.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/shortcut_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kTextWidth = 900;                       // 0xf5e8d0
constexpr std::array<int, 3> kTextSize{30, 28, 30};   // 0xf5e8c8
constexpr int kMargin = 0, kRowHeight = 28;           // 0xf5e918: cDefine 0x513180; 0xf5e91c: 0x42b730, no other writer
constexpr int kSideRoom = 30;                         // the column in which the pointer chooses is so much wider
constexpr int kSlideFrames = 12;
constexpr int kGroups = 5, kLayers = 32;
constexpr uint32_t kQuestionShade = 0xb4000000;       // 0xf5e930

constexpr uint64_t kCloseKeys = bits(Key::Cancel, Key::Escape, Key::X, Key::M);
constexpr uint64_t kCloseKeysUsed = bits(Key::Cancel, Key::Escape, Key::X);
constexpr uint64_t kPageUp = bits(Key::PadL1, Key::PageUp), kPageDown = bits(Key::PadR1, Key::PageDown);
constexpr uint64_t kPlayKeys = bits(Key::Decide, Key::Space);
constexpr uint64_t kStartKey = uint64_t{1} << 62;     // the picture of the hint that goes back; 0x1000 where 0x801c54 isn't 3

constexpr int kCloseSound = 2, kMoveSound = 3, kDecideSound = 4, kKeywordSound = 7;  // of the system's sounds
constexpr float kKeywordVolume = 512.0f / 255.0f;  // 0x494275: twice as loud as the others
constexpr int kPlayHint = 0, kStartHint = 1, kCloseHint = 3;
constexpr int kBlackPicture = 0xfde9;

constexpr float kLongPress = 80.0f;
constexpr double kPulseChosen = -15.0, kPulsePlayed = 15.0;  // the light begins to pulse so late, so far on
constexpr char16_t kLowLine = u'\uff3f';                     // 0x794e04

// The names of its pictures: paper, strip, the speaker, two sheets of signs for the text.
constexpr uint64_t kPaperName = 0x79b2e4, kBarName = 0x79b2f8, kSpeakerName = 0x79b30c, kSignsName = 0x79b140, kEmojiName = 0x79b31c;

bool touching(const Pointer& p) { return p.down || p.tap || p.movement.x != 0.0f || p.movement.y != 0.0f; }
float larger(float mean, float movement) { return std::abs(mean) < std::abs(movement) ? movement : mean; }

bool idle(const Fader<int>& fader) {
    return (fader.state == Fader<int>::Rising && fader.delay != 0.0f) || fader.state == Fader<int>::Off;
}

}  // namespace

EarlyMessageLog::EarlyMessageLog(Engine& engine) : MessageLog(engine), signs_{Image(engine), Image(engine)} {
    guide_.lineHeight = kRowHeight;
    guide_.down = 0;
    guide_.bottomMargin = kMargin;
}

void EarlyMessageLog::init() {
    outside_ = false;
    topMargin_ = 6;
    topInset_ = kMargin;
}

void EarlyMessageLog::onStart() {
    MessageLog::onStart();
    playing_ = -1;
    closeAreas_.unlink();
    areas_.unlink();
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    const int strip = kRowHeight * 3 / 2;
    areas_.add(1, {w - 24.0f, 0.0f, 24.0f, h - static_cast<float>(kRowHeight + kMargin)});
    closeAreas_.add(0, {-w, h - static_cast<float>(strip + kMargin), w * 2.0f, static_cast<float>(strip)});
    areas_.add(2, {0.0f, 0.0f, 40.0f, h});
}

// The key for another language is asked by main() here.
void EarlyMessageLog::beforeFibers() { runBuilder(); }

// 0x5231e0.
void EarlyMessageLog::setUpPage() {
    openNamed(paper_, kPaperName);
    openNamed(bar_, kBarName);
    openNamed(speaker_[0], kSpeakerName);
    speaker_[0].setSource(0.0f, 0.0f, 32.0f, 32.0f);
    speaker_[0].setPlace2(-46, -4);
    openNamed(speaker_[1], kSpeakerName);
    speaker_[1].setCells(32, 32, 0, 5, 120);
    speaker_[1].show(0);
    speaker_[1].setPlace2(-46, -4);

    const bool japanese = language() == 0;
    const int spacing = japanese ? 13 : 12;
    textSize_ = kTextSize;
    textSpacing_ = {};
    lineSpacing_ = {spacing, spacing, spacing};
    lineWidth_ = {kTextWidth, kTextWidth, kTextWidth};
    above_ = gap_ = {};
    text_.create(kTextWidth, 3000, 0, 16);
    text_.baseSize = here(textSize_);
    text_.height = height - 34;
    text_.lineSpacing = spacing;
    text_.nameBeside = true;
    text_.quoteIndent = false;
    text_.alphaColours = true;
    text_.dropLowLines = 1;
    text_.bar.shown = 2;
    text_.bar.height = text_.height;
    text_.bar.y = -5;
    text_.bar.atScreenEdge = true;
    text_.bar.thumb = 0xc8f5f5f5;
    text_.maxTakenBack = japanese ? 0 : here(textSize_) * 12;
    const auto sheet = [&](size_t slot, uint64_t name, uint16_t first, int16_t w, int16_t h, int8_t outlined) {  // 0x47cd50
        Image& picture = signs_[slot];
        openNamed(picture, name);
        TextIcons& icons = text_.icons[slot];
        icons.loaded = picture.stateNow() != -1;
        icons.picture = picture.textures[0].texture();
        icons.width = w;
        icons.height = h;
        icons.first = first;
        icons.outlined = outlined;
        icons.count = icons.loaded ? static_cast<int16_t>(picture.canvasWidth() / w) : int16_t{0};
    };
    sheet(0, kSignsName, 0x2460, 31, 31, 1);
    sheet(1, kEmojiName, 0, 204, 208, 0);

    hints_.setUp(GuideButtons::kLeft);
    hints2_.setUp(GuideButtons::kRight);
    Dialog& words = engine_.dialog();
    hints_.add(kPlayHint, bit(Key::Decide), words.fixedText(FixedText::HintPlayVoice));
    hints_.add(kStartHint, kStartKey, words.fixedText(FixedText::HintJump), kDecideSound, -1);
    hints2_.add(kCloseHint, bit(Key::Cancel), words.fixedText(FixedText::Close), 0, -1);
    for (GuideButtons* row : {&hints_, &hints2_}) {
        row->setColours(0xffff5a28, 0xffff5a28);  // 0x4d0ba0: the grey ones at 0x50 of 0xff
        row->setTextColours({0xffffffff, 0xffffffff, 0}, {0x50ff5a28, 0x50ff5a28}, {0x50ffffff, 0x50ffffff, 0});
    }
}

// ---- the text -------------------------------------------------------------------------------------------------------------

// Kinds 1 and 2 of 0x497400.
int EarlyMessageLog::layOutMessage(Context& entry, int number, bool, int& glyphsBefore) {
    const size_t language = static_cast<size_t>(this->language());
    const int firstNew = entry_.lineCount;
    lookForEntries();
    entry_.baseColour = 0xffffffff;
    entry_.fullScreen = false;
    entry_.noCentreTag = false;
    entry_.newLine = 0;
    entry_.wrappedAlign = language != 0 ? 0 : 3;

    const ShownBlock& shown = entry.shown;
    const auto textOf = [&](int k) -> const std::u16string& {
        static const std::u16string none;
        return k >= 0 && k < ShownBlock::kTexts ? shown.texts[static_cast<size_t>(k)].text[language] : none;
    };
    const bool noHistory = entry.read(kVarNoHistory) != 0;
    const int from = noHistory ? entry.firstOfRun() : 0;
    // An empty text has its lines, too; only one that was never given has none (0x497810).
    const auto given = [&](int k) { return k >= 0 && k < ShownBlock::kTexts && shown.texts[static_cast<size_t>(k)].given(); };
    if (!given(from)) return -1;
    const auto add = [&](int k, int more) {
        if (given(k)) entry_.setText(textOf(k), more);
    };

    // One end of a line at the beginning goes. (For an empty text the exe looks in a scenario the game doesn't have, 0x490d40.)
    std::u16string_view first = textOf(from);
    if (first.starts_with(u"\r\n") || first.starts_with(u"\n\r") || first.starts_with(u"$d"))
        first.remove_prefix(2);
    else if (first.starts_with(u'\r') || first.starts_with(u'\n'))
        first.remove_prefix(1);
    const bool named = first.starts_with(u'`');

    // Every text's own voice, else the message's.
    int voiceOf = 0;
    if (0 < entry.voice) {
        voiceOf = voiceCount_;
        for (int k = from; k <= shown.index && k < ShownBlock::kTexts; ++k)
            if (const int voice = ownVoice(entry, shown.texts[static_cast<size_t>(k)])) addVoice(0, voice);
        if (voiceOf == voiceCount_) addVoice(0, entry.voice);
        addVoice(0, 0);
    }

    int firstLine = firstNew;
    if (named || 0 < voiceOf) {
        entry_.noCentreTag = 0 < voiceOf;
        entry_.lineIndent = 0;
        entry_.setText(first, 0);
        for (int k = from + 1; k < ShownBlock::kTexts; ++k) add(k, -1);
        entry_.newLine = 0;
        // Three lines at least, or two.
        const int missing = (firstNew - entry_.lineCount) + (shown.what == ShownBlock::kLogLine ? 2 : 3);
        for (int i = 0; i < missing; ++i) entry_.setText(std::u16string_view(&kLowLine, 1), 0);
        entry_.wrapped = false;
        for (int i = firstNew; i < entry_.lineCount; ++i) entry_.lines_[static_cast<size_t>(i)].user[0] = kNoVoice - voiceOf;
    } else {
        // What stood in the window before is laid out, too, so that the lines break as they did there.
        if (noHistory && from != 0) {
            for (int k = 0; k < from; ++k) add(k, -1);
            firstLine = entry_.lineCount;
            glyphsBefore = entry_.glyphTotal;
            entry_.newLine = 1;
        }
        entry_.setText(first, -1);
        for (int k = from + 1; k < ShownBlock::kTexts; ++k) add(k, -1);
        if (entry_.wrapped && entry_.lineCount > 0 && entry_.lines_[static_cast<size_t>(entry_.lineCount - 1)].width == 0)
            --entry_.lineCount;
        entry_.wrapped = false;
    }

    std::vector<TextLine>& lines = entry_.lines_;
    if (static_cast<size_t>(firstLine) < lines.size()) lines[static_cast<size_t>(firstLine)].rubyFull = true;
    const size_t words = static_cast<size_t>(firstLine + (named ? 1 : 0));
    if (words < lines.size()) lines[words].rubyHalf = 1;
    for (int i = firstLine; i < entry_.lineCount; ++i) lines[static_cast<size_t>(i)].user[1] = number;
    return firstLine;
}

// The word in front of a Japanese text in the script, 0 = none.
int EarlyMessageLog::ownVoice(const Context& entry, const ShownText& text) {
    if (text.offset < 2 || !entry.script()) return 0;
    const Bytes& data = entry.script()->data();
    const size_t at = static_cast<size_t>(text.offset) - 2;
    return at + 2 <= data.size() ? data[at] | data[at + 1] << 8 : 0;
}

// What the player chose.
int EarlyMessageLog::layOutChoice(Context& entry, int number, int item) {
    const int first = entry_.lineCount;
    lookForEntries();
    entry_.baseColour = 0xff00ffff;
    // 0x4c5320: all of them, also those that were not to be seen.
    const std::u16string& text = entry.shown.texts[0].text[static_cast<size_t>(language())];
    for (const early_select::Piece& piece : early_select::split(text, [](std::u16string_view) { return 1; }).shown)
        if (piece.place == item) entry_.setText(piece.text, 0);
    if (static_cast<size_t>(first) >= entry_.lines_.size()) return first;
    TextLine& line = entry_.lines_[static_cast<size_t>(first)];
    line.rubyFull = true;
    line.user[0] = kChoiceMark;
    for (int i = first; i < entry_.lineCount; ++i) entry_.lines_[static_cast<size_t>(i)].user[1] = number;
    return first;
}

// 0x4963e0.
void EarlyMessageLog::onLanguageChange() {
    const float top = scrollNow();
    const int spacing = text_.lineSpacing, size = text_.baseSize;
    const int chosen = static_cast<int>(chosenLine_);
    const float down = (chosenLine_ - top) * static_cast<float>(size + spacing);
    const int chosenEntry = text_.lineUser(chosen, 1);

    int last = static_cast<int>(scrollTo_);
    float y = static_cast<float>(text_.lineTop(last) - (spacing + size));  // (0x496580: a line higher, as it stands)
    const float bottom = static_cast<float>(text_.y + text_.height);
    for (int i = last + 1; i < text_.lineCount && static_cast<float>(text_.lineHeight(rawLine(last))) + y - 1.0f < bottom; ++i) {
        y += static_cast<float>(text_.lineHeight(rawLine(last)) + spacing);
        ++last;
    }

    // The chosen message isn't on the page: the one at its top stays there.
    int topEntry = -1;
    const bool away = chosenLine_ < 0.0f || chosenLine_ < static_cast<float>(static_cast<int>(scrollTo_)) ||
                      static_cast<float>(last) < chosenLine_;
    if (away) {
        int line = static_cast<int>(scrollNow());
        topEntry = rawLine(0).user[1];
        for (; 0 < line; --line)
            if (rawLine(line).rubyFull) {
                topEntry = rawLine(line).user[1];
                break;
            }
    }

    text_.clear();
    text_.ringStart = 0;
    joinBuilder();
    builder_.create(0x20000, [this] { buildLines(); });
    joinBuilder();

    const int wanted = topEntry < 0 ? chosenEntry : topEntry;
    for (int i = 0; i < text_.lineCount; ++i) {
        if (rawLine(i).user[1] != wanted) continue;
        if (topEntry < 0) chosenLine_ = static_cast<float>(i);
        else putScroll(static_cast<float>(i));
        break;
    }
    if (topEntry < 0) putScroll(chosenLine_ - down / static_cast<float>(text_.lineSpacing + size));
    if (scrollNow() < 0.0f) putScroll(0.0f);
    if (static_cast<float>(bottomLine_) < scrollNow()) putScroll(static_cast<float>(bottomLine_));
    scrollTo_ = scrollNow();
    if (away) chosenLine_ = scrollTo_;
    engine_.input->pointers.use();
}

// ---- small pieces ---------------------------------------------------------------------------------------------------------

// The pressed key scrolls slower than one that is held.
int EarlyMessageLog::keyFrames() const { return engine_.input->keys.isPressed(bits(Key::Up, Key::Down)) ? 8 : 4; }

bool EarlyMessageLog::inColumn(float x, int columnWidth) const {
    return static_cast<float>(text_.x - kSideRoom) <= x && x < static_cast<float>(columnWidth + kSideRoom + text_.x);
}

// (The exe forgets that the text begins below the screen's upper edge: the line is the one 22 pixels further down.)
int EarlyMessageLog::lineUnder(float y) { return static_cast<int>(text_.lineAt(text_.scrollPixels() + y)); }

void EarlyMessageLog::clampScroll() {
    if (scrollTo_ < 0.0f) {
        scrollTo_ = 0.0f;
        scrollThere(0);
    }
    if (static_cast<float>(bottomLine_) <= scrollTo_) {
        scrollTo_ = static_cast<float>(bottomLine_);
        scrollThere(0);
    }
}

// ---- its loop -------------------------------------------------------------------------------------------------------------

bool EarlyMessageLog::waitForPage() {
    Input& input = *engine_.input;
    // fitted: the exe waits for the first full page only; its thread is at the end long before the page can be seen.
    while (building()) Fiber::yield();
    pageFade_.put(height);
    pageFade_.rise(kSlideFrames);
    for (;;) {
        pageFade_.look(engine_.motion, engine_.motionRules);
        if (!pageFade_.busy() && !building()) return false;
        if (input.keys.isPressed(kCloseKeys) || input.mouse.right.clicked()) {
            input.keys.use(input.keys.held & kCloseKeysUsed);
            engine_.sound->playSystem(kCloseSound);
            pageFade_.finish();
            return true;
        }
        chosenAt_ = engine_.clock->counter() - kPulsePlayed;
        Fiber::yield();
    }
}

// 0x495fca.
void EarlyMessageLog::closeNow() {
    Pointer& p0 = engine_.input->pointers[0];
    engine_.images->framesStandStill = false;
    leaving_ = true;
    if (p0.down && !p0.used) p0.used = true;
    if (0.0f <= playingLine_) engine_.sound->voice(0).stop(4);
    pageFade_.fall(kSlideFrames, engine_.motionRules);
    for (;;) {
        pageFade_.look(engine_.motion, engine_.motionRules);
        if (!pageFade_.busy() && !building()) break;
        Fiber::yield();
    }
    end();
    if (touching(p0)) p0.used = true;
    joinBuilder();
}

// 0x493bcf: a press beside the bar's thumb puts the text there, the thumb is dragged. True: it has the finger.
bool EarlyMessageLog::dragBar() {
    const Pointers& pointers = engine_.input->pointers;
    const Pointer& p0 = pointers[0];
    if (dragFrom_ < 0.0f && closing_ == 0 && pointers.down() && areas_.under(pointers, {x(), y()}) == 1) {
        glide_ = 0.0f;
        const float range = static_cast<float>(height - kRowHeight - kMargin - 32), bottom = static_cast<float>(text_.firstLineToFit());
        float at = p0.position.y - 16.0f;
        const TouchAreas::Box thumb = text_.thumb();  // 0x4ff3a0
        const bool onThumb = thumb.x + x() <= p0.position.x && p0.position.x < thumb.width + thumb.x + x() &&
                             thumb.y + y() <= p0.position.y && p0.position.y < thumb.height + thumb.y + y();
        if (!onThumb && barDrag_ != 2) {
            at = std::clamp(at, 0.0f, range);
            barDrag_ = 1;
            scrollTo_ = bottom * at / range;
        } else {
            if (barDrag_ != 2) barGrab_ = at, barFrom_ = scrollTo_;
            scrollTo_ = std::clamp((at - barGrab_) * static_cast<float>(linesReady_) / range + barFrom_, 0.0f, bottom);
            barDrag_ = 2;
        }
        scrollThere(0);
    }
    return barDrag_ != 0;
}

// 0x493f89: a finger moves the text; its flick at the end of the text closes the page.
bool EarlyMessageLog::dragText() {
    Pointers& pointers = engine_.input->pointers;
    Pointer& p0 = pointers[0];
    if (!engine_.input->options().mouseGestures) return false;  // 0x88e5a4: a finger can't drag either then
    if (dragFrom_ == -2.0f && !pointers.down()) dragFrom_ = -1.0f;
    const auto speedY = [&] { return p0.used ? 0.0f : larger(p0.mean.y, p0.movement.y); };
    const auto speedX = [&] { return p0.used ? 0.0f : larger(p0.mean.x, p0.movement.x); };
    if (dragFrom_ == -1.0f && pointers.down() && std::abs(speedX()) < std::abs(speedY()) && closing_ == 0) {
        dragFrom_ = scrollTo_;
        dragPixels_ = text_.scrollPixels();
    }
    if ((closing_ != 0 || atBottom_) && pointers.flicksUp()) return true;
    if (dragFrom_ < 0.0f) return false;
    if (!pointers.down() || closing_ != 0) {
        dragFrom_ = -1.0f;
        dragState_ = 0;
        return false;
    }
    text_.scrollTo(dragPixels_ - static_cast<float>(static_cast<int>(pointers.dragY())));
    scrollTo_ = scrollNow();
    clampScroll();
    glide_ = -speedY();
    if (pointers.steady() && 60.0f < std::abs(pointers.dragY())) {
        dragState_ = 1;
        if (touching(p0)) p0.usedPress = true;
    }
    return false;
}

// 0x493ea1, 0x4941ba: the keyword under the finger or the mouse is lit; its number if it was tapped.
int EarlyMessageLog::keywordUnderPointer() {
    KeywordLook& look = engine_.fonts->keywords;
    if (!hasFocus() || !look.marked) return 0;
    const Input& input = *engine_.input;
    int keyword = 0;
    if (input.pointers.down() || input.pointers.tapped())
        keyword = text_.keywordAt(input.pointers[0].position.x, input.pointers[0].position.y);
    else if (input.device == Device::Mouse && !input.mouse.cursorHidden())
        keyword = text_.keywordAt(input.mouse.x, input.mouse.y);
    look.chosen = keyword;
    look.glow = keyword != 0 ? 0xff : 0;
    return input.pointers.tapped() ? keyword : 0;
}

void EarlyMessageLog::openKeyword(int keyword) {
    engine_.sound->playSystem(kKeywordSound, kKeywordVolume);
    Pointer& p0 = engine_.input->pointers[0];
    if (touching(p0)) p0.used = true;
    const auto* window = dynamic_cast<const EarlyMessageWin*>(&engine_.messageWin());
    if (window && window->openKeyword) window->openKeyword(keyword);  // 0x52fe30
}

// 0x4942d0.
bool EarlyMessageLog::moveByKeys() {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    wheelMoved_ = false;
    const auto page = [&](Key key, float by) {
        if (keys.isHeld(bit(key))) input.hideCursor();
        engine_.sound->playSystem(kMoveSound);
        scrollTo_ += by;
        float whole = 0.0f;
        if (std::modf(scrollTo_, &whole) != 0.0f) scrollTo_ = static_cast<float>(static_cast<int>(scrollTo_) + (by < 0.0f ? 1 : 0));
        scrollTo_ = by < 0.0f ? std::max(scrollTo_, 0.0f) : std::min(scrollTo_, static_cast<float>(bottomLine_));
        scrollThere(0);
    };
    const auto only = [&](uint64_t wanted) { return (keys.held & ~wanted) == 0 && keys.isRepeated(wanted); };

    if (!keys.isHeld(bits(Key::PadR1, Key::C)) && keys.isRepeated(bits(Key::Up, Key::Z))) {
        chooseAbove(scrollNow());
    } else if (only(kPageUp)) {
        glide_ = 0.0f;
        if (scrollTo_ != 0.0f) page(Key::PageUp, -12.0f);
    } else if (keys.isRepeated(bit(Key::Down))) {
        // The last one: the page goes.
        if (!chooseBelow() && (keys.isPressed(bit(Key::Down)) || 0 < input.mouse.wheel)) return true;
    } else if (0 < input.mouse.wheel && scrollTo_ == static_cast<float>(bottomLine_)) {
        glide_ = 0.0f;
        return true;
    } else if (only(kPageDown)) {
        glide_ = 0.0f;
        if (scrollTo_ < static_cast<float>(bottomLine_)) page(Key::PageDown, 11.0f);
        else if (keys.isPressed(bit(Key::PageDown))) return true;
    } else {
        const int range = height * 0x2e / 0x220;
        if (const float by = keys.stickYUsed ? 0.0f : stickScroll(range, 0); by != 0.0f) {
            glide_ = 0.0f;
            text_.scrollTo(static_cast<float>(static_cast<int>(text_.scrollPixels()) + static_cast<int>(by)));
            scrollTo_ = scrollNow();
            clampScroll();
        } else if (input.mouse.wheel != 0) {
            glide_ = 0.0f;
            scrollTo_ = std::clamp(scrollNow() + static_cast<float>(input.mouse.wheel), 0.0f, static_cast<float>(bottomLine_));
            scrollThere(0);
            wheelMoved_ = true;
        }
    }
    return false;
}

// The message under the pointer is the chosen one. `always`: its light waits, also if it was so before.
void EarlyMessageLog::followPointer(float x, float y, bool always) {
    if (!inColumn(x, always ? text_.width : text_.widest)) return;
    const int line = lineUnder(y);
    if (line < 0) return;
    const int before = static_cast<int>(chosenLine_);
    chosenLine_ = static_cast<float>(line);
    chosenToEntryStartChecked();
    if (always || static_cast<float>(before) != chosenLine_) chosenAt_ = engine_.clock->counter() - kPulseChosen;
}

// 0x496a40, and written out twice in 0x4934e0.
bool EarlyMessageLog::chosenOnShow() { return chosenIsSeen(); }

// 0x494777: a long press, pad X, Enter, the hint, a double click.
bool EarlyMessageLog::wayBackAsked() {
    const Input& input = *engine_.input;
    const Pointer& p0 = input.pointers[0];
    const auto& left = input.mouse.left;
    return (closing_ == 0 && dragState_ == 0 && !(p0.stillFor < kLongPress || p0.used || p0.usedLongPress) &&
            (input.device != Device::Mouse || input.options().mouseGestures)) ||
           ((input.keys.held & ~bit(Key::PadX)) == 0 && input.keys.isPressed(bit(Key::PadX))) ||
           input.keys.codePressed(Keys::kCodeEnter) || hints_.pressed(kStartHint) ||
           (left.doubleClicked && !left.used && !input.mouse.lastWasRight);
}

// 0x4947d5: the game goes on from the chosen message, if the player says yes to the question.
void EarlyMessageLog::goBack() {
    Input& input = *engine_.input;
    Pointer& p0 = input.pointers[0];
    hasHistory_ = 0;
    pointed_ = 0;
    if (!(p0.stillFor < kLongPress || p0.used || p0.usedLongPress) && input.options().mouseGestures) {
        if (inColumn(p0.position.x, text_.widest)) {
            if (touching(p0)) p0.usedLongPress = true;
            pointed_ = 1;
            chosenLine_ = static_cast<float>(lineUnder(p0.position.y));
            chosenToEntryStartChecked();
            hasHistory_ = text_.lineUser(static_cast<int>(chosenLine_), 1);
        }
    } else if (chosenOnShow()) {
        hasHistory_ = text_.lineUser(static_cast<int>(chosenLine_), 1);
    }
    if (hasHistory_ == 0) {
        input.keys.use(input.keys.held & bit(Key::Decide));
        return;
    }
    if (!hints_.pressed(kStartHint)) {
        engine_.sound->playSystem(kDecideSound);
        flashing_ = 0x13;
        do {
            Fiber::yield();
            --flashing_;
        } while (flashing_ != 0);
    }
    Dialog& dialog = engine_.dialog();
    dialog.shadeAtOnce(kQuestionShade);
    dialog.ask(Dialog::kQuestion, dialog.fixedText(FixedText::AskJumpToMessage), -1, 0);
    while (dialog.open()) Fiber::yield();
    if (dialog.answer != 1) return;

    Fader<int>& cover = engine_.app().waitingSign();  // 0x80cce8, the one that the script takes off when all is loaded (0x42f120)
    cover.put(0xff);
    cover.rise(20);
    engine_.sound->music().fadeOut(20);
    for (;;) {
        cover.look(engine_.motion, engine_.motionRules);
        if (!cover.busy()) break;
        Fiber::yield();
    }
    Screen& screen = engine_.screen();
    for (int group = 0; group < kGroups; ++group) screen.initPicture(group, -1);  // 0x4b6d80
    for (int i = 0; i < kLayers; ++i) {  // 0x4b6d80, too
        Layer& layer = screen.layer(i);
        if (layer.anythingAsked()) layer.clearAsked();
        layer.asked.init = true;
        layer.asked.x = kUnset;
        layer.asked.y = kUnset;
    }
    screen.showPicture(kBlackPicture, 0);  // 0x4b5670
    engine_.messageWin().close(-1, false);
    engine_.selectWin().end();
    engine_.script().goBackFromLog(hasHistory_);  // 0x4bfaa0
    engine_.script().marks.autoMode = 0;          // 0x8bbf48
    engine_.fonts->keywords.chosen = engine_.fonts->keywords.glow = 0;
    // The page is gone at once: the exe ends the task before all this, and its fiber doesn't run on.
    pageFade_.switchOff();
    engine_.images->framesStandStill = false;
    leaving_ = true;
    if (p0.down && !p0.used) p0.used = true;
    if (0.0f <= playingLine_) engine_.sound->voice(0).stop(4);
    end();
}

void EarlyMessageLog::hear(int voice, float line) {
    playing_ = voice;
    engine_.sound->voice(0).play({.id = voices_[static_cast<size_t>(voice)], .mode = -1});
    playingLine_ = line;
}

// 0x495535: Enter, space, pad A or the hint: the chosen message's voices.
void EarlyMessageLog::hearChosen() {
    const Keys& keys = engine_.input->keys;
    if (!((keys.held & ~kPlayKeys) == 0 && keys.isPressed(kPlayKeys)) && !hints_.pressed(kPlayHint)) return;
    if (!chosenOnShow()) return;
    const int voice = kNoVoice - text_.lineUser(static_cast<int>(chosenLine_), 0);
    if (voice <= 0) return;
    hear(voice, chosenLine_);
    Pointer& p0 = engine_.input->pointers[0];
    if (touching(p0)) p0.used = true;
    chosenAt_ = engine_.clock->counter() - kPulsePlayed;
}

// 0x495ba0: the text goes on after a drag, slower by a pixel in every frame.
void EarlyMessageLog::glideOn() {
    if (dragFrom_ != -1.0f || glide_ == 0.0f) return;
    const bool down = 0.0f < glide_;
    const float most = static_cast<float>(height * 0x2e / 0x220);
    const float by = std::clamp(glide_, -most, most);
    text_.scrollTo(static_cast<float>(static_cast<int>(text_.scrollPixels()) + static_cast<int>(by)));
    scrollTo_ = scrollNow();
    if (scrollTo_ < 0.0f || static_cast<float>(bottomLine_) <= scrollTo_) glide_ = 0.0f;
    clampScroll();
    if (!down) scrollThere(0);
    glide_ = down ? std::max(glide_ - 1.0f, 0.0f) : std::min(glide_ + 1.0f, 0.0f);
}

void EarlyMessageLog::main() {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    Pointers& pointers = input.pointers;
    Pointer& p0 = pointers[0];
    SoundPlayer& sound = *engine_.sound;
    const FrameClock& clock = *engine_.clock;

    pageOpen_ = true;
    scriptWaits = true;
    if (waitForPage()) return closeNow();

    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        engine_.images->framesStandStill = closing_ == 0;
        if (!pointers.down()) barDrag_ = 0;

        // The voices of the message that is being heard, one after the other.
        if (0.0f <= playingLine_ && !sound.voice(0).busy() && playing_ != 0) {
            ++playing_;
            if (voices_[static_cast<size_t>(playing_)] == 0) {
                playingLine_ = -1.0f;
                playing_ = -1;
            } else {
                hear(playing_, playingLine_);
            }
        }

        // The page is pushed up at its lower edge.
        if (closing_ > 0) {
            if (pointers.down()) closeSlide_.put(static_cast<int>(pointers.dragY()));
            if (!pointers.down() && !pointers.flicksUp()) {
                const int pushed = closeSlide_.value();
                const float speed = p0.used ? 0.0f : larger(p0.mean.y, p0.movement.y);
                if ((pushed < height / -3 && speed <= 0.0f) || speed < -10.0f) {
                    sound.playSystem(kCloseSound);
                    break;
                }
                closeSlide_.glide(0, pushed * -12 / height, 0);
                closing_ = -1;
                if (touching(p0)) {
                    p0.usedFlick = true;
                    if (p0.down || p0.tap) p0.usedDragY = true;
                }
            }
        } else if (closing_ < 0) {
            closeSlide_.stepOwn(engine_.motion, engine_.motionRules);
            if (!closeSlide_.busy()) {
                closing_ = 0;
                continue;
            }
        }

        if (!hasFocus()) continue;
        hints_.update(true);
        hints2_.update(true);
        if (GuideButtons::anyBusy(engine_)) continue;

        if (closing_ == 0) {
            if (keys.isPressed(kCloseKeys) || hints2_.pressed(kCloseHint) || input.mouse.right.clicked()) {
                keys.use(keys.held & kCloseKeysUsed);
                sound.playSystem(kCloseSound);
                break;
            }
            text_.scroll.look(engine_.motion, engine_.motionRules);
            if (text_.scroll.busy() || dragBar()) continue;

            if (pointers.pressed()) {
                atBottom_ = scrollNow() == static_cast<float>(bottomLine_);
                if (glide_ != 0.0f) {
                    glide_ = 0.0f;
                    if (p0.down || p0.tap) p0.usedTap = true;
                    if (touching(p0)) p0.usedPress = true;
                }
                if (closeAreas_.under(pointers, {x(), y()}) == 0) closing_ = 1;
            }
            if (const int keyword = keywordUnderPointer(); keyword != 0) {
                openKeyword(keyword);
                continue;
            }
            if (dragText()) {
                sound.playSystem(kCloseSound);
                break;
            }
            if (engine_.languageIndicator().nextLanguage()) continue;
            if (moveByKeys()) {
                sound.playSystem(kCloseSound);
                break;
            }
            // (Only with the setting +0xa0, which is on and which nothing changes.)
            if ((input.mouse.moved && !input.mouse.ignorePosition) || wheelMoved_)
                followPointer(input.mouse.x, input.mouse.y, false);
            if (wayBackAsked()) {
                goBack();
                if (leaving_) return;
            }
            hearChosen();
            if (pointers.anyPress() && areas_.under(pointers, {x(), y()}) == -1 && !hints_.held() && !hints2_.held())
                followPointer(p0.position.x, p0.position.y, true);
        }

        // 0x4958ca, also while the page is pushed: a tap on a message plays its voices; a finger on it keeps its light still.
        const bool onLines = inColumn(p0.position.x, text_.width) &&
                             p0.position.y < static_cast<float>(height - text_.baseSize / 2 - kRowHeight - kMargin);
        if (pointers.tapped() && !p0.usedTap && onLines) {
            const int line = lineUnder(p0.position.y);
            if (const int voice = line < 0 ? 0 : kNoVoice - text_.lineUser(line, 0); 0 < voice) {
                hear(voice, static_cast<float>(line));
                chosenLine_ = static_cast<float>(line);
                chosenToEntryStartChecked();
                chosenAt_ = clock.counter() - kPulseChosen;
            }
        }
        if (pointers.down() && areas_.under(pointers, {x(), y()}) == -1 && !hints_.held() && !hints2_.held() && onLines) {
            int line = std::max(lineUnder(p0.position.y), 0);
            while (0 < line && !rawLine(line).rubyFull) --line;
            if (chosenLine_ == static_cast<float>(line)) chosenAt_ = clock.counter() - kPulseChosen;
        }
        glideOn();
    }
    closeNow();
}

// ---- drawing ----------------------------------------------------------------------------------------------------------------

void EarlyMessageLog::drawPage() {
    if (!pageOpen_ || pageFade_.stepOwn(engine_.motion, engine_.motionRules) == 0) return;
    Canvas& canvas = *engine_.canvas;
    paper_.setPlace(0, pageY_);
    paper_.drawPlain(0xff);
    const int end = pageY_ + height;
    canvas.clipRect(0, 0, width, end);
    if (text_.queued) text_.layoutQueued();
    text_.scroll.stepOwn(engine_.motion, engine_.motionRules);
    text_.drawBox(0xff, true);

    constexpr uint32_t kTop = 0xffffe37c, kBottom = 0xffffad06, kWhite = 0x32ffffff;
    const float w = static_cast<float>(width), strip = static_cast<float>(end - 27);
    canvas.fillRectAtTask(0.0f, strip, w, 28.0f, 0xff000000, kModeNormal);
    canvas.fillRectAtTask(0.0f, strip, w, 28.0f, {kTop, kTop, kBottom, kBottom}, kModeNormal);
    bar_.setPlace((width - bar_.canvasWidth()) / 2, end - 25);
    const uint32_t top = ShortcutMenuMinimum::mixed(kTop, kWhite), bottom = ShortcutMenuMinimum::mixed(kBottom, kWhite);  // 0x4a0e50
    bar_.drawRect({top, top, bottom, bottom});
    drawHintRows();
    canvas.clipRect(0, 0, 0, 0);
}

// 0x496ce0.
void EarlyMessageLog::drawHintRows() {
    if (!text_.hasText()) return;
    const int chosen = static_cast<int>(chosenLine_);
    const bool shown = chosenOnShow();
    hints_.setState(kPlayHint, shown && 0 < kNoVoice - text_.lineUser(chosen, 0) ? GuideButtons::kUsable : GuideButtons::kGrey);
    hints_.setState(kStartHint, shown && text_.lineUser(chosen, 1) != 0 ? GuideButtons::kUsable : GuideButtons::kGrey);
    const float row = static_cast<float>(pageY_ + height - kRowHeight - kMargin);
    hints_.place.y.put(row);
    hints2_.place.y.put(row);
    hints_.draw(0xff);
    hints2_.draw(0xff);
}

// 0x496ec0: behind the lines of each message that can be heard, or is somebody's, a box; the speaker's sign; the light around
// the chosen one.
void EarlyMessageLog::drawBehindLines(Text& text, int scroll, int boxHeight) {
    int light = 0xff;
    if (flashing_ != 0) {
        light = static_cast<int>(static_cast<float>(flashing_ & 4) * 0.25f * 127.0f + 128.0f);
    } else if (const double since = engine_.clock->counter() - chosenAt_; 0.0 <= since) {
        light = 0x80 - static_cast<int>(static_cast<float>(std::cos(static_cast<double>(static_cast<float>(since) * std::numbers::pi_v<float> / 30.0f))) * -127.0f);
    }

    const auto wrapped = [&](int place) {
        while (text.maxLines <= place) place -= text.maxLines;
        return place;
    };
    Parts& parts = *engine_.parts;
    const auto frame = [&](Parts::EarlyFrame which, int style, int x, int y, int w, int h, uint32_t colour) {
        parts.earlyFrame(which, style, static_cast<float>(x), static_cast<float>(y), w, h, {colour, colour, colour, colour});
    };

    bool first = true, lightDrawn = false;
    int place = wrapped(text.ringStart + scroll);
    float y = static_cast<float>(topOf(text, rawLine(place)));
    for (int number = scroll; y < static_cast<float>(text.y + boxHeight); ++number, first = false) {
        if (number == text.lineCount) return;
        place = wrapped(text.ringStart + number);
        const TextLine& line = rawLine(place);
        int start = place;
        while (0 < start && !rawLine(start).rubyFull) --start;

        int tall = -text.lineSpacing, left = 0;
        bool sounds = false, chosen = false;
        for (int k = start;;) {
            const TextLine& l = rawLine(k);
            tall += text.lineHeight(l) + text.lineSpacing;
            if (const TextGlyph* glyphs = text.glyphs(l); glyphs && l.placed) {
                left = std::min<int>(left, glyphs[0].x);
                sounds = sounds || static_cast<float>(k) == playingLine_;
                chosen = chosen || static_cast<float>(k) == chosenLine_;
            }
            ++k;
            if (k - text.ringStart >= text.lineCount || rawLine(k).rubyFull) break;
        }

        int boxY = static_cast<int>(y);
        const int top = topOf(text, rawLine(start)) + 1;
        if (line.user[0] <= kNoVoice) {
            if (first || line.rubyFull) {
                boxY = top;
                const bool voiced = line.user[0] < kNoVoice;
                if (voiced) {
                    int markY = top;
                    // Small letters over the first line: the sign stands lower.
                    const TextLine& head = rawLine(start);
                    if (head.rubyFull && !text.nameBeside)
                        if (const TextGlyph* glyphs = text.glyphs(head))
                            for (int g = 0; g < head.glyphs; ++g)
                                if (glyphs[g].ruby != 0) {
                                    markY = top + 14;
                                    break;
                                }
                    Image& sign = speaker_[sounds ? 1 : 0];
                    sign.setPlace(text.x, markY);
                    if (sounds) sign.draw(0xff);
                    else sign.drawPlain(0xff);
                }
                // 0x523790
                const auto box = [&](int style, uint32_t colour) {
                    frame(Parts::EarlyFrame::Round8, style, text.x - 4, top - 3, text.width + 6, tall, colour);
                };
                box(4, 0x28000000);
                box(1, (voiced ? 0x78000000 : 0x46000000) | 0xaf8478);
                if (voiced && sounds) box(1, 0xffaf8478);
            }
        } else {
            boxY = top;
        }

        if (chosen && !lightDrawn) {
            if (!hasFocus()) light = 0xff;
            // 0x523830
            const uint32_t colour = static_cast<uint32_t>(std::min(light, 0xff)) << 24 | 0xffffff;
            for (int i = 0; i < 2; ++i)
                frame(Parts::EarlyFrame::Cursor, 0, text.x + 2 + left - i, boxY - 2 - i, text.width - 4 - left + i * 2, tall + 2 + i * 2, colour);
            lightDrawn = true;
        }
        y += static_cast<float>(text.lineHeight(line) + text.lineSpacing);
    }
}

}  // namespace nyan::luca
