#include "nyan/luca/tasks/early_keywords.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/early_message_win.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kFirstSeen = 0x2f21;             // variables: word n has been met
constexpr int kFirstOfScene = 0x6d6e;
constexpr int kMostOfScene = 4;                // [0xf5e92c]
constexpr uint64_t kClosed = 0x795570, kClosedEnglish = 0x79557c, kNext = 0x79df58, kNextEnglish = 0x79df50;
constexpr uint64_t kUnknown = 0x79df60;
constexpr uint64_t kNone = 0x79df28, kNoneEnglish = 0x79df10;
constexpr int kTextWidth = 0x310;
constexpr uint32_t kInk = 0xff1e82ff, kGreyInk = 0x501e82ff;
constexpr int kTaskCommand = 0x5a;

float real(int value) { return static_cast<float>(value); }

}  // namespace

// ---- the table

void KeywordTable::read(OperandReader& in) {
    const int number = in.i16();
    // (Compared without a sign.)
    if (static_cast<uint32_t>(number) >= static_cast<uint32_t>(kMost)) return;
    Word& word = words[static_cast<size_t>(number)];
    word.there = true;
    for (std::u16string& name : word.name) name = in.utf16Text().str();
    for (std::u16string& text : word.text) text = in.utf16Text().str();
    ++count;
}

void KeywordTable::arrange(int moved, int movedTo) {
    std::vector<int> order;
    for (int i = 1; i <= count; ++i) order.push_back(i == movedTo ? moved : i > movedTo ? i - 1 : i);
    const auto letterOf = [this](int number) {
        const std::u16string& name = words[static_cast<size_t>(number)].name[1];
        const uint32_t letter = name.empty() ? 0u : name[0];
        return letter > 0x5f ? letter - 0x20 : letter;
    };
    const auto there = [this](int number) { return number < kMost && words[static_cast<size_t>(number)].there; };

    // First the columns are counted; here one has room for eight (exe slip), so with so many words under one letter there would
    // be a page too few. The rooms below grow instead of running over.
    int columns = 0, row = 0;
    int64_t letter = -1;
    for (const int number : order) {
        if (!there(number)) continue;
        if (letterOf(number) != letter) {
            ++columns, row = 0;
            letter = letterOf(number);
        } else if (row == kRows) {
            ++columns, row = 0;
        } else {
            ++row;
        }
    }
    pages = (columns * kRows + row + kPerPage - 1) / kPerPage;

    places.clear();
    letters.clear();
    place = {};
    letter = -1;
    int used = 0;
    for (const int number : order) {
        if (!there(number)) continue;
        const uint32_t own = letterOf(number);
        if (own != letter || used == kRows) {
            if (own != letter && letter > 0) places.insert(places.end(), static_cast<size_t>(kRows - used), -1);
            letters.push_back(own == letter ? u'\0' : static_cast<char16_t>(own));
            letter = own;
            used = 0;
        }
        place[static_cast<size_t>(number)] = static_cast<int>(letters.size() - 1) * kRows + used;
        places.push_back(number);
        ++used;
    }
}

int KeywordTable::at(int page, int column, int row) const {
    const int64_t index = (static_cast<int64_t>(page) * kColumns + column) * kRows + row;
    return index >= 0 && index < static_cast<int64_t>(places.size()) ? places[static_cast<size_t>(index)] : 0;
}

int KeywordTable::placeOf(int number) const { return number > 0 && number <= kMost ? place[static_cast<size_t>(number)] : 0; }

// ---- the task

EarlyKeywords::EarlyKeywords(Engine& engine) : EarlyExtra(engine), texts_{Text(engine), Text(engine)}, pictures_(engine) {}

void EarlyKeywords::startFromScript(ScriptVm& script) { table_.read(script.operands()); }

