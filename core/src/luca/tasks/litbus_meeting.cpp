// The line-up before a match of Little Busters! English Edition: tasks/litbus_meeting.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_meeting.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/early_message_look.hpp"
#include "nyan/luca/tasks/message_look.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

// ---- cuts

void LitbusCuts::set(Image& image, uint32_t table, int row) const {
    const Cut c = cut(table, row);
    image.setSource(static_cast<float>(c.u), static_cast<float>(c.v), static_cast<float>(c.w), static_cast<float>(c.h));
}

void LitbusCuts::draw(Engine& engine, Image& sheet, uint32_t table, int row, float x, float y, uint32_t colour) const {
    const Cut c = cut(table, row);
    sheet.prepare();
    DrawParams params = sheet.params;
    params.color.fill(colour);
    const float w = static_cast<float>(c.w), h = static_cast<float>(c.h);
    engine.canvas->drawRect(params, x, y, w, h, static_cast<float>(c.u), static_cast<float>(c.v), w, h);
}

namespace {

// Phases, +0x9fc.
constexpr int kLeaves = -2, kAsks = -1, kChooses = 0, kPartner = 1, kRow = 0x14, kRowUp = 0x1e, kRowDown = 0x28, kShows = 100;

constexpr int kMoveSound = 3, kCancelSound = 2, kDecideSound = 6;
constexpr int kList = 4;            // the column that is the batting order
constexpr int kFirstRow = 10;       // the rows' numbers among what a finger can take
constexpr int kRowHeight = 45, kRowsBelow = 22;
constexpr int kGlide = 8;
constexpr int kBlackPicture = 0xfde9;

constexpr int kVarNinth = 0x17d2, kVarOrder = 0x17f5, kVarPlayers = 0x1807, kVarNewOrder = 0x195a, kVarNewPlayers = 0x196c;
constexpr int kVarAbilities = 0x1f6f, kVarSeen = 0x2f15;

// The cuts by player, by place in the order and by position.
constexpr uint32_t kCutNumber = 0x804ee0, kCutRowName = 0x804f28, kCutKana = 0x804fc0, kCutLine = 0x805058;
constexpr uint32_t kCutRole = 0x8050f0, kCutTurn = 0x805138, kCutDigit = 0x805180, kCutName = 0x8051d0;

constexpr std::array<int, 4> kGrounds{0x20, 0x22, 0x20, 0x20};  // 0x76a0c0

// The texts, Japanese and English: 0x585ea0.
constexpr uint32_t kFirst[2]{0x7a61d0, 0x7a6218}, kFirstOfNine[2]{0x7a617c, 0x7a6194};
constexpr uint32_t kSecond[2]{0x7a62dc, 0x7a6318}, kThird[2]{0x7a63a8, 0x7a63f0};
constexpr uint32_t kJokes[7][2]{{0x7a64c0, 0x7a6508}, {0x7a65a0, 0x7a65d8}, {0x7a6660, 0x7a6670}, {0x7a66c0, 0x7a66cc},
                                {0x7a65a0, 0x7a65d8}, {0x7a66e0, 0x7a6700}, {0x7a6764, 0x7a6790}};

bool alone(const Keys& keys, Key key) { return (keys.held & ~bit(key)) == 0 && keys.isPressed(bit(key)); }  // 0x434290

}  // namespace

LitbusMeeting::LitbusMeeting(Engine& engine) : LitbusEffect(engine), list_(engine), texts_{Text(engine), Text(engine)}, hints_(engine) {
    usesPhases = true;  // 0x585670: +0x9d0
    // (Its random numbers, +0x1488, are seeded there and never drawn.)
    black_.skips = true;  // 0xfa9398
    stepsItself(black_);
    if (!engine.exe) return;
    const ExeImage& exe = *engine.exe;
    cuts_ = LitbusCuts(exe, little_busters::kLineUpCuts);
    const std::vector<int32_t> cells = readExeNumbers(exe, little_busters::kFieldCells);
    for (size_t i = 0; i + 1 < cells.size(); i += 2) cells_.push_back({cells[i], cells[i + 1]});
    const std::vector<int32_t> neighbours = readExeNumbers(exe, little_busters::kFieldNeighbours);
    std::copy_n(neighbours.begin(), std::min(neighbours.size(), neighbours_.size()), neighbours_.begin());
    at_ = places(little_busters::kFieldPlaces.address, {0x1c2, 0x1bf, 0x273, 0x216, 0x16b, 0x112, 0x27e, 0x1c7, 0x112});      // 0x429cc0
    home_ = places(little_busters::kFieldPlacesHome.address, {0x1ca, 0x1ca, 0x206, 0x210, 0x181, 0x18f, 0x24f, 0x1cc, 0x14b});  // 0x429d30
    away_ = places(little_busters::kFieldPlacesAway.address, {0x1ca, 0x1c5, 0x1cc, 0x209, 0x224, 0x206, 0x170, 0x196, 0x1ca});  // 0x429da0
}

