#include "nyan/luca/tasks/language_indicator.hpp"

#include <algorithm>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kSlideFrames = 12;
constexpr int kBoxPicture = 63628;  // KOUSAI_TOSHI.exe 0x140348e60

uint32_t withAlpha(int alpha, uint32_t colour) { return static_cast<uint32_t>(std::min(alpha, 0xff)) << 24 | colour; }
}  // namespace

LanguageIndicatorRules languageIndicatorRulesFor(LucaGame game) {
    LanguageIndicatorRules rules;  // Kanon.exe 0x1402fdb20, AIR.exe 0x1402fcc50; `stays`: Kanon.exe 0x1404a55d0, CARTAGRA.exe 0x1405182a0, LUNARiA.exe 0x1404a2900
    switch (game) {
        case LucaGame::Harmonia:  // 0x1402e0620, 0x1402e0ae0
            rules.boxWidth = 240;
            rules.boxHeight = 54.0f;
            rules.colours = {0x965a0f, 0x824600};
            rules.paint = LanguageIndicatorRules::Paint::Rows;
            rules.outline = 0x643200;
            rules.textSize = 40;
            rules.textDown = 7.0f;
            rules.radius = 16;
            rules.down = 8.0f;
            break;
        case LucaGame::SnowGlobe:  // 0x140305a60, 0x140305f30
            rules.colours = {0xac6628, 0xac6628};
            rules.paint = LanguageIndicatorRules::Paint::One;
            rules.outline = 0xff8935;
            rules.textLower = {0, 0, 0, 0, 1};
            break;
        case LucaGame::KousaiToshi:  // 0x140348f90, 0x140349430
            rules.boxWidth = 213;
            rules.paint = LanguageIndicatorRules::Paint::Picture;
            rules.outline = 0xc49a00;
            rules.textSize = 37;
            rules.textDown = 7.0f;
            rules.textLower = {0, -3, 0, 0, 0};
            break;
        case LucaGame::Cartagra:  // 0x14035f250, 0x14035f6f0
        case LucaGame::SummerPocketsRB:  // guess: made for 1920 pixels, too; not checked in SummerPocketsRB.exe
            rules.boxWidth = 213;
            rules.boxHeight = 48.0f;
            rules.colours = {0x502314, 0x692d1e};
            rules.paint = LanguageIndicatorRules::Paint::Rows;
            rules.outline = 0x502314;
            rules.textSize = 37;
            rules.textDown = 6.0f;  // 5.0f and 1.0f, added one after the other
            break;
        case LucaGame::Lunaria:  // 0x1402f66b0, 0x1402f6b40
            rules.boxWidth = 213;
            rules.boxHeight = 48.0f;
            rules.colours = {0xd7462d, 0xd7462d};
            rules.paint = LanguageIndicatorRules::Paint::One;
            rules.outline = 0;
            rules.textSize = 37;
            rules.textDown = 5.0f;
            break;
        case LucaGame::LittleBusters:  // 0x525340, 0x525560
            rules.boxWidth = 136;
            rules.boxHeight = 9.0f;
            rules.colours = {0xac6628, 0xac6628};
            rules.paint = LanguageIndicatorRules::Paint::Early;
            rules.outline = 0xff8935;
            rules.textSize = 18;
            rules.textDown = 1.0f;
            rules.slideRoom = 120;
            rules.outlineReach = 1;
            rules.stays = 60.0;
            rules.early = true;
            break;
        default:  // LOOPERS.exe: guess, made for 1280 pixels as Kanon.exe; not checked in LOOPERS.exe
            break;
    }
    if (!rules.early) rules.slideRoom = rules.boxWidth;
    return rules;
}

// The object is made with nothing but these fields: Kanon.exe 0x14001bfa0. INIT (0x1402fd4d0, CARTAGRA.exe 0x14035f140,
// LUNARiA.exe 0x1402f6540, AIR.exe 0x1402fc620) only readies the thread that writes the settings.
LanguageIndicator::LanguageIndicator(Engine& engine)
    : Task(*engine.tasks), engine_(engine), rules_(languageIndicatorRulesFor(engine.game)), box_(engine),
      languages_(optionsRulesFor(engine.game, 0, 1).languages) {
    if (languages_.empty()) languages_ = {0, 1, 2};
}

const std::u16string& LanguageIndicator::name() {
    if (!namesRead_) {
        names_ = fixedText(*engine_.exe, FixedText::LanguageName);
        namesRead_ = true;
    }
    // Every language's own name; the exe asks for the text in the current language (0x14017d190 with -1).
    return names_[static_cast<size_t>(engine_.language)];
}

void LanguageIndicator::start() {
    if (startedWithParents()) {
        end();
        Task::start();
        phase_ = Phase::Shown;
        return;
    }
    Task::start();
}

void LanguageIndicator::init() {
    if (rules_.paint == LanguageIndicatorRules::Paint::Picture) box_.open(kBoxPicture);
}

void LanguageIndicator::onStart() { phase_ = Phase::New; }