void EarlyKeywords::init() {
    table_ = {};
    if (const auto file = engine_.scriptMachine().scripts().script("_KEYWORD")) {
        // The exe runs it like any script. It has nothing but TASK commands, and all of them are for this task.
        const ByteSpan data = file->data();
        size_t at = 0;
        while (at + 4 <= data.size()) {
            size_t length = static_cast<size_t>(data[at] | data[at + 1] << 8);
            const int command = data[at + 2], flags = data[at + 3];
            length = std::min(length == 0 ? data.size() - at : length, data.size() - at);
            const size_t head = 4 + (flags & 1 ? 2u : 0u) + (flags & 2 ? 2u : 0u);
            if (command == kTaskCommand && head < length) {
                OperandReader in(data.subspan(at + head, length - head), engine_.scriptMachine().dialect());
                if (in.i16() > 0) table_.read(in);
            }
            at += (length + 1) & ~size_t{1};
        }
    }
    table_.arrange();
    columns_ = KeywordTable::kColumns;
    rows_ = KeywordTable::kRows;
    left_ = (width - 0x48c) / 2;
    staysOnPage_ = goesRound_ = true;
    // The message window opens it (0x4aa350): with the word under the pointer, or by the key for its list.
    if (auto* window = dynamic_cast<EarlyMessageWin*>(engine_.findTask("task::MessageWin"))) {
        window->openKeyword = [this](int number) { open(number); };
        window->keywordOpen = [this] { return startedWithParents(); };
        window->keywordListAsked = [this] { return engine_.input->keys.isPressed(Action::Keywords); };
    }
    engine_.script().setVariable(0x2f48, 1);
    engine_.script().setVariable(0x2f9a, 1);
}

int EarlyKeywords::sceneWord(int index) const {
    return index >= 0 && index < kMostOfScene ? engine_.script().variable(kFirstOfScene + index) : 0;
}

void EarlyKeywords::open(int number) {
    if (const uint32_t blocks = engine_.script().context().endedBlocks; blocks != blocks_) chosen_ = 0, blocks_ = blocks;  // 0x490df0
    ofScene_ = 0;
    while (sceneWord(ofScene_) != 0) ++ofScene_;
    kind = number != 0 ? kWord : kList;
    if (number > 0) {
        word_ = number;
        for (int i = 0; i < ofScene_; ++i) {
            if (sceneWord(i) == number) chosen_ = i;
        }
    }
    if (number < 0) {
        kind = kNewest;
        chosen_ = 0;
        word_ = sceneWord(0);
        if (word_ == 0) {
            Dialog& dialog = engine_.dialog();
            dialog.ask(Dialog::kMessage, {utf8ToUtf16(engine_.exe->string(kNone)), utf8ToUtf16(engine_.exe->string(kNoneEnglish)), {}});
            dialog.downCancels = true;   // +0x11e2
            dialog.slideY = real(height);  // +0x13fc
            return;
        }
    }
    if (!startedWithParents()) start();
}

void EarlyKeywords::onStart() {
    takesInput = true;
    tasks().findActive();
    shown_ = false;
    shownWord_ = 0;
    underPointer_ = 0;
}

bool EarlyKeywords::known(int number) const {
    return number > 0 && number < KeywordTable::kMost && engine_.script().variable(kFirstSeen + number) != 0;
}

bool EarlyKeywords::hasItem(int page, int column, int row) { return column >= 0 && row >= 0 && table_.at(page, column, row) > 0; }

int EarlyKeywords::unseen() {
    int sum = 0;
    for (int i = 1; i <= table_.count; ++i) sum += known(i) ? 0 : 1;
    return sum;
}

int EarlyKeywords::wordUnderCursor() const {
    const size_t p = static_cast<size_t>(page_);
    return table_.at(page_, column_[p], row_[p]);
}

bool EarlyKeywords::show(int number) {
    if (shownWord_ == number) return false;
    shownWord_ = number;
    for (Text& text : texts_) text.clear();
    if (known(number)) {
        for (size_t i = 0; i < texts_.size(); ++i) {
            if (table_.words[static_cast<size_t>(number)].there) texts_[i].setText(table_.words[static_cast<size_t>(number)].text[i]);
        }
    }
    return true;
}

void EarlyKeywords::goTo(int number) {
    if (number <= 0 || number > table_.count) return;
    const int place = table_.placeOf(number);
    page_ = std::min(place / KeywordTable::kPerPage, kMostPages - 1);
    const int inPage = place % KeywordTable::kPerPage;
    column_[static_cast<size_t>(page_)] = inPage / KeywordTable::kRows;
    row_[static_cast<size_t>(page_)] = inPage % KeywordTable::kRows;
    mover_.fader.glide(real(width * page_), 0, 2);
}

