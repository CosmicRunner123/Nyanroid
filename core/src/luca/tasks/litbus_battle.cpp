// The battle page of Little Busters!: its pictures, and what each BATTLE command does. Frame by frame it goes on in
// litbus_battle_run.cpp, and litbus_battle_draw.cpp draws it. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_battle.hpp"

#include <algorithm>
#include <cstdio>

#include "nyan/luca/battle_rules.hpp"
#include "nyan/luca/battle_words.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/litbus_battle_pages.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr float kMiddleOfThing = 60.0f;  // 0x7bfbd0

// Script variables, one after the other for the two sides.
constexpr int kVarPerson = 0x1818, kVarWeapon = 0x181e, kVarDrumCount = 0x186e, kVarDrums = 0x1887, kVarThing = 0x1fe2, kVarDrumThings = 0x566a,
              kVarCurve = 0x1983, kVarPlace = 0x1933, kVarCat = 0x1795, kVarStranger = 0x179a, kVarMask = 0x17a1, kVarOtherLook = 0x3eb;
constexpr int kPlacesPerDrum = 30;

// Pictures and sounds.
constexpr int kThingPictures = 0x7648, kSheet = 0x755e, kLetterSheet = 0x755c, kArrow = 0x755d, kNames[2] = {0x760d, 0x760f}, kRankPlate = 0x7611,
              kRankNumbers = 0x7612, kTurnNumbers = 0x7613, kGround = 0x75ce, kGroundFrame = 0x75d3, kStockPlate = 0x76d1, kStockDigits = 0x76d2,
              kHearts = 0x76d3, kBlow = 0x7560, kStrongBlow = 0x7562, kSideBlow = 0x7563, kBurst = 0x7565, kBanner = 0x75df, kBroken = 0x75e4;
constexpr int kDrumSound = 0x314fb, kDrumStopSound = 0x314fc;

// Tables of the exe.
constexpr uint32_t kPortraits = 0x7a5ac8, kAttackers = 0x7a5b78, kAttackers2 = 0x7a5b10, kAttackersOther = 0x7a5b00, kPoses = 0x7a5cb0,
                   kVictims = 0x7a5da0, kVictims2 = 0x7a5d38, kVictimsOther = 0x7a5ccc, kVictimsCat = 0x7a5cd8, kCats = 0x769760,
                   kFifthsPictures = 0x7c0650, kPersonNames = 0x769770, kItemNames = 0x7697f0, kDescriptions = 0x769c38, kDigits = 0x7a2b20;
constexpr uint32_t kGirlsDescription[2] = {0x7a4518, 0x7a4548}, kThrowsIn[2] = {0x7a28e0, 0x7a2908}, kEmpty = 0x794e04;

constexpr int kStanding = 6;  // the pose that goes by the weapon

}  // namespace

LitbusBattle::LitbusBattle(Engine& engine)
    : LitbusEffect(engine), scene_(engine), front_(engine), cursor_(engine), letterIcons_(engine), says_{Text(engine), Text(engine)},
      names_{Text(engine), Text(engine), Text(engine), Text(engine)}, descriptions_{Text(engine), Text(engine), Text(engine), Text(engine)} {
    usesPhases = true;
    rule(TaskRule::NoRewinding) = true;
    scene_.smooth = front_.smooth = 0;  // 0x56fdea, 0x56fdf4
}

std::u16string LitbusBattle::wide(uint32_t address) const { return utf8ToUtf16(engine_.exe->wideString(address)); }

std::u16string LitbusBattle::wideAt(uint32_t table, int index) const {
    return wide(engine_.exe->u32(table + 4 * static_cast<uint32_t>(index)));
}

// ---- LitbusNames: the popups ask for them, whether the page is open or not

std::u16string LitbusBattle::itemName(int item, int language) const {
    const BattleWords::Thing* const thing = script().commands().battleWords.thing(item);
    return thing ? thing->name[static_cast<size_t>(language)] : std::u16string();
}

int LitbusBattle::itemColour(int item) const {
    const BattleWords::Thing* const thing = script().commands().battleWords.thing(item);
    return thing ? thing->icon : 0;
}

// 0x57b5e0, with " " or whatever stands at 0x7685f8 between the two words in English.
std::u16string LitbusBattle::titleOf(int person, int language) const {
    return script().commands().battleWords.title(variable(0x1f51 + person), variable(0x1f60 + person), language, wide(0x7685f8));
}

// ---- which picture: by the person, the pose and the weapon's class; three persons have more than one look

int LitbusBattle::attackerPicture(Context& c, int person, int pose, int weapon) const {
    const ExeImage& exe = *engine_.exe;
    const auto at = [&](uint32_t table, int i) { return exe.i32(table + 4 * static_cast<uint32_t>(i)); };
    if (pose == kStanding) pose = at(kPoses, weapon);
    if (person >= 13) return at(kAttackersOther, c.read(kVarStranger));
    int picture = at(kAttackers, pose + 6 * person);
    if (picture == 0) picture = at(kAttackers2, (weapon >= 5 ? 1 : 0) + 2 * person);
    if (person == 8) picture += at(kCats, c.read(kVarCat));
    if (person == 12) picture += c.read(kVarMask);
    return picture;
}

int LitbusBattle::victimPicture(Context& c, int person, int pose, int weapon) const {
    const ExeImage& exe = *engine_.exe;
    const auto at = [&](uint32_t table, int i) { return exe.i32(table + 4 * static_cast<uint32_t>(i)); };
    if (pose == kStanding) pose = at(kPoses, weapon);
    if (person >= 13) return at(kVictimsOther, c.read(kVarStranger));
    int picture = at(kVictims, pose + 6 * person);
    if (picture == 0) picture = at(kVictims2, (weapon >= 5 ? 1 : 0) + 2 * person);
    if (person == 5 && c.read(kVarOtherLook) != 0) return pose < 4 ? at(kFifthsPictures, pose) : pose == 4 ? 0x2a46 : 0x2a2e;
    if (person == 8) return at(kVictimsCat, pose + 6 * at(kCats, c.read(kVarCat)));
    return picture;
}