void LanguageIndicator::main() {
    const auto look = [&](auto& fader) { fader.look(engine_.motion, engine_.motionRules); };
    const auto finish = [&](auto& fader) {
        look(fader);
        fader.finish();
    };
    const auto wait = [&](auto& fader) {
        while (look(fader), fader.busy()) Fiber::yield();
    };

    x_.put(static_cast<float>(width));
    y_.put(rules_.down != 0.0f ? rules_.down : static_cast<float>(width * 8 / 1280));
    x_.glide(static_cast<float>(width - rules_.slideRoom), kSlideFrames);
    alpha_.put(255);
    alpha_.rise(kSlideFrames, engine_.motionRules);
    if (phase_ != Phase::New) {
        finish(x_);
        finish(alpha_);
    }
    // The exe writes them in a thread of its own, and the box stays until it is done.
    engine_.app().writeSettings();
    phase_ = Phase::Shown;
    wait(alpha_);

    since_ = engine_.clock->counter();
    while (engine_.clock->counter() - since_ < rules_.stays) Fiber::yield();

    phase_ = Phase::Leaving;
    x_.glide(static_cast<float>(width), kSlideFrames);
    alpha_.fall(kSlideFrames, engine_.motionRules);
    wait(alpha_);
}

void LanguageIndicator::draw(DrawStep step) {
    if (step != DrawStep::Overlay) return;
    if (rules_.early) return drawEarly();
    if (rules_.paint == LanguageIndicatorRules::Paint::Picture) return drawPicture();
    const auto look = [&](auto& fader) { fader.look(engine_.motion, engine_.motionRules); };

    const int radius = rules_.radius != 0 ? rules_.radius : width * 16 / 1280;
    const float boxWidth = static_cast<float>(radius + rules_.boxWidth);
    look(alpha_);
    const int alpha = alpha_.value();
    Parts& parts = *engine_.parts;
    // The box is where its movement was before this frame's step, the text where it is after it (exe).
    parts.frame(radius, x_.value(), y_.value(), boxWidth, rules_.boxHeight, 4, withAlpha(alpha * 80 / 255, 0));
    const uint32_t top = withAlpha(alpha, rules_.colours[0]), bottom = withAlpha(alpha, rules_.colours[1]);
    switch (rules_.paint) {
        using Paint = LanguageIndicatorRules::Paint;
        case Paint::One: parts.frame(radius, x_.value(), y_.value(), boxWidth, rules_.boxHeight, 1, top); break;
        case Paint::Rows: parts.frame(radius, x_.value(), y_.value(), boxWidth, rules_.boxHeight, 1, top, bottom); break;
        case Paint::Early:
        case Paint::Picture: break;
        case Paint::Corners: parts.frame(radius, x_.value(), y_.value(), boxWidth, rules_.boxHeight, 1, {top, top, bottom, bottom}); break;
    }

    FontStore& fonts = *engine_.fonts;
    const TextFont* font = fonts.find(rules_.textSize);
    if (!font) return;
    const std::u16string& text = name();
    const float size = static_cast<float>(rules_.textSize);
    const int textWidth = fonts.width(*font, size, text);
    look(y_);
    const int y = static_cast<int>(y_.value() + rules_.textDown) + rules_.textLower[static_cast<size_t>(engine_.language)];
    look(x_);
    const float x = x_.value() + static_cast<float>((rules_.boxWidth - textWidth) / 2) + static_cast<float>(radius / 3);
    fonts.drawOutline(*font, x, static_cast<float>(y), StringLook::plain(size, withAlpha(alpha, rules_.outline)), text, 2);
    fonts.draw(*font, x, static_cast<float>(y), size, withAlpha(alpha, 0xffffff), text);
}

// KOUSAI_TOSHI.exe 0x140349430: a picture in the place of the box, everything on whole pixels.
void LanguageIndicator::drawPicture() {
    const auto look = [&](auto& fader) { fader.look(engine_.motion, engine_.motionRules); };
    look(x_);
    const int left = static_cast<int>(x_.value() - 1.0f);
    look(y_);
    const int top = static_cast<int>(y_.value() + 2.0f);
    look(alpha_);
    const int alpha = alpha_.value();
    box_.setPlace(left - 6, top - 14);
    box_.drawPlain(alpha);

    FontStore& fonts = *engine_.fonts;
    const TextFont* font = fonts.find(rules_.textSize);
    if (!font) return;
    const std::u16string& text = name();
    const float size = static_cast<float>(rules_.textSize);
    const float x = static_cast<float>(left + (rules_.boxWidth - fonts.width(*font, size, text)) / 2 + width * 16 / 3840);
    const float y = static_cast<float>(top + static_cast<int>(rules_.textDown) + rules_.textLower[static_cast<size_t>(engine_.language)]);
    fonts.drawOutline(*font, x, y, StringLook::plain(size, withAlpha(alpha, rules_.outline)), text, 2);
    fonts.draw(*font, x, y, size, withAlpha(alpha, 0xffffff), text);
}

