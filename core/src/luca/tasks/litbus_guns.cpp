// What the gun fights have in common; see the header. Addresses without a name are LITBUS_WIN32.exe's.
#include "nyan/luca/tasks/litbus_guns.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/own_pictures.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/early_message_look.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {
namespace gun_words {

const Word& word(int kind) {
    // The bar and the letters: 0x80c2b8, 0x80c318, 0x80c268, 0x80c1e8, 0x80c190.
    static const std::array<Word, kWords> kAll{{
        {0x636c, {0, 128, 730, 36},
         {{0, 0, 80, 118}, {80, 0, 88, 118}, {168, 0, 78, 118}, {246, 0, 78, 118}, {324, 0, 68, 118}, {392, 0, 76, 118}, {468, 0, 82, 118},
          {550, 0, 78, 118}, {628, 0, 88, 118}, {716, 0, 80, 118}, {796, 0, 78, 118}},
         6, -1, 60, 30},
        {0x636b, {0, 128, 610, 36},
         {{0, 0, 78, 118}, {78, 0, 88, 118}, {166, 0, 78, 118}, {244, 0, 78, 118}, {322, 0, 68, 118}, {390, 0, 76, 118}, {466, 0, 76, 118},
          {542, 0, 78, 118}, {620, 0, 82, 118}},
         6, -1, 60, 30},
        {0x636d, {0, 128, 514, 36},
         {{0, 0, 80, 118}, {80, 0, 76, 118}, {156, 0, 80, 118}, {236, 0, 76, 118}, {312, 0, 76, 118}, {388, 0, 76, 118}, {464, 0, 78, 118},
          {542, 0, 42, 118}, {584, 0, 42, 118}},
         -1, -1, 60, 30},
        {0x636e, {0, 128, 770, 36},
         {{0, 0, 64, 120}, {72, 0, 66, 120}, {146, 0, 60, 120}, {214, 0, 68, 120}, {290, 0, 62, 120}, {360, 0, 58, 120}, {426, 0, 58, 120},
          {492, 0, 58, 120}, {558, 0, 64, 120}, {630, 0, 60, 120}, {698, 0, 68, 120}, {774, 0, 64, 120}, {846, 0, 64, 120}, {918, 0, 32, 120},
          {958, 0, 32, 120}},
         3, 6, 40, 120},
        {0x6370, {0, 128, 586, 36},
         {{0, 0, 82, 120}, {82, 0, 84, 120}, {166, 0, 78, 120}, {244, 0, 68, 120}, {312, 0, 84, 120}, {396, 0, 82, 120}, {478, 0, 76, 120},
          {554, 0, 40, 120}, {594, 0, 40, 120}, {634, 0, 40, 120}},
         3, -1, 60, 30},
    }};
    return kAll[static_cast<size_t>(std::clamp(kind, 0, kWords - 1))];
}

int widthOf(const Word& word) {
    int total = (word.gapA >= 0 ? word.gap : 0) + (word.gapB >= 0 ? word.gap : 0);
    for (const Cut& letter : word.letters) total += letter.width;
    return total;
}

float jump(int frames) {
    constexpr float kPi = 3.14159274f;
    if (frames <= 0) return 0.0f;
    if (frames < 30) return std::fabs(static_cast<float>(std::sin(static_cast<double>((static_cast<float>(frames) * kPi) / 60.0f)))) * 64.0f;
    if (frames >= 120) return 0.0f;
    const float half = std::fabs(static_cast<float>(std::sin(static_cast<double>((static_cast<float>(120 - frames) * kPi) / 180.0f))));
    return 64.0f - (1.0f - half) * 512.0f;
}

int textOf(int voice) {
    int number = voice;
    if (static_cast<uint32_t>(voice - 0x970e) <= 10) number = voice - 0x970e;
    if (static_cast<uint32_t>(number - 0x9fc2) <= 0x15d) number -= 0x9fb7;
    return static_cast<uint32_t>(number) < static_cast<uint32_t>(kTexts) ? number : -1;
}

std::vector<SpokenText> readTexts(ByteSpan data) {
    constexpr int kSayingCommand = 0x69;
    std::vector<SpokenText> all(static_cast<size_t>(kTexts));
    size_t at = 0;
    while (at + 4 <= data.size()) {
        size_t length = static_cast<size_t>(data[at] | data[at + 1] << 8);
        const int command = data[at + 2], flags = data[at + 3];
        length = std::min(length == 0 ? data.size() - at : length, data.size() - at);
        size_t place = 4 + (flags & 1 ? 2u : 0u) + (flags & 2 ? 2u : 0u);
        const auto unit = [&]() -> uint16_t {
            if (place + 2 > length) return 0;
            const uint16_t value = static_cast<uint16_t>(data[at + place] | data[at + place + 1] << 8);
            place += 2;
            return value;
        };
        if (command == kSayingCommand && place + 2 <= length) {
            const size_t number = unit();
            const auto text = [&] {
                std::u16string all16;
                while (const uint16_t c = unit()) all16.push_back(static_cast<char16_t>(c));
                return all16;
            };
            if (number < all.size()) {
                all[number].japanese = text();
                all[number].english = text();
            }
        }
        at += std::max<size_t>((length + 1) & ~size_t{1}, 4);
    }
    return all;
}

}  // namespace gun_words