// The heights lie in the exe; the other half it works out when it starts, from the left edge [0xfa6548] of 0x429c80.
std::vector<LitbusMeeting::Place> LitbusMeeting::places(uint64_t table, const std::array<int, kPositions>& x) const {
    const std::vector<int32_t> numbers = readExeNumbers(*engine_.exe, {table, "ii", kPositions});
    const int left = (engine_.width - 960) / 2 - 12;
    std::vector<Place> places(kPositions);
    for (size_t i = 0; i < kPositions; ++i) places[i] = {left + x[i], numbers[2 * i + 1]};
    return places;
}

// ---- arithmetic

int LitbusMeeting::positionAt(Cell cell, bool ninth, const Neighbours& neighbours) {
    const int at = cell.column + (cell.row + (ninth ? 2 : 0)) * 4;
    // (Behind the last row the exe reads the first of kGrounds. It happens in the list alone, where nobody asks for the position.)
    return at >= 0 && at < static_cast<int>(neighbours.size()) ? neighbours[static_cast<size_t>(at)] : kGrounds[0];
}

LitbusMeeting::Cell LitbusMeeting::sideways(Cell from, int step, int position, bool withList, bool ninth, const Neighbours& neighbours) {
    const int last = withList ? kList : kList - 1;
    Cell cell = from;
    if (cell.row != 0) {
        if (withList && cell.column == -1) return {step < 0 ? 0 : 3, 1};
        cell.column += step;
        if (cell.column < 0) cell.column = last;
        if (cell.column > last) cell.column = 0;
        return cell;
    }
    do {
        cell.column += step;
        if (step < 0) {
            if (cell.column < 0) cell.column = last;
            else if (cell.column == 1) cell.column = 0;
        } else {
            if (cell.column > last) cell.column = 0;
            else if (cell.column == 2) cell.column = 3;
        }
    } while (position == positionAt(cell, ninth, neighbours));
    return cell;
}

LitbusMeeting::Cell LitbusMeeting::upDown(Cell from, int step, int& position, int count) {
    Cell cell = from;
    if (cell.column != -1) {
        cell.row += step;
        if (cell.row < 0) cell.row = 1;
        if (cell.row > 1) cell.row = 0;
        return cell;
    }
    // Between the two who stay; without the ninth player nothing lies beyond them.
    const bool first = position == 0;
    if (first == (step > 0) || count == 8) {
        position = first ? 1 : 0;
        return cell;
    }
    return {1, 0};
}

int LitbusMeeting::rowFor(float y, float listY, int under, int count) {
    int row = under;
    if (listY + 21.0f > y) row = 0;
    if (y >= listY + 21.0f + static_cast<float>(count * kRowHeight)) row = count - 1;
    return row;
}

// ---- the start

void LitbusMeeting::startFromScript(ScriptVm& vm) {
    Context& context = *vm.asContext();
    mode_ = context.operands().i16();
    variant_ = context.operands().i16();
    if (!startedWithParents()) start();
    openStep_ = phase_ = 0;
    hold();
}

void LitbusMeeting::listFiles(FileList& files) {
    for (int id = 0x7d6f; id < 0x7d7a; ++id) files.add(FileKind::Images, id);
    for (int id = 0x7d8d; id < 0x7da2; ++id) files.add(FileKind::Images, id);
    files.add(FileKind::Images, kGrounds[static_cast<size_t>(std::clamp(mode_, 0, 3))]);
}