// LITBUS_WIN32.exe 0x525560: everything on whole pixels.
void LanguageIndicator::drawEarly() {
    alpha_.look(engine_.motion, engine_.motionRules);
    x_.look(engine_.motion, engine_.motionRules);
    y_.look(engine_.motion, engine_.motionRules);
    const int alpha = alpha_.value();
    const float x = x_.value(), y = y_.value();
    Parts& parts = *engine_.parts;
    const auto box = [&](int style, uint32_t colour) {
        parts.earlyFrame(Parts::EarlyFrame::Round16, style, static_cast<float>(static_cast<int>(x)), static_cast<float>(static_cast<int>(y + 3.0f)),
                         rules_.boxWidth, static_cast<int>(rules_.boxHeight), {colour, colour, colour, colour});
    };
    box(4, withAlpha(alpha * 80 / 255, 0));
    box(1, withAlpha(alpha, rules_.colours[0]));

    FontStore& fonts = *engine_.fonts;
    const TextFont* font = fonts.find(rules_.textSize);
    if (!font) return;
    const std::u16string& text = name();
    const float size = static_cast<float>(rules_.textSize);
    const float textX = static_cast<float>(static_cast<int>(x + static_cast<float>((rules_.slideRoom - fonts.width(*font, size, text)) / 2)));
    const float textY = static_cast<float>(static_cast<int>(y + (engine_.language == Language::Japanese ? 1.0f : 0.0f) + rules_.textDown));
    fonts.drawOutline(*font, textX, textY, StringLook::plain(size, withAlpha(alpha, rules_.outline)), text, rules_.outlineReach);
    fonts.draw(*font, textX, textY, size, withAlpha(alpha, 0xffffff), text);
}

// LITBUS_WIN32.exe 0x432da0: the key L, both mouse buttons whatever the options say, or a second finger; to the other of its
// two languages, whatever is open.
bool LanguageIndicator::earlyNext() {
    Input& input = *engine_.input;
    if (!input.keys.codePressed(Keys::kCodeL) && !input.mouse.both.clicked() &&
        !(engine_.options->twoFingers == 1 && input.pointers.pressed(1)))
        return false;
    Options& options = *engine_.options;
    previous_ = options.language;
    options.language ^= 1;
    usePointers();
    engine_.fonts->setLanguage(options.language);
    start();
    engine_.tasks->languageChanged();
    return true;
}

void LanguageIndicator::usePointers() {
    Input& input = *engine_.input;
    Pointer& first = input.pointers[0];
    if (first.down || first.tap || first.flick.x != 0.0f || first.flick.y != 0.0f)
        first.usedFlick = first.usedTap = first.usedLongPress = true;  // not `used`: it can still be dragged
    input.pointers.use(1);
    input.mouse.left.used = input.mouse.both.used = true;
}

bool LanguageIndicator::asked() {
    const Input& input = *engine_.input;
    if (input.keys.isPressed(Action::Language)) return true;
    if (engine_.options->bothButtons == 1 && input.mouse.both.clicked()) return true;
    return engine_.options->twoFingers == 1 && input.pointers.pressed(1);
}

// The developers' ways are left out: with Shift held the key cycles through the views of Kanon.exe 0x140521828
// (CARTAGRA.exe 0x14059f4c8), and a switch of CARTAGRA.exe (0x1405c1de8), which `byTask` belongs to, has the key go through
// all three languages. On a Steam Deck Kanon.exe, LUNARiA.exe and AIR.exe offer every language, whatever the options say.
bool LanguageIndicator::nextLanguage(bool /*byTask*/) {
    if (asked_ == engine_.clock->counter()) return false;
    asked_ = engine_.clock->counter();
    if (rules_.early) return earlyNext();

    Script& script = engine_.script();
    if (script.startedWithParents() && script.hasFocus() && script.variable(kVarMovieNext) != 0) return false;
    if (engine_.movie().playerOpen()) return false;
    if (notDuring && notDuring->startedWithParents()) return false;
    if (!asked()) return false;
    if (engine_.tasks->anyTask(TaskRule::NoLanguageChange)) return false;

    Options& options = *engine_.options;
    const int count = static_cast<int>(languages_.size());
    int place = 0;
    while (!options.languageShown[static_cast<size_t>(place)])
        if (++place >= count) return false;

    const int before = options.language;
    previous_ = before;
    // CARTAGRA.exe counts among those the game offers, the others the languages themselves, which are all there.
    const bool byPlace = count < 3;
    place = byPlace ? options.languageIndex : options.language;
    do {
        if (++place >= count) place = 0;
    } while (!options.languageShown[static_cast<size_t>(place)]);
    if (byPlace) options.languageIndex = place;
    options.language = languages_[static_cast<size_t>(place)];
    if (options.language == before) return false;

    Input& input = *engine_.input;
    usePointers();
    input.keys.use(input.keys.held & bit(Key::L));
    input.keys.useCode(Keys::kCodeL);  // 0x141074144 held: 0x141074244 = 1, so that L doesn't load the quick save besides

    engine_.fonts->setLanguage(options.language);
    start();
    engine_.tasks->languageChanged();
    return true;
}

}  // namespace nyan::luca