namespace {

float sine(float a) { return static_cast<float>(std::sin(static_cast<double>(a))); }
constexpr float kPi = 3.14159274f;
constexpr int kLetterTop = 264, kBarTop = 384;
constexpr int kShoot = 0x2c00;  // Decide, PadL1, PadR1
constexpr int kLife = 8003, kLifeWhole = 1000;
constexpr int kMayGrowStrong = 307, kGathered = 6364, kEnough = 20;
constexpr int kWinsInARow = 10002;
constexpr int kMapX = 6073, kMapY = 6074, kCellStates = 6076;

float real(int value) { return static_cast<float>(value); }
size_t at(int index) { return static_cast<size_t>(index); }

// The shot.
constexpr std::array<Image::ListKey, 5> kFlashKeys{{{0, 0, 0, 30, 255, 0}, {1, 0, 0, 30, 255, 0}, {2, 0, 0, 30, 255, 0}, {3, 0, 0, 30, 255, 0}, {4, 0, 0, 30, 255, 1}}};
constexpr std::array<Image::ListPart, 5> kFlashParts{{{31, 31, 0, 0, 61, 61}, {36, 36, 0, 61, 72, 72}, {80, 80, 0, 133, 160, 160}, {145, 145, 162, 0, 290, 290}, {227, 227, 0, 293, 454, 454}}};
// 0x80c130, 0x80c160: the player is hit. No end is marked: behind the fourth the exe reads on into its parts, and into the letters'.
constexpr std::array<Image::ListKey, 5> kHurtKeys{{{0, 0, 0, 48, 255, 0}, {1, 0, 0, 48, 255, 0}, {2, 0, 0, 48, 255, 0}, {3, 0, 0, 48, 255, 0}, {4, 43, 0, 0, 85, 85}}};
constexpr std::array<Image::ListPart, 5> kHurtParts{{{43, 43, 0, 0, 85, 85}, {70, 70, 0, 85, 141, 139}, {125, 125, 0, 224, 250, 249}, {175, 178, 0, 473, 350, 347}, {82, 118, 0, 0, 1280, 108}}};

}  // namespace

const std::array<std::array<int, 6>, 6> kFallenCuts{{{26, -70, 272, 720, 54, 24}, {38, -98, 326, 720, 78, 32}, {52, -140, 404, 720, 108, 46},
                                                     {74, -196, 244, 762, 152, 64}, {100, -266, 244, 826, 204, 86}, {130, -352, 244, 912, 268, 112}}};

