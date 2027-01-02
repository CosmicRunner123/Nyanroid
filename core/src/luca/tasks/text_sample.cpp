#include "nyan/luca/tasks/text_sample.hpp"

#include <algorithm>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/dialog.hpp"

namespace nyan::luca {

TextSampleRules textSampleRulesFor(LucaGame game) {
    TextSampleRules rules;
    switch (game) {
        case LucaGame::KousaiToshi:  // KOUSAI_TOSHI.exe 0x140355c10, 0x140081880
            rules.insetX = 22;
            rules.insetY = 23;
            rules.radius = 6;
            rules.windowInset = true;
            rules.ownCorners = true;
            rules.textDown = 1;
            break;
        case LucaGame::Cartagra:  // CARTAGRA.exe 0x140365f80, 0x140055330
            rules.insetX = rules.insetY = 22;
            rules.radius = 6;
            rules.windowInset = true;
            rules.ownCorners = true;
            rules.textDown = 1;
            break;
        case LucaGame::Lunaria:  // LUNARiA.exe 0x140300d00, 0x14004b450
        case LucaGame::Loopers:  // guess: the nearest in age. Not checked in LOOPERS.exe
            rules.insetX = rules.insetY = 22;
            rules.radius = 6;
            rules.windowInset = true;
            rules.textDown = 1;
            rules.readTextsOff = 1;
            break;
        case LucaGame::SnowGlobe:  // planetarian_SnowGlobe.exe 0x140310e20, 0x14004d310
        case LucaGame::Air: rules.textDown = 1; break;  // AIR.exe 0x140302eb0 as Kanon.exe, 0x14004af50 at 0x14004b569
        default: break;  // Kanon.exe 0x140303b90, 0x14004ad00
                         // SummerPocketsRB.exe: guess, not checked there
    }
    if (game == LucaGame::Harmonia || game == LucaGame::SnowGlobe || game == LucaGame::KousaiToshi) rules.readTextsOff = 1;
    return rules;
}

TextSample::TextSample(Engine& engine)
    : background(engine), window(engine), windowOver(engine), chosenWindow(engine), rules(textSampleRulesFor(engine.game)), engine_(engine), texts_(engine) {
    reveal_.rules = textRulesFor(engine.game);
}

void TextSample::setUp() {
    const Style& style = *engine_.style;
    for (int l = 0; l < languageCount(engine_.game); ++l) {
        Text& text = texts_[l];
        text.create(engine_.width, 2, style.keptLines * 2, 2);
        text.baseSize = style.textSize[static_cast<size_t>(l)];
        text.baseSpacing = style.letterSpacing[static_cast<size_t>(l)];
        text.lineSpacing = 4;
        text.baseColour = style.messageColor;
        text.paletteColours = colours_.data();
    }
}

void TextSample::unlink() {
    for (int l = 0; l < languageCount(engine_.game); ++l) texts_[l].unlink();
}

// The end of the options' slot 1 (Kanon.exe 0x140302240, CARTAGRA.exe 0x140363f30, LUNARiA.exe 0x1402ff240, AIR.exe
// 0x140301370; the same in all four): 0x140583ac4 = 0 and 0x14024a7a0(0x140507eb0, 1).
void TextSample::restart() {
    phase_ = Phase::New;
    reveal_.finish(true);
}

double TextSample::waitUnits() {
    const Options& options = *engine_.options;
    int units = options.baseWait * 15;
    if (options.characterWait != 0) {
        const Text& text = texts_.current();
        int glyphs = 0;
        for (int i = 0; i < text.lineCount; ++i) glyphs += text.line(i).mainGlyphs;
        if (engine_.language == Language::English) glyphs /= 2;
        units += glyphs * options.characterWait * 12 / 16;
    }
    return std::max(units, 3);
}

void TextSample::advance() {
    const double now = engine_.clock->counter();
    if (phase_ == Phase::New) {
        for (int l = 0; l < languageCount(engine_.game); ++l) {
            Text& text = texts_[l];
            text.clear();
            text.basePalette = 1;
            text.width = width() - (rules.insetX * 2 + 40);
        }
        texts_.setTexts(engine_.dialog().fixedText(next_ == 0 ? FixedText::TextPreview : FixedText::TextPreviewLong));
        next_ = next_ == 0 ? 1 : 0;
        reveal_.setting = engine_.options->textSpeed;
        reveal_.language = static_cast<int>(engine_.language);
        Text& text = texts_.current();
        reveal_.start(text, 0, text.lineCount, -1, -1);
        phase_ = Phase::Appears;
    }
    if (phase_ == Phase::Appears) {
        if (reveal_.running()) return;
        until_ = now + waitUnits();
        phase_ = Phase::Waits;
    }
    if (until_ <= now) phase_ = Phase::New;
}

void TextSample::draw(int x, int y) {
    const Style& style = *engine_.style;
    const Options& options = *engine_.options;
    // Dark letters on a white window have a white shadow, others a black one.
    const uint8_t shade = style.box[0] == 0xffffffff ? 0xff : 0;
    texts_.setShadow(shade, shade, shade);

    // Two pages that slide past each other may both ask for it.
    if (engine_.clock->counter() != static_cast<double>(drawnAt_)) advance();

    const int boxWidth = width(), boxHeight = height();
    background.setPlace(x, y);
    background.drawRect();
    Image& frame = chosenWindow.source != nullptr ? chosenWindow : window;
    if (frame.stateNow() == -1) {
        const auto faded = [&options](uint32_t colour) {
            const uint32_t alpha = std::min((colour >> 24) * static_cast<uint32_t>(options.windowTransparency) / 0xff, 0xffu);
            return alpha << 24 | (colour & 0xffffff);
        };
        std::array<uint32_t, 4> corners{faded(style.box[0]), faded(style.box[1]), faded(style.box[2]), faded(style.box[3])};
        if (!rules.ownCorners) corners = {corners[0], corners[0], corners[1], corners[1]};
        engine_.parts->frame(rules.radius, static_cast<float>(x + rules.insetX), static_cast<float>(y + rules.insetY),
                             static_cast<float>(boxWidth - rules.insetX * 2), static_cast<float>(boxHeight - rules.insetY * 2), 1, corners);
    } else {
        if (rules.windowInset) frame.setPlace(x + rules.insetX, y + rules.insetY);
        else frame.setPlace(x, y);
        frame.drawPlain(options.windowTransparency);
    }
    if (windowOver.stateNow() != -1) {
        windowOver.setPlace(x + rules.insetX, y + rules.insetY);
        windowOver.drawPlain(options.windowTransparency);
    }

    reveal_.step(engine_.clock->units());
    colours_[0] = colours_[1] = style.messageColor;
    if (options.readTexts != rules.readTextsOff) colours_[1] = style.readColor(options.readColour);

    // (The exe has a second way to place the box and the text, by numbers at 0x14170ad28 that nothing ever writes.)
    Text& text = texts_.current();
    text.x = x + rules.insetX + 20;
    text.y = (boxHeight - rules.insetY * 2 - text.textHeight()) / 2 + rules.insetY + rules.textDown + y;
    text.draw(0xff);
    drawnAt_ = static_cast<int>(engine_.clock->counter());
}

}  // namespace nyan::luca
