// CARTAGRA.exe's texts in the scene: the common part, and the six classes with their numbers.

#include "nyan/luca/tasks/moji_text.hpp"

#include <iterator>
#include <utility>

#include "nyan/common/error.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/moji0206.hpp"
#include "nyan/luca/tasks/moji_a1.hpp"
#include "nyan/luca/tasks/moji_a2.hpp"
#include "nyan/luca/tasks/moji_op1.hpp"
#include "nyan/luca/tasks/moji_op2.hpp"
#include "nyan/luca/tasks/moji_prologue.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr uint64_t kNumberName = 0x140511468;  // what the value with the script is called
constexpr int kOpaque = 0xff;
}  // namespace

// The constructors 0x1400201a0, 0x1400205f0, 0x140020ac0, 0x140020db0, 0x1400210c0 and 0x1400214b0 set nothing beside the base's.
MojiText::MojiText(Engine& engine, const Look& look, std::vector<Strings> strings)
    : ImageLinkedTask(engine), look_(look), strings_(std::move(strings)) {
    for (auto& text : texts_) text = std::make_unique<Text>(engine);
}

int MojiText::language() const { return static_cast<int>(engine_.language); }

int32_t& MojiText::number() { return value_->in(engine_.script().context()); }

void MojiText::init() {
    if (!engine_.exe || !identifyExe(*engine_.exe).knownBuild) fail("Luca System: another build of this exe, the texts of " + name() + " can't be found");
    Script& script = engine_.script();
    const size_t place = script.newTaskValue();
    value_ = std::make_unique<TaskValue>(place);
    tasks().link(*value_, savedParts);  // 0x1403cc9d0
    script.taskValueNames.emplace_back(name() + "." + engine_.exe->string(kNumberName), place);  // 0x1403ccb40
}

void MojiText::main() {
    if (number() == 0) return;
    for (;;) Fiber::yield();
}

void MojiText::resetFields() {
    for (auto& text : texts_) text->unlink();
    shown_ = 0;
}

void MojiText::startFromScript(ScriptVm& script) {
    readPlace(script);
    const int asked = script.asContext()->operands().i16(0);
    if (asked >= 0 && asked < look_.numbers) {
        show(asked);
        return;
    }
    number() = 0;
}

void MojiText::scriptCommand(ScriptVm& script) {
    OperandReader& operands = script.asContext()->operands();
    const int group = operands.s8(kNumberUnset);
    if (group < 0 || group >= 8) return;
    operands.s8(kNumberUnset);
    operands.i16(kNumberUnset);
}

void MojiText::renderTextures() {
    const Script& script = engine_.script();
    const int wanted = number();
    if (wanted == 0 || wanted == shown_ || script.restoring || script.fromSave) return;
    show(wanted);
}

// The string of the language, or the one that stands for it (0x1401dcdc0). Numbers without a text: an empty one (the exe takes
// whatever lies behind its table if the value holds such a number).
std::u16string MojiText::stringOf(int number, int language) {
    if (number < 1 || static_cast<size_t>(number) > strings_.size()) return {};
    std::array<std::u16string, 3> texts;
    for (size_t l = 0; l < texts.size(); ++l) {
        const uint64_t at = strings_[static_cast<size_t>(number) - 1][l];
        if (at != 0) texts[l] = utf8ToUtf16(engine_.exe->string(at));
    }
    return texts[static_cast<size_t>(languageWithText(texts, language))];
}

void MojiText::show(int wanted) {
    const FontStore& fonts = *engine_.fonts;
    number() = wanted;
    if (!look_.alwaysAgain) shown_ = wanted;
    for (int l = 0; l < 3; ++l) {
        Text& t = text(l);
        const bool english = l == kTextEnglish;
        t.create(width, look_.lines, 200, 0);
        const int fontSize = english ? look_.fontEnglish : 44;
        t.font = l == kTextChinese ? fonts.systemFont(fontSize, true) : nullptr;
        if (!t.font) t.font = fonts.systemFont(fontSize);
        if (!t.font) fail("Luca System: the fonts for the texts in the scene are missing");
        t.verticalFont = nullptr;
        t.rubyFont = nullptr;
        t.size = t.font->size;
        const int size = english ? look_.sizeEnglish : look_.size;
        t.baseSize = size != 0 ? size : t.font->size;
        t.baseSpacing = engine_.style->letterSpacing[static_cast<size_t>(l)];
        if (const int spacing = english ? look_.lineSpacingEnglish : look_.lineSpacing; spacing != 0) t.lineSpacing = spacing;
        if (look_.shadow) t.setStyle(Text::kShadow, 0xff000000, -2);
        if (look_.centred) t.centred = true;
    }
    Text& japanese = text(kTextJapanese);
    if (look_.smallRubyFont) japanese.rubyFont = fonts.systemFont(20);
    japanese.baseSpacing = look_.spacingJapanese;
    const TextDefaults& defaults = fonts.defaults;
    japanese.rubySize = defaults.rubySize;
    japanese.rubyPitch = defaults.rubyPitch;
    japanese.rubyOverhang = defaults.rubySize * 70 / 100;
    japanese.rubyHeight = defaults.rubyHeight + 4;
    for (int l = 0; l < 3; ++l) {
        text(l).language = l;
        text(l).setRawText(stringOf(wanted, l), -1);
    }
}