bool shotMeets(const ShotTarget& target, std::span<const uint8_t> pixels, float aimX, float aimY, bool edgesOnly) {
    const int first = target.sourceY * target.sheetWidth + target.sourceX;
    const auto shows = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= target.width || y >= target.height) return false;
        if (edgesOnly) return true;
        const size_t strength = static_cast<size_t>(first + y * target.sheetWidth + x) * 4 + 3;
        return strength < pixels.size() && pixels[strength] != 0;
    };
    const float back = (target.angle * -kPi) / 180.0f, c = static_cast<float>(std::cos(static_cast<double>(back))), s = sine(back);
    const int lastX = static_cast<int>(aimX + 2.0f), lastY = static_cast<int>(aimY + 2.0f);
    for (int y = static_cast<int>(aimY - 2.0f); y <= lastY; ++y) {
        for (int x = static_cast<int>(aimX - 2.0f); x <= lastX; ++x) {
            if (target.angle == 0.0f) {
                if (shows(x - target.left, y - target.top)) return true;
                continue;
            }
            const float dx = real(x - target.left) - target.centreX, dy = real(y - target.top) - target.centreY;
            if (shows(static_cast<int>((c * dx - s * dy) + target.centreX), static_cast<int>((s * dx + c * dy) + target.centreY))) return true;
        }
    }
    return false;
}

int gunColumnOf(int number, int before, std::span<bool> used, RandomGenerator& random) {
    int column = 0;
    const auto pair = [&](int first) { return random.next() % 2 + first; };
    if (number == 0) {
        column = pair(4);
    } else if (number == 1) {
        column = random.next() % 2 == 0 ? pair(1) : pair(7);
    } else if (number == 2) {
        column = before == 1 || before == 2 ? pair(7) : pair(1);
    } else {
        std::vector<int> free;
        for (size_t i = 0; i < used.size(); ++i)
            if (!used[i]) free.push_back(static_cast<int>(i));
        column = free.empty() ? 0 : free[at(random.next() % static_cast<int>(free.size()))];
    }
    used[at(column)] = true;
    return column;
}

LitbusGuns::LitbusGuns(Engine& engine) : LitbusEffect(engine), texts_{Text(engine), Text(engine)} {
    rule(TaskRule::NoSkipping) = true;  // [0xf2b716], from slot 12 to slot 35
    stepsItself(red_);
    red_.skips = true;  // 0x5e5768, 0x5ebedf
}

void LitbusGuns::init() {
    if (const auto file = engine_.scriptMachine().scripts().script("_SAYAVOICE")) spokenTexts_ = gun_words::readTexts(file->data());
}

// ---- the words

void LitbusGuns::takeLetters(ImageList& list) {
    sheet_ = &list.add();
    for (ImageRef*& letter : letters_) letter = &list.addRef();
    bar_ = &list.addRef();
}

void LitbusGuns::showWord(int kind) {
    const gun_words::Word& word = gun_words::word(kind);
    wordKind_ = kind;
    const int total = gun_words::widthOf(word);
    wordLeft_ = (engine_.width - total) / 2;
    take(*sheet_, word.picture);
    engine_.clock->countNextAsOne();  // [0x8bbf7c]
    int x = wordLeft_;
    for (size_t i = 0; i < word.letters.size(); ++i) {
        const int number = static_cast<int>(i);
        if (number == word.gapA) x += word.gap;
        if (number == word.gapB) x += word.gap;
        ImageRef& letter = *letters_[i];
        const gun_words::Cut& cut = word.letters[i];
        letter.refer(*sheet_);
        letter.setSource(cut.u, cut.v, cut.width, cut.height);
        if (kind == 4) {
            showAs(letter, 30, 0, 0);
            letter.setPlace(x, engine_.height);
            slideY(letter, kLetterTop, word.frames);
        } else {
            showAs(letter, 20, 0, 0);
            letter.setPlace(engine_.width + x, kLetterTop);
            slideX(letter, x, word.frames);
        }
        letter.move[0].delay = real(number * 4);
        letter.move[0].kind = 12;
        letter.place[2].y.put(0.0f);
        x += static_cast<int>(letter.width);
    }
    bar_->refer(*sheet_);
    bar_->setSource(word.bar.u, word.bar.v, word.bar.width, word.bar.height);
    bar_->width = real(total);
    showAs(*bar_, 30, 0, 0);
    bar_->setPlace(-engine_.width, kBarTop);
    slideX(*bar_, (engine_.width - total) / 2, word.frames);
    bar_->move[0].kind = 12;
    wordSince_ = clock();
    wordPhase_ = 1;
}