void LitbusMeeting::onStart() {
    if (Image& date = engine_.screen().picture(4, 0); date.stateNow() != -1)  // [0xee00f4]: ScreenRules::optionalPicture
        slideY(date, date.stateNow() < 5 ? 0 : -date.canvasHeight(), 20);
    count_ = variable(kVarNinth) != 0 ? 9 : 8;
    for (int i = 0; i < kPositions; ++i) {
        const auto at = static_cast<size_t>(i);
        players_[at] = variable(kVarPlayers + i);
        if (players_[at] == -1) players_[at] = kNobody;
        order_[at] = variable(kVarOrder + i);
        // (Two more copies are kept, +0xcb4 and +0xce4, that nothing reads before they are written again.)
    }
    drawn_ = false;
    position_ = 2;
    partner_ = finger_ = resumes_ = -1;
    cell_ = {3, 1};
    row_ = 0;
    takesInput = playerChooses();
    tasks().findActive();  // 0x439c50
    if (playerChooses()) script().marks.filmRuns = true;  // 0x8bbf74
    for (Text& text : texts_) text.clear();
    script().marks.windowBusy = 1;  // 0x8bbf78
    if (engine_.messageWin().startedWithParents()) engine_.messageWin().close(-1, false);

    const EarlyWindowRules look;
    for (size_t l = 0; l < texts_.size(); ++l) {
        Text& text = texts_[l];
        text.create(look.textWidth, 2, 2000, 0);
        text.language = static_cast<int>(l);
        text.baseSize = look.textSize[l];
        text.lineSpacing = look.lineSpacing[l];
        text.height = (look.textSize[l] + look.lineSpacing[l]) * 2;
        text.setShadow(0, 0, 0);
    }
}

void LitbusMeeting::openPictures() {
    headline_ = &open(list_, 0x7d94);
    hand_ = &open(list_, 0x7d96);
    hand2_ = &open(list_, 0x7d96);
    title_ = &open(list_, 0x7d8d);
    open(list_, 0x7d8f);  // +0xb84: never shown
    card_ = &open(list_, 0x7d6f);
    name_ = &open(list_, 0x7d71);
    absent_ = &open(list_, 0x7d92);
    for (size_t i = onField_.size(); i-- != 0;) onField_[i] = &open(list_, 0x7d71);  // 0x585f7f on: from the last down, so the first lies on top
    for (Image*& image : fixed_) image = &open(list_, 0x7d97);
    kana_ = &open(list_, 0x7d72);
    line_ = &open(list_, 0x7d74);
    turn_ = &open(list_, 0x7d77);
    role_ = &open(list_, 0x7d79);
    digits_ = &open(list_, 0x7d76);
    orderList_ = &open(list_, 0x7d9b);
    cursor_ = &open(list_, 0x7da0);
    for (size_t i = 0; i < kPositions; ++i) {
        rowNames_[i] = &open(list_, 0x7d71);
        rowNumbers_[i] = &open(list_, 0x7da1);
        rowLines_[i] = &open(list_, 0x7d74);
    }
    window_ = &open(list_, 0xfa5b);
}

bool LitbusMeeting::onOpen() {
    const auto show = [](Image& image, int x, int y) {
        showAs(image, 0, 0, 0);
        image.setPlace(x, y);
    };
    if (openStep_ == 0) {
        openPictures();
        Screen& screen = engine_.screen();
        screen.transition.oldSide = Screen::kNone;  // [0x9be2bc]
        screen.keepOldPicture(true, false);         // 0x4b59c0
        screen.showPicture(kGrounds[static_cast<size_t>(std::clamp(mode_, 0, 3))], 30);

        const int left = (engine_.width - 960) / 2 - 12;  // [0xfa6548]
        show(*title_, left - 20, 8);
        show(*card_, left - 20, 0x5f);
        if (playerChooses()) {
            const float x = card_->place[0].x.value(), y = card_->place[0].y.value();
            const auto onCard = [&](Image& image, float dx, float dy) {
                showAs(image, 0, 0, 0);
                image.setPlace(x + dx, y + dy);
            };
            onCard(*name_, 21.0f, 34.0f);
            onCard(*turn_, 100.0f, 80.0f);
            onCard(*role_, 144.0f, 80.0f);
            onCard(*kana_, 194.0f, 33.0f);
            onCard(*line_, 238.0f, 46.0f);
            for (int i = 0; i < 2; ++i) show(*fixed_[static_cast<size_t>(i)], placeOf(i).x + 0x22, placeOf(i).y + 0x34);
        }
        const auto showAbsent = [&] { show(*absent_, placeOf(7).x + 0xc, placeOf(7).y + 0x26); };
        for (int i = 0; i < kPositions; ++i) {
            if (count_ == 8 && i == 7) {
                if (mode_ != 3) showAbsent();
                continue;
            }
            show(*onField_[static_cast<size_t>(i)], placeOf(i).x, placeOf(i).y);
            field_.add(i, {static_cast<float>(placeOf(i).x - 16), static_cast<float>(placeOf(i).y - 16), 96.0f, 120.0f});
        }
        if (mode_ == 3) {
            const auto stand = [&](const std::vector<Place>& places) {
                for (size_t i = 0; i < places.size(); ++i) onField_[i]->setPlace(places[i].x, places[i].y);
            };
            if (variant_ == 0) stand(home_);
            if (variant_ == 3 || variant_ == 6) stand(away_);
            else if (count_ == 8 && (variant_ == 1 || variant_ == 2 || variant_ == 4 || variant_ == 5)) showAbsent();
        }
        show(*orderList_, left + 0x2de, 0x60);
        const float x = orderList_->place[0].x.value(), y = orderList_->place[0].y.value();
        for (int i = 0; i < count_; ++i)
            rows_.add(kFirstRow + i, {x, y + 21.0f + static_cast<float>(i * kRowHeight), 244.0f, static_cast<float>(kRowHeight)});
        placeRows(order_);
        show(*headline_, left + 0xfd, 100);
        drawn_ = true;
        if (playerChooses()) {
            const LanguageStrings exit = exeTexts(*engine_.exe, {0x7a6174, 0x7a616c, 0});
            hints_.setUp(GuideButtons::kRight);
            hints_.add(0, bit(Key::PadX), exit, 4, -1);
            hints_.setColours(0xffbe8214, 0xffa0640a);
            hints_.setTextColours({0xffffffff, 0xffffffff, 0}, {0x50be8214, 0x50a0640a}, {0x50ffffff, 0x50ffffff, 0});
        }
        ++openStep_;  // 0x58721c: straight on, in the same frame
    }
    if (openStep_ != 1) return true;
    touched();
    if (screenChanges()) return true;
    if (!playerChooses()) phase_ = kShows;
    showAs(*window_, 12, 0, 0);
    window_->setPlace(0, windowTop());
    window_->color.fill(static_cast<uint32_t>(std::min(engine_.options->windowTransparency, 0xff)) << 24 | 0xffffff);
    write();
    clearHurry();  // 0x587568: [0x8bbf64] and [0x8bbf68] alone
    return false;  // (without +0xa50: the next phase begins in the next frame)
}

