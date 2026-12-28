// The message window's pictures as LITBUS_WIN32.exe has them, 0x546930 to 0x547d30. Addresses without a name are that exe's.
// tasks/early_message_look.hpp.

#include "nyan/luca/tasks/early_message_look.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kWindowLayer = 9;  // of the scenario: the window goes along with it
constexpr int kPlates = 0xfa5b;  // three pictures of the exe's own: no name, a short one, a long one
constexpr int kSignSheet = 0xfa21, kSkipArrows = 0xfa22, kRewindArrows = 0xfa23;
constexpr int kEdge = 12;        // so much of the face's right edge fades away

constexpr int32_t kVarPlates = 6071;       // the windows' set; 10 = as it is
constexpr int32_t kVarPageIndent = 28001;
constexpr int32_t kVarLineSpacing = 28008;  // and 28009 for English

// 0x462880.
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

}  // namespace

namespace early_window {

int squeezedSpacing(int spacing, int textHeight, int box, int lines) {
    if (textHeight <= box || lines == 0) return spacing;
    return std::max(spacing - (lines + (textHeight - box)) / lines, 1);
}

int plateFor(int nameWidth) { return nameWidth == 0 ? 0 : nameWidth < 0xbb ? 1 : 2; }

int readingTime(int wait, int perLetter, int letters) {
    int time = wait * 30;
    if (perLetter != 0) time += letters * perLetter * 12 / 16;
    return std::max(time, 2);
}

// (0x754290 is sinf.)
int fadingTextAlpha(int alpha) {
    constexpr float kPi = 3.14159274f;
    const float first = std::fabs(std::sin(static_cast<float>(0xff - alpha) * kPi / 510.0f));
    const float second = std::fabs(std::sin((1.0f - (1.0f - first)) * kPi * 0.5f));
    return static_cast<int>((1.0f - second) * 255.0f);
}

float swipeStepMs(float way) { return 700.0f - std::fabs(std::sin(way * 3.14159274f * 0.5f)) * 700.0f; }

}  // namespace early_window

EarlyMessageLook::EarlyMessageLook(MessageWin& window, Engine& engine)
    : MessageLook(window, engine),
      plates_{Image(engine), Image(engine), Image(engine)},
      face_(engine),
      waiting_(engine),
      atText_(engine),
      endLower_(engine),
      endUpper_(engine),
      skipArrows_(engine),
      rewindArrows_(engine),
      userLetters_(engine),
      emoji_(engine),
      arrows_(engine) {
    sinceMade_.restart(engine.clock->time().milliseconds());
}

int EarlyMessageLook::windowTop() const { return engine_.height - rules_.windowUp; }

void EarlyMessageLook::lieInLayer(Image& image) {
    image.layers = &engine_.screen().layer(0);
    image.layerIndex = kWindowLayer;
    image.layerCount = 0x20;
}

void EarlyMessageLook::make() {
    for (size_t i = 0; i < plates_.size(); ++i) plates_[i].open(kPlates + static_cast<int>(i));
    win_.window.refer(plates_[1]);
    plate_ = 1;
    plateSet_ = 0;
    waiting_.open(kSignSheet);
    waiting_.setCells(0x20, 0x20, 0, 7, 0x28);
    windowY = windowTop();
    skipArrows_.open(kSkipArrows, true);
    rewindArrows_.open(kRewindArrows, true);
    skipArrows_.textures[0].setWrap(true);
    rewindArrows_.textures[0].setWrap(true);

    // The three signs that the game's own files have, by their names; two of them swing for ever: from side to side, and up and down.
    const auto open = [&](Image& image, std::string_view name) {
        const std::optional<int> id = engine_.files->find(FileKind::Images, name);
        if (id) image.open(*id);
    };
    open(atText_, "PARTS/SS_KCUR10");
    open(endLower_, "PARTS/SS_KCUR11A");
    open(endUpper_, "PARTS/SS_KCUR11B");
    atText_.shake[0].setQuake(engine_.motionRules, 0, 15, 8.0f, 2, 0, 0, 0.0f);
    atText_.setPlace2(0, 4);
    endLower_.shake[0].setQuake(engine_.motionRules, 0, 15, 8.0f, 4, 0, 0, 0.0f);

    open(userLetters_, "PARTS/USERFONT_32");
    open(emoji_, "PARTS/II_EMOJI");
    giveIcons();
}