void LitbusGuns::stepWord() {
    const gun_words::Word& word = gun_words::word(wordKind_);
    const int letters = static_cast<int>(word.letters.size());
    const auto leave = [&](Image& letter, int number, int fade, int frames, int apart) {
        letter.fadeOut(fade);
        slideToX(letter, letter.place[0].x.value() - real(engine_.width), frames);
        letter.move[0].delay = real(number * apart);
        letter.move[0].kind = 11;
    };
    const auto barLeaves = [&](int frames) {
        slideX(*bar_, engine_.width, frames);
        bar_->move[0].kind = 11;
        bar_->fadeOut(frames);
    };
    switch (wordPhase_) {
        case 1:
            if (wordKind_ == 0) {
                // Each letter is turned by as many degrees as it is away from its place.
                int x = wordLeft_;
                for (int i = 0; i < letters; ++i) {
                    if (i == word.gapA) x += word.gap;
                    if (i == word.gapB) x += word.gap;
                    ImageRef& letter = *letters_[at(i)];
                    turnTo(letter, -(letter.place[0].x.value() - real(x)), static_cast<int>(letter.width * 0.5f), static_cast<int>(letter.height * 0.5f));
                    x += static_cast<int>(letter.width);
                }
            }
            if (clock() - wordSince_ < 150) return;
            if (wordKind_ == 3) {
                wordPhase_ = 3;
                return;
            }
            for (int i = 0; i < letters; ++i) {
                ImageRef& letter = *letters_[at(i)];
                if (wordKind_ == 4) {
                    letter.fadeOut(30);
                    slideY(letter, -180, 30);
                    letter.move[0].delay = real(i * 3);
                    letter.move[0].kind = 11;
                } else {
                    leave(letter, i, 60, 30, 2);
                }
            }
            barLeaves(30);
            wordPhase_ = 2;
            [[fallthrough]];
        case 2: break;
        case 4:
            for (int i = 0; i < letters; ++i) leave(*letters_[at(i)], i, 120, 120, 4);
            barLeaves(60);
            wordSince_ = clock();
            wordPhase_ = 5;
            [[fallthrough]];
        case 5:
            for (int i = 0; i < letters; ++i) {
                const int frames = static_cast<int>(clock() - wordSince_) - i * 4;
                if (0 < frames && frames < 120) letters_[at(i)]->place[2].y.put(gun_words::jump(frames));
            }
            break;
        default: return;
    }
    for (int i = 0; i < letters; ++i) {
        const Image& letter = *letters_[at(i)];
        if (letter.stateNow() != -1 && letter.visible && (letter.fades() || slides(letter) || zooms(letter))) return;
    }
    wordPhase_ = 0;
}

// ---- the voices

void LitbusGuns::makeTexts() {
    const EarlyWindowRules rules;
    for (size_t l = 0; l < texts_.size(); ++l) {
        Text& text = texts_[l];
        text.create(rules.textSize[0] * 30, 10, rules.keptPerLine * 10, 0);
        text.language = static_cast<int>(l);
        text.width = rules.textWidth;
        text.height = text.fullHeight = (rules.textSize[0] + rules.lineSpacing[0]) * rules.textLines;
        text.lineSpacing = rules.lineSpacing[l];
        text.baseSize = rules.textSize[l];
        text.nameBeside = rules.nameInOwnLine;
        text.separateName = true;
        text.indent = text.nameWidth = 0;
        text.setShadow(0, 0, 0);
    }
    texts_[0].maxTakenBack = 0;
    texts_[1].maxTakenBack = rules.textSize[1] * rules.wordLetters;
    texts_[1].nameInBrackets = false;
    spoken_ = 0;
}