void EarlyKeywords::onPageComing(int page) {
    if (pages_ < 1) return;
    page = (page % pages_ + pages_) % pages_;
    const size_t p = static_cast<size_t>(page);
    column_[p] = row_[p] = 0;
    for (int i = 0; i < KeywordTable::kPerPage; ++i) {
        if (!known(table_.at(page, 0, i))) continue;
        column_[p] = i / KeywordTable::kRows;
        row_[p] = i % KeywordTable::kRows;
        return;
    }
}

void EarlyKeywords::onPageShown(int page) {
    if (pages_ < 1) return;
    page = (page % pages_ + pages_) % pages_;
    word_ = table_.at(page, column_[static_cast<size_t>(page)], row_[static_cast<size_t>(page)]);
    show(word_);
}

void EarlyKeywords::mark(int number) {
    engine_.fonts->keywords.chosen = number;
    engine_.fonts->keywords.glow = 0xff;
}

// ---- opening

void EarlyKeywords::openPictures() {
    const auto open = [this](int id) {
        Image* image = pictures_.open(id);
        return image ? pictures_.track(*image) : PicturePointer<Image>();
    };
    const auto cut = [](PicturePointer<Image>& image, int y, int w, int h) {
        if (!image) return;
        image->setSource(0.0f, real(y), real(w), real(h));
        image->setSize(w, h);
    };
    if (kind == kList) {
        if (Image* ground = pictures_.open(0xfa49)) ground->show(0);
        leftArrow_ = open(0xfa48);
        rightArrow_ = open(0xfa48);
    }
    for (size_t i = 0; i < cell_.size(); ++i) {
        cell_[i] = open(0xfa4c);
        cut(cell_[i], static_cast<int>(i) * 0x38, 0x180, 0x38);
    }
    textBox_ = open(0xfa4e);
    window_ = open(0xfa4d);
    digits_ = open(0xfa4b);
    ring_ = open(0xfa4a);
    cut(ring_, 0, 0x50, 0x50);
    box_.reset();
    box_.put(0xff);
    dim_.reset();
    if (kind == kOver) box_.rise(12);

    for (size_t i = 0; i < texts_.size(); ++i) {
        Text& text = texts_[i];
        text.create(kTextWidth, i == 0 ? 8 : 12, i == 0 ? 800 : 0x4b0, 0);
        text.language = static_cast<int>(i);
        text.baseSize = i == 0 ? 28 : 24;
        if (i == 0) text.lineSpacing = 8;
        text.baseColour = 0xff000000;
    }
}

void EarlyKeywords::openList() {
    openBase(pictures_);
    if (ofScene_ == 0) {
        word_ = wordUnderCursor();
        if (!known(word_)) {
            word_ = table_.at(page_, 0, 0);
            do {
                if (known(word_)) break;
                ++word_;
            } while (word_ < table_.count);
            if (!known(word_)) word_ = 0;
        }
    } else {
        if (ofScene_ <= chosen_) chosen_ = 0;
        word_ = sceneWord(chosen_);
    }
    goTo(word_);
    if (const int number = chosen_ < ofScene_ ? sceneWord(chosen_) : 0; number != 0) {
        const auto found = std::find(table_.places.begin(), table_.places.end(), number);
        const int place = static_cast<int>(found - table_.places.begin());
        if (place < table_.pages * KeywordTable::kPerPage && found != table_.places.end()) {
            page_ = place / KeywordTable::kPerPage;
            column_[static_cast<size_t>(page_)] = place % KeywordTable::kPerPage / KeywordTable::kRows;
            row_[static_cast<size_t>(page_)] = place % KeywordTable::kRows;
        }
    }
    mover_.fader.put(real(page_ * width));
    engine_.fonts->keywords.chosen = engine_.fonts->keywords.glow = 0;
    setArrows(leftArrow_.get(), rightArrow_.get());
    for (int i = 0; i < KeywordTable::kPerPage; ++i) {
        cells_.add(i, {real(left_ - 6 + i / KeywordTable::kRows * kStepX), real(i % KeywordTable::kRows * kStepY + 0x13a), 392.0f, 50.0f});
    }
    hints_[1].setUp(GuideButtons::kRight);
    hints_[1].add(0, bit(Key::Cancel), {utf8ToUtf16(engine_.exe->string(kClosed)), utf8ToUtf16(engine_.exe->string(kClosedEnglish)), {}}, 0, -1);
    for (const size_t row : {0u, 1u}) {
        hints_[row].setColours(kInk, kInk);
        hints_[row].setTextColours({0xffffffff, 0xffffffff, 0}, {kGreyInk, kGreyInk}, {0x50ffffff, 0x50ffffff, 0});
    }
}

