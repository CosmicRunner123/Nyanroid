// What the message windows of three exes have in common: message_look_common.hpp.

#include "message_look_common.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr EngineVar kVarLineSpacing{30015};  // and the two behind it: by language; 0 = the style's
constexpr EngineVar kVarPageIndents{30004};  // the same: how many letters text over the screen is moved in; without one, the first's
constexpr EngineVar kVarCentred{26023};

}  // namespace

bool sameWord(std::u16string_view shown, std::string_view word) {
    // The exe's names are UTF-8, some of them Japanese and Chinese.
    const std::u16string other = utf8ToUtf16(word);
    const auto low = [](char16_t c) { return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 0x20) : c; };
    return std::equal(shown.begin(), shown.end(), other.begin(), other.end(), [&](char16_t a, char16_t b) { return low(a) == low(b); });
}

LookRules lookRulesFor(LucaGame game) {
    LookRules r;
    switch (game) {
    case LucaGame::Harmonia:  // 0x140339c70, 0x14033b1b0
        r.rubyOverhang = 70;
        r.arrowsCentred = true;
        r.arrowsByLanguage = true;
        r.arrowsDown = {0x98, 0x98, 0x98};
        r.pageRightLetters = 4.5;
        break;
    case LucaGame::SnowGlobe:  // 0x140363640, 0x140364860
        r.rubyOverhang = 70;
        r.marksRestored = true;
        r.arrowsX = 0xaa;
        r.arrowsDown = {0x13, 0xf, 0xf, 0x13, 0x13};
        r.pageSizes = true;
        break;
    case LucaGame::Kanon:
        r.arrowsDown = {0x31, 0x31, 0x31};
        r.plates = 4;
        r.signTurns = true;
        r.beside = 166;
        break;
    case LucaGame::Air:
        r.rubyOverhang = 70;
        r.marksRestored = true;
        r.arrowsDown = {0x10, 0x10, 0x10};
        r.plates = 5;
        break;
    case LucaGame::Lunaria:
        r.rubyOverhang = 70;
        r.marksRestored = true;
        r.arrowsX = 0x16c;
        r.arrowsByLanguage = true;
        r.arrowsDown = {99, 0x68, 99};
        break;
    case LucaGame::KousaiToshi:  // 0x1403a9990; its applyTextOptions() is one of its own
        r.arrowsX = 0xf2;
        r.arrowsByLanguage = true;
        r.arrowsDown = {0x75, 0x7a, 0x75};
        break;
    case LucaGame::Cartagra:  // its applyTextOptions() is one of its own; only the arrows are shared
        r.arrowsX = 0xef;
        r.arrowsY = 0x356;
        break;
    case LucaGame::SummerPocketsRB:  // guess: Kanon.exe's on a larger screen; not checked in SummerPocketsRB.exe
        r.arrowsX = 0xf0;
        r.arrowsDown = {0x49, 0x49, 0x49};
        r.plates = 5;  // Data: as many pictures
        r.beside = 249;
        break;
    case LucaGame::Loopers:  // guess: as LUNARiA.exe; not checked in LOOPERS.exe
        r.rubyOverhang = 70;
        r.marksRestored = true;
        r.arrowsX = 0x16c;
        r.arrowsByLanguage = true;
        r.arrowsDown = {99, 0x68, 99};
        break;
    case LucaGame::LittleBusters:  // not asked: its window has EarlyMessageLook
    case LucaGame::Unknown: break;
    }
    return r;
}

CommonMessageLook::CommonMessageLook(MessageWin& window, Engine& engine)
    : MessageLook(window, engine),
      rules_(lookRulesFor(engine.game)),
      turning_(engine),
      atText_(engine),
      skipArrows_(engine),
      rewindArrows_(engine),
      arrows_(engine) {
    sinceMade_.restart(engine.clock->time().milliseconds());
}

size_t CommonMessageLook::language() const { return static_cast<size_t>(engine_.language); }

bool CommonMessageLook::commandsRunThrough() { return engine_.script().maySkipCommands() || engine_.script().marks.swipe != 0; }

size_t CommonMessageLook::tableLanguage() const { return language() < static_cast<size_t>(languageCount(engine_.game)) ? language() : 0; }

void CommonMessageLook::openArrows(int skip, int rewind) {
    skipArrows_.open(skip, true);
    rewindArrows_.open(rewind, true);
    skipArrows_.textures[0].setWrap(true);  // Kanon.exe +0x17a4
    rewindArrows_.textures[0].setWrap(true);
}

void CommonMessageLook::lieInLayer(Image& image) {
    image.layers = &engine_.screen().layer(0);
    image.layerIndex = kWindowLayer;
    if (image.stateNow() == -1) image.homeLayer = kWindowLayer;
    image.layerCount = 0;
}

void CommonMessageLook::turnAboutMiddle(Image& sign, int lower) {
    const int x = static_cast<int>(sign.width) / 2, y = static_cast<int>(sign.height) / 2 + lower;
    sign.setCentre(static_cast<float>(x), static_cast<float>(y));
    sign.setPlace2(x, y);
}