void LitbusMeeting::write() {
    const int seen = kVarSeen + (mode_ == 3 ? mode_ + variant_ : mode_);
    const bool read = engine_.options->readTexts == 0 && variable(seen) != 0;
    const uint32_t* words = nullptr;
    switch (mode_) {
        case 0: words = variable(kVarNinth) != 0 ? kFirstOfNine : kFirst; break;
        case 1: words = kSecond; break;
        case 2: words = kThird; break;
        case 3: words = variant_ >= 0 && variant_ < 7 ? kJokes[variant_] : nullptr; break;
        default: break;
    }
    for (size_t l = 0; l < texts_.size(); ++l) {
        Text& text = texts_[l];
        text.clear();
        text.baseColour = read ? engine_.style->readColor(engine_.options->readColour) : 0xffffffff;
        if (words) text.setText(utf8ToUtf16(engine_.exe->wideString(words[l])), -1);
    }
    setVariable(seen, 1);
}

// ---- the game

bool LitbusMeeting::onContinue() {
    if (!script().hasFocus() && !hasFocus()) return true;  // ([0xa64dfc], which would stop it, stays 0)
    if (phase_ >= 0) hints_.update(true);
    if (GuideButtons::anyBusy(engine_)) return true;

    const Keys& keys = engine_.input->keys;
    if (playerChooses()) {
        for (const auto& [key, step] : {std::pair{Key::Up, -1}, std::pair{Key::Down, 1}}) {
            if (cell_.column >= kList) {
                if (phase_ >= 2 || !keys.isRepeated(bit(key))) continue;
                playSystemSound(kMoveSound);
                row_ += step;
                if (row_ < 0) row_ = count_ - 1;
                if (row_ > count_ - 1) row_ = 0;
            } else {
                if (!keys.isRepeated(bit(key))) continue;
                playSystemSound(kMoveSound);
                cell_ = upDown(cell_, step, position_, count_);
            }
            touched();
        }
    }

    switch (phase_) {
        case kChooses: choose(); break;
        case kPartner: choosePartner(); break;
        case kRow: moveRow(); break;
        case kRowUp: rowMoved(-1); break;
        case kRowDown: rowMoved(1); break;
        case kShows: {
            const bool whole = keys.isPressed(Action::NextWholeMessage);
            if (!keys.isPressed(Action::GoOn) && !whole && script().marks.emptyTexts == 0 && !tapped()) break;
            phase_ = kAsks;
            if (whole) wholeKey();
            break;
        }
        case kAsks:
            if (engine_.dialog().startedWithParents()) break;
            if (engine_.dialog().answer != 1 && resumes_ != -1) {
                phase_ = std::exchange(resumes_, -1);
                break;
            }
            black_.put(255);
            black_.rise(30);
            phase_ = kLeaves;
            resumes_ = -1;
            break;
        case kLeaves:
            if (changes(black_)) break;
            leave();
            return false;
        default: break;
    }
    return true;
}