int LitbusBattle::portrait(Context& c, int person, int side) const {
    const ExeImage& exe = *engine_.exe;
    if (person < 0 || person >= 14) return 0;
    const int picture = exe.i32(kPortraits + 4 * static_cast<uint32_t>(person)) + side;
    if (person == 5) return c.read(kVarOtherLook) != 0 ? picture + 2 : picture;
    if (person == 8) return picture + 2 * exe.i32(kCats + 4 * static_cast<uint32_t>(c.read(kVarCat)));
    if (person == 13) return picture + 2 * c.read(kVarStranger);
    return picture;
}

int LitbusBattle::attackerOf(Context& c, int side, int pose) const {
    return attackerPicture(c, c.read(kVarPerson + side), pose, c.read(kVarWeapon + side));
}

int LitbusBattle::victimOf(Context& c, int side, int pose) const {
    return victimPicture(c, c.read(kVarPerson + side), pose, c.read(kVarWeapon + side));
}

// ---- files

void LitbusBattle::filesOf(int command, Context& c, FileList& files) {
    const auto picture = [&](int id) {
        if (id > 0) files.add(FileKind::Images, id);
    };
    const auto pictures = [&](int from, int to) {
        for (int id = from; id <= to; ++id) picture(id);
    };
    const auto attacker = [&](int side, int pose) { picture(attackerOf(c, side, pose)); };
    const auto victim = [&](int side, int pose) { picture(victimOf(c, side, pose)); };
    switch (command) {
        case -1: picture(c.records.picture(0, 0).picture); break;
        case 1:
            picture(c.records.picture(0, 0).picture);
            for (int side = 0; side < 2; ++side) picture(portrait(c, c.read(kVarPerson + side), side));
            picture(kLetterSheet);
            pictures(0x75ce, 0x75d4);
            for (const int id : {kSheet, kArrow, kNames[0], kNames[1], kRankPlate, kRankNumbers, kTurnNumbers}) picture(id);
            pictures(0x76d1, 0x76d3);
            if (c.read(kVarDrums) == 1) {
                files.add(FileKind::Effects, kDrumSound);
                files.add(FileKind::Effects, kDrumStopSound);
            } else {
                for (int side = 0; side < 2; ++side)
                    if (const int thing = c.read(kVarThing + side); thing != -1) picture(kThingPictures + thing);
            }
            break;
        case 10:
            for (int side = 0; side < 2; ++side)
                for (int i = 0; i < c.read(kVarDrumCount + side); ++i) picture(kThingPictures + c.read(kVarDrumThings + kPlacesPerDrum * side + i));
            files.add(FileKind::Effects, kDrumSound);
            break;
        case 11: files.add(FileKind::Effects, kDrumStopSound); break;
        case 200: case 202: attacker(kLeft, kStanding), victim(kRight, kStanding); break;
        case 201: attacker(kRight, kStanding), victim(kLeft, kStanding); break;
        case 203: case 213: case 215: victim(kRight, kStanding); break;
        case 210: attacker(kLeft, kStanding); break;
        case 211: victim(kLeft, kStanding); break;
        case 212: attacker(kRight, kStanding); break;
        case 220: attacker(kLeft, 3); break;
        case 221: victim(kLeft, 3); break;
        case 222: attacker(kRight, 3); break;
        case 223: victim(kRight, 3); break;
        case 230: attacker(kLeft, 4); break;
        case 231: victim(kLeft, 4); break;
        case 232: attacker(kRight, 4); break;
        case 233: victim(kRight, 4); break;
        case 240: case 241: picture(c.operands().u16()), picture(c.operands().u16()); break;
        case 242: case 243: case 244: case 245: picture(c.operands().u16()); break;
        case 260: attacker(kLeft, 5); break;
        case 261: victim(kLeft, 5); break;
        case 262: attacker(kRight, 5); break;
        case 263: victim(kRight, 5); break;
        case 300:
            switch (c.value()) {
                case 0: picture(kBlow); break;
                case 1: picture(kStrongBlow); break;
                case 2: picture(kSideBlow + c.random.next() % 2); break;
                case 3: picture(kBurst); break;
                default: break;
            }
            break;
        case 500: pictures(kBanner, 0x75e3); break;
        case 510: picture(kBroken); break;
        default: break;
    }
}

bool LitbusBattle::ahead(Context& walker) {
    const int command = walker.operands().i16();
    FileList wanted;
    {
        Context copy(walker);  // the numbers that 400 and 420 have are read once more
        filesOf(command, copy, wanted);
        if (command == 300) walker.random = copy.random;  // the exe draws in the walker
    }
    wanted.requestOnly(*engine_.loader);
    if (command == kCounts) {
        const int side = walker.value(), row = walker.value();
        const bool down = walker.value() != 0;
        const int count = walker.value(), number = 0x2000 + side + 2 * row;
        walker.write(number, walker.read(number) + (down ? -count : count));
    } else if (command == kGauge) {
        const int which = walker.value(), goal = walker.value();
        walker.write(0x1ffc + which, goal);
    }
    return command == kDrumsRun;
}

// Only two scripts of the battles are walked through for their files; Nyanroid's look ahead gets to them by itself.
void LitbusBattle::init() {}

// ---- the start

void LitbusBattle::makeTexts() {
    if (letterIcons_.stateNow() == -1)
        if (const std::optional<int> id = engine_.files->find(FileKind::Images, "PARTS/EXTFONT01")) letterIcons_.open(*id);
    if (cursor_.stateNow() == -1)
        if (const std::optional<int> id = engine_.files->find(FileKind::Images, "PARTS/CURSOR")) cursor_.open(*id);
    const std::u16string empty = wide(kEmpty);
    for (size_t l = 0; l < says_.size(); ++l) {
        Text& text = says_[l];
        text.create(884, 8, 800, 3);
        text.baseSize = l == 0 ? 28 : 24;
        text.lineSpacing = l == 0 ? 4 : 7;
        text.setStyle(Text::kShadow, 0xff000000, 0x80);
        text.x = 190;
        text.y = 436;
        TextIcons& icons = text.icons[0];  // 0x47cd50
        icons.loaded = letterIcons_.stateNow() != -1;
        icons.picture = letterIcons_.textures[0].texture();
        icons.first = 0;
        icons.width = icons.height = 18;
        icons.count = icons.loaded ? static_cast<int16_t>(letterIcons_.canvasWidth() / 18) : int16_t{0};
        icons.outlined = 1;
        icons.coloured = 0;
        for (int i = 0; i < 4; ++i) text.setText(empty, -1);
    }
    for (Text& text : names_) {
        text.create(284, 2, 200, 0);
        text.baseSize = 20;
        text.centred = true;
    }
    for (Text& text : descriptions_) {
        text.create(528, 3, 300, 0);
        text.baseSize = 24;
        text.setStyle(Text::kShadow, 0xff000000, 0x80);
    }
}