// ---- the frames

void EarlyKeywords::takeCell() {
    word_ = wordUnderCursor();
    if (ofScene_ != 0) {
        chosen_ = ofScene_ > 1 ? 1 : 0;
        for (int i = 0; i < ofScene_; ++i) {
            if (sceneWord(i) == word_) {
                chosen_ = i;
                break;
            }
        }
    }
    show(word_);
}

void EarlyKeywords::sceneStep(int by, int number) {
    chosen_ += by;
    if (chosen_ < 0) chosen_ = ofScene_ - 1;
    if (chosen_ >= ofScene_) chosen_ = 0;
    word_ = sceneWord(chosen_);
    mark(word_);
    if (show(word_)) sound(number);
}

bool EarlyKeywords::windowFrame(bool& closes) {
    Input& input = *engine_.input;
    const Pointers& pointers = input.pointers;
    const uint64_t left = bit(Key::Left), right = bit(Key::Right);
    if (input.keys.isRepeated(left | right)) {
        sceneStep(input.keys.isRepeated(left) ? -1 : 1, kMoveSound);
        input.hideCursor();
        underPointer_ = 0;
        return true;
    }
    const Text& text = texts_[engine_.language == Language::English ? 1 : 0];
    if (pointers.steady() || pointers.tapped()) {  // 0x53106c
        underPointer_ = text.keywordAt(pointers[0].position.x, pointers[0].position.y);
    } else if ((input.mouse.moved && !input.mouse.ignorePosition) || (input.mouse.cursorMode == 0 && pointers.isMouse)) {
        underPointer_ = text.keywordAt(input.mouse.x, input.mouse.y);
    }
    if (underPointer_ == 0) {
        show(word_);
        mark(word_);
    } else {
        mark(underPointer_);
        if (pointers.tapped()) {
            for (int i = 0; i < ofScene_; ++i) {
                if (sceneWord(i) == underPointer_) chosen_ = i, word_ = underPointer_;
            }
            if (show(underPointer_)) sound(kMoveSound);
            return true;
        }
    }
    const bool decides = input.keys.isPressed(bit(Key::Decide));
    if (!decides && !pointers.tapped()) return false;
    if (ofScene_ == 1) {
        closes = true;
        return true;
    }
    sceneStep(1, kPageSound);
    if (decides) input.hideCursor();
    underPointer_ = 0;
    return true;
}

bool EarlyKeywords::listFrame() {
    Input& input = *engine_.input;
    const Pointers& pointers = input.pointers;
    const bool steady = pointers[0].steady && !pointers[0].used;
    if ((pointers.tapped() || pointers.anyPress() || steady) && pointers.earlyFlickX() == 0.0f && pointers.earlyFlickY() == 0.0f &&
        !pointers[0].used) {
        const int cell = cells_.under(pointers, offset());
        if (cell >= 0 && cell < KeywordTable::kPerPage) {
            const int column = cell / KeywordTable::kRows, row = cell % KeywordTable::kRows;
            if (known(table_.at(page_, column, row))) {
                const size_t p = static_cast<size_t>(page_);
                if (column != column_[p] || row != row_[p]) {
                    column_[p] = column;
                    row_[p] = row;
                    sound(kMoveSound);
                }
                lightCursor();
                takeCell();
                return true;
            }
        }
    }
    if (moveCell()) {
        takeCell();
        return true;
    }
    const int turned = turnAsked();
    if (turned == 0) return false;
    if (input.keys.isHeld(bit(turned > 0 ? Key::PageDown : Key::PageUp))) input.hideCursor();
    if (!(turned > 0 ? nextPage(kPageSound, false) : previousPage(kPageSound, false))) return true;
    onPageComing(page_);  // (its first word that is known, once more)
    chosen_ = ofScene_ > 1 ? 1 : 0;
    word_ = wordUnderCursor();
    show(word_);
    return true;
}

