#include "nyan/luca/tasks/record_list.hpp"

#include <string>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/summer_awards.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

namespace {
constexpr int kBackground = 64237, kRow = 64238, kDigits = 64240;  // the bright ones follow
constexpr int kRowWidth = 1630, kRowHeight = 72, kRowStep = 82, kRowsTop = 145;
constexpr int kDigitWidth = 30, kDigitsX = 136, kNameX = 296, kNameSize = 36;
constexpr int kHead = 96, kTitleSize = 56, kShareSize = 40;
constexpr uint32_t kDim = 0xff908a80, kDark = 0xff403830;
constexpr int kCloseHint = 0;
constexpr uint64_t kCloseHintKeys = 0x4000, kCloseKeys = 0x4000800004000;  // as LUNARiA.exe's pages
constexpr uint64_t kNextKeys = bits(Key::Right, Key::StickRight, Key::WheelDown), kPreviousKeys = bits(Key::Left, Key::StickLeft, Key::WheelUp);
constexpr int kCloseSound = 2;
constexpr int kSlide = 60;

std::u16string digitsOf(int number) {
    const std::string text = std::to_string(number);
    return {text.begin(), text.end()};
}
}  // namespace

RecordList::RecordList(Engine& engine)
    : ExtraBase(engine), engine_(engine), names_(*engine.exe), pictures_(engine), list_(engine), hints_(engine) {}

void RecordList::listFiles(FileList& files) {
    for (const int id : {kBackground, kRow, kRow + 1, kDigits, kDigits + 1}) files.add(FileKind::Images, id);
}

void RecordList::onStart() {
    shown_ = false;
    takesInput = true;
    tasks().findActive();
    won_ = 0;
    for (int i = 0; i < SummerNames::kRecords; ++i) won_ += RecordWon::won(engine_, i);
}

void RecordList::openPictures() {
    if (Image* const background = pictures_.open(kBackground)) background->show();
    const auto opened = [&](int id) {
        Image* const image = pictures_.open(id);
        return image ? pictures_.track(*image) : PicturePointer<Image>();
    };
    for (int bright = 0; bright < 2; ++bright) {
        rows_[static_cast<size_t>(bright)] = opened(kRow + bright);
        digits_[static_cast<size_t>(bright)] = opened(kDigits + bright);
    }
    hints_.setUp(GuideButtons::kRight);
    hints_.add(kCloseHint, kCloseHintKeys, fixedText(*engine_.exe, FixedText::HintClose), 0, -1);
}

void RecordList::addRecords() {
    list_.clearPages();
    list_.hoverOnly = 1;
    list_.next.arrangement = ItemSelect::kRows;
    list_.next.columns = 1;
    list_.next.rows = kRows;
    list_.next.itemWidth = kRowWidth;
    list_.next.itemHeight = kRowHeight;
    list_.next.stepX = 0;
    list_.next.stepY = kRowStep;
    list_.next.x = (width - kRowWidth) / 2;
    list_.next.y = kRowsTop;
    for (int i = 0; i < SummerNames::kRecords; ++i) {
        ItemSelect::Page& page = i % kRows == 0 ? list_.addPage() : *list_.pageAt(list_.pageCount() - 1);
        ItemSelect::Item& item = page.add(kUnset, kUnset, nullptr);
        item.choice.value = i;
        item.sound = item.soundAfter = 0;
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor&) { drawRecord(one); };
    }
    list_.wraps = true;
}

void RecordList::drawRecord(const ItemSelect::Item& item) {
    const int number = item.choice.value;
    const bool won = RecordWon::won(engine_, number);
    const int x = static_cast<int>(item.x), y = static_cast<int>(item.y);
    if (Image* const row = rows_[won].get()) {
        row->setPlace(x, y);
        row->drawRect();
    }
    if (Image* const digits = digits_[won].get()) {
        const int shown = number + 1;
        const std::array<int, 3> each = {shown / 100, shown / 10 % 10, shown % 10};
        for (int i = 0; i < 3; ++i) {
            digits->setPart(static_cast<float>(x + kDigitsX + i * kDigitWidth), static_cast<float>(y), static_cast<float>(each[static_cast<size_t>(i)] * kDigitWidth), 0.0f, kDigitWidth, kRowHeight);
            digits->drawRect();
        }
    }
    static const SummerNames::Texts unknown = {u"？？？", u"？？？", u"？？？"};
    drawTexts(*engine_.fonts, static_cast<float>(x + kNameX), static_cast<float>(y + (kRowHeight - kNameSize) / 2), kNameSize, won ? kDark : kDim, won ? names_.record(number) : unknown);
}

void RecordList::draw(DrawStep step) {
    if (step != (parent() == &engine_.titleMenu() ? DrawStep::Scene : DrawStep::Menu) || !shown_) return;
    pictures_.draw();
    const auto written = [&](float x, int size, const std::u16string& text) {
        if (const TextFont* const font = engine_.fonts->find(size)) engine_.fonts->draw(*font, x, static_cast<float>(kHead - size) / 2, static_cast<float>(size), 0xffffffff, text);
    };
    written(kTitleSize, kTitleSize, u"RECORD");
    const std::u16string share = digitsOf(won_) + u" / " + digitsOf(SummerNames::kRecords) + u"   " + digitsOf(percent(won_, SummerNames::kRecords)) + u"%";
    drawTextsCentred(*engine_.fonts, static_cast<float>(width - 230), static_cast<float>(kHead - kShareSize) / 2, kShareSize, 0xffffffff, {share, share, share});
    list_.draw(255);
    const std::u16string page = digitsOf(list_.where().page + 1) + u" / " + digitsOf(list_.pageCount());
    drawTextsCentred(*engine_.fonts, static_cast<float>(width) / 2, static_cast<float>(height - 78), kNameSize, 0xffffffff, {page, page, page});
    hints_.draw(255);
}

bool RecordList::closeAsked() {
    const Input& input = *engine_.input;
    return input.keys.isPressed(kCloseKeys) || input.mouse.right.clicked() || input.pointers.flicksDown() || hints_.pressed(kCloseHint);
}

void RecordList::main() {
    openPictures();
    shown_ = true;
    engine_.clock->countNextAsOne();
    slide_.slideIn(kSlide);
    addRecords();
    list_.enter();
    list_.start();
    const bool fromTitle = parent() == &engine_.titleMenu();
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            if (slide_.state >= 0 && fromTitle) engine_.titleMenu().retakePicture(true);
            if (slide_.state == SlideScreen::SlidingOut || slide_.state == SlideScreen::SlidingBack) break;
            continue;
        }
        hints_.update(true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (list_.decided != ItemSelect::kNothing) {
            if (!list_.running && !list_.inCallback) list_.start();
            continue;
        }
        // guess: the arrows and the wheel turn the pages, too; a flick and the page keys are the list's own.
        if (engine_.input->keys.isPressed(kNextKeys)) list_.turnToNext();
        if (engine_.input->keys.isPressed(kPreviousKeys)) list_.turnToPrevious();
        if (closeAsked()) {
            if (fromTitle) engine_.titleMenu().retakePicture(true);
            slide_.slideOut();
            break;
        }
    }
    engine_.sound->playSystem(kCloseSound);
    list_.stop();
    while (slide_.step(true)) Fiber::yield();
}

}  // namespace nyan::luca