void LitbusBattle::onStart() {
    if (!looked_) look_ = readBattleLook(*engine_.exe);
    looked_ = true;
    engine_.tasks->findActive();
    state_ = kIdle;
    letterKind_ = letterStep_ = letterCount_ = 0;
    makeTexts();
    reveal_.setting = engine_.options->textSpeed;
    reveal_.rules = TextRules::littleBusters();
    scrolled_ = 0;
    scrolling_ = false;
    random_ = RandomGenerator(seedNow());
    victimShakes_.steps = groundShakes_.steps = nullptr;
    shows_ = false;
    drumsTurn_ = false;
    countSide_ = countRow_ = -1;
    countSign_ = 0;
    autoLeft_ = 0;
    clearHurry();
}

void LitbusBattle::resetFields() {
    // The fades belong to the page's parts, which are put back when it closes (their slot 3, 0x499530).
    black_.reset();
    white_.reset();
    reveal_.forget();
    victimShakes_.steps = groundShakes_.steps = thingShakes_.steps = nullptr;
    victoryStep_ = 0;
    letterStep_ = 0;
    shows_ = false;
    sheet_ = victim_ = attacker_ = turn_ = ground_ = groundFrame_ = blow_ = countArrow_ = hearts_ = letterSheet_ = stockPlate_ = stockDigits_ = banner_ =
        petals_ = victoryWord_ = victoryStar_ = victoryFlash_ = broken_ = nullptr;
    top_ = bottom_ = mark_ = digits_ = nullptr;
    portraits_ = personNames_ = rankPlates_ = ranks_ = things_ = {};
    barFrames_ = bars_ = barGrounds_ = drumGrounds_ = drumRings_ = drumPlates_ = descriptionBoxes_ = boxes_ = plates_ = {};
    letters_ = {};
    petal_ = {};
    hands_ = {};
    for (std::unique_ptr<Context>& context : private_) context.reset();
    script_ = nullptr;
}

bool LitbusBattle::rebuild() {
    end();
    return false;
}

void LitbusBattle::beforeFibers() {
    // (the reading time [0x8bbf40] = the setting * 30 is LogVoice's here, too)
    engine_.logVoice().setReadingTime(engine_.options->baseWait * 30);
    if (startedWithParents() && state_ >= kScrollFirst && state_ <= kScrollLast) return;
    if (!hasFocus() || !engine_.languageIndicator().nextLanguage()) return;
    if (reveal_.running()) reveal_.finish(true);
}

// ---- the page

void LitbusBattle::openPictures() {
    Context& c = *script_;
    const auto piece = [&](ImageList& list, float u, float v, float w, float h) {
        ImageRef& ref = list.add(*sheet_);
        ref.setSource(u, v, w, h);
        return &ref;
    };
    const auto openOrNothing = [&](int id) { return id > 0 ? &open(scene_, id) : &scene_.add(); };
    sheet_ = &open(scene_, kSheet);
    victim_ = &scene_.add();
    top_ = piece(scene_, 0, 0, 1280, 105);
    for (int side = 0; side < 2; ++side) portraits_[static_cast<size_t>(side)] = openOrNothing(portrait(c, c.read(kVarPerson + side), side));
    for (Image*& plate : rankPlates_) plate = &open(scene_, kRankPlate);
    for (Image*& rank : ranks_) rank = &open(scene_, kRankNumbers);
    for (size_t side = 0; side < 2; ++side) {
        barFrames_[side] = piece(scene_, side == 0 ? 6 : 496, 157, 457, 24);
        bars_[side] = piece(scene_, side == 0 ? 10 : 499, 136, 450, 18);
        barGrounds_[side] = piece(scene_, side == 0 ? 10 : 497, 112, 452, 18);
    }
    bottom_ = piece(scene_, 0, 585, 1280, 88);
    for (size_t side = 0; side < 2; ++side) personNames_[side] = &open(scene_, kNames[side]);
    turn_ = &open(scene_, kTurnNumbers);
    ground_ = &open(scene_, kGround);
    groundFrame_ = &open(scene_, kGroundFrame);
    mark_ = &scene_.add(cursor_);
    blow_ = &scene_.add();
    for (size_t side = 0; side < 2; ++side) {
        drumGrounds_[side] = piece(scene_, 1149, 118, 127, 128);
        drumRings_[side] = piece(front_, 1000, 112, 138, 138);
    }
    drumPlates_[0] = piece(front_, 574, 187, 295, 86);
    drumPlates_[1] = piece(front_, 574, 275, 295, 86);
    descriptionBoxes_[0] = piece(scene_, 2, 369, 564, 112);
    descriptionBoxes_[1] = piece(scene_, 574, 369, 564, 112);
    boxes_[0] = piece(scene_, 2, 491, 474, 92);
    boxes_[1] = piece(scene_, 388, 484, 386, 92);
    for (int side = 0; side < 2; ++side) {
        const int thing = c.read(kVarThing + side);
        things_[static_cast<size_t>(side)] = c.read(kVarDrums) == 1 || thing == -1 ? &scene_.add() : openOrNothing(kThingPictures + thing);
        plates_[static_cast<size_t>(side)] = piece(scene_, side == 0 ? 2 : 291, 189, 277, 172);
    }
    hearts_ = &open(scene_, kHearts);
    digits_ = &scene_.add(*sheet_);
    countArrow_ = &open(scene_, kArrow);
    attacker_ = &scene_.add();
    letterSheet_ = &open(front_, kLetterSheet);
    for (ImageRef*& letter : letters_) letter = &front_.addRef();
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < std::min(c.read(kVarDrumCount + side), kPlacesPerDrum); ++i)
            hands_[static_cast<size_t>(side)][static_cast<size_t>(i)] = &scene_.add();
    stockPlate_ = &open(scene_, kStockPlate);
    stockDigits_ = &open(scene_, kStockDigits);
    banner_ = &front_.add();
    petals_ = &front_.add();
    for (ImageRef*& petal : petal_) petal = &front_.addRef();
    victoryWord_ = &front_.add();
    victoryStar_ = &front_.add();
    victoryFlash_ = &front_.add();
    broken_ = &front_.add();
}