bool EarlyKeywords::closeAsked() {
    const Input& input = *engine_.input;
    if (kind != kList && input.pointers.tapped()) return true;
    if (input.keys.isPressed(kClose | bit(Key::Down))) return true;
    if (kind != kOver && input.pointers.flicksDown()) return true;
    return hints_[1].pressed(0) || input.mouse.right.clicked();
}

void EarlyKeywords::main() {
    hovered_ = -1;
    pages_ = std::clamp(table_.pages, 1, static_cast<int>(kMostPages));
    openPictures();
    shown_ = true;
    if (kind == kList) {
        openList();
    } else {
        if (kind == kOver) dim_.put(0x80);
        mark(word_);
        if (kind != kOver) {
            GuideButtons& hints = hints_[1];
            hints.setUp(GuideButtons::kRight);
            hints.setColours(kInk, kInk);
            hints.setTextColours({0xffffffff, 0xffffffff, 0}, {kGreyInk, kGreyInk}, {0x50ffffff, 0x50ffffff, 0});
            if (ofScene_ > 1) {
                hints.add(1, bits(Key::Left, Key::Right), {utf8ToUtf16(engine_.exe->string(kNext)), utf8ToUtf16(engine_.exe->string(kNextEnglish)), {}}, 0, -1);
            }
        }
    }
    show(word_);
    if (kind == kList) addMarks();
    if (kind != kOver) slide_.slideIn(0);

    Input& input = *engine_.input;
    bool pulledOut = false;
    for (bool first = true, yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (kind != kOver && slide_.step(true)) {
            pulledOut = slide_.state == SlideScreen::SlidingOut;
            if (pulledOut) break;
            continue;
        }
        if (kind == kList) {
            if (first && engine_.options->snapPointer == 2 && cell_[1]) {
                input.moveCursor({real(static_cast<int>(cell_[1]->placeX(true) + real(static_cast<int>(cell_[1]->width) / 2))),
                                  real(static_cast<int>(cell_[1]->placeY(true) + real(static_cast<int>(cell_[1]->height) / 2)))});
            }
            first = false;
            hints_[0].update(true);
            hints_[1].update(true);
            if (dragStrip(false)) continue;
        }
        if (hasFocus() && engine_.languageIndicator().nextLanguage()) continue;  // 0x530f14
        bool closes = false;
        if ((kind == kWord || kind == kNewest) && windowFrame(closes) && !closes) continue;
        if (kind == kList && listFrame()) continue;
        if (closes || closeAsked()) break;
    }
    sound(kCloseSound);
    if (kind == kOver) {
        const Pointer& finger = input.pointers[0];
        if (input.pointers.down() || input.pointers.tapped() || finger.earlyFlick.x != 0.0f || finger.earlyFlick.y != 0.0f) input.pointers.use(0);
        dim_.fall(12);
        box_.fall(12);
        while (box_.moving(engine_)) Fiber::yield();
    } else {
        if (!pulledOut) slide_.slideOut();
        while (slide_.step(true)) Fiber::yield();
    }
    if (kind != kList) mark(word_);
    dim_.switchOff();
}

void EarlyKeywords::resetFields() { shown_ = false; }

// ---- drawing

void EarlyKeywords::drawLetters(int x, int y, int step, int page, int now) {
    std::u16string text = u"[";
    for (int i = 0; i < KeywordTable::kColumns; ++i) {
        const size_t column = static_cast<size_t>(page * KeywordTable::kColumns + i);
        const char16_t letter = column < table_.letters.size() ? table_.letters[column] : u'\0';
        if (letter >= 0x40) {
            if (text.size() > 1) text += u',';
            text += letter;
        } else if (i == 0 && column > 0 && column <= table_.letters.size() && table_.letters[column - 1] > 0x3f) {
            text += table_.letters[column - 1];
        }
    }
    text += u']';
    FontStore& fonts = *engine_.fonts;
    const TextFont* const font = fonts.find(20);
    if (!font) return;
    fonts.draw(*font, real((step - fonts.width(*font, 20.0f, text)) / 2 + x), real(y), 20.0f, page == now ? 0xffffffff : kInk, text);
}