void LitbusMeeting::leave() {
    window_->fadeOut(0);
    for (Text& text : texts_) text.clear();
    engine_.screen().showPicture(kBlackPicture, 1);
    script().context().records.picture(0, 0) = {};  // 0x4924f0 of [0xee1660]
    if (mode_ > 2) return;
    const bool ninth = variable(kVarNinth) != 0;
    for (int i = 0; i < kPositions; ++i) {
        if (ninth || i != 7) setVariable(kVarNewPlayers + i, players_[static_cast<size_t>(i)]);
        if (ninth || i != 8) setVariable(kVarNewOrder + i, order_[static_cast<size_t>(i)]);
    }
}

void LitbusMeeting::ask() {
    if (!hints_.pressed(0)) playSystemSound(kCancelSound);
    resumes_ = phase_;
    phase_ = kAsks;
    Dialog& dialog = engine_.dialog();
    Input& input = *engine_.input;
    dialog.shadeAtOnce(engine_.style->pageShade);
    dialog.ask(Dialog::kQuestion, exeTexts(*engine_.exe, {0x7a67f8, 0x7a67e0, 0}));
    input.keys.used |= input.keys.held;
    input.mouse.right.used = true;  // 0xf2ad01
    dialog.slideY = static_cast<float>(engine_.height);
}

void LitbusMeeting::choose() {
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const bool ninth = variable(kVarNinth) != 0;
    finger_ = -1;
    const auto takePosition = [&](int position) {
        if (position_ != position) touched();
        position_ = position;
        cell_ = cells_[static_cast<size_t>(position)];
    };
    const auto takeRow = [&](int row) {
        cell_.column = kList;
        if (row_ != row) touched();
        row_ = row;
    };
    if (playerChooses() && input.pointers.pressed(0)) {
        finger_ = field_.under(input.pointers);
        if (finger_ >= 0) {
            takePosition(finger_);
            if (finger_ < 2) finger_ = -1;
        } else {
            finger_ = rows_.under(input.pointers);
            if (finger_ >= 0) takeRow(finger_ - kFirstRow);
        }
    }
    if (engine_.options->unused != 0 && input.mouse.moved && !input.mouse.ignorePosition) {  // 0x88e5b0, 0xf2ad14, 0xf2ad08
        if (const int position = field_.under(input.pointers); position >= 0) takePosition(position);
        else if (const int row = rows_.at({input.mouse.x, input.mouse.y}); row >= 0) takeRow(row - kFirstRow);
    }
    for (const auto& [key, step] : {std::pair{Key::Left, -1}, std::pair{Key::Right, 1}}) {
        if (!keys.isRepeated(bit(key))) continue;
        playSystemSound(kMoveSound);
        cell_ = sideways(cell_, step, position_, true, ninth, neighbours_);
        touched();
    }
    if (keys.isPressed(bits(Key::PadX, Key::Escape, Key::W)) || input.pointers.flicksUp() || input.mouse.right.clicked() || hints_.pressed(0))
        return ask();

    if (finger_ == -1 && clock() == since_ && cell_.column >= 0 && cell_.row >= 0) position_ = positionAt(cell_, ninth, neighbours_);
    const bool decided = alone(keys, Key::Decide);
    if ((cell_.column < kList && decided) || (finger_ >= 0 && finger_ < kFirstRow)) {
        if (decided) playSystemSound(kDecideSound);
        if (position_ < 2) return;
        pointAt(*hand_, position_);
        phase_ = kPartner;
        partner_ = -1;
        return;
    }
    if ((cell_.column >= kList && decided) || finger_ >= kFirstRow) {
        if (decided) playSystemSound(kDecideSound);
        grabbed_ = row_;
        kept_ = order_;
        partner_ = -1;
        drag_ = 0.0f;
        phase_ = kRow;
    }
}

void LitbusMeeting::pointAt(Image& hand, int position) {
    showAs(hand, 0, 0, 0);
    hand.setPlace(placeOf(position).x + 8, placeOf(position).y + 0x38);
}

void LitbusMeeting::backToPlace(int position) { onField_[static_cast<size_t>(position)]->setPlace(placeOf(position).x, placeOf(position).y); }