void MojiText::drawInMiddle(int language, int y) {
    Text& t = text(language);
    t.y = y;
    t.x = (width - t.widest) / 2;
    t.draw(kOpaque);
}

// ----------------------------------------------------------------------------------------------- MojiPrologue

// The look: 0x1403ce1d0. The strings: 0x1400216c0.
MojiPrologue::MojiPrologue(Engine& engine)
    : MojiText(engine, {.numbers = 37, .size = 0x30, .sizeEnglish = 0x2c, .shadow = true, .smallRubyFont = true, .alwaysAgain = true}, {
        {0x140513670, 0x140513640, 0x140513708},
        {0x1405136c0, 0x140513770, 0x140513730},
        {0x140513828, 0x1405137d0, 0x1405138a0},
        {0x140513868, 0x140513910, 0x1405138d8},
        {0x140513980, 0x140513948, 0x1405139f8},
        {0x1405139c8, 0x140513a50, 0x140513a30},
        {0x140513aa0, 0x140513a68, 0x140513b48},
        {0x140513af0, 0x140513bc0, 0x140513b80},
        {0x140513c40, 0x140513bf8, 0x140513ca8},
        {0x140513c90, 0x140513cf8, 0x140513ce8},
        {0x140513d50, 0x140513d10, 0x140513dc8},
        {0x140513670, 0x140513640, 0x140513708},
        {0x140513d90, 0x140513e20, 0x140513df0},
        {0x140513e88, 0x140513e60, 0x140513f08},
        {0x140513ec8, 0x140513f60, 0x140513f30},
        {0x140513fb0, 0x140513f88, 0x140514018},
        {0x140513ff8, 0x140514068, 0x140514050},
        {0x1405140b0, 0x140514080, 0x140514148},
        {0x1405140e0, 0x140514190, 0x140514170},
        {0x140514200, 0x1405141d0, 0x140514270},
        {0x140514238, 0x1405142d0, 0x1405142a8},
        {0x140514340, 0x140514300, 0x1405143b0},
        {0x140514388, 0x140514410, 0x1405143e8},
        {0x140514450, 0x140514430, 0x1405144a8},
        {0x140514470, 0x1405144e8, 0x1405144c8},
        {0x140514520, 0x140514508, 0x140514560},
        {0x140514548, 0x1405145a0, 0x140514580},
        {0x1405145f0, 0x1405145c0, 0x140514658},
        {0x140514638, 0x1405146a8, 0x140514690},
        {0x1405146d8, 0x1405146c0, 0x140514728},
        {0x140514700, 0x140514778, 0x140514748},
        {0x140514810, 0x1405147b0, 0x140514890},
        {0x140514850, 0x1405148f0, 0x1405148c8},
        {0x140514960, 0x140514938, 0x1405149c0},
        {0x140514980, 0x140514a30, 0x1405149e0},
        {0x140514a98, 0x140514a78, 0x140514ac8},
    }) {}

void MojiPrologue::draw(DrawStep step) {
    if (step == DrawStep::InPicture) drawInMiddle(language(), 0x3ca - text(language()).baseSize);
}

// ----------------------------------------------------------------------------------------------- MojiOp1

// The look: 0x1403cd7b0. The strings: 0x140020fc0.
MojiOp1::MojiOp1(Engine& engine)
    : MojiText(engine, {.numbers = 3, .spacingJapanese = 3}, {
        {0x140512e38, 0x140512e68, 0x140512e50},
        {0x140512e98, 0x140512e80, 0x140512ec0},
    }) {}

void MojiOp1::draw(DrawStep step) {
    if (step == DrawStep::InPicture) drawInMiddle(language(), (height - text(language()).baseSize) / 2);
}

// ----------------------------------------------------------------------------------------------- MojiOp2

