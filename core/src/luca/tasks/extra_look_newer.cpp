// The halves of ExtraLook for HarmoniaFHD.exe, planetarian_SnowGlobe.exe and KOUSAI_TOSHI.exe: other pictures than in the other games.
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/extra_look.hpp"
#include "nyan/luca/tasks/nine_cells.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

namespace {

constexpr int kWhite = 65000;  // a picture of one colour, made by the engine

PicturePointer<Image> opened(ImageList& list, int id) {
    Image* const made = list.open(id);
    return made ? list.track(*made) : PicturePointer<Image>();
}

PicturePointer<ImageRef> cellOf(ImageList& list, const PicturePointer<Image>& sheet) {
    return sheet ? list.track(list.add(*sheet)) : PicturePointer<ImageRef>();
}

}  // namespace

// HarmoniaFHD.exe 0x140079ed0, without the captions and digits (ExtraBase::openSeenPictures) and the hints (open()).
void ExtraLook::openHarmonia(ImageList& front, int number) {
    background = opened(front, kWhite);
    if (background) {
        background->color.fill(0xff282828);
        background->show();
    }
    hasWritten_ = showsBelow_ = false;
    if (number >= 0) {
        constexpr int kBarHeight = 111;
        for (int i = 0; i < 2; ++i) {
            const PicturePointer<Image> bar = opened(front, kWhite);
            if (!bar) continue;
            bar->color.fill(0xff3c3c3c);
            bar->setPart(0.0f, static_cast<float>(i * services_.height), 0.0f, 0.0f, services_.width, kBarHeight);
            bar->show();
        }
        // The pages' names. (The exe writes them on pictures, which the list draws on top of the bars: 0x1401204c0.)
        constexpr std::array<uint64_t, 5> kNames{0x140470110, 0x140470118, 0x140470120, 0x140470128, 0x140470138};
        if (number < static_cast<int>(kNames.size()) && services_.exe && identifyExe(*services_.exe).knownBuild) {
            const std::u16string name = utf8ToUtf16(services_.exe->string(services_.exe->here(kNames[static_cast<size_t>(number)])));
            const int size = services_.width == 1280 ? 38 : 56;
            int y = (kBarHeight - size) / 2;
            for (Text* text : {&written_, &writtenBelow_}) {
                text->create(services_.width, 16, static_cast<int>(name.size()) + 1, 0);
                text->baseSize = size;
                text->setRawText(name, -1);
                text->x = services_.width * 40 / 1280;
                text->y = y;
                y += services_.height;
            }
            hasWritten_ = true;
        }
    }
    frame = opened(front, 60009);  // +0x5fa8: the arrows and the digits
    sign = opened(front, services_.width == 1280 ? 64009 : 64015);
    if (sign) sign->color.fill(0xffc8c8c8);
}

void ExtraLook::drawWritten() {
    if (!hasWritten_) return;
    written_.draw(255);
    if (showsBelow_) writtenBelow_.draw(255);
}

// planetarian_SnowGlobe.exe 0x14007fee0, likewise.
void ExtraLook::openSnowGlobe(ImageList& front, int number) {
    background = opened(front, 60003);
    if (background) background->show();
    parts = opened(front, 64047);
    cells[0] = cellOf(front, parts);  // (+0x7478: no page that was read asks for it.)
    if (cells[0]) cells[0]->setSource(28.0f, 40.0f, 24.0f, 36.0f);
    if (number >= 0) {
        frame = opened(front, 64048);
        title = cellOf(front, frame);
        titleBelow = cellOf(front, frame);
        if (title) {
            title->setPart(0.0f, 0.0f, 0.0f, static_cast<float>(number * 82 + 2), 554, 82);
            title->show();
        }
        if (titleBelow) {
            titleBelow->setPart(0.0f, static_cast<float>(services_.height), 0.0f, static_cast<float>(number * 64), 554, 64);
            titleBelow->show();
        }
    }
    sign = opened(front, services_.width == 1280 ? 64001 : 64007);
    if (sign) sign->color.fill(0xffc8c8c8);
}

// KOUSAI_TOSHI.exe 0x1400b0530, likewise.
void ExtraLook::openKousai(ImageList& front, int number) {
    background = opened(front, 60212);
    if (background) background->show();
    if (number >= 0) {
        bigTitle = opened(front, number == 1 ? 60230 : 60216);
        if (bigTitle) bigTitle->show();
    }
    arrowLeft = opened(front, 60231);
    arrowRight = opened(front, 60233);
    openMarks(front);
}

void ExtraLook::openMarks(ImageList& front) {
    markPlate = opened(front, 63694);
    if (!services_.exe || !identifyExe(*services_.exe).knownBuild) return;
    std::string name = services_.exe->string(services_.exe->here(0x1404f1798));  // 0x1400b2290
    if (const size_t at = name.find("%d"); at != std::string::npos) name.replace(at, 2, std::to_string(services_.width));
    Image* const numbers = front.open(name);
    if (numbers) markNumbers = front.track(*numbers);
}

// KOUSAI_TOSHI.exe 0x1400b0fd0: a plate, a box on the mark of the page that is shown, and the numbers.
void ExtraLook::drawPlatedMarks(int current, int count, int x, int y, int w, int h, float at, int markWidth) {
    const FiberTask* const task = services_.tasks->current();
    const int besideX = task ? static_cast<int>(task->x()) : 0, besideY = task ? static_cast<int>(task->y()) : 0;
    if (markPlate) drawNineCells(services_, *markPlate, 0xffffffff, x + besideX, y + besideY, w, h, {0, 20, 40, 60}, {0, 16, 34, 50});
    services_.parts->frame(0, at + 7.0f, static_cast<float>(y + 7), static_cast<float>(markWidth - 14), static_cast<float>(h - 14), 1, 0xffc49a00);
    Image* const numbers = markNumbers.get();
    if (!numbers) return;
    for (int i = 0; i < count; ++i) {
        const int own = numbers->canvasWidth(), cell = numbers->canvasHeight() / 12;
        numbers->setPart(static_cast<float>(markWidth / 2 - own / 2 + i * w / count + x), static_cast<float>((h - cell) / 2 + y), 0.0f,
                         static_cast<float>((i + 1) * cell), own, cell);
        numbers->color.fill(i == current ? 0xffffffff : 0xff000000);
        numbers->drawRect();
    }
}

void ExtraLook::widen(GuideButtons& row, int id, const GuideButtons::Texts& texts) {
    int widest = 0;
    for (int language = 0; language < languageCount(services_.game); ++language) {
        const int size = services_.style->guide.size[static_cast<size_t>(language)];
        const TextFont* const font = services_.fonts->find(size, language);
        if (font) widest = std::max(widest, size + services_.fonts->width(*font, static_cast<float>(size), texts[static_cast<size_t>(language)], language));
    }
    std::array<int, kMostLanguages> widths;
    widths.fill(widest);
    row.setWidths(id, widths);
}

}  // namespace nyan::luca