// Kanon.exe 0x140032170.
bool CommonMessageLook::windowOnShow() {
    const ImageRef& window = win_.window;
    return window.stateNow() != -1 && window.visible && (window.alpha.state != Fader<int>::Rising || window.alpha.delay == 0.0f);
}

int CommonMessageLook::windowAlpha() {
    ImageRef& window = win_.window;
    window.alpha.look(engine_.motion, engine_.motionRules);  // Kanon.exe 0x140023620
    return windowOnShow() ? window.alpha.value() : 0;
}

// Kanon.exe 0x140351f80, LUNARiA.exe 0x14034f1e0, AIR.exe 0x1403502a0.
void CommonMessageLook::applyTextOptions() {
    Script& script = engine_.script();
    const Style& style = *engine_.style;
    Text& first = win_.texts[0];
    for (int i = 0; i < languageCount(engine_.game); ++i) {
        const size_t l = static_cast<size_t>(i);
        Text& text = win_.texts[i];
        text.emptyLineHeight = 0;
        text.baseSize = style.textSize[l];
        text.baseSpacing = style.letterSpacing[l];
        text.rubySize = style.rubySize;
        text.rubyPitch = style.rubyPitch;
        text.rubyOverhang = win_.pageMode == 0 ? (style.rubySize * rules_.rubyOverhang) / 100 : style.rubySize;
        text.rubyHeight = style.rubyHeight;
        text.afterMark = static_cast<int8_t>(style.afterMark);
        if (win_.pageMode == 0) {
            text.nameBeside = style.nameInOwnLine;
            text.separateName = true;
            text.width = style.textWidth[l];
            text.height = text.fullHeight = (style.lineSpacing[l] + style.textSize[l]) * style.textLines[l];
            text.lineSpacing = style.lineSpacing[l];
            if (const int32_t own = script.variable(kVarLineSpacing + i); own != 0) text.lineSpacing = own;
            text.indent = text.nameWidth = 0;
            text.setShadow(0, 0, 0);
            text.centred = script.variable(kVarCentred) != 0;
            if (rules_.pageRightLetters != 0) text.rightWidth = text.width;
            continue;
        }
        text.nameBeside = style.pageNameInOwnLine;
        text.separateName = false;
        if (rules_.pageSizes) text.baseSize = style.pageTextSize[l], text.baseSpacing = style.pageLetterSpacing[l];
        text.lineSpacing = style.pageLineSpacing[l];
        text.height = text.fullHeight = style.pageTextHeight[l];
        text.indent = text.nameWidth = rules_.pageSizes ? style.value434[l] : first.baseSpacing + first.baseSize;  // the first language's for all (exe)
        text.width = style.pageTextWidth[l];
        if (rules_.pageRightLetters != 0) text.rightWidth = static_cast<int>(text.width - (text.baseSize + text.baseSpacing) * rules_.pageRightLetters);
        if (const int32_t own = script.variable(kVarPageIndents + i); own != 0) {
            if (own > 0) text.indent = text.nameWidth = (text.baseSize + text.baseSpacing) * own;
        } else if (const int32_t all = script.variable(kVarPageIndents); all > 0) {
            text.indent = text.nameWidth = (first.baseSpacing + first.baseSize) * all;
        }
        text.fullHeight = text.height;
        if (text.height < text.textHeight() && text.lineSpacing < 1) text.lineSpacing = 1;
        if (win_.pageMode == 4) text.width = (win_.width - (textX() + text.indent)) - textX();
    }
    first.maxTakenBack = 0;
    win_.texts[1].maxTakenBack = style.textSize[1] * 12;
    win_.texts[1].wrappedAlign = 0;

    const float top = static_cast<float>(style.windowTop[tableLanguage()]);
    win_.areaBoxes[0] = {0.0f, 0.0f, static_cast<float>(win_.width), top};
    for (size_t i : {size_t{1}, size_t{2}}) win_.areaBoxes[i].y = top, win_.areaBoxes[i].height = static_cast<float>(win_.height) - top;
    win_.window.followsSkipping = true;
    lineRead_ = script.lineRead();
    if (rules_.marksRestored && script.context().shown.index < 2) win_.pageRestored = script.restoringOrLoaded();
}

// In 0x140352e90: the swipe does something here.
bool CommonMessageLook::swipeShows(float amount) {
    Script& script = engine_.script();
    const int reversed = engine_.options->dragReversed;
    if (reversed != 0 && reversed != 1) return false;
    if (reversed == 0 ? amount >= 0.0f : amount <= 0.0f)
        return engine_.options->skipAll == 1 || (engine_.options->skipAll == 0 && script.lineRead());
    if (script.history.count < 1) return false;
    // (The other way round the exe also takes a swipe that runs, which one always does here.)
    return script.hasFocus() || win_.ranDuring[1] || reversed == 1;
}