void LitbusGuns::showTexts(int voice) {
    spoken_ = voice;
    const int number = gun_words::textOf(voice);
    if (number < 0) return;
    for (Text& text : texts_) text.clear();
    if (at(number) >= spokenTexts_.size()) return;
    texts_[0].setText(spokenTexts_[at(number)].japanese);
    texts_[1].setText(spokenTexts_[at(number)].english);
}

void LitbusGuns::speak(int voice) {
    engine_.sound->voice(0).play({.id = voice, .mode = -1});
    showTexts(voice);
}

void LitbusGuns::speakBeside(int voice) {
    if (voice == 0) return;
    playSound(voice);
    showTexts(voice);
}

void LitbusGuns::drawSpoken() {
    const EarlyWindowRules rules;
    const size_t l = english() ? 1 : 0;
    Text& text = texts_[l];
    TextLine& name = text.nameLine;
    // Some have their words in the picture, but only in Japanese.
    const bool inPicture = spoken_ >= 0x9fff && spoken_ <= 0xa03a;
    const int above = rules.lineSpacing[l] + rules.textSize[l];
    if (inPicture) {
        text.x = 530, text.y = 289;
        name.x = 530, name.top = real(284 - above);
        if (l == 0) return;
    } else {
        MessageLook& look = engine_.messageWin().look();
        text.x = look.textX(), text.y = look.textY();
        name.x = static_cast<int16_t>(text.x), name.top = real(text.y - above - 5);
    }
    if (name.placed && name.width != 0 && name.glyphs != 0) {
        text.drawLine(name, 255, true);
        engine_.canvas->flushGlyphs();
    }
    text.scroll.put(0.0f);
    text.draw(255);
}

void LitbusGuns::forgetSpoken() {
    for (Text& text : texts_) {
        text.clear();
        text.nameLine.width = text.nameLine.glyphs = 0;  // the name goes, too
    }
    spoken_ = 0;
}

// ---- what they do alike

void LitbusGuns::begin() {
    takesInput = true;
    engine_.tasks->findActive();
    random_.seed(seedNow());
    script().marks.windowBusy = -1;  // [0x8bbf78]
    script().marks.filmRuns = true;  // [0x8bbf74]
    script().setRunMode(RunMarks::kNone);
}

void LitbusGuns::over() { script().marks.filmRuns = false; }

void LitbusGuns::clearCell() {
    const auto* const pictures = dynamic_cast<const LittleBustersPictures*>(engine_.images->ownPictures);
    const int cell = pictures ? pictures->view().cellAt(variable(kMapX), variable(kMapY)) : -1;
    if (cell >= 0) setVariable(kCellStates + cell, (variable(kCellStates + cell) & 0xfb) | 4);
}

void LitbusGuns::countWin() { setVariable(kWinsInARow, std::min(variable(kWinsInARow) + 1, 1000000)); }

void LitbusGuns::readAheadAgain() {
    script().startReadingAhead();
}

void LitbusGuns::playMusic(int id) { engine_.scriptSounds().playMusic(id, 2, 1.0f); }

void LitbusGuns::stopMusic(int frames) {
    auto& record = script().context().sounds.music;
    SoundChannel& music = engine_.sound->music();
    if (music.busy()) music.stop(record.id != 0 && frames != 0 && script().maySkipScene() ? 0 : frames);
    record.id = 0;
}

bool LitbusGuns::pressed(uint64_t keys) const { return engine_.input->keys.isPressed(keys); }

bool LitbusGuns::shotAsked() const { return pressed(kShoot) || engine_.input->pointers.pressed(0); }

// The exe looks at the finger while it is down and at the mouse otherwise (0x5ea46f, 0x5f764e). Windows moves the mouse along with a
// finger, so there it still stands where the finger was let go.
std::array<float, 2> LitbusGuns::pointer() const {
    const Input& input = *engine_.input;
    const Pointer& finger = input.pointers[0];
    if (finger.down && !finger.used) return {finger.position.x, finger.position.y};
    if (const auto& last = input.pointers.lastTouch) return {last->x, last->y};
    return {input.mouse.x, input.mouse.y};
}