void LitbusMeeting::exchange(int other) {
    backToPlace(position_);
    if (other >= 0) {
        backToPlace(other);
        std::swap(players_[static_cast<size_t>(position_)], players_[static_cast<size_t>(other)]);
        position_ = other;
    }
    hand_->fadeOut(0);
    hand2_->fadeOut(0);
    phase_ = kChooses;
    partner_ = finger_ = -1;
}

void LitbusMeeting::choosePartner() {
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const auto image = [&](int position) -> Image& { return *onField_[static_cast<size_t>(position)]; };
    // One picture goes to a position's place: 0x45d8d0.
    const auto glide = [&](int which, int to) { image(which).moveSlotTo(0, static_cast<float>(placeOf(to).x), static_cast<float>(placeOf(to).y), kGlide, 0); };

    if (finger_ >= 0) {
        if (input.pointers.down(0)) {
            image(position_).place[2].x.put(input.pointers.dragX());
            image(position_).place[2].y.put(input.pointers.dragY());
            const int under = field_.under(input.pointers);
            if (under < 2 || (partner_ < 0 && position_ == under) || partner_ == under) return;
            if (partner_ >= 0) glide(partner_, partner_);
            partner_ = under;
            pointAt(*hand2_, partner_);
            glide(partner_, position_);
            playSystemSound(kMoveSound);
            return;
        }
        if (partner_ >= 0 && slides(image(partner_))) return;
        image(position_).setPlace2(0, 0);
        if (partner_ >= 0) image(partner_).setPlace2(0, 0);  // (with none it is the second hand's: exe)
        exchange(partner_);
        input.pointers.use(0);
        cell_ = cells_[static_cast<size_t>(position_)];
        return;
    }

    if (!slides(image(position_))) {
        const bool ninth = variable(kVarNinth) != 0;
        for (const auto& [key, step] : {std::pair{Key::Left, -1}, std::pair{Key::Right, 1}}) {
            if (!keys.isRepeated(bit(key))) continue;
            playSystemSound(kMoveSound);
            if (cell_.row == 0 && partner_ == -1) partner_ = position_;
            cell_ = sideways(cell_, step, partner_, false, ninth, neighbours_);
            touched();
        }
        if (alone(keys, Key::PadX) || input.pointers.flicksUp() || hints_.pressed(0)) return ask();
        if (alone(keys, Key::Decide)) {
            playSystemSound(kDecideSound);
            return exchange(partner_);
        }
        if (keys.isPressed(bits(Key::Cancel, Key::Escape)) || input.mouse.right.clicked()) {
            playSystemSound(kCancelSound);
            if (partner_ >= 0) backToPlace(partner_);
            exchange(-1);
            cell_ = cells_[static_cast<size_t>(position_)];
            return;
        }
    }
    if (clock() != since_) return;
    if (partner_ >= 0) glide(partner_, partner_);
    partner_ = positionAt(cell_, variable(kVarNinth) != 0, neighbours_);
    pointAt(*hand2_, partner_);
    glide(position_, partner_);
    glide(partner_, position_);
}

// ---- the batting order

void LitbusMeeting::placeRows(const Order& numbers) {
    const int x = static_cast<int>(orderList_->place[0].x.value()), y = static_cast<int>(orderList_->place[0].y.value());
    const auto show = [&](Image& image, uint32_t table, int row, int left, int top) {
        showAs(image, 0, 0, 0);
        cuts_.set(image, table, row);
        image.setPlace(left, top);
    };
    for (int i = 0; i < count_; ++i) {
        const auto at = static_cast<size_t>(i);
        const int top = y + i * kRowHeight + kRowsBelow;
        int number = i;
        for (int j = 0; j < count_; ++j)
            if (order_[at] == numbers[static_cast<size_t>(j)]) number = j;
        show(*rowNames_[at], kCutRowName, order_[at], x + 1, top);
        show(*rowNumbers_[at], kCutNumber, number, x + 0x3e, top + 0xf);
        show(*rowLines_[at], kCutLine, order_[at], x + 0x6a, top + 8);
    }
}

void LitbusMeeting::slideRows(int from, int to) {
    const auto a = static_cast<size_t>(from), b = static_cast<size_t>(to);
    for (auto* rows : {&rowNames_, &rowNumbers_, &rowLines_}) slideYTo(*(*rows)[a], (*rows)[b]->place[0].y.value(), kGlide);
}