void LitbusBattle::placePictures() {
    const auto put = [](Image& image, int x, int y, int frames) {
        showAs(image, frames, 0, 0);
        image.setPlace(x, y);
    };
    const auto cut = [](Image& image, const BattleLetters::Cut& part) { image.setSource(part.u, part.v, part.w, part.h); };
    const auto person = [&](int side) { return static_cast<size_t>(std::clamp(variable(kVarPerson + side), 0, 14)); };
    put(*top_, 0, 0, 1);
    put(*turn_, 617, 51, 1);
    put(*portraits_[0], 0, 0, 1);
    put(*portraits_[1], 1054, 0, 1);
    showAs(*personNames_[0], 1, 0, 0);
    cut(*personNames_[0], look_.names[person(0)]);
    personNames_[0]->setPlace(165, 83);
    showAs(*personNames_[1], 1, 0, 0);
    cut(*personNames_[1], look_.names[person(1)]);
    personNames_[1]->setPlaceMixed(1115.0f - personNames_[1]->width, 83);
    const LitbusBattleVs* const versus = battlePage<LitbusBattleVs>(engine_);
    if (versus && versus->ranked()) {
        put(*rankPlates_[0], 186, 30, 1);
        put(*rankPlates_[1], 1008, 30, 1);
        for (int side = 0; side < 2; ++side) {
            const int place = std::clamp(variable(kVarPlace + variable(kVarPerson + side)), 0, 14);
            cut(*ranks_[static_cast<size_t>(side)], look_.ranks[static_cast<size_t>(place)]);
            put(*ranks_[static_cast<size_t>(side)], side == 0 ? 246 : 1068, 30, 1);
        }
    }
    // (The exe shows these at a first place and moves them on at once.)
    const int frames = hurried() ? 1 : 20;
    groundFor(-1);
    put(*barFrames_[0], 166, 52, frames);
    put(*barGrounds_[0], 170, 55, frames);
    put(*bars_[0], 170, 55, frames);
    put(*barFrames_[1], 656, 52, frames);
    put(*barGrounds_[1], 657, 55, frames);
    put(*bars_[1], 657, 55, frames);
    put(*ground_, 64, 556, frames);
    put(*groundFrame_, 225, 556, frames);
    put(*bottom_, 0, 633, frames);
    put(*drumGrounds_[0], 93, 241, frames);
    put(*drumRings_[0], 88, 235, frames);
    put(*drumPlates_[0], 72, 172, frames);
    put(*plates_[0], 17, 375, frames);
    descriptionBoxes_[0]->setPlace(300, 230);
    put(*drumGrounds_[1], 1059, 241, frames);
    put(*drumRings_[1], 1054, 235, frames);
    put(*drumPlates_[1], 912, 172, frames);
    put(*plates_[1], 986, 375, frames);
    descriptionBoxes_[1]->setPlace(416, 350);
    for (int side = 0; side < 2; ++side) {
        const Image& box = *descriptionBoxes_[static_cast<size_t>(side)];
        for (int l = 0; l < 2; ++l) {
            Text& text = descriptionText(side, l);
            text.x = static_cast<int>(box.place[0].x.value()) + (side == 0 ? 22 : 16);
            text.y = static_cast<int>(box.place[0].y.value()) + 16;
        }
    }
    for (int side = 0; side < 2; ++side) {
        const size_t s = static_cast<size_t>(side);
        const int thing = variable(kVarThing + side);
        if (thing >= 0) {
            if (wideAt(kItemNames, thing * 2 + (english() ? 1 : 0)).empty() && things_[s]->visible) things_[s]->leavesAtEnd ? things_[s]->drop() : things_[s]->init();
            if (variable(kVarDrums) != 1) {
                showThing(side, false);
                for (int l = 0; l < 2; ++l) {
                    nameText(side, l).setText(wideAt(kItemNames, thing * 2 + l), -1);
                    placeName(side, l);
                }
            }
        }
        drumPlace_[s] = 0.0f;
        drumSpeed_[s] = battle_drum::kFastest;
    }
    areas_.~TouchAreas();
    new (&areas_) TouchAreas;
    const float top = groundFrame_->place[0].y.value(), across = static_cast<float>(engine_.width);
    areas_.add(0, {0.0f, 0.0f, across, top});
    areas_.add(1, {0.0f, top, across, groundFrame_->height});
}

void LitbusBattle::showThing(int side, bool atOnce) {
    Image& thing = *things_[static_cast<size_t>(side)];
    const Image& ground = *drumGrounds_[static_cast<size_t>(side)];
    showAs(thing, atOnce ? 0 : hurried() ? 1 : 20, 0, 0);
    thing.setCentre(kMiddleOfThing, kMiddleOfThing);
    thing.setPlace(ground.place[0].x.value() + 66.0f, ground.place[0].y.value() + 66.0f);
}

// In 0x571ef0 and 0x573b30: in the middle of the name plate above the drum.
void LitbusBattle::placeName(int side, int language) {
    Text& text = nameText(side, language);
    const Image& plate = *drumPlates_[static_cast<size_t>(side)];
    text.y = static_cast<int>(plate.place[0].y.value()) - text.textHeight() / 2 + 30;
    text.x = static_cast<int>(plate.place[0].x.value()) + 4;
}

bool LitbusBattle::onOpen() {
    if (files.wait(*engine_.loader) || screenChanges()) return true;
    if (step == 0) {
        openPictures();
        const int picture = script_->records.picture(0, 0).picture;
        if (engine_.screen().picture(0, 0).picture != picture) engine_.screen().showPicture(picture, 12);
        shows_ = true;
        placePictures();
        ++step;
    }
    if (step == 1) {
        ++step;
        if (stillMoves(scene_)) return true;
    }
    if (stillMoves(scene_)) return true;
    goOn();
    return false;
}