// 0x47cd50: the pictures that stand in a text, characters of the player's own and small faces.
void EarlyMessageLook::giveIcons() {
    const auto give = [](TextIcons& icons, Image& image, uint16_t first, int16_t width, int16_t height, bool outlined) {
        icons.loaded = image.stateNow() != -1;
        icons.picture = image.textures[0].texture();
        icons.first = first;
        icons.width = width;
        icons.height = height;
        icons.count = icons.loaded ? static_cast<int16_t>(image.canvasWidth() / width) : int16_t{0};
        icons.outlined = outlined ? 1 : 0;
        icons.coloured = 0;
    };
    for (int language = 0; language < 2; ++language) {
        give(win_.texts[language].icons[0], userLetters_, 0x2460, 0x20, 0x20, true);
        give(win_.texts[language].icons[1], emoji_, 0, 0xcc, 0xd0, false);
    }
}

void EarlyMessageLook::applyTextOptions() {
    giveIcons();  // (their size is known when the files are there)
    Script& script = engine_.script();
    const EarlyWindowRules& r = rules_;
    for (int i = 0; i < 2; ++i) {
        const size_t l = static_cast<size_t>(i);
        Text& text = win_.texts[i];
        text.emptyLineHeight = 0;
        text.baseSize = r.textSize[l];
        windowX = 0;
        if (win_.pageMode == 0) {
            text.nameBeside = r.nameInOwnLine;
            text.separateName = true;
            text.width = r.textWidth;
            text.height = text.fullHeight = (r.textSize[0] + r.lineSpacing[0]) * r.textLines;  // the first language's for both (exe)
            text.lineSpacing = r.lineSpacing[l];
            if (const int32_t own = script.variable(kVarLineSpacing + i); own != 0) text.lineSpacing = own;
            text.indent = 0;  // (nameWidth stays: exe)
            windowY = windowTop();
        } else {
            text.nameBeside = r.pageNameInOwnLine;
            text.separateName = false;
            text.lineSpacing = r.lineSpacing[l] - r.pageLessSpacing;
            text.width = r.pageWidth;
            text.height = r.pageHeight;
            text.fullHeight = 0;
            text.indent = text.nameWidth = 0;
            if (const int32_t letters = std::min(script.variable(kVarPageIndent), static_cast<int32_t>(r.mostIndent)); letters > 0) {
                text.nameWidth = text.baseSize * letters;
                text.indent = text.baseSize / 2 + text.nameWidth;
            }
            windowY = (engine_.height - text.height) / 2;
            if (text.height < text.textHeight() && text.lineSpacing < 1) text.lineSpacing = 1;
        }
        text.setShadow(0, 0, 0);
    }
    win_.texts[0].maxTakenBack = 0;
    win_.texts[1].maxTakenBack = r.textSize[1] * r.wordLetters;
    win_.texts[1].nameInBrackets = false;

    const float top = static_cast<float>(windowTop()), w = static_cast<float>(engine_.width);
    win_.areaBoxes[0] = {0.0f, 0.0f, w, top};
    win_.areaBoxes[1] = {0.0f, top, w, static_cast<float>(engine_.height) - top};
    win_.window.followsSkipping = true;

    const int32_t set = script.variable(kVarPlates);
    if (set != 10 && set != plateSet_) {
        // (The exe opens them each time; the same picture again changes nothing.)
        for (size_t i = 0; i < plates_.size(); ++i) plates_[i].open(kPlates + set * 3 + static_cast<int>(i));
        win_.window.follow(plates_[static_cast<size_t>(plate_)]);
        plateSet_ = set;
    }
}

int EarlyMessageLook::textX() {
    if (win_.pageMode != 0) return (engine_.width - win_.texts[static_cast<int>(engine_.language)].width) / 2 + windowX;
    return static_cast<int>(engine_.screen().layer(kWindowLayer).shake[0].x + 0.0f + rules_.textX + static_cast<float>(windowX));
}

int EarlyMessageLook::textY() {
    if (win_.pageMode != 0) return windowY;
    return static_cast<int>(engine_.screen().layer(kWindowLayer).shake[0].y + 0.0f + rules_.textY + static_cast<float>(windowY));
}

int EarlyMessageLook::windowAlpha() {
    ImageRef& window = win_.window;
    window.alpha.look(engine_.motion, engine_.motionRules);  // 0x433a50
    return onShow(window) ? window.alpha.value() : 0;
}