void LitbusMeeting::moveRow() {
    Input& input = *engine_.input;
    const auto rowsOf = [&](int row) {
        const auto at = static_cast<size_t>(row);
        return std::array<Image*, 3>{rowNames_[at], rowNumbers_[at], rowLines_[at]};
    };
    const auto rowY = [&](int row) { return rowNames_[static_cast<size_t>(row)]->place[0].y.value(); };
    const auto swapRows = [&](int a, int b) { std::swap(order_[static_cast<size_t>(a)], order_[static_cast<size_t>(b)]); };

    if (finger_ >= 0) {
        if (input.pointers.down(0)) {
            touched();
            for (Image* image : rowsOf(row_)) {
                image->place[2].x.put(0.0f);
                image->place[2].y.put(input.pointers.dragY() + drag_);
            }
            const int target = rowFor(input.pointers[0].position.y, orderList_->place[0].y.value(), rows_.under(input.pointers) - kFirstRow, count_);
            if (target < 0 || (partner_ < 0 && grabbed_ == target) || partner_ == target) return rowKeys();
            // Every row on the way makes room, one after the other.
            int row = partner_ >= 0 ? partner_ : grabbed_;
            const int step = target < row ? -1 : 1;
            while (row != target) {
                row += step;
                if (partner_ >= 0) {
                    for (Image* image : rowsOf(row_)) image->setPlace2(0, 0);
                    for (Image* image : rowsOf(partner_)) image->finishMoveEarly();
                    swapRows(partner_, row_);
                    row_ = partner_;
                    placeRows(kept_);
                    drag_ = rowY(grabbed_) - rowY(row_);
                }
                partner_ = row;
                slideRows(partner_, row_);
            }
            return rowKeys();
        }
        if (partner_ >= 0 && slides(*rowNames_[static_cast<size_t>(partner_)])) return rowKeys();
        for (Image* image : rowsOf(row_)) image->setPlace2(0, 0);
        if (partner_ >= 0) {
            swapRows(partner_, row_);
            row_ = partner_;
            placeRows(kept_);
            partner_ = -1;
        }
        phase_ = kChooses;
        placeRows(order_);
        return rowKeys();
    }

    if (!input.pointers.down(0)) return rowKeys();
    // A finger comes while the keys have hold of a row.
    finger_ = field_.under(input.pointers);
    row_ = grabbed_;
    order_ = kept_;
    placeRows(order_);
    if (finger_ >= 0) {
        phase_ = kChooses;
        position_ = finger_;
        const Cell before = std::exchange(cell_, cells_[static_cast<size_t>(finger_)]);
        if (finger_ < 2) finger_ = -1;
        if (!(cell_ == before)) playSystemSound(kMoveSound);
        return rowKeys();
    }
    finger_ = rows_.under(input.pointers);
    if (finger_ < 0) {
        phase_ = kChooses;
        return;
    }
    partner_ = -1;
    kept_ = order_;
    row_ = grabbed_ = finger_ - kFirstRow;
    drag_ = 0.0f;
    rowKeys();
}

void LitbusMeeting::rowKeys() {
    if (finger_ != -1) return;
    const Keys& keys = engine_.input->keys;
    for (const auto& [key, step] : {std::pair{Key::Up, -1}, std::pair{Key::Down, 1}}) {
        if (!keys.isRepeated(bit(key))) continue;
        playSystemSound(kMoveSound);
        const int other = row_ + step;
        if (other < 0 || other > count_ - 1) continue;
        slideRows(row_, other);
        // The other one to where this one stands: its own way has not begun yet.
        slideRows(other, row_);
        touched();
        phase_ = step < 0 ? kRowUp : kRowDown;
    }
    if (alone(keys, Key::Decide)) {
        playSystemSound(kDecideSound);
        phase_ = kChooses;
        placeRows(order_);
    }
    if (keys.isPressed(bit(Key::Cancel))) {
        playSystemSound(kCancelSound);
        row_ = grabbed_;
        order_ = kept_;
        phase_ = kChooses;
        placeRows(order_);
    }
}

void LitbusMeeting::rowMoved(int step) {
    touched();
    if (slides(*rowNames_[static_cast<size_t>(row_)])) return;
    // (The names' places are exchanged, too; then all rows get their places anew.)
    std::swap(order_[static_cast<size_t>(row_ + step)], order_[static_cast<size_t>(row_)]);
    row_ += step;
    placeRows(kept_);
    phase_ = kRow;
}

// ---- the end

bool LitbusMeeting::onClose() {
    drawn_ = false;
    black_.leave(0);  // 0x432f40, written out
    script().startReadingAhead();
    goOn();
    script().marks.windowBusy = 0;
    script().marks.filmRuns = false;
    return false;
}

// ---- drawing