// 0x57aad0: some things are nothing but a stick in a girl's hands.
std::u16string LitbusBattle::description(int side, int language) const {
    const int person = script_->read(kVarPerson + side);
    const int thing = variable(kVarThing + side);
    const bool girl = (person >= 0 && person <= 5) || person == 11 || person == 12;
    if (girl && (thing == 0x20 || thing == 0x21)) return wide(kGirlsDescription[language]);
    return wideAt(kDescriptions, thing * 2 + language);
}

// ---- the commands

bool LitbusBattle::victimStands(Context& c) {
    if (hurried() || !slides(*victim_)) return true;
    c.repeat();
    return false;
}

bool LitbusBattle::nothingSaid(Context& c) {
    if (!talks()) return true;
    c.repeat();
    return false;
}

int LitbusBattle::speed() const { return english() ? 8 : 16; }

// The line of ground the attacker stands on: 0 the left one's, 1 the right one's, -1 none.
void LitbusBattle::groundFor(int who) {
    const int row = ground_->canvasHeight() / 3;
    ground_->setSource(0.0f, static_cast<float>(row * (who == 0 ? 1 : who == 1 ? 2 : 0)), static_cast<float>(ground_->canvasWidth()), static_cast<float>(row));
}

void LitbusBattle::put(Image& image, int id) {
    if (id > 0) take(image, id);
    if (const int curve = variable(kVarCurve); curve != 0) image.setCurve(static_cast<uint8_t>(curve));
}

void LitbusBattle::attackerStands(int id) {
    put(*attacker_, id);
    attacker_->setPlace(0, 490);
    showAs(*attacker_, 0, 0, 0);
}

void LitbusBattle::victimStandsAt(int id) {
    put(*victim_, id);
    showAs(*victim_, 0, 0, 0);
    victim_->setPlace(engine_.width / 2, engine_.height);
}

void LitbusBattle::victimSlides(int from, int by) {
    victim_->setPlace(engine_.width / 2 + from, engine_.height);
    victim_->move[0].kind = 2;
    victim_->moveSlotTo(0, victim_->place[0].x.value() + static_cast<float>(by), victim_->place[0].y.value(), 30, 0);
}

int LitbusBattle::below(int most) { return most == 0 ? 0 : random_.next() % most; }