int EarlyMessageLook::drawWindow(int x, int y) {
    Script& script = engine_.script();
    ImageRef& window = win_.window;
    const TextLine& name = win_.names[static_cast<size_t>(engine_.language)];
    const int plate = early_window::plateFor(name.width);
    // While a state is put back the name is not known yet: the plate stays.
    if (!(plate == 0 && (script.restoringOrLoaded() || plate_ == 0))) {
        window.follow(plates_[static_cast<size_t>(plate)]);
        plate_ = plate;
    }
    if (win_.pageMode == 0) {
        const Layer& layer = engine_.screen().layer(kWindowLayer);
        window.setPlace(static_cast<int>(static_cast<float>(x + windowX) + layer.shake[0].x + 0.0f),
                        static_cast<int>(static_cast<float>(y + windowY) + layer.shake[0].y + 0.0f));
        const int alpha = windowAlpha();
        window.color.fill(static_cast<uint32_t>(std::min(engine_.options->windowTransparency, 0xff)) << 24 | 0xffffff);
        window.draw(0xff);
        return alpha;
    }
    // The text covers the screen: the window only goes on, below it.
    window.setPlace(0, engine_.height);
    window.draw(0xff);
    const int alpha = windowAlpha();
    if (win_.pageMode == 1) {
        const int black = std::min(alpha * 0x80 / 0xff, 0xff);
        engine_.canvas->fillRectAtTask(0, 0, engine_.width, engine_.height, static_cast<uint32_t>(black) << 24, kModeNormal);
    }
    return alpha;
}

// A band of arrows across the window that runs as fast as the finger is far.
bool EarlyMessageLook::drawSwipeSign() {
    Script& script = engine_.script();
    const Options& options = *engine_.options;
    const float amount = std::clamp(engine_.input->pointers.swipeAmount(), -1.0f, 1.0f);
    const double now = std::trunc(sinceMade_.elapsed(engine_.clock->time().milliseconds()) / 16.675);
    const double before = arrowsDrawnAt_;
    arrowsDrawnAt_ = now;
    win_.swipeSignDrawn = false;
    if (script.marks.swipe == 0) return false;
    if (engine_.systemMenu().startedWithParents() || engine_.messageLog().startedWithParents()) return false;
    if (engine_.selectWin().startedWithParents() && !engine_.selectWin().notChoosing()) return false;
    if (engine_.tasks->anyTask(TaskRule::NoSkipping) || script.marks.filmRuns) return false;
    arrowsBy_ += static_cast<float>(static_cast<int>(before - now)) * amount * 18.0f;

    if (options.dragReversed != 0 && options.dragReversed != 1) return false;
    const float forward = options.dragReversed == 0 ? amount : -amount;
    const bool skips = forward >= 0.0f && (options.skipAll == 1 || (options.skipAll == 0 && script.lineRead()));
    if (!skips && !(forward < 0.0f && script.history.count > 0)) return false;

    arrows_.refer(forward < 0.0f || amount == 0.0f ? rewindArrows_ : skipArrows_);
    arrows_.setPlace(windowX + 0x96, windowTop() + 0x2a);
    const float width = static_cast<float>(arrows_.canvasWidth());
    arrows_.setSource(0.0f, 0.0f, width, static_cast<float>(arrows_.canvasHeight()));
    arrows_.sourceX = static_cast<float>(std::fmod(static_cast<double>(arrowsBy_), static_cast<double>(width)));
    const auto next = [&] { arrows_.place[0].x.put(width + arrows_.place[0].x.held); };
    constexpr uint32_t kClear = 0x00ffffff, kFull = 0xb4ffffff;
    arrows_.drawRect({kClear, kFull, kClear, kFull});
    next();
    arrows_.drawPlain(0xb4);
    next();
    arrows_.drawPlain(0xb4);
    next();
    arrows_.drawRect({kFull, kClear, kFull, kClear});
    win_.swipeSignDrawn = true;
    return true;
}

void EarlyMessageLook::readySign() {
    win_.signSince = engine_.clock->counter();
    // (A fifth sign, +0x28358, is made ready and never drawn.)
    const int frames = engine_.script().mayShorten() ? 0 : 15;
    waiting_.show(frames);
    waiting_.setCells(0x20, 0x20, 0, 7, 0x28);  // from its first cell again
    atText_.show(frames);
    endLower_.show(frames);
    endUpper_.show(frames);
}