void LitbusMeeting::drawNumber(int32_t value, int x, int y) {
    std::string digits = std::to_string(value);
    if (digits.size() < 3) digits.insert(0, 3 - digits.size(), ' ');  // "%3d", 0x79f74c
    for (const char c : digits) {
        if (c >= '0' && c <= '9') cuts_.draw(engine_, *digits_, kCutDigit, c - '0', static_cast<float>(x), static_cast<float>(y), 0xffffffff);
        x += 14;
    }
}

// The card shows the player under the cursor.
void LitbusMeeting::drawCard() {
    const bool inList = cell_.column >= kList;
    const int at = inList ? row_ : position_;
    if (at < 0) return;
    const int player = (inList ? order_ : players_)[static_cast<size_t>(at)];
    const auto placeIn = [&](const Order& all) {
        const auto found = std::find(all.begin(), all.end(), player);
        return found == all.end() ? -1 : static_cast<int>(found - all.begin());
    };
    cuts_.set(*turn_, kCutTurn, inList ? row_ : placeIn(order_));
    cuts_.set(*role_, kCutRole, inList ? placeIn(players_) : position_);
    cuts_.set(*name_, kCutName, player);
    const auto fromRight = [&](Image& image, uint32_t table) {
        cuts_.set(image, table, player);
        image.place[2].x.put(static_cast<float>(-cuts_.cut(table, player).w));
    };
    fromRight(*kana_, kCutKana);
    fromRight(*line_, kCutLine);
}

void LitbusMeeting::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Message) {
        if (drawn_) {
            Text& text = texts_[english() ? 1 : 0];
            text.x = engine_.messageWin().look().textX();
            text.y = engine_.messageWin().look().textY();
            text.draw(isThere(*window_) ? valueOf(window_->alpha) : 0);
        }
        return plate(0, valueOf(black_));
    }
    if (drawStep != DrawStep::Scene || !drawn_) return;

    const auto passed = static_cast<float>(clock() - since_) * 3.14159274f / 30.0f;
    const auto white = [](int alpha) { return alpha == 0 ? 0u : static_cast<uint32_t>(std::min(alpha, 0xff)) << 24 | 0xffffffu; };
    for (size_t i = 0; i < kPositions; ++i) {
        cuts_.set(*onField_[i], kCutName, players_[i]);
        onField_[i]->params.color2 = 0;
        onField_[i]->color.fill(0xffffffff);
    }
    if (playerChooses()) {
        if (cell_.column < kList) {
            const auto s = static_cast<float>(std::sin(static_cast<double>(passed)));  // 0x589c8c
            const uint32_t shine = white(static_cast<int>(s * 96.0f + 96.0f));
            if (partner_ >= 0)
                onField_[static_cast<size_t>(partner_)]->color.fill(static_cast<uint32_t>(0x80 - static_cast<int>(s * -127.0f)) << 24 | 0xffffff);
            hand_->params.color2 = hand2_->params.color2 = shine;
            if (position_ >= 0 && position_ < kPositions) onField_[static_cast<size_t>(position_)]->params.color2 = shine;
        }
        drawCard();
    }
    list_.draw();
    if (playerChooses()) {
        const bool inList = cell_.column >= kList;
        const int at = inList ? row_ : position_;
        if (at >= 0) {
            const int player = (inList ? order_ : players_)[static_cast<size_t>(at)];
            const int x = static_cast<int>(card_->place[0].x.value()) + 0xba, y = static_cast<int>(card_->place[0].y.value()) + 0x88;
            for (int i = 0; i < 7; ++i) drawNumber(variable(kVarAbilities + player + 15 * i), x, y + 27 * i);
        }
    }
    if (cell_.column == kList && row_ >= 0) {
        Image& row = *rowNames_[static_cast<size_t>(row_)];
        const float x = orderList_->place[0].x.value();
        engine_.canvas->fillRectAtTask(static_cast<float>(static_cast<int>(x) + 5), static_cast<float>(static_cast<int>(row.placeY(false))), 235.0f, 42.0f,  // whole numbers: 0x58a728
                                       white(static_cast<int>(static_cast<float>(std::cos(static_cast<double>(passed))) * 100.0f + 100.0f)), kModeNormal);
        if (finger_ < 0 && phase_ >= 2) {
            cursor_->setPlace(x, row.place[0].y.value() + 13.0f);
            cursor_->prepare();
            cursor_->drawRect();  // 0x454970
        }
    }
    for (int i = 0; i < count_; ++i) {
        const auto at = static_cast<size_t>(i);
        for (Image* image : {rowNames_[at], rowNumbers_[at], rowLines_[at]}) image->draw(0xff);
    }
    hints_.draw(0xff);
}

}  // namespace nyan::luca