void LitbusBattle::startFromScript(ScriptVm& vm) {
    Context& c = *vm.asContext();
    const int command = c.operands().i16();
    if (jumping()) {
        c.running = true;
        return;
    }
    if (command == 1) {
        script_ = &script().context();
        const LitbusBattleVs* const versus = battlePage<LitbusBattleVs>(engine_);
        if ((versus && versus->startedWithParents()) || screenChanges()) {
            c.repeat();
            return;
        }
        Context copy(c);
        filesOf(command, copy, files);
        start();
        hold();
        return;
    }
    if (!sheet_) return;  // (the exe would crash: the page has not been opened)
    if (command < 0) {
        hold();
        black_.put(255);
        black_.rise(30);
        state_ = kLeaves;
        return;
    }
    {
        FileList wanted;
        Context copy(c);
        filesOf(command, copy, wanted);
        if (!wanted.allLoaded(*engine_.loader)) {
            wanted.requestOnly(*engine_.loader);
            c.repeat();
            return;
        }
    }
    const int width = engine_.width;
    // The pictures that come and stand: by then the script goes on in the same frame.
    const auto stands = [&](bool attacks, int id) {
        attacks ? attackerStands(id) : victimStandsAt(id);
        c.running = true;
    };
    const auto leaves = [&](Image& image) {
        image.fadeOut(60);
        state_ = kPicturesMove;
        hold();
    };
    switch (command) {
        case 2: case 3: case 4: case 5: {
            if (!nothingSaid(c)) return;
            lettersCome(command == 2 ? 0 : command == 3 ? 2 : command == 4 ? 3 : 1);
            state_ = kLettersMove;
            hold();
            break;
        }
        case 6:
            if (!nothingSaid(c)) return;
            if (letterStep_ == 2) letterStep_ = 3;
            state_ = kLettersMove;
            hold();
            break;
        case 10:
            if (nothingSaid(c)) drumsBegin();
            break;
        case 100:
            if (!nothingSaid(c)) return;
            for (Text& text : says_) text.clear();
            break;
        case 101:
            shout_ = c.operands().u16();
            if (!engine_.sound->voice(0).load(shout_)) {
                c.repeat();
                return;
            }
            [[fallthrough]];
        case 102:
            if (!nothingSaid(c)) return;
            if (state_ != kIdle) {
                c.repeat();
                return;
            }
            say(c, false);
            break;
        case 103:
            if (nothingSaid(c)) say(c, true);
            break;
        case 110: {  // until all is said
            SoundChannel& voice = engine_.sound->voice(0);
            const bool still = talks() || (state_ >= kScrollFirst && state_ <= kScrollLast);
            if (!still && !voice.busy()) return;
            if (voice.busy() && (hurried() || nextPressedWithWhole())) voice.stop(0);
            c.repeat();
            break;
        }
        case 111: case 112:  // until the player goes on
            if (!nothingSaid(c)) return;
            if (state_ >= kScrollFirst && state_ <= kScrollLast) {
                c.repeat();
                return;
            }
            showAs(*mark_, 0, 0, 0);
            mark_->setCells(32, 32, 0, 7, 40);
            state_ = command;
            hold();
            clearHurry();
            autoLeft_ = 0;
            break;
        case 113: {
            if (!nothingSaid(c) || hurried()) return;
            SoundChannel& channel = engine_.sound->effect(std::clamp(6 + c.value(), 0, 23));  // 0xa67d90 is the seventh
            if (!channel.busy()) return;
            c.repeat();
            if (hurried()) channel.stop(0);
            break;
        }
        case 114: {
            if (!nothingSaid(c)) return;
            SoundChannel& channel = engine_.sound->effect(std::clamp(6 + c.value(), 0, 23));
            if (channel.busy()) channel.stop(0);
            break;
        }
        case 200: case 201: {  // one before the other, who comes in
            if (!victimStands(c) || !nothingSaid(c)) return;
            const int side = command == 200 ? kLeft : kRight;
            groundFor(side);
            attackerStands(attackerOf(c, side, kStanding));
            put(*victim_, victimOf(c, 1 - side, kStanding));
            showAs(*victim_, 0, 0, 0);
            victimSlides(side == kLeft ? width : -width, side == kLeft ? -width : width);
            c.running = true;
            break;
        }
        case 202:
            if (!victimStands(c) || !nothingSaid(c)) return;
            groundFor(0);
            attackerStands(attackerOf(c, kLeft, kStanding));
            stands(false, victimOf(c, kRight, kStanding));
            break;
        case 203:
            if (!victimStands(c) || !nothingSaid(c)) return;
            groundFor(-1);
            attacker_->drop();
            stands(false, victimOf(c, kRight, kStanding));
            break;
        case 210: case 212: case 220: case 222: case 230: case 232: {
            const int side = command % 10 == 0 ? kLeft : kRight;
            groundFor(side);
            stands(true, attackerOf(c, side, command < 220 ? kStanding : command < 230 ? 3 : 4));
            break;
        }
        case 211: case 213: case 221: case 223: case 231: case 233:
            if (!victimStands(c)) return;
            stands(false, victimOf(c, command % 10 == 1 ? kLeft : kRight, command < 220 ? kStanding : command < 230 ? 3 : 4));
            break;
        case 214: groundFor(-1); break;
        case 215:
            if (!victimStands(c) || !nothingSaid(c)) return;
            put(*victim_, victimOf(c, kRight, kStanding));
            showAs(*victim_, 30, 0, 0);
            victimSlides(width, -width);
            hold();
            state_ = kPicturesMove;
            break;
        case 240: case 241: {
            if (!nothingSaid(c)) return;
            const int side = command == 240 ? kLeft : kRight;
            groundFor(side);
            const int first = c.operands().u16(), second = c.operands().u16();
            if (side == kLeft) {  // (the one who comes isn't shown anew)
                attackerStands(first);
                put(*victim_, second);
                victimSlides(width, -width);
            } else {
                put(*victim_, first);
                showAs(*victim_, 0, 0, 0);
                victimSlides(-width, width);
                attackerStands(second);
            }
            if (hurried()) c.running = true;
            break;
        }
        case 242:
            groundFor(0);
            stands(true, c.operands().u16());
            break;
        case 243:
            if (!victimStands(c)) return;
            groundFor(0);
            stands(false, c.operands().u16());
            break;
        case 244:
            if (!victimStands(c)) return;
            groundFor(1);
            stands(true, c.operands().u16());
            break;
        case 245:
            if (!victimStands(c)) return;
            groundFor(1);
            stands(false, c.operands().u16());
            break;
        case 250:
            if (!victimStands(c) || !nothingSaid(c)) return;
            groundFor(0);
            leaves(*attacker_);
            break;
        case 251: case 253:
            if (nothingSaid(c)) leaves(*victim_);
            break;
        case 252:
            if (!nothingSaid(c)) return;
            groundFor(1);
            leaves(*attacker_);
            break;
        case 260: case 262: {
            if (!nothingSaid(c)) return;
            const int side = command == 260 ? kLeft : kRight;
            groundFor(side);
            stands(true, attackerOf(c, side, 5));
            break;
        }
        case 261: case 263:
            if (!victimStands(c) || !nothingSaid(c)) return;
            stands(false, victimOf(c, command == 261 ? kLeft : kRight, 5));
            break;
        case 300:
            if (victimStands(c)) blow(c);
            break;
        case 301: case 302: {
            if (!victimStands(c)) return;
            const int kind = c.value();
            if (kind == 3) return flash();
            if (kind < 0 || kind > 3) return;
            if (command == 301) {
                victimShakes_.begin(look_.victim[static_cast<size_t>(kind)], milliseconds());
                c.running = true;
            } else {
                groundShakes_.begin(look_.ground[static_cast<size_t>(kind)], milliseconds());
            }
            break;
        }
        case 400:
            if (nothingSaid(c)) countBegins(c);
            break;
        case 410: {
            const int side = c.value() == 0 ? 0 : 1;
            const Image& ground = *drumGrounds_[static_cast<size_t>(side)];
            showAs(*hearts_, 0, 0, 0);
            cutsOver(*hearts_, look_.hearts);
            hearts_->setPlace(static_cast<int>(ground.drawX()) + 10, static_cast<int>(ground.drawY()) + 2);
            hearts_->list.hideAtEnd = 1;
            Context& main = script().context();
            const BattleTables tables = readBattleTables(*engine_.exe);
            BattleRules(tables, {[&](int32_t number) { return main.read(number); }, [&](int32_t number, int32_t value) { main.write(number, value); },
                                 main.random})
                .blows(side);
            c.running = true;
            break;
        }
        case 420:
            if (!nothingSaid(c)) return;
            gauge_ = c.value();
            gaugeGoal_ = c.value();
            hold();
            state_ = kGauge;
            break;
        case 500:
            if (!nothingSaid(c)) return;
            victoryBegins();
            hold();
            victorySince_ = clock();
            state_ = kVictory;
            break;
        case 510:
            if (nothingSaid(c)) thingBreaks();
            break;
        default: break;
    }
}

void LitbusBattle::drumsBegin() {
    groundFor(-1);
    if (isThere(*attacker_)) attacker_->fadeOut(1);
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < std::min(variable(kVarDrumCount + side), kPlacesPerDrum); ++i)
            if (Image* const hand = hands_[static_cast<size_t>(side)][static_cast<size_t>(i)])
                take(*hand, kThingPictures + variable(kVarDrumThings + kPlacesPerDrum * side + i));
    state_ = kDrumsRun;
    hold();
    drumsLeft_ = random_.between(60, 120);
    for (size_t l = 0; l < 2; ++l) {
        says_[l].clear();
        says_[l].setText(wide(kThrowsIn[l]), 0);
    }
    if (!hurried()) reveal_.start(said(), 0, 1, 1, speed());
}

// ---- what is said