// While the mouse counts as what points, a finger that is let go is looked for at the mouse's place, and is no tap if that is elsewhere.
void LitbusGuns::showCursor() {
    engine_.input->setCursor(0);
    if (engine_.input->pointers.lastTouch) engine_.input->pointers.isMouse = false;
}

void LitbusGuns::middleAt(Image& image, float x, float y) {
    image.setPlace(x - real(image.canvasWidth() / 2), y - real(image.canvasHeight() / 2));
}

void LitbusGuns::whiten(Image& image, int amount) const {
    image.params.color2 = amount == 0 ? 0 : static_cast<uint32_t>(std::min(amount, 255)) << 24 | 0xffffff;
}

void LitbusGuns::playList(Image& image, const Image::ListKey* keys, const Image::ListPart* parts) const {
    image.list = {};
    image.list.parts = parts;
    image.list.next = keys;
    image.list.until = engine_.motion.now;
    if (keys->part < 0) return;
    const Image::ListPart& first = parts[keys->part];
    image.setSource(first.x, first.y, first.width, first.height);
    image.list.alpha = keys->alpha;
}

void LitbusGuns::slideToX(Image& image, float x, int frames) { image.moveSlotTo(0, x, image.place[0].y.value(), frames, -1); }

void LitbusGuns::quake(float size) { engine_.screen().layer(0).shake[0].setQuake(engine_.motionRules, 1, 6, size, 0, 1, 1, 0.0f); }

void LitbusGuns::lifeBar(Image& bar) const {
    bar.setSource(0, 0, real(bar.canvasWidth() * variable(kLife) / kLifeWhole), real(bar.canvasHeight()));
}

void LitbusGuns::holdGun(Image& cross, Image& gun, float x, float y) const {
    middleAt(cross, x, y);
    const float low = y * 0.125f;
    const float across = (x - real(engine_.width / 2)) / 1.5f;
    gun.setSize(gun.canvasWidth(), gun.canvasHeight() - static_cast<int>(low / 5.0f));
    const float top = real(engine_.height - static_cast<int>(gun.height)) + low + 26.0f;
    gun.setPlace(real(engine_.width / 2 - gun.canvasWidth() / 2) + across, top);
    turnTo(gun, across * 0.0625f, gun.canvasWidth() / 2, gun.canvasHeight());
}

std::array<float, 2> LitbusGuns::insideOf(float x, float y) const {
    x = std::max(x, 0.0f);
    y = std::max(y, 80.0f);
    if (real(engine_.width) < x) x = real(engine_.width - 1);
    return {x, std::min(y, real(engine_.height - 60))};
}

// ---- the player's strength comes back

float GunNewsSize::at(int now) {
    struct SizeKey {
        float until, size, easing;
    };
    constexpr std::array<SizeKey, 3> kKeys{{{3150.0f, 1.0f, 2.0f}, {5000.0f, 5.0f, 1.0f}, {-1.0f, -1.0f, -1.0f}}};  // 0x897c10, 0x897ce0
    if (runs && to <= now) {
        const SizeKey& key = kKeys[static_cast<size_t>(next)];
        if (key.until >= 0.0f) {
            from = std::exchange(to, static_cast<int>(key.until));
            before = std::exchange(after, key.size);
            easing = static_cast<int>(key.easing);
            ++next;
        } else {
            runs = false;
        }
    }
    if (!runs) return after;
    const int gone = now - from, length = to - from;
    const float by = after - before;
    float size = (real(gone) * by) / real(length) + before;
    if (easing == 1) {
        const float first = 1.0f - std::fabs(sine((real(length - gone) * kPi) / real(length * 2)));
        size = (1.0f - std::fabs(sine((1.0f - first) * kPi * 0.5f))) * by + before;
    } else if (easing == 2) {
        size = std::fabs(sine((real(gone) * kPi) / real(length * 2))) * by + before;
    }
    return size;
}

void LitbusGuns::gather(int amount, bool onlyJust) {
    if (variable(kMayGrowStrong) == 0) return;
    const int gathered = variable(kGathered) + amount;
    if (onlyJust ? gathered == kEnough : gathered >= kEnough) goodNews();
    setVariable(kGathered, std::min(gathered, kEnough));
}