// Kanon.exe 0x140352e90, LUNARiA.exe 0x140350690, AIR.exe 0x140352630, CARTAGRA.exe 0x1403bec80 (which also asks for the bit 0x10 of two marks
// of its Pointers, 0x1417b1e78 and 0x1417b1e7c, that nothing ever sets): a band of arrows across the window, soft at both ends, that runs as fast as the finger is far.
bool CommonMessageLook::drawSwipeSign() {
    Script& script = engine_.script();
    const float amount = engine_.input->pointers.swipeAmount();
    const double now = sinceMade_.elapsed(engine_.clock->time().milliseconds()) / 16.675;
    const double before = arrowsDrawnAt_;
    arrowsDrawnAt_ = std::trunc(sinceMade_.elapsed(engine_.clock->time().milliseconds()) / 16.675);
    win_.swipeSignDrawn = false;
    if (script.marks.swipe == 0) return false;
    if (engine_.systemMenu().startedWithParents() || engine_.messageLog().startedWithParents()) return false;
    if (engine_.selectWin().startedWithParents() && !engine_.selectWin().notChoosing()) return false;
    if (engine_.tasks->anyTask(TaskRule::NoSkipping) || script.marks.filmRuns) return false;
    arrowsBy_ = (static_cast<float>(static_cast<int>(before - now)) * amount * 18.0f * static_cast<float>(win_.width)) / 1280.0f + arrowsBy_;
    if (!swipeShows(amount)) return false;

    const bool rewinds = (engine_.options->dragReversed == 0 ? amount < 0.0f : amount > 0.0f) || amount == 0.0f;
    arrows_.refer(rewinds ? rewindArrows_ : skipArrows_);
    const size_t l = rules_.arrowsByLanguage ? tableLanguage() : 0;
    const int across = rules_.arrowsCentred ? (win_.width - arrows_.canvasWidth() * 4) / 2 : rules_.arrowsX;
    arrows_.setPlace(across, rules_.arrowsY >= 0 ? rules_.arrowsY : engine_.style->windowTop[l] + rules_.arrowsDown[tableLanguage()]);
    const float width = static_cast<float>(arrows_.canvasWidth());
    arrows_.setSource(0.0f, 0.0f, width, static_cast<float>(arrows_.canvasHeight()));
    arrows_.sourceX = static_cast<float>(std::fmod(static_cast<double>(arrowsBy_), static_cast<double>(arrows_.canvasWidth())));
    const auto next = [&] { arrows_.place[0].x.put(static_cast<float>(arrows_.canvasWidth()) + arrows_.place[0].x.held); };
    constexpr uint32_t kClear = 0x00ffffff, kFull = 0xc8ffffff;
    arrows_.drawRect({kClear, kFull, kClear, kFull});
    next();
    arrows_.drawPlain(200);
    next();
    arrows_.drawPlain(200);
    next();
    arrows_.drawRect({kFull, kClear, kFull, kClear});
    win_.swipeSignDrawn = true;
    return true;
}

// The three below are pieces of Kanon.exe 0x140353620, LUNARiA.exe 0x140350e80, AIR.exe 0x140352df0.
bool CommonMessageLook::signsMayShow() {
    win_.pageScroll.look(engine_.motion, engine_.motionRules);
    return !win_.pageScroll.busy();
}

void CommonMessageLook::putAtLine(const Text& text, int below, int less, int lower) {
    for (int line = below - 1; line >= 0; --line) {
        const TextLine& at = text.ring()[static_cast<size_t>(line)];
        if (at.forcedWidth == 0 && at.width == 0) continue;
        const int top = static_cast<int>(static_cast<float>(static_cast<int>(at.top) + at.y));
        const int end = text.lineEnd(line);
        if (win_.width < end + text.baseSize) atText_.setPlace(text.x, top + text.lineSpacing + text.baseSize + lower);
        else atText_.setPlace(end - less, top + lower);
        return;
    }
}

void CommonMessageLook::drawWaiting(int alpha) {
    atText_.draw(alpha);
    const double turns = ((engine_.clock->counter() - win_.signSince + 45.0) * 3.1415927410125732) / 60.0;
    const float wave = std::cos(static_cast<float>(turns));  // 0x140441900
    atText_.draw(static_cast<int>((wave * 127.0f * static_cast<float>(alpha)) / 255.0f + 128.0f));
}

bool CommonMessageLook::drawMoreBelow(const Text& text, int alpha) {
    if (text.lineCount <= 4) return false;
    if (text.lineWidth(win_.firstLine + 3) < text.width - 0x10 && !win_.reveals[0].waiting()) return false;
    if (win_.firstLine >= text.lineCount - win_.linesPerPage[tableLanguage()]) return false;
    const int y = textY() + (text.height - text.lineSpacing);
    atText_.setPlace(textX() - 0x11 + text.width, y - 0x21);
    atText_.draw(alpha);
    return true;
}

}  // namespace nyan::luca