// Two texts, for each language one, and a person after them; and so on until no person comes. Or a number, written in the
// characters the exe has for the digits. In 0x56c7ec and 0x56cc3e.
bool LitbusBattle::gather(Context& c, bool numbers) {
    toSay_ = {};
    OperandReader& in = c.operands();
    for (;;) {
        const std::u16string japanese = in.utf16Text().str();
        if (!in.present()) break;
        toSay_[0] += japanese;
        toSay_[1] += in.utf16Text().str();
        {
            OperandReader look = in;
            const ScriptExpression next = look.expression();
            if (next.kind == ScriptExpression::Kind::Missing || (next.kind == ScriptExpression::Kind::Text && next.text.empty())) break;
        }
        const int32_t value = c.value();
        if (!numbers) {
            if (value >= 0 && value <= 14)
                for (int l = 0; l < 2; ++l) toSay_[static_cast<size_t>(l)] += wideAt(kPersonNames, value * 2 + l);
            continue;
        }
        for (const char digit : std::to_string(value))
            for (int l = 0; l < 2; ++l) {
                if (digit >= '0' && digit <= '9') toSay_[static_cast<size_t>(l)] += wideAt(kDigits, (digit - '0') * 2 + l);
                else toSay_[static_cast<size_t>(l)] += static_cast<char16_t>(digit);
            }
    }
    return !toSay_[0].empty();
}

void LitbusBattle::hideLines(Text& text, int from, int to) {
    for (int i = from; i < std::min(to, text.lineCount); ++i) text.setLineAlpha(i, 0);
}

void LitbusBattle::playShout() {
    if (shout_ != 0) engine_.sound->voice(0).play({.id = shout_, .mode = -1});
    shout_ = 0;
}

// The pane has three lines. A full one scrolls first, or the new text's first lines come while the rest waits below.
void LitbusBattle::say(Context& c, bool numbers) {
    if (!gather(c, numbers)) return;
    const size_t now = english() ? 1 : 0;
    for (size_t l = 0; l < 2; ++l) {
        if (says_[l].lineCount < 3) continue;
        if (l == now && !hurried()) {
            state_ = kScrollFirst;
            scrolling_ = true;
        } else {
            says_[l].dropFirstLine();
        }
    }
    for (size_t l = 0; l < 2; ++l) {
        Text& text = says_[l];
        const int before = text.lineCount;
        if (before >= 3 && l == now) continue;
        const int lines = text.setText(toSay_[l], 0);
        if (lines > 3) {
            if (l != now || hurried()) {
                text.dropFirstLine();
                continue;
            }
            hideLines(text, before, lines);
            reveal_.start(text, before, 1, 1, speed());
            state_ = kFirstLines;
            scrolling_ = true;
            continue;
        }
        if (l != now) continue;
        const int count = lines - before + (numbers ? 0 : 1);
        if (!hurried()) reveal_.start(text, before, count, count, speed());
        playShout();
        goesOnIfHurried();
    }
    if (state_ == kIdle) c.running = true;
}

void LitbusBattle::goesOnIfHurried() {
    if (!hurried()) return;
    Context next(script().context());
    if (next.fetch() != static_cast<int>(Op::BATTLE)) return;
    const int command = next.operands().i16();
    if (command >= 101 && command <= 103) script().context().running = true;
}

// ---- the letters

void LitbusBattle::lettersCome(int kind) {
    const BattleLetters& all = look_.letters[static_cast<size_t>(kind)];
    letterKind_ = kind;
    letterCount_ = static_cast<int>(all.cuts.size());
    int x = all.left(engine_.width);
    for (int i = 0; i < letterCount_; ++i) {
        const BattleLetters::Cut& cut = all.cuts[static_cast<size_t>(i)];
        ImageRef& letter = *letters_[static_cast<size_t>(i)];
        if (i == all.gapBefore) x += BattleLetters::kGap;
        letter.refer(*letterSheet_);
        letter.setSource(cut.u, cut.v, cut.w, cut.h);
        if (kind == 1) {
            showAs(letter, 30, 0, 0);
            letter.setPlace(x, engine_.height);
            slideY(letter, 228, 30);
        } else {
            showAs(letter, 20, 0, 0);
            letter.setPlace(engine_.width + x, 228);
            slideX(letter, x, 30);
        }
        letter.move[0].delay = static_cast<float>(i * 4);
        letter.move[0].kind = 12;
        letter.followsSkipping = true;
        letter.smooth = 1;
        x += static_cast<int>(letter.width);
    }
    lettersSince_ = clock();
    letterStep_ = 1;
}

// It runs while the scene is drawn: once in a frame.
void LitbusBattle::lettersRun() {
    if (lettersAt_ == clock()) return;
    lettersAt_ = clock();
    const auto each = [&](auto&& what) {
        for (int i = 0; i < letterCount_; ++i) what(*letters_[static_cast<size_t>(i)], i);
    };
    if (letterStep_ == 1) {
        const Keys& keys = engine_.input->keys;
        if (keys.isPressed(bits(Key::Right, Key::WheelDown)) || goOnPressed() || hurried()) {
            each([](Image& letter, int) {
                letter.finishMove();
                showAs(letter, 0, 0, 0);
            });
            ++letterStep_;
        } else if (clock() - lettersSince_ >= (letterKind_ == 0 ? 150 : 60)) {
            ++letterStep_;
        }
        return;
    }
    if (letterStep_ == 3) {
        if (letterKind_ == 1) {
            each([&](Image& letter, int i) {
                letter.fadeOut(30);
                slideY(letter, -96, 30);
                letter.move[0].delay = static_cast<float>(i * 3);
                letter.move[0].kind = 11;
            });
        } else {
            each([&](Image& letter, int i) {
                letter.fadeOut(60);
                letter.moveSlotTo(0, letter.place[0].x.value() - static_cast<float>(engine_.width), letter.place[0].y.value(), 30, 0);
                letter.move[0].delay = static_cast<float>(i * 2);
                letter.move[0].kind = 11;
            });
        }
        ++letterStep_;
    }
    if (letterStep_ != 4) return;
    for (int i = 0; i < letterCount_; ++i) {
        const Image& letter = *letters_[static_cast<size_t>(i)];
        if (letter.stateNow() != -1 && letter.visible && (letter.alpha.edgeLength != 0.0f || slides(letter))) return;
    }
    letterStep_ = 0;
}

// ---- blows

// A movement of cut pictures from its first one on: 0x45ec00.
void LitbusBattle::cutsOver(Image& image, const BattleCuts& cuts) {
    image.list.parts = cuts.parts.data();
    image.list.sized = false;
    image.list.next = cuts.keys.data();
    image.list.again = nullptr;
    image.list.hideAtEnd = 0;
    image.list.until = engine_.motion.now;
    const Image::ListKey& first = cuts.keys.front();
    if (first.part < 0) return;
    const Image::ListPart& part = cuts.parts[static_cast<size_t>(image.list.firstPart + first.part)];
    image.setSource(part.x, part.y, part.width, part.height);
    image.list.alpha = first.alpha;
}