void LitbusGuns::goodNews() {
    strongSince_ = milliseconds();
    beat_ = 0;
    newsVoice_ = chance_.next() % 6 + 0xa0fb;
    engine_.loader->queue(FileKind::Voices, newsVoice_);
    engine_.loader->queue(FileKind::Effects, 0x31348);
}

void LitbusGuns::bringNews(int x) {
    showWord(3);
    showAs(*news_, 60, 0, 0);
    news_->setPlace(x, 0);
    const auto y = [&](int height) { return real(engine_.height * height / 448); };
    // The exe has the frames and the easing the wrong way round: it is there after a few.
    newsWay_ = {MoveKey{2.0f, 212.0f, y(186), 84.0f}, MoveKey{1.0f, 212.0f, y(74), 51.0f}, MoveKey{2.0f, 212.0f, y(-34), 54.0f}, MoveKey{1.0f, 212.0f, y(10), 103.0f},
                MoveKey{-1.0f, 212.0f, y(10), -1.0f}};
    moveAlong(*news_, newsWay_);
    newsSince_ = milliseconds();
    newsSize_ = {};
    newsSize_.runs = true;
}

bool LitbusGuns::newsStands() const { return !newsSize_.runs && !slides(*news_); }

void LitbusGuns::growNews() {
    if (!newsSize_.runs || !news_) return;
    const float size = newsSize_.at(static_cast<int>(milliseconds() - newsSince_));
    if (newsSize_.runs) zoomAt(news_->scale, size, size, real(news_->canvasWidth() / 2), real(news_->canvasHeight() / 2));
}

// 0x5f1500, 0x5fc290: how much he has gathered, and how they beat then.
void LitbusGuns::drawHearts(Image& heart, const Image& frame, bool beating, bool ofRange) {
    constexpr std::array<int, 6> kBeats{0, 140, 310, 460, 620, 790};
    if (variable(kMayGrowStrong) == 0) return;
    const int now = static_cast<int>(milliseconds() - strongSince_);
    if (beat_ >= 0 && kBeats[at(beat_)] <= now) {
        playSound(0x31347);
        beat_ = beat_ + 1 < static_cast<int>(kBeats.size()) ? beat_ + 1 : -1;
    }
    heart.visible = true;
    // Once where nobody sees it, 0x5f1677: this drawing takes the picture's step, which would put the first one's size back.
    heart.setPlace(0, -100);
    heart.draw(255);
    const int alpha = static_cast<int>(frame.params.color[0] >> 24);
    const int gathered = variable(kGathered), full = gathered / 4, part = gathered % 4;
    for (int i = 0; i < 5; ++i) {
        heart.setSource(0, 0, 44, 34);  // 0x80c870, 0x80c878; 0x80c930, 0x80c938
        heart.setPlace(260 + i * 46, 48);
        float size = 1.0f;
        if (beating) {
            // They beat one after the other.
            const int gone = std::max(now - i * 128, 0), length = 640 + i * 128;
            if (gone < length) size = std::fabs(sine((real(gone) * kPi) / real(length)) * (real(i) * 0.4f + 2.0f)) * 0.5f + 1.0f;
            if (ofRange) whiten(heart, 32 - static_cast<int>(sine((real(gone) * kPi) / 1000.0f) * -32.0f));
        }
        heart.setScale(size);  // 0x45e8e0: for this tick, whose step is done (0x458a30, +0x588)
        if (i < full) {
            heart.draw(alpha);
            heart.setSource(0, 48, 44, 34);
        } else if (i == full && part != 0) {
            if (!ofRange) heart.draw(alpha);
            heart.setSource(0, 48, real(part * 40 / 4 + 2), 34);
        }
        heart.draw(alpha);
    }
    heart.visible = false;
}

void LitbusGuns::playShot(Image& image) const { playList(image, kFlashKeys.data(), kFlashParts.data()); }