void EarlyKeywords::drawRing(Image& image, float percent, float centre, float radius) {
    percent = percent < 0.4f ? 0.4f : percent > 99.6f && percent < 100.0f ? 99.6f : percent;
    const float x = image.placeX(true) + centre, y = image.placeY(true) + centre;
    int parts = static_cast<int>(percent / 10.0f);
    if (std::fmod(static_cast<double>(percent / 10.0f), 1.0) != 0.0) ++parts;
    Canvas& canvas = *engine_.canvas;
    image.prepare(0xff);
    if (!image.params.texture) return;
    canvas.select(image.params.texture, image.params.linear, image.params.mode, false);
    constexpr float kPi = 3.14159274f;  // 0x7bf930
    const float u = canvas.uScale(), v = canvas.vScale(), z = canvas.baseZ();
    const uint32_t colour = image.color[0];
    const uint32_t at = canvas.allocate(static_cast<size_t>(parts) * 3 * sizeof(TextureVertex));
    uint32_t to = at;
    const auto put = [&](float dx, float dy) {
        canvas.put(to, TextureVertex{u * (dx + 40.0f), v * (dy + 120.0f), colour, x + dx, y + dy, z});
        to += static_cast<uint32_t>(sizeof(TextureVertex));
    };
    for (int i = 0; i < parts; ++i) {
        const float from = real(i) * kPi / 5.0f, end = i < parts - 1 ? real(i + 1) * kPi / 5.0f : percent * kPi / 50.0f;
        put(0.0f, 0.0f);
        for (const float angle : {from, end}) {
            put(static_cast<float>(std::sin(static_cast<double>(angle))) * radius, -(static_cast<float>(std::cos(static_cast<double>(angle))) * radius));
        }
    }
    canvas.applyDepth(image.params);
    canvas.drawTriangles(at, parts);
}

void EarlyKeywords::drawPage(int x, int page) {
    if (page == -1) page = pages_ - 1;
    if (page == pages_) page = 0;
    if (width + x <= 0 || x >= width) return;
    Input& input = *engine_.input;
    hovered_ = [&] {
        if (engine_.options->unused == 0 || input.keys.isHeld(bit(Key::Tab)) || !hasFocus() || !input.mouse.moved) return -1;
        const int under = cells_.underMouse(input, {}, offset());
        if (under < 0 || under >= KeywordTable::kPerPage || !hasItem(page_, under / KeywordTable::kRows, under % KeywordTable::kRows)) return -1;
        if (hovered_ != under) lightCursor();
        return under;
    }();
    const int light = hovered_ >= 0 ? 200 : cursorLight();
    FontStore& fonts = *engine_.fonts;
    const size_t language = engine_.language == Language::English ? 1 : 0;
    const auto text = [&](int size, const std::u16string& words, int from, int over, int y, uint32_t colour) {
        if (const TextFont* font = fonts.find(size)) fonts.draw(*font, real((over - fonts.width(*font, real(size), words)) / 2 + from), real(y), real(size), colour, words);
    };
    for (int column = 0; column < KeywordTable::kColumns; ++column) {
        const size_t index = static_cast<size_t>(page * KeywordTable::kColumns + column);
        if (index < table_.letters.size() && table_.letters[index] != 0) {
            text(24, std::u16string(1, table_.letters[index]), column * kStepX + left_ + x, kCellWidth, 0x11e, 0xffffffff);
        }
    }
    if (!cell_[0] || !cell_[1] || !cell_[2]) return;
    const size_t p = static_cast<size_t>(page);
    for (int i = 0; i < KeywordTable::kPerPage; ++i) {
        const int column = i / KeywordTable::kRows, row = i % KeywordTable::kRows;
        const int number = table_.at(page, column, row);
        // (Below -0x40 a place would be a letter; the table never has one.)
        if (number < 0 || number > table_.count || number >= KeywordTable::kMost || !table_.words[static_cast<size_t>(number)].there) continue;
        const int left = column * kStepX + left_ + x, top = row * kStepY + 0x140;
        const bool open = known(number), under = column == column_[p] && row == row_[p];
        cell_[0]->setPlace(left, top);
        cell_[0]->drawPlain(open ? 0xff : 0x6e);
        if (under) {
            cell_[1]->setPlace(left, top);
            cell_[1]->drawPlain(open ? light : light * 0x80 / 0xff);
        }
        if (i == hovered_) {
            cell_[2]->setPlace(left, top);
            cell_[2]->drawPlain(open ? cursorLight() : cursorLight() * 0x50 / 0xff);
        }
        if (!open) {
            text(24, utf8ToUtf16(engine_.exe->string(kUnknown)), left, kCellWidth, top + 12, 0xdce1e1e1);
            continue;
        }
        const std::u16string& name = table_.words[static_cast<size_t>(number)].name[language];
        const int size = language == 1 ? 24 : 28;
        const TextFont* const font = fonts.find(size);
        if (!font) continue;
        int across = size, wide = fonts.width(*font, real(size), name);
        if (wide > 0x173) {
            across = size * 0x174 / wide;
            wide = fonts.width(*font, real(across), name);
        }
        const int at = (kCellWidth - wide) / 2 + left;
        if (at >= width || wide + at < 0) continue;
        uint32_t ink = 0xffffffff, edge = 0xff195497;
        for (int n = 0; sceneWord(n) != 0; ++n) {
            if (sceneWord(n) == number) ink = 0xfffff0c8, edge = 0xff975419;
        }
        StringLook look = StringLook::plain(real(across), real(size), edge);
        const float y = real(top + (kCellHeight - size) / 2);
        fonts.drawOutline(*font, real(at), y, look, name, 2);
        look.colors.fill(ink);
        fonts.draw(*font, real(at), y, look, name);
    }
}