// The look: 0x1403cdbf0. The strings: 0x1400212d0. The first has no other language.
MojiOp2::MojiOp2(Engine& engine)
    : MojiText(engine, {.numbers = 7, .fontEnglish = 44, .shadow = true}, {
        {0x1405131b8, 0, 0},
        {0x140513198, 0x140513200, 0x1405131e0},
        {0x140513238, 0x140513220, 0x140513290},
        {0x140513260, 0x1405132d8, 0x1405132b0},
        {0x140513310, 0x140513300, 0x140513338},
        {0x140513320, 0x140513368, 0x140513348},
    }) {}

void MojiOp2::draw(DrawStep step) {
    if (step != DrawStep::InPicture) return;
    // The first text is written in Latin letters in every language: always with the English one's font.
    const int l = number() == 1 ? static_cast<int>(kTextEnglish) : language();
    drawInMiddle(l, (height - text(l).baseSize) / 2);
}

// ----------------------------------------------------------------------------------------------- MojiA1

// The look: 0x1403ccf40. The strings: 0x140020800.
MojiA1::MojiA1(Engine& engine)
    : MojiText(engine, {.numbers = 10, .lines = 4, .lineSpacing = 0x1a, .lineSpacingEnglish = 0x16, .size = 0x30, .sizeEnglish = 0x2c, .spacingJapanese = 3, .shadow = true, .centred = true}, {
        {0x140511bb0, 0x140511b20, 0x140511cd0},
        {0x140511c60, 0x140511d90, 0x140511d40},
        {0x140511e60, 0x140511df0, 0x140511fa0},
        {0x140511ed0, 0x1405120a0, 0x140512000},
        {0x140512210, 0x140512160, 0x1405123a0},
        {0x1405122e0, 0x1405124d0, 0x140512440},
        {0x1405125c0, 0x140512570, 0x1405126b0},
        {0x140512650, 0x140512768, 0x140512710},
        {0x140512800, 0x1405127b0, 0x140512848},
    }) {}

void MojiA1::draw(DrawStep step) {
    if (step != DrawStep::InPicture) return;
    Text& t = text(language());
    t.x = 0;
    int y = t.lineCount < 2 ? 0x370 : 0x352;
    if (t.lineCount == 4) y -= 0x42;
    t.y = y;
    t.draw(0xff);
}

// ----------------------------------------------------------------------------------------------- Moji0206

// The look: 0x1403cbbc0. The strings: 0x1400203b0.
Moji0206::Moji0206(Engine& engine)
    : MojiText(engine, {.numbers = 6, .lines = 2, .lineSpacing = 0x1a, .lineSpacingEnglish = 0x1a}, {
        {0x140511440, 0x1405114a0, 0x140511478},
        {0x140511520, 0x1405114d0, 0x1405115a0},
        {0x140511568, 0x140511630, 0x1405115f0},
        {0x1405116c0, 0x140511670, 0x140511728},
        {0x140511700, 0x140511798, 0x140511768},
    }) {}

void Moji0206::draw(DrawStep step) {
    if (step != DrawStep::InPicture) return;
    // x, y, and which side of the text x is: 0 the left one, 1 its middle, 2 the right one. 0x1418898b0, filled in by 0x1400203b0.
    struct Place {
        int x = 0, y = 0, side = 0;
    };
    static constexpr Place kPlaces[] = {{}, {620, 540, 1}, {1320, 540, 1}, {167, 816, 0}, {1757, 822, 2}, {960, 822, 1}};
    const Place place = shown() >= 0 && shown() < static_cast<int>(std::size(kPlaces)) ? kPlaces[shown()] : Place{};
    if (numbers[0] < 0 || numbers[1] < 0) return;  // the exe reads outside its pictures then
    Text& t = text(language());
    int left = 0;
    if (place.side == 1) left = -(t.widest / 2);
    else if (place.side == 2) left = -t.widest;
    t.x = place.x + left;
    t.y = place.y - t.textHeight() / 2;
    Fader<int>& alpha = engine_.screen().picture(numbers[0], numbers[1]).alpha;  // 0x14002e300
    alpha.look(engine_.motion, engine_.motionRules);
    t.draw(alpha.value());
}

// ----------------------------------------------------------------------------------------------- MojiA2

// The look: 0x1403cd3b0. The strings: 0x140020cd0. The exe takes 2 as well, whose text is empty.
MojiA2::MojiA2(Engine& engine)
    : MojiText(engine, {.numbers = 3, .spacingJapanese = 3, .shadow = true, .alwaysAgain = true}, {
        {0x140512b40, 0x140512b28, 0x140512b68},
    }) {}

void MojiA2::draw(DrawStep step) {
    if (step == DrawStep::InPicture) drawInMiddle(language(), 0x3ca - text(language()).baseSize);
}

}  // namespace nyan::luca