ShotTarget LitbusGuns::shotAt(const Image& image, float angle) {
    return {static_cast<int>(image.place[2].x.value() + image.place[0].x.value()), static_cast<int>(image.place[2].y.value() + image.place[0].y.value()),
            static_cast<int>(image.width), static_cast<int>(image.height), static_cast<int>(image.sourceX), static_cast<int>(image.sourceY),
            image.canvasWidth(), angle, image.turn[2].centreX, image.turn[2].centreY};
}

void LitbusGuns::cutOut(Image& image, const std::array<int, 6>& cut) {
    image.setCentre(real(cut[0]), real(cut[1]));
    image.setSource(real(cut[2]), real(cut[3]), real(cut[4]), real(cut[5]));
}

void LitbusGuns::moveAlong(Image& image, std::span<const MoveKey> keys) const {
    const MoveKey& first = keys.front();
    if (first.frames < 0.0f) {
        image.place[0].put(first.x, first.y);
        return;
    }
    image.moveSlotTo(0, first.x, first.y, static_cast<int>(first.frames), -1);
    image.move[0].kind = static_cast<int16_t>(static_cast<int>(first.kind));
    image.move[0].keys = keys.subspan(1);
}

// ---- those who are left

void LitbusGuns::takeShooters(ImageList& list, int count) {
    Image& figure = open(list, 0x638d);
    shooters_.assign(at(count), nullptr);
    startY_.assign(at(count), 0.0f);
    for (size_t i = shooters_.size(); i-- > 0;) shooters_[i] = &list.add(figure);
    hurt_ = &open(list, 0x638f);
}

void LitbusGuns::showShooters(std::span<bool> columns) {
    int column = 0;
    for (int i = 0; i < shooterCount(); ++i) {
        column = gunColumnOf(i, column, columns, random_);
        Image& one = *shooters_[at(i)];
        showAs(one, 0, 0, 0);
        const int down = random_.next() % 32, across = random_.next() % 30;
        one.setMiddle((across + column * 60 + 15) * engine_.width / 800, engine_.height / 2 - 32 + down);
        startY_[at(i)] = one.place[0].y.value();
    }
}

void LitbusGuns::letShoot() {
    for (int i = 0; i < shooterCount(); ++i) {
        Image& one = *shooters_[at(i)];
        one.wait = real(i * 30);
        const int x = (random_.next() % 240 - 120) * 1280 / 960 - static_cast<int>(one.width) / 2 + engine_.width / 2;
        one.moveTo(x, engine_.height * -60 / 448, 12, 0);
        one.alpha.delay = real(i * 30 + 12);
        zoomAt(one.scale, 1.0f, 1.0f, 0.0f, 0.0f);
        zoomOver(one.scale, 1.75f, 1.75f, one.width * 0.5f, 0.0f, hurried() ? 0 : 12, 0, 0);
        one.fadeOut(10);
    }
}

bool LitbusGuns::shotsFly() {
    bool any = false;
    for (int i = 0; i < shooterCount(); ++i) {
        Image& one = *shooters_[at(i)];
        if (startY_[at(i)] != 0.0f) {
            const float from = startY_[at(i)];
            one.setScale((one.place[0].y.value() - from) / (100.0f - from) + 1.0f);
            if (!slides(one)) {
                startY_[at(i)] = 0.0f;
                quake(20.0f);
                playSound(0x31346);
                speak(painVoice());
                showAs(*hurt_, 0, 0, 0);
                playList(*hurt_, kHurtKeys.data(), kHurtParts.data());
                const int y = random_.next() % 182 + 440;
                hurt_->setPlaceMixed(real(static_cast<int>(one.width) >> 1) + one.place[0].x.value(), y);
                zoomAt(hurt_->scale, 3.0f, 3.0f, 0.0f, 0.0f);
                hurt_->alpha.delay = 12.0f;
                hurt_->fadeOut(3);
                red_.put(0x80);
                red_.fall(6);
                const int life = std::max(variable(kLife) - 80, 0);
                tired();
                setVariable(kLife, life);
                showLife(life);
            }
        }
        any = any || isThere(one);
    }
    return any;
}

}  // namespace nyan::luca