void EarlyMessageLook::drawSign(int alpha, bool ends) {
    const int language = static_cast<int>(engine_.language);
    const size_t l = static_cast<size_t>(language);
    Text& text = win_.texts[language];
    if (win_.pageMode == 0) {
        const Shake& shake = engine_.screen().layer(kWindowLayer).shake[0];
        const int x = static_cast<int>(shake.x + 0.0f + rules_.textX + static_cast<float>(windowX));
        const int y = static_cast<int>(shake.y + 0.0f + rules_.textY + static_cast<float>(windowY));
        waiting_.setPlace(text.width - 15 + x, y + (rules_.textSize[l] + 1 + rules_.lineSpacing[l]) * 2);
        waiting_.draw(alpha);
        return;
    }
    if (!ends) {
        for (int line = text.lineCount - 1; line >= 0; --line) {
            const TextLine& at = text.ring()[static_cast<size_t>(line)];
            if (at.width == 0) continue;
            const int top = static_cast<int>(static_cast<float>(static_cast<int>(at.top) + at.y));
            atText_.setPlace(text.lineEnd(line) + 2, top - (language == 0 ? 3 : 5));
            break;
        }
        atText_.draw(alpha);
        return;
    }
    const int x = textX() + text.width - 8, y = engine_.height - static_cast<int>(waiting_.height) - 0x18;
    endLower_.setPlace(x, y);
    endLower_.draw(alpha);
    endUpper_.setPlace(x, y);
    endUpper_.draw(alpha);
}

// ---- the face -------------------------------------------------------------------------------------------------------

bool EarlyMessageLook::faceOnShow() const { return onShow(face_); }

void EarlyMessageLook::showFace(int picture, int alpha, int flip) {
    face_.alpha.look(engine_.motion, engine_.motionRules);
    const bool going = face_.alpha.keep == 0 && face_.alpha.state == Fader<int>::Falling;  // 0x45fe20
    // (Which picture it is told by the one the message asks for, +0x1fd60, also when the script gives it: exe.)
    if (onShow(face_) && win_.messageFace == face_.picture && !going) return;
    face_.open(picture);  // 0x547760
    lieInLayer(face_);
    face_.flip = static_cast<uint8_t>(flip);
    face_.setPlace(0, windowTop());
    face_.show(0);
    face_.color.fill(0xffffffff);
    if (alpha >= 0) face_.setAlpha(alpha);
}

void EarlyMessageLook::faceAway() {
    face_.drop();
    face_.visible = false;
}

void EarlyMessageLook::fadeFace(int frames) {
    if (frames < 0) faceAway();
    else face_.fadeOut(frames);
}

void EarlyMessageLook::drawFace(int alpha, int textX) {
    if (face_.stateNow() == -1) return;
    Canvas& canvas = *engine_.canvas;
    canvas.clipRect(0, 0, textX - 4, engine_.height);
    const float u = face_.sourceX, v = face_.sourceY, w = face_.width, sourceW = face_.sourceWidth;
    face_.width = w - kEdge;
    face_.sourceWidth = sourceW - kEdge;
    face_.draw(alpha);
    face_.sourceX = w - kEdge;
    face_.width = face_.sourceWidth = kEdge;
    face_.setPlace2(static_cast<int>(w - kEdge), 0);
    face_.alpha.look(engine_.motion, engine_.motionRules);
    const uint32_t strong = static_cast<uint32_t>(std::min(face_.alpha.value() * alpha / 0xff, 0xff)) << 24 | 0xffffff;
    if (onShow(face_)) face_.drawRect({strong, 0x00ffffff, strong, 0x00ffffff});
    face_.setPlace2(0, 0);
    face_.sourceX = u, face_.sourceY = v, face_.width = w, face_.sourceWidth = sourceW;
    canvas.clipRect(0, 0, 0, 0);
}

void EarlyMessageLook::drawName(int textX, int textY, int alpha) {
    const int language = static_cast<int>(engine_.language);
    const size_t l = static_cast<size_t>(language);
    TextLine& name = win_.names[l];
    if (name.width == 0) return;
    if (language == 1) textY -= 3;
    name.x = static_cast<int16_t>(textX);
    name.top = static_cast<float>(textY - rules_.lineSpacing[l] - rules_.textSize[l] - 5);
    if (!name.placed || name.glyphs == 0 || alpha == 0) return;
    win_.texts[language].drawLine(name, alpha, false);
    engine_.canvas->flushGlyphs();
}

void EarlyMessageLook::stopMotions() {
    for (Shake& shake : face_.shake) {
        if (face_.asked.updating && shake.state == Shake::Endless) shake.dying = true;
        else shake.reset();
    }
}

std::unique_ptr<MessageLook> earlyMessageLook(MessageWin& window, Engine& engine) {
    return std::make_unique<EarlyMessageLook>(window, engine);
}

}  // namespace nyan::luca