void LitbusBattle::blow(Context& c) {
    const int kind = c.value();
    const bool large = c.value() != 0;
    const int x = engine_.width / 2, y = engine_.height / 2;
    const auto comes = [&](int picture, const BattleCuts& cuts) {
        take(*blow_, picture);
        showAs(*blow_, 0, 0, 0);
        cutsOver(*blow_, cuts);
        blow_->list.hideAtEnd = 1;
        blow_->leavesAtEnd = true;
    };
    const auto somewhere = [&] {
        const int down = random_.between(-48, 48);  // drawn first
        const int across = random_.between(-48, 48);
        blow_->setPlace(x + across, y + down);
    };
    float size = 1.0f;
    switch (kind) {
        case 0:
            comes(kBlow, look_.blow);
            blow_->setPlace(x, y - 13);
            size = 1.4f;
            break;
        case 1:
            comes(kStrongBlow, look_.strongBlow);
            somewhere();
            size = large ? 4.0f : 2.2f;  // 0x7bf9f8, 0x7bf848
            break;
        case 2: {
            const int side = c.random.next() % 2;  // of the script's generator, not the page's
            comes(kSideBlow + side, side == 0 ? look_.sideBlow : look_.otherSideBlow);
            if (large) blow_->setPlace(x - 54 + 108 * side, y + 54);
            else blow_->setPlace(x, y + 13);
            size = large ? 1.8f : 1.0f;
            break;
        }
        case 3:
            comes(kBurst, look_.burst);
            somewhere();
            size = large ? 2.8f : 1.3f;
            break;
        default: break;
    }
    if (kind >= 0 && kind <= 3) zoomAt(blow_->scale, size, size, 0.0f, 0.0f);
    if (hurried()) c.running = true;
}

void LitbusBattle::flash() {
    white_.put(255);
    white_.fall(30);
    Screen& screen = engine_.screen();
    for (int i = 0; i < 3; ++i) screen.shakeList(-1, i, false, 7, 0);
    screen.startDraw(0, 0, -1, -1, -1, false);
    Context& main = script().context();
    main.running = false;
    main.waits.frames = 48.0;
}

// ---- 400: a row of numbers on a plate goes up or down by one in every frame, with an arrow beside it

void LitbusBattle::countBegins(Context& c) {
    countSide_ = c.value();
    countRow_ = c.value();
    countSign_ = c.value() != 0 ? -1 : 1;
    countLeft_ = c.value();
    countSince_ = milliseconds();
    showAs(*countArrow_, 0, 0, 0);
    const int half = countArrow_->canvasHeight() / 2;
    countArrow_->setSource(0.0f, countSign_ > 0 ? 0.0f : static_cast<float>(half), static_cast<float>(countArrow_->canvasWidth()), static_cast<float>(half));
    countArrow_->setSize(16, 16);
    const Image& plate = *plates_[countSide_ == 0 ? 0 : 1];
    const float y = plate.place[0].y.value() + 22.0f + static_cast<float>(countRow_ * 22) - 8.0f;
    const float left = plate.place[0].x.value();
    const float x = countSide_ == 0 ? left + static_cast<float>(static_cast<int>(plate.width)) + 4.0f
                                    : left - static_cast<float>(static_cast<int>(countArrow_->width)) - 4.0f;
    countArrow_->setPlace(x, y);
    hold();
    state_ = kCounts;
}

// ---- 500: petals fly past behind a banner, and a star comes to rest

void LitbusBattle::victoryBegins() {
    victoryStep_ = 1;
    take(*banner_, kBanner);
    banner_->setSize(1280, 176);
    banner_->setPlace(0, 378);
    showAs(*banner_, 0, 0, 0);
    take(*petals_, 0x75e1);
    const int across = petals_->canvasWidth(), row = petals_->canvasHeight() / 3;
    for (size_t i = 0; i < petal_.size(); ++i) {
        ImageRef& petal = *petal_[i];
        const int kind = i < 12 ? 0 : i < 14 ? 1 : 2;
        petal.refer(*petals_);
        petal.setSource(0.0f, static_cast<float>(row * kind), static_cast<float>(across), static_cast<float>(row));
        petal.parent = banner_;
        const int y = below(static_cast<int>(banner_->height) - row);
        const int x = below(engine_.width + across) - across;
        petal.setPlace(x, y);
        petal.params.clip = {static_cast<int16_t>(banner_->place[0].x.value()), static_cast<int16_t>(banner_->place[0].y.value()),
                             static_cast<int16_t>(banner_->width), static_cast<int16_t>(static_cast<int>(banner_->height) - 3)};
        petal.params.clipKind = 0;
        showAs(petal, 0, 0, 0);
    }
    take(*victoryWord_, 0x75e0);
    showAs(*victoryWord_, 0, 0, 0);
    victoryWord_->setPlaceMixed(-36, banner_->place[0].y.value() + 1.0f);
    slideX(*victoryWord_, 72, 240);
    victoryWord_->smooth = 1;
    victoryWord_->place[2].x.put(-800.0f);
    const auto centred = [&](Image& image, int id) {
        take(image, id);
        image.setCentre(static_cast<float>(image.canvasWidth() / 2), static_cast<float>(image.canvasHeight() / 2));
    };
    centred(*victoryStar_, 0x75e2);
    centred(*victoryFlash_, 0x75e3);
}

// ---- 510: the right one's thing breaks

void LitbusBattle::thingBreaks() {
    thingShakes_.begin(look_.thing, milliseconds());
    hold();
    take(*broken_, kBroken);
    showAs(*broken_, 0, 0, 0);
    cutsOver(*broken_, look_.broken);
    const Image& ground = *drumGrounds_[1];
    broken_->setPlace(ground.place[0].x.value() + 66.0f, ground.place[0].y.value() + 66.0f);
    zoomAt(broken_->scale, 3.0f, 3.0f, 0.0f, 0.0f);
    broken_->alpha.delay = 8.0f;
    broken_->fadeOut(1);
}

}  // namespace nyan::luca
