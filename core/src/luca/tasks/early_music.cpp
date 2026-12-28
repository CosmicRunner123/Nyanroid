#include "nyan/luca/tasks/early_music.hpp"

#include <algorithm>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/system_data.hpp"

namespace nyan::luca {

namespace {

constexpr int kFirstMusic = 100000;            // [0xa7cb18]: the number before the first
constexpr uint64_t kClosed = 0x795570;         // the hint's text
constexpr uint64_t kUnheard = 0x79df60, kDots = 0x79e0c0;
constexpr int kLouderFrames = 60, kBackFrames = 12;
constexpr int kLongTitle = 0x26;               // one title that is drawn narrower in English

float real(int value) { return static_cast<float>(value); }

void drawLit(Image& image, int x, int y, uint32_t colour, int alpha) {
    image.setPlace(x, y);
    image.params.color2 = colour;
    image.params.mode = kModeAdd;
    image.drawPlain(alpha);
    image.params.color2 = 0;
    image.params.mode = kModeNormal;
}

}  // namespace

EarlyMusic::EarlyMusic(Engine& engine) : EarlyExtra(engine), notes_{Text(engine), Text(engine)}, pictures_(engine) {}

void EarlyMusic::init() {
    const LucaExe exe = engine_.exe ? identifyExe(*engine_.exe) : LucaExe{};
    if (exe.knownBuild && exe.game == LucaGame::LittleBusters) pieces_ = listedMusicTracks(engine_);
    columns_ = kColumns;
    rows_ = kRows;
}

void EarlyMusic::listFiles(FileList& files) {
    for (const int picture : {0xea6f, 0xea72, 0xea70, 0xea71, 0xea6e, 0xea74, 0xea6d}) files.add(FileKind::Images, picture);
}

void EarlyMusic::onStart() {
    takesInput = true;
    tasks().findActive();
    pages_ = 4;
    playing_ = -1;
    left_ = (width - 0x494) / 2;
    const SoundChannel& music = engine_.sound->music();
    const int sounds = music.busy() ? music.id() : 0;
    for (size_t i = 0; sounds != 0 && i < pieces_.size(); ++i) {
        if (pieces_[i].number == sounds) playing_ = static_cast<int>(i);
    }
    for (size_t language = 0; language < notes_.size(); ++language) {
        Text& note = notes_[language];
        note.create(0x270, 4, 400, 0);
        note.language = static_cast<int>(language);
        note.baseSize = 16;
        note.lineSpacing = 4;
        note.baseColour = 0xff1d498e;
        if (playing_ >= 0) note.setText(pieces_[static_cast<size_t>(playing_)].credits[0][language]);
    }
    mover_.fader.put(real(page_ * width));
}

bool EarlyMusic::heard(int number) const { return engine_.systemData().musicHeard(number - kFirstMusic); }

int EarlyMusic::pieceAt(int page, int column, int row) const {
    if (column < 0 || row < 0) return -1;
    const int index = row + (column + page * kColumns) * kRows;
    return index < static_cast<int>(pieces_.size()) ? index : -1;
}

bool EarlyMusic::hasItem(int page, int column, int row) { return pieceAt(page, column, row) >= 0; }
int EarlyMusic::total() { return static_cast<int>(pieces_.size()); }
int EarlyMusic::unseen() {
    return static_cast<int>(std::count_if(pieces_.begin(), pieces_.end(), [this](const MusicTrack& one) { return one.number != 0 && !heard(one.number); }));
}

void EarlyMusic::openPictures() {
    const auto open = [this](int id) {
        Image* image = pictures_.open(id);
        return image ? pictures_.track(*image) : PicturePointer<Image>();
    };
    leftArrow_ = open(0xea6e);
    rightArrow_ = open(0xea6e);
    digits_ = open(0xea74);
    openBase(pictures_);
    for (const int id : {0xea6f, 0xea72}) {
        if (Image* image = pictures_.open(id)) image->show(0);
    }
    plate_ = open(0xea70);
    playingRow_ = open(0xea71);
    sign_ = open(0xea6d);
    setArrows(leftArrow_.get(), rightArrow_.get());
    addMarks();
    for (int i = 0; i < kColumns * kRows; ++i) {
        cells_.add(i, {real(left_ - 6 + i / kRows * kStepX), real(i % kRows * kStepY + 0x74), 600.0f, 70.0f});
    }
    for (GuideButtons* row : {&hints_[0], &hints_[1]}) {
        row->setColours(0xff1e82ff, 0xff1e82ff);
        row->setTextColours({0xffffffff, 0xffffffff, 0}, {0x501e82ff, 0x501e82ff}, {0x50ffffff, 0x50ffffff, 0});
    }
    hints_[1].add(0, bit(Key::Cancel), utf8ToUtf16(engine_.exe->string(kClosed)));
}

bool EarlyMusic::closeAsked() {
    const Input& input = *engine_.input;
    return input.keys.isPressed(kClose) || (engine_.options->early78 != 0 && input.mouse.sideWheel < 0) || input.pointers.earlyFlickX() > 0.0f ||
           hints_[0].pressed(0) || hints_[1].pressed(0) || input.mouse.right.clicked();
}

void EarlyMusic::choose() {
    const size_t p = static_cast<size_t>(page_);
    const int index = pieceAt(page_, column_[p], row_[p]);
    if (index < 0 || !heard(pieces_[static_cast<size_t>(index)].number)) return sound(kNoSound);
    const MusicTrack& piece = pieces_[static_cast<size_t>(index)];
    for (size_t language = 0; language < notes_.size(); ++language) {
        notes_[language].clear();
        notes_[language].setText(piece.credits[0][language]);
    }
    if (playing_ != index && piece.number != 0) {
        playing_ = index;
        engine_.scriptSounds().playMusic(piece.number, 2, 1.0f);
    } else {
        engine_.scriptSounds().stopMusic(0, false);
        playing_ = -1;
    }
}

void EarlyMusic::main() {
    if (pieces_.empty()) fail("Luca System: the titles of the music can't be read from this build of the exe");
    openPictures();
    engine_.clock->countNextAsOne();
    shown_ = true;
    const int option = engine_.options->musicVolume;
    loudness_.reset();
    loudness_.put(std::min(option, Options::kFull));
    loudness_.glide(option * 14 / 9, kLouderFrames);
    ownLoudness_ = true;
    slide_.slideIn(60);

    for (bool first = true, yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            if (slide_.state == SlideScreen::SlidingOut) break;
            continue;
        }
        if (first && engine_.options->snapPointer == 2) {
            const size_t p = static_cast<size_t>(page_);
            engine_.input->moveCursor({real(left_ + column_[p] * kStepX + 0x11d), real(row_[p] * kStepY + 0x92)});
        }
        first = false;
        hints_[0].update(true);
        hints_[1].update(true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (closeAsked()) {
            slide_.slideOut();
            break;
        }
        if (dragStrip(true)) continue;
        const int under = hover(cells_, false, true);
        if (moveCell()) continue;
        const int turned = turnAsked();
        if (turned != 0) {
            if (engine_.input->keys.isHeld(bit(turned > 0 ? Key::PageDown : Key::PageUp))) engine_.input->hideCursor();
            if (turned > 0) nextPage(kPageSound, false);
            else previousPage(kPageSound, false);
            continue;
        }
        if (engine_.input->keys.isPressed(kDecide) || (under >= 0 && under < kColumns * kRows && engine_.input->pointers.tapped())) choose();
    }
    sound(kCloseSound);
    if (engine_.sound->music().busy()) {
        loudness_.glide(engine_.options->musicVolume, kBackFrames);
    } else {
        ownLoudness_ = false;
        engine_.sound->music().ownVolume = engine_.options->musicVolume;
    }
    while (slide_.step(true)) Fiber::yield();
}

void EarlyMusic::afterFibers() {
    if (!ownLoudness_) return;
    loudness_.look(engine_.motion, engine_.motionRules);
    engine_.sound->music().ownVolume = loudness_.value();
}

void EarlyMusic::resetFields() {
    shown_ = false;
    if (!ownLoudness_) return;
    ownLoudness_ = false;
    engine_.sound->music().ownVolume = engine_.options->musicVolume;
}

// ---- drawing

void EarlyMusic::draw(DrawStep step) {
    if (step != DrawStep::Menu || !shown_) return;
    pictures_.draw();
    const int by = static_cast<int>(scrolled());
    for (int page = -1; page <= pages_; ++page) drawPage(page * width - by, page);
    drawPercent(digits_.get());
    if (playing_ >= 0) drawPlaying();
    if (pages_ > 1 && pagesRest()) drawArrows(0x176, coming_ >= 0 ? coming_ : page_, pages_, false);
    drawStrip(height, 0xff1e82ff);
    drawHints();
}

void EarlyMusic::drawPlaying() {
    const int language = engine_.language == Language::English ? 1 : 0;
    engine_.parts->earlyFrame(Parts::EarlyFrame::Round4, 1, 215.0f, 11.0f, 0x27b, 0x47, {0xc882e1ff, 0xc882e1ff, 0xc882e1ff, 0xc882e1ff});
    FontStore& fonts = *engine_.fonts;
    if (const TextFont* font = fonts.find(20)) fonts.draw(*font, 213.0f, 30.0f, 20.0f, 0xffffffff, utf8ToUtf16(engine_.exe->string(kDots)));
    if (const TextFont* font = fonts.find(24)) {
        fonts.draw(*font, 223.0f, 12.0f, 24.0f, 0xff000000, pieces_[static_cast<size_t>(playing_)].title[static_cast<size_t>(language)]);
    }
    Text& note = notes_[static_cast<size_t>(language)];
    note.x = 0xdf;
    note.y = 0x2d;
    note.draw(0xff);
}

void EarlyMusic::drawPage(int x, int page) {
    if (page == -1) page = pages_ - 1;
    if (page == pages_) page = 0;
    if (x + width <= 0 || x >= width) return;
    Image* const plate = plate_.get();
    Image* const lit = playingRow_.get();
    if (!plate || !lit) return;
    const int language = engine_.language == Language::English ? 1 : 0;
    FontStore& fonts = *engine_.fonts;
    const size_t p = static_cast<size_t>(page);
    const int cursor = pieceAt(page, column_[p], row_[p]);
    for (int i = 0; i < kColumns * kRows; ++i) {
        const int index = page * kColumns * kRows + i;
        if (index >= static_cast<int>(pieces_.size()) || pieces_[static_cast<size_t>(index)].number == 0) continue;
        const MusicTrack& piece = pieces_[static_cast<size_t>(index)];
        const int left = i / kRows * kStepX + left_ + x, top = i % kRows * kStepY + 0x7a;
        if (!heard(piece.number)) {
            plate->setPlace(left, top);
            plate->drawPlain(0xa0);
            if (index == cursor) drawLit(*plate, left, top, 0xff64c8ff, cursorLight() * 0x50 / 0xff);
            if (const TextFont* font = fonts.find(24)) {
                const std::u16string text = utf8ToUtf16(engine_.exe->string(kUnheard));
                fonts.draw(*font, real((0x23a - fonts.width(*font, 24.0f, text)) / 2 + left), real(top + 12), 24.0f, 0xdcffffff, text);
            }
            continue;
        }
        if (index == playing_) {
            lit->setPlace(left, top);
            lit->drawPlain(0xff);
            if (index == cursor) drawLit(*lit, left, top, 0xffffffff, cursorLight() * 0x60 / 0xff);
            if (Image* sign = sign_.get()) {
                sign->setPlace(left - 6, top - 4);
                sign->drawPlain(0xff);
            }
        } else {
            plate->setPlace(left, top);
            plate->drawPlain(0xff);
            if (index == cursor) drawLit(*plate, left, top, 0xff64c8ff, cursorLight() * 200 / 0xff);
        }
        const int size = language == 1 ? 24 : 28;
        const int wide = language == 1 && index == kLongTitle ? 23 : size;
        const TextFont* const font = fonts.find(size);
        if (!font) continue;
        const std::u16string& title = piece.title[static_cast<size_t>(language)];
        const int at = (0x23a - fonts.width(*font, real(wide), title)) / 2 + left, y = top + (0x30 - size) / 2;
        StringLook look = StringLook::plain(real(size), 0xff195497);
        look.width = real(wide);
        fonts.drawOutline(*font, real(at), real(y), look, title, 2);
        look.colors.fill(0xffffffff);
        fonts.draw(*font, real(at), real(y), look, title);
    }
}

}  // namespace nyan::luca