void EarlyKeywords::draw(DrawStep step) {
    if (!shown_ || step != (kind == kOver ? DrawStep::Popup : DrawStep::Menu)) return;
    if (const int dark = std::min(dim_.now(engine_), 0xff); dark > 0) {
        engine_.canvas->fillRect(0.0f, 0.0f, real(width), real(height), static_cast<uint32_t>(dark) << 24, kModeNormal);
    }
    pictures_.draw();
    const int x = (width - kTextWidth) / 2;
    const int y = kind == kList ? 0x28 : kind == kOver ? (height - 0xf0) / 2 : 0x206 - 0x110;  // [0xf5e8e4]
    const int alpha = box_.now(engine_);
    if (kind != kList && window_) {
        window_->setPlace(100, 100);
        window_->drawPlain(alpha);
    }
    if (textBox_) {
        textBox_->setPlace(x - 0x13, y - 0xf);
        textBox_->drawPlain(alpha);
    }
    Text& text = texts_[engine_.language == Language::English ? 1 : 0];
    text.x = x;
    text.y = y;
    text.draw(alpha);
    if (kind == kList) {
        const int percent = percentSeen();
        if (Image* ring = ring_.get()) {
            ring->setPlace(0x432, 0xc0);
            ring->drawPlain(0xff);
            if (percent != 0) drawRing(*ring, real(percent), 40.0f, 40.0f);
        }
        drawDigit(digits_.get(), 0x490, 0xde, 0x2a, 10);
        drawDigit(digits_.get(), 0x472, 0xde, 0x2a, percent % 10);
        if (percent > 9) drawDigit(digits_.get(), 0x454, 0xde, 0x2a, percent / 10 % 10);
        if (percent > 99) drawDigit(digits_.get(), 0x43a, 0xde, 0x2a, percent / 100 % 10);
        const float by = scrolled();
        for (int page = -1; page <= pages_; ++page) drawPage(static_cast<int>(real(page * width) - by), page);
        if (pages_ > 1 && pagesRest()) drawArrows(0x1d0, coming_ >= 0 ? coming_ : page_, pages_, true);
        drawHints();
        drawStrip(height, kInk, [this](int left, int top, int step, int page, int now) { drawLetters(left, top, step, page, now); });
    } else if (kind != kOver) {
        hints_[1].place.x.put(real(x + kTextWidth));
        hints_[1].place.y.put(real(y + (texts_[0].lineSpacing + texts_[0].baseSize) * 8 - texts_[0].lineSpacing + 10));
        hints_[1].draw(0xff);
    }
}

}  // namespace nyan::luca
