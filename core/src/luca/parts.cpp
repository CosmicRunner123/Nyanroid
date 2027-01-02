#include "nyan/luca/parts.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdio>
#include <utility>

#include "nyan/common/error.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"

namespace nyan::luca {

// ---- What differs ---------------------------------------------------------------------------------------------------

PartsRules partsRulesFor(LucaGame game) {
    PartsRules r;
    switch (game) {
        case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x140451f10, read by 0x140055fc0
        case LucaGame::Kanon: r.padPictureIds = 0x140468010; break;        // read by 0x140057410
        case LucaGame::KousaiToshi:  // KOUSAI_TOSHI.exe 0x140562d50, by 0x1400ca530
        case LucaGame::Cartagra:
            r.padPictureNames = 0x140564d20;  // by 0x1400ebfd0
            r.unnamedKeyIsA = true;
            break;
        case LucaGame::Lunaria: r.padPictureNames = 0x1404e8d00; break;    // by 0x1400939d0
        case LucaGame::SnowGlobe:
            r.padPictureNames = 0x1404e0d20;  // planetarian_SnowGlobe.exe 0x1404f5d20, by 0x140099dd0
            r.unnamedKeyIsA = true;           // 0x14005a200
            break;
        case LucaGame::Air: r.padPictureNames = 0x1404e0d20; break;        // by 0x140094090
        // The same table lies in its data. The code that reads it was not checked in SummerPocketsRB.exe; the rest is as in
        // CARTAGRA.exe, the exe next to it in age.
        case LucaGame::SummerPocketsRB:
            r.padPictureNames = 0x1407c1d10;
            r.unnamedKeyIsA = true;
            break;
        // LOOPERS.exe has no names of such pictures.
        case LucaGame::Loopers:
        case LucaGame::Unknown: break;
        case LucaGame::LittleBusters: r.early = true; break;  // and no pictures of pad buttons but the sheet
    }
    return r;
}

// ---- Names ----------------------------------------------------------------------------------------------------------

namespace {

constexpr std::string_view kFolder = "PARTS/";
constexpr const char* kLanguageEnds[] = {"", "_en", "_zc"};                    // Kanon.exe 0x140573a10
constexpr const char* kFiveLanguageEnds[] = {"", "_en", "_fr", "_zc", "_zt"};  // planetarian_SnowGlobe.exe 0x140584880

bool has(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }
bool endsWith(std::string_view text, std::string_view end) {
    return text.size() >= end.size() && text.substr(text.size() - end.size()) == end;
}

std::vector<std::string> folderStrings(const ExeImage& exe) {
    std::vector<std::string> found;
    for (const ExeSection& s : exe.sections()) {
        if (s.name != ".rdata") continue;
        const Bytes data = exe.read(s);
        const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
        for (size_t at = text.find(kFolder); at != std::string_view::npos; at = text.find(kFolder, at + 1)) {
            const size_t end = text.find('\0', at);
            if (end != std::string_view::npos) found.emplace_back(text.substr(at, end - at));
        }
    }
    return found;
}

std::string withSize(const std::string& name, int size) {
    char digits[16];
    std::snprintf(digits, sizeof digits, "%03d", size);
    std::string out = name;
    const size_t at = out.find("%03d");
    if (at != std::string::npos) out.replace(at, 4, digits);
    return out;
}

}  // namespace

PartsNames readPartsNames(const ExeImage& exe, int width) {
    const std::vector<std::string> all = folderStrings(exe);
    // The compiler put the strings of InitParts one behind the other in the order they are used: the cursor, the frames (the
    // first name with a number of three digits), the tab's frame, the indicator, the pad's cells, the keys' for both widths.
    const auto frame = std::find_if(all.begin(), all.end(), [](const std::string& s) { return has(s, "%03d"); });
    if (frame == all.begin() || all.end() - frame < 7) fail("luca: the exe has no names of shared pictures");
    PartsNames n;
    n.cursor = frame[-1];
    n.frame = frame[0];
    n.tabFrame = frame[1];
    n.indicator = frame[2];
    // planetarian_SnowGlobe.exe 0x140099dd0 has the third indicator's name for French behind the common one.
    auto rest = frame + (endsWith(frame[3], "_en") ? 4 : 3);
    if (all.end() - rest < 4) fail("luca: the exe has no names of shared pictures");
    n.padSheet = *rest++;
    const bool narrow = width == 1280;  // Kanon.exe 0x140093c20: every other width has the pictures for 1920
    const std::string_view end = narrow ? "_1280" : "_1920";
    for (std::string& sheet : n.keySheet) {
        if (all.end() - rest < 2 || !endsWith(rest[0], "_1280") || !endsWith(rest[1], "_1920")) break;
        sheet = endsWith(rest[0], end) ? rest[0] : rest[1];
        rest += 2;
    }
    const auto number = std::find_if(rest, all.end(), [](const std::string& s) { return has(s, "%03d"); });
    if (n.keySheet[0].empty() || !has(n.indicator, "%s") || number == all.end()) fail("luca: the exe's names of shared pictures are not known");
    n.number = *number;
    return n;
}

PartsNames readEarlyPartsNames(const ExeImage& exe) {
    // Seventeen strings of LITBUS_WIN32.exe 0x42e090, in the order it opens them: a window, the cursor's frame, two more
    // windows, the cursor, two buttons, five frames, the tab's, the sign, the pad's cells, the keys', and the table of tone curves.
    const std::vector<std::string> all = folderStrings(exe);
    if (all.size() < 17) fail("luca: the exe has no names of shared pictures");
    PartsNames n;
    std::copy_n(all.begin(), 4, n.windows.begin());
    n.cursor = all[4];
    std::copy_n(all.begin() + 5, 2, n.buttons.begin());
    std::copy_n(all.begin() + 7, 5, n.frames.begin());
    n.tabFrame = all[12];
    n.indicator = all[13];
    n.padSheet = all[14];
    n.keySheet[0] = all[15];
    return n;
}

// ---- Opening --------------------------------------------------------------------------------------------------------

Parts::Parts(Services& services, const PartsRules& rules) : services_(services), rules_(rules) {
    if (!services.exe) fail("luca: the shared pictures need the exe");
    names_ = rules.early ? readEarlyPartsNames(*services.exe) : readPartsNames(*services.exe, services.width);
}

bool Parts::open(TextureRef& ref, std::string_view name) {
    if (name.empty()) return false;
    const std::optional<int> id = services_.files->find(FileKind::Images, name);
    return id && services_.textures->openNow(ref, *id) && ref;
}

// Kanon.exe 0x140093c20. (The tone curves it also reads are TextureStore::loadToneCurves.)
void Parts::load() {
    open(cursor_, names_.cursor);
    for (size_t i = 0; i < windows_.size(); ++i) open(windows_[i], names_.windows[i]);
    for (size_t i = 0; i < buttons_.size(); ++i) open(buttons_[i], names_.buttons[i]);
    for (size_t i = 0; i < earlyFrames_.size(); ++i) open(earlyFrames_[i], names_.frames[i]);
    for (size_t i = 0; i < kFrameSizes.size() && !rules_.early; ++i) open(frames_[i], withSize(names_.frame, kFrameSizes[i]));
    open(tabFrame_, names_.tabFrame);

    // Cells of the four; from..to, each shown for 120 ms.
    static constexpr int kCells[kIndicators][2] = {{3, 0}, {7, 4}, {8, 11}, {12, 15}};
    const bool five = languageCount(services_.game) == 5;
    for (size_t language = 0; language < static_cast<size_t>(languageCount(services_.game)); ++language) {
        for (int k = 0; k < kIndicators; ++k) {
            const char* const* const ends = five ? kFiveLanguageEnds : kLanguageEnds;
            std::string name = names_.indicator;
            // Kanon.exe alone would ask for 1280 on a screen 1920 wide, too; its screen is 1280 wide.
            if (const size_t at = name.find("%d"); at != std::string::npos) name.replace(at, 2, std::to_string(services_.width));
            // planetarian_SnowGlobe.exe 0x140099dd0: French has the English picture for the third.
            const size_t own = five && language == 2 && k == 2 ? 1 : language;
            if (const size_t at = name.find("%s"); at != std::string::npos) name.replace(at, 2, ends[own]);
            Indicator& i = indicators_[language][static_cast<size_t>(k)];
            if (!open(i.picture, name)) continue;
            i.cellWidth = i.picture.place().canvasWidth / 4;
            i.cellHeight = i.picture.place().canvasHeight / 5;
            i.x = services_.width - i.cellWidth - 4;
            if (services_.width == 1920 && language == 2 && k == 3) i.x = 0x79c - i.cellWidth;  // 32 further, only this one
            i.y = 3;
            if (rules_.early) {  // LITBUS_WIN32.exe: cells of a fixed size; 0x42e24b
                i.cellWidth = 0x68;
                i.cellHeight = 0x20;
                i.x = services_.width - 0x6c;
                i.y = 0;
            }
            i.first = i.now = kCells[k][0];
            i.last = kCells[k][1];
            if (rules_.early && k == 0) std::swap(i.first, i.last);
        }
    }

    for (TextureRef& sheet : padSheet_) open(sheet, names_.padSheet);  // both are the same picture
    for (size_t i = 0; i < keySheet_.size(); ++i) open(keySheet_[i], names_.keySheet[i]);
    for (size_t i = 0; i < kNumberSizes.size() && !rules_.early; ++i) open(numbers_[i], withSize(names_.number, kNumberSizes[i]));
}

// ---- Drawing a picture ----------------------------------------------------------------------------------------------

// Where a picture is drawn that was put at 0, 0: Kanon.exe 0x140110af0, 0x140111320, what is left of them for a picture that
// belongs to no layer and moves in no way.
float Parts::atX(const TextureRef& ref) const {
    float x = static_cast<float>(ref.place().left);
    if (sceneShiftX) x += *sceneShiftX;
    if (services_.canvas->origin().task) x += services_.canvas->origin().x;
    return x;
}
float Parts::atY(const TextureRef& ref) const {
    float y = static_cast<float>(ref.place().top);
    if (sceneShiftY) y += *sceneShiftY;
    if (services_.canvas->origin().task) y += services_.canvas->origin().y;
    return y;
}

namespace {

// Kanon.exe 0x1401138d0 for a picture at rest: smooth, but for one with a palette.
DrawParams paramsFor(const TextureRef& ref, int mode) {
    DrawParams p;
    p.texture = ref.texture();
    p.pictureId = ref.picture();
    p.linear = p.texture && p.texture->format != kFormatIndexed;
    p.mode = mode;
    p.depthMode = -1;  // as every picture object: the clip region that is set goes on
    return p;
}

}  // namespace

// Kanon.exe 0x140113150 (the place), 0x140113640 (the cell), 0x140114220 or 0x140113cd0 (the drawing). What lies wholly beside
// the screen is left out there; that can't be seen.
void Parts::drawPart(const TextureRef& ref, float x, float y, float w, float h, float u, float v, float sw, float sh, int alpha,
                     uint32_t color) {
    if (!ref) return;
    DrawParams p = paramsFor(ref, kModeNormal);
    if (alpha < 0xff) color = (color >> 24) * static_cast<uint32_t>(alpha) / 0xff << 24 | (color & 0xffffff);
    p.color = {color, color, color, color};
    const Canvas::Origin& o = services_.canvas->origin();
    float px = static_cast<float>(ref.place().left), py = static_cast<float>(ref.place().top);
    if (sceneShiftX) px += *sceneShiftX;
    if (sceneShiftY) py += *sceneShiftY;
    px += x;
    py += y;
    if (o.task) {
        px += o.x;
        py += o.y;
    }
    services_.canvas->drawRect(p, px, py, w, h, u, v, sw, sh);
}

void Parts::drawPieces(const TextureRef& ref, std::span<const Piece> pieces, int mode, uint32_t over) {
    if (!ref) return;
    Canvas& canvas = *services_.canvas;
    DrawParams p = paramsFor(ref, mode);
    p.color2 = over;
    canvas.beginBatch(p, p.texture, static_cast<int>(pieces.size()) * 4);
    for (const Piece& c : pieces)
        canvas.batchRect(p, c.color[0], c.color[1], c.color[2], c.color[3], c.x, c.y, c.w, c.h, c.u, c.v, c.sw, c.sh);
    canvas.endBatch(p);
}

// ---- The frames of the older set -------------------------------------------------------------------------------------

namespace {

struct EarlyShape {
    int corner, middle;   // sizes of the cells; LITBUS_WIN32.exe has them written out from 0x7e1420 on, for every function
    int left, top;        // how far the first cell stands beside the rectangle
    int lessW, lessH;     // what the middle is smaller than the rectangle
    int apart;            // from style to style
};

constexpr EarlyShape earlyShape(Parts::EarlyFrame which) {
    switch (which) {
        case Parts::EarlyFrame::Round4: return {6, 4, 4, 4, 3, 3, 16};
        case Parts::EarlyFrame::Round8: return {12, 8, 8, 8, 6, 6, 32};
        case Parts::EarlyFrame::Round16: return {24, 16, 16, 16, 12, 12, 64};
        case Parts::EarlyFrame::Window: return {20, 20, 20, 8, -4, 22, 0};
        case Parts::EarlyFrame::Cursor: return {10, 10, 10, 5, -2, 11, 0};
        case Parts::EarlyFrame::LongRow: return {10, 10, 10, 5, 0, 11, 0};
    }
    return {};
}

}  // namespace

Parts::Pieces Parts::earlyFramePieces(EarlyFrame which, int style, float x, float y, int w, int h, const std::array<uint32_t, 4>& c,
                                      float atX, float atY) {
    const EarlyShape s = earlyShape(which);
    int middleH = h - s.lessH;
    if (middleH < 0) middleH = 1;  // the width has no such care
    const int middleW = which == EarlyFrame::LongRow ? 0x456 : w - s.lessW;
    const int left = static_cast<int>(atX + (x - static_cast<float>(s.left)));
    Pieces out;
    int top = static_cast<int>(atY + (y - static_cast<float>(s.top)));
    for (int row = 0; row < 3; ++row) {
        const int height = row == 1 ? middleH : s.corner;
        int at = left;
        for (int column = 0; column < 3; ++column) {
            const int width = column == 1 ? middleW : s.corner;
            const auto from = [&s](int cell) { return cell == 0 ? 0 : cell == 1 ? s.corner : s.corner + s.middle; };
            Piece& p = out[static_cast<size_t>(row * 3 + column)];
            // A corner's cell has its corner's colour, one of an edge those of the edge, the middle all four.
            const size_t t = row == 2 ? 2 : 0, b = row == 0 ? 0 : 2, l = column == 2 ? 1 : 0, r = column == 0 ? 0 : 1;
            p.color = {c[t + l], c[t + r], c[b + l], c[b + r]};
            p.x = static_cast<float>(at);
            p.y = static_cast<float>(top);
            p.w = static_cast<float>(width);
            p.h = static_cast<float>(height);
            p.u = static_cast<float>(from(column) + style * s.apart);
            p.v = static_cast<float>(from(row));
            p.sw = static_cast<float>(column == 1 ? s.middle : s.corner);
            p.sh = static_cast<float>(row == 1 ? s.middle : s.corner);
            at += width;
        }
        top += height;
    }
    return out;
}

void Parts::earlyFrame(EarlyFrame which, int style, float x, float y, int w, int h, const std::array<uint32_t, 4>& corners, int mode) {
    const TextureRef& ref = which == EarlyFrame::Round4    ? earlyFrames_[0]
                            : which == EarlyFrame::Round8  ? earlyFrames_[1]
                            : which == EarlyFrame::Round16 ? earlyFrames_[2]
                            : which == EarlyFrame::Cursor  ? windows_[1]
                            : which == EarlyFrame::Window  ? windows_[2]
                                                           : windows_[3];
    drawPieces(ref, earlyFramePieces(which, style, x, y, w, h, corners, atX(ref), atY(ref)), mode);
}

// ---- Boxes with round corners ---------------------------------------------------------------------------------------

namespace {

// The nine cells for corners of 4 pixels: x, y, width, height. Kanon.exe 0x140522030, CARTAGRA.exe 0x14059fe40, LUNARiA.exe
// 0x140523cf0, AIR.exe 0x14051bd10, SummerPocketsRB.exe 0x1407fce30, LOOPERS.exe 0x1404aaaf0.
constexpr int kFrameCells[9][4] = {{0, 0, 6, 6}, {6, 0, 4, 6},  {10, 0, 6, 6}, {0, 6, 6, 4},  {6, 6, 4, 4},
                                   {10, 6, 6, 4}, {0, 10, 6, 6}, {6, 10, 4, 6}, {10, 10, 6, 6}};

// cvttss2si: toward 0, and of NaN and what doesn't fit the smallest int.
int cut(float v) { return v >= -2147483648.0f && v < 2147483648.0f ? static_cast<int>(v) : std::numeric_limits<int>::min(); }

struct Frame {
    int column = 0;            // width of a style's part of the picture
    int cells[9][4]{};
    float x = 0, y = 0;        // where the first cell goes
    float middleW = 0, middleH = 0;
};

// The part the three functions have in common. `corner`: what a picture's radius is divided by for its cells, when it is the
// next smaller one. That is 4, the radius of kFrameCells; the function with four colours has 8 instead, in all four exes, so
// it draws such a box with cells half as large as they are.
Frame frameFor(int radius, float x, float y, float w, float h, int instead, int corner = 4) {
    Frame f;
    float s = static_cast<float>(radius) * 0.25f;
    if (radius < 4) s = 1.0f;
    const auto scale = [&f](float by) {
        for (int i = 0; i < 9; ++i)
            for (int k = 0; k < 4; ++k) f.cells[i][k] = static_cast<int16_t>(cut(static_cast<float>(kFrameCells[i][k]) * by));
        f.column = cut(by * 16.0f);
    };
    scale(s);
    f.middleW = w - s * 8.0f;
    f.middleH = h - s * 8.0f;
    if (instead >= 0) scale(instead < 4 ? 1.0f : static_cast<float>(instead / 4));  // see Parts::pictureFor()
    else if (const int size = Parts::kFrameSizes[static_cast<size_t>(Parts::frameIndex(radius))]; size != radius)
        scale(static_cast<float>(size / corner));
    if (f.middleW < 0.0f) f.middleW = 0.0f;
    if (f.middleH < 0.0f) f.middleH = 0.0f;
    const auto outside = static_cast<float>(cut(s + s));
    f.x = x - outside;
    f.y = y - outside;
    return f;
}

// Lays the cells out; colorAt(row, column) is the colour of a point of the grid of 4 x 4 (rows and columns 0 to 3).
template <typename ColorAt>
Parts::Pieces layOut(const Frame& f, int style, float atX, float atY, ColorAt colorAt) {
    Parts::Pieces out;
    int y = cut(atY + f.y);
    for (int row = 0; row < 3; ++row) {
        int x = cut(atX + f.x);
        int height = 0;
        for (int column = 0; column < 3; ++column) {
            const int* c = f.cells[row * 3 + column];
            const int w = column == 1 ? cut(f.middleW) : c[2];
            height = row == 1 ? cut(f.middleH) : c[3];
            Parts::Piece& p = out[static_cast<size_t>(row * 3 + column)];
            p.color = {colorAt(row, column), colorAt(row, column + 1), colorAt(row + 1, column), colorAt(row + 1, column + 1)};
            p.x = static_cast<float>(x);
            p.y = static_cast<float>(y);
            p.w = static_cast<float>(w);
            p.h = static_cast<float>(height);
            p.u = static_cast<float>(c[0] + f.column * style);
            p.v = static_cast<float>(c[1]);
            p.sw = static_cast<float>(c[2]);
            p.sh = static_cast<float>(c[3]);
            x += w;
        }
        y += height;
    }
    return out;
}

// a * partA + b * partB, each of the four bytes cut to a whole number.
uint32_t mix(uint32_t a, float partA, uint32_t b, float partB) {
    const auto byte = [&](int shift) {
        return static_cast<uint32_t>(cut(static_cast<float>(b >> shift & 0xff) * partB + static_cast<float>(a >> shift & 0xff) * partA));
    };
    return std::min(byte(24), 0xffu) << 24 | byte(16) << 16 | byte(8) << 8 | byte(0);
}

// How far along the side the two inner lines of the grid are.
struct Inner {
    float first, second;
};
Inner innerLines(int corner, float middle) {
    const auto whole = static_cast<float>(cut(static_cast<float>(corner * 2) + middle));
    if (whole == 0.0f) return {0.0f, 0.0f};  // the exe divides by 0, for a box without any size
    return {static_cast<float>(corner) / whole, (whole - static_cast<float>(corner)) / whole};
}

}  // namespace

// Kanon.exe 0x1400969a0, CARTAGRA.exe 0x1400eebd0, LUNARiA.exe 0x140096730, AIR.exe 0x140097040.
Parts::Pieces Parts::framePieces(int radius, float x, float y, float w, float h, int style, uint32_t color, float atX, float atY,
                                 int instead) {
    const Frame f = frameFor(radius, x, y, w, h, instead);
    return layOut(f, style, atX, atY, [color](int, int) { return color; });
}

// Kanon.exe 0x140097500, CARTAGRA.exe 0x1400f01f0, LUNARiA.exe 0x1400972a0, AIR.exe 0x140097ba0.
Parts::Pieces Parts::framePieces(int radius, float x, float y, float w, float h, int style, uint32_t top, uint32_t bottom, float atX, float atY,
                                 int instead) {
    const Frame f = frameFor(radius, x, y, w, h, instead);
    const Inner rows = innerLines(f.cells[0][3], f.middleH);
    const uint32_t lines[4] = {top, mix(top, 1.0f - rows.first, bottom, rows.first), mix(top, 1.0f - rows.second, bottom, rows.second), bottom};
    return layOut(f, style, atX, atY, [&lines](int row, int) { return lines[row]; });
}

// Kanon.exe 0x140098330, CARTAGRA.exe 0x1400f10b0, LUNARiA.exe 0x1400980c0, AIR.exe 0x140098a50.
Parts::Pieces Parts::framePieces(int radius, float x, float y, float w, float h, int style, const std::array<uint32_t, 4>& corners, float atX,
                                 float atY, int instead) {
    const Frame f = frameFor(radius, x, y, w, h, instead, 8);
    const Inner columns = innerLines(f.cells[0][2], f.middleW), rows = innerLines(f.cells[0][3], f.middleH);
    uint32_t grid[4][4];
    const auto down = [&rows](uint32_t from, uint32_t to, int row) {
        if (row == 0 || row == 3) return row == 0 ? from : to;
        const float part = row == 1 ? rows.first : rows.second;
        return mix(from, 1.0f - part, to, part);
    };
    // The two outer columns first; the inner ones are mixed from their rounded colours.
    for (int row = 0; row < 4; ++row) {
        const uint32_t left = down(corners[0], corners[2], row), right = down(corners[1], corners[3], row);
        grid[row][0] = left;
        grid[row][1] = mix(left, 1.0f - columns.first, right, columns.first);
        grid[row][2] = mix(left, 1.0f - columns.second, right, columns.second);
        grid[row][3] = right;
    }
    return layOut(f, style, atX, atY, [&grid](int row, int column) { return grid[row][column]; });
}

int Parts::frameIndex(int radius) {
    int index = 0;
    for (size_t i = 0; i < kFrameSizes.size(); ++i)
        if (radius >= kFrameSizes[i]) index = static_cast<int>(i);
    return index;
}

// fitted: LOOPERS has pictures for eleven sizes only. Whatever its exe asks for, a box whose picture is missing would not be
// seen at all, so the next smaller one that is there takes its place. In the other games none is missing.
Parts::Chosen Parts::pictureFor(int radius) const {
    const int wanted = frameIndex(radius);
    int index = wanted;
    while (index > 0 && !frames_[static_cast<size_t>(index)]) --index;
    return {frames_[static_cast<size_t>(index)], index == wanted ? -1 : kFrameSizes[static_cast<size_t>(index)]};
}

void Parts::frame(int radius, float x, float y, float w, float h, int style, uint32_t color) {
    frameWithMode(kModeNormal, radius, x, y, w, h, style, color);
}

void Parts::frameWithMode(int mode, int radius, float x, float y, float w, float h, int style, uint32_t color) {
    if (color >> 24 == 0) return;
    if (radius == 0 && style == 1) return services_.canvas->fillRectAtTask(x, y, w, h, color, mode);
    const auto [ref, instead] = pictureFor(radius);
    drawPieces(ref, framePieces(radius, x, y, w, h, style, color, atX(ref), atY(ref), instead), mode);
}

void Parts::frameOf(const TextureRef& picture, float x, float y, float w, float h, uint32_t color) {
    if (color >> 24 == 0) return;
    drawPieces(picture, framePieces(16, x, y, w, h, 0, color, atX(picture), atY(picture)), kModeNormal);
}

void Parts::frame(int radius, float x, float y, float w, float h, int style, uint32_t top, uint32_t bottom) {
    if (radius == 0 && style == 1)  // whatever its alpha
        return services_.canvas->fillRectAtTask(x, y, w, h, {top, top, bottom, bottom}, kModeNormal);
    if (top >> 24 == 0 && bottom >> 24 == 0) return;
    const auto [ref, instead] = pictureFor(radius);
    drawPieces(ref, framePieces(radius, x, y, w, h, style, top, bottom, atX(ref), atY(ref), instead), kModeNormal);
}

void Parts::frame(int radius, float x, float y, float w, float h, int style, const std::array<uint32_t, 4>& corners, int mode) {
    if (corners[0] >> 24 == 0 && corners[1] >> 24 == 0 && corners[2] >> 24 == 0 && corners[3] >> 24 == 0) return;
    if (radius == 0 && style == 1) return services_.canvas->fillRectAtTask(x, y, w, h, corners, kModeNormal);  // not `mode`
    const auto [ref, instead] = pictureFor(radius);
    drawPieces(ref, framePieces(radius, x, y, w, h, style, corners, atX(ref), atY(ref), instead), mode);
}

// ---- A window's frame -----------------------------------------------------------------------------------------------

Parts::Pieces Parts::windowPieces(const std::array<Cell, 9>& cells, int edge, int x, int y, int w, int h, int alpha, float atX, float atY) {
    const int middleW = std::max(w + (edge - cells[0].width) * 2, 0), middleH = std::max(h + (edge - cells[0].height) * 2, 0);
    const uint32_t color = static_cast<uint32_t>(std::min(alpha, 0xff)) << 24 | 0xffffff;
    Pieces out;
    float top = atY + static_cast<float>(y - edge);
    for (size_t row = 0; row < 3; ++row) {
        int left = cut(atX + static_cast<float>(x - edge));
        int height = 0;
        for (size_t column = 0; column < 3; ++column) {
            const Cell& c = cells[row * 3 + column];
            const int width = column == 1 ? middleW : c.width;
            height = row == 1 ? middleH : c.height;
            Piece& p = out[row * 3 + column];
            p.color = {color, color, color, color};
            p.x = static_cast<float>(left), p.y = top;
            p.w = static_cast<float>(width), p.h = static_cast<float>(height);
            p.u = static_cast<float>(c.x), p.v = static_cast<float>(c.y);
            p.sw = static_cast<float>(c.width), p.sh = static_cast<float>(c.height);
            left += width;
        }
        top += static_cast<float>(height);
    }
    return out;
}

void Parts::windowFrame(const TextureRef& picture, const std::array<Cell, 9>& cells, int edge, int x, int y, int w, int h, int alpha,
                        uint32_t over) {
    drawPieces(picture, windowPieces(cells, edge, x, y, w, h, alpha, atX(picture), atY(picture)), kModeNormal, over);
}

// LITBUS_WIN32.exe 0x431be0 (cells: 0x7e1424), 0x4316f0 (0x7e14c4), 0x4318c0 (0x7e1474).
Parts::Pieces Parts::glassPieces(int x, int y, int w, int h, int style, const std::array<uint32_t, 4>& corners, float atX, float atY) {
    constexpr int kCorner = 24, kMiddle = 16, kOutside = 16, kColumn = 64;
    const int from[3] = {0, kCorner, kCorner + kMiddle}, size[3] = {kCorner, kMiddle, kCorner};
    const int middleW = w - 12, middleH = h - 12 < 0 ? 1 : h - 12;
    Pieces out;
    int top = cut(atY + static_cast<float>(y - kOutside));
    for (size_t row = 0; row < 3; ++row) {
        int left = cut(atX + static_cast<float>(x - kOutside));
        const int height = row == 1 ? middleH : kCorner;
        for (size_t column = 0; column < 3; ++column) {
            const int width = column == 1 ? middleW : kCorner;
            const auto colour = [&](size_t down, size_t across) {
                const size_t r = row == 1 ? down : row / 2, c = column == 1 ? across : column / 2;
                return corners[r * 2 + c];
            };
            Piece& p = out[row * 3 + column];
            p.color = {colour(0, 0), colour(0, 1), colour(1, 0), colour(1, 1)};
            p.x = static_cast<float>(left), p.y = static_cast<float>(top);
            p.w = static_cast<float>(width), p.h = static_cast<float>(height);
            p.u = static_cast<float>(from[column] + style * kColumn), p.v = static_cast<float>(from[row]);
            p.sw = static_cast<float>(size[column]), p.sh = static_cast<float>(size[row]);
            left += width;
        }
        top += height;
    }
    return out;
}

// LITBUS_WIN32.exe 0x431030; the cells 0x7e15b0 are kFrameCells.
void Parts::smallGlass(const TextureRef& picture, int x, int y, int w, int h, int style, uint32_t colour) {
    if (colour >> 24 == 0) return;
    Pieces out;
    const int middleW = w - 3, middleH = h - 3 < 0 ? 1 : h - 3;
    int top = cut(atY(picture) + static_cast<float>(y - 4));
    for (size_t row = 0; row < 3; ++row) {
        int left = cut(atX(picture) + static_cast<float>(x - 4));
        const int high = row == 1 ? middleH : 6;
        for (size_t column = 0; column < 3; ++column) {
            const int* const c = kFrameCells[row * 3 + column];
            const int wide = column == 1 ? middleW : 6;
            out[row * 3 + column] = {{colour, colour, colour, colour}, static_cast<float>(left), static_cast<float>(top), static_cast<float>(wide),
                                     static_cast<float>(high), static_cast<float>(c[0] + style * 16), static_cast<float>(c[1]),
                                     static_cast<float>(c[2]), static_cast<float>(c[3])};
            left += wide;
        }
        top += high;
    }
    drawPieces(picture, out, kModeNormal);
}

void Parts::glass(const TextureRef& picture, int x, int y, int w, int h, int style, const std::array<uint32_t, 4>& corners) {
    drawPieces(picture, glassPieces(x, y, w, h, style, corners, atX(picture), atY(picture)), kModeNormal);
}

void Parts::bar(const TextureRef& picture, const std::array<Cell, 3>& cells, int x, int y, int w, int alpha) {
    const uint32_t color = static_cast<uint32_t>(std::min(alpha, 0xff)) << 24 | 0xffffff;
    const int middle = std::max(w - cells[0].width * 2, 0);
    std::array<Piece, 3> pieces;
    float left = atX(picture) + static_cast<float>(x);
    for (size_t i = 0; i < pieces.size(); ++i) {
        const Cell& c = cells[i];
        Piece& p = pieces[i];
        p.color = {color, color, color, color};
        p.x = left, p.y = atY(picture) + static_cast<float>(y);
        p.w = static_cast<float>(i == 1 ? middle : c.width), p.h = static_cast<float>(c.height);
        p.u = static_cast<float>(c.x), p.v = static_cast<float>(c.y);
        p.sw = static_cast<float>(c.width), p.sh = static_cast<float>(c.height);
        left += p.w;
    }
    drawPieces(picture, pieces, kModeNormal);
}

// ---- Keys and pad buttons -------------------------------------------------------------------------------------------

void Parts::key(int sheet, int style, const Cell& c, float x, float y, int alpha) {
    // A task with a size of its own: everything is meant in its pixels (0x140113150, 0x140113640).
    const Canvas::Origin& o = services_.canvas->origin();
    const auto wide = [&](float v) { return o.task && o.width != 0 ? static_cast<float>(services_.width) * v / static_cast<float>(o.width) : v; };
    const auto high = [&](float v) { return o.task && o.width != 0 ? static_cast<float>(services_.height) * v / static_cast<float>(o.height) : v; };
    const float u = wide(c.x), v = high(c.y), w = wide(c.width), h = high(c.height);
    drawPart(this->sheet(sheet, style), wide(x), high(y), w, h, u, v, w, h, alpha);
}

namespace {

enum PadButton { kPadLeft, kPadRight, kPadA, kPadB, kPadX, kPadY, kPadStart, kPadSelect };

// Steam's numbers of these buttons (k_EInputActionOrigin), which the exes' table of pictures goes by; the names in it say
// the same. Which button does what is a setting of the player's in Steam; here it is what the names of the exe's actions
// say: menu_A is A, or the cross (fitted: Steam's own default layouts for the games were not looked at).
constexpr int kPadNumbers[7][8] = {
    {0, 0, 0, 0, 0, 0, 0, 0},                  // None
    {140, 141, 114, 115, 116, 117, 120, 121},  // XboxOne
    {179, 180, 153, 154, 155, 156, 159, 160},  // Xbox360
    {97, 98, 50, 51, 53, 52, 56, 57},          // Ps4: cross, circle, square, triangle, options, share
    {306, 307, 258, 259, 261, 260, 264, 265},  // Ps5: the same, create for share
    {219, 220, 192, 193, 194, 195, 198, 199},  // Switch
    {380, 381, 333, 334, 335, 336, 339, 340},  // SteamDeck
};
constexpr int kPs4Options = 56, kPs4Share = 57;
constexpr int kPadPictures = 406;

}  // namespace

// Kanon.exe 0x140058fc0, CARTAGRA.exe 0x1400a9fd0, LUNARiA.exe 0x140057a20, AIR.exe 0x140057f30. The numbers they look up
// ([0x140bfb724..0x140bfb740]) are what Steam says for the actions menu_left, menu_right, menu_A, menu_B, menu_X, menu_Y,
// menu_start and menu_select (0x140286000).
int Parts::padButton(uint64_t keys) const {
    int button;
    switch (keys) {
        case bit(Key::Left): button = kPadLeft; break;
        case bit(Key::Right): button = kPadRight; break;
        case bit(Key::Decide): button = kPadA; break;
        case bit(Key::Cancel):
        case bit(Key::X): button = kPadB; break;
        case bit(Key::PadX):
        case bit(Key::Delete):
        case bit(Key::W): button = kPadX; break;
        case bit(Key::Unnamed): button = rules_.unnamedKeyIsA ? kPadA : kPadX; break;
        case bit(Key::PadY):
        case bit(Key::F1):
        case bit(Key::Tab):
        case bit(Key::D): button = kPadY; break;
        case bit(Key::S): button = kPadStart; break;
        case bit(Key::A): button = kPadSelect; break;
        default: return 0;
    }
    return kPadNumbers[static_cast<size_t>(pad_)][button];
}

void Parts::setPad(PadKind kind) {
    // An exe without such pictures goes on with the sheets'.
    pad_ = rules_.padPictureIds != 0 || rules_.padPictureNames != 0 ? kind : PadKind::None;
}

int Parts::padPicture(uint64_t keys) const {
    const int button = padButton(keys);
    if (button <= 0 || button >= kPadPictures) return 0;
    if (const auto known = padIds_.find(button); known != padIds_.end()) return known->second;
    int id = 0;
    const auto at = static_cast<uint64_t>(button);
    if (rules_.padPictureIds != 0) {
        id = services_.exe->i32(rules_.padPictureIds + at * 4);
    } else if (const uint64_t name = services_.exe->pointer(rules_.padPictureNames + at * services_.exe->pointerSize()); name != 0) {
        id = services_.files->find(FileKind::Images, services_.exe->string(name)).value_or(0);
    }
    return padIds_[button] = id;
}

const TextureRef& Parts::padRef(uint64_t keys) {
    // The exe opens all 406 pictures when it starts (0x140057410); here each one when it is first shown.
    const int id = padPicture(keys);
    const auto [at, isNew] = padPictures_.try_emplace(id);
    if (isNew && id != 0) services_.textures->openNow(at->second, id);
    return at->second;
}

// Kanon.exe 0x140220cc0 knows the two pictures by their ids, 64169 and 64170. LUNARiA.exe, CARTAGRA.exe and AIR.exe don't
// move any (0x14021cc50, 0x140286530, 0x140225d50).
Parts::Shift Parts::padKeyShift(uint64_t keys) const {
    const int button = padButton(keys);
    if (rules_.padPictureIds != 0 && (button == kPs4Options || button == kPs4Share)) return {-3, -2};
    return {};
}

int Parts::padKeyWidth(uint64_t keys) { return padRef(keys).place().shownWidth; }

void Parts::padKey(uint64_t keys, float x, float y, int alpha) {
    const TextureRef& ref = padRef(keys);
    if (!ref) return;
    const Canvas::Origin& o = services_.canvas->origin();
    if (o.task && o.width != 0) {
        x = static_cast<float>(services_.width) * x / static_cast<float>(o.width);
        y = static_cast<float>(services_.height) * y / static_cast<float>(o.height);
    }
    const auto w = static_cast<float>(ref.place().shownWidth), h = static_cast<float>(ref.place().shownHeight);
    drawPart(ref, x, y, w, h, 0, 0, w, h, alpha);
}

// ---- Numbers --------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14009a360 and 0x14009a290, LUNARiA.exe 0x14009a340, AIR.exe 0x14009a7e0, CARTAGRA.exe 0x1400f3b60: the digits
// stand one below the other in their picture, 0 first.
void Parts::number(int size, int x, int y, int w, unsigned value, uint32_t color) {
    const auto at = std::find(kNumberSizes.begin(), kNumberSizes.end(), size);
    if (at == kNumberSizes.end()) return;
    // In a task with a size of its own the exe takes the width it scaled for one digit as the picture's own for the next, so
    // that the numbers would shrink with every frame. Here the width stays what it is.
    const TextureRef& ref = numbers_[static_cast<size_t>(at - kNumberSizes.begin())];
    if (!ref) return;
    const Canvas::Origin& o = services_.canvas->origin();
    const int width = ref.place().shownWidth;
    const auto digit = [&](int left, unsigned number) {
        float u = 0, v = static_cast<float>(size * static_cast<int>(number)), sw = static_cast<float>(width), sh = static_cast<float>(size);
        int px = left, py = y;
        if (o.task && o.width != 0) {
            v = static_cast<float>(services_.height) * v / static_cast<float>(o.height);
            sw = static_cast<float>(services_.width) * sw / static_cast<float>(o.width);
            sh = static_cast<float>(services_.height) * sh / static_cast<float>(o.height);
            px = px * services_.width / o.width;
            py = py * services_.height / o.height;
        }
        drawPart(ref, static_cast<float>(px), static_cast<float>(py), sw, sh, u, v, sw, sh, 0xff, color);
    };
    const int middle = x + w / 2;
    if (static_cast<int>(value) < 10) {
        digit(middle - width / 2, value);
    } else {
        digit(middle - width, value / 10);
        digit(middle, value % 10);
    }
}

// ---- Plain shapes ---------------------------------------------------------------------------------------------------

void Parts::outline(float x, float y, float w, float h, const std::array<uint32_t, 4>& corners) {
    Canvas& canvas = *services_.canvas;
    if (canvas.origin().task) {
        x += canvas.origin().x;
        y += canvas.origin().y;
    }
    // Through the middle of the pixels.
    x += 0.5f;
    y += 0.5f;
    if (!canvas.selectFill(kModeNormal)) return;
    const float right = (w - 1.0f) + x, bottom = (h - 1.0f) + y, z = canvas.baseZ();
    const float points[8][2] = {{x, y}, {right, y}, {right, y}, {right, bottom}, {right, bottom}, {x, bottom}, {x, bottom}, {x, y - 1.0f}};
    const uint32_t colors[8] = {corners[0], corners[1], corners[1], corners[3], corners[3], corners[2], corners[2], corners[0]};
    const uint32_t offset = canvas.allocate(sizeof(FillVertex) * 8);
    for (uint32_t i = 0; i < 8; ++i) canvas.put(offset + i * uint32_t{sizeof(FillVertex)}, FillVertex{colors[i], points[i][0], points[i][1], z});
    canvas.drawLines(offset, 4);
}

void Parts::ball(int radius, float x, float y, float w, float h, uint32_t color) {
    Canvas& canvas = *services_.canvas;
    const auto r = static_cast<float>(radius);
    const auto across = static_cast<float>(radius * 2);
    // What lies between the halves of the ball.
    w = std::max(across, w) - across;
    h = std::max(across, h) - across;
    x += r;
    if (w > 0.0f && h > 0.0f) canvas.fillRectAtTask(x - r, y + r, w + across, h + 1.0f, color, kModeNormal);
    if (const Canvas::Origin& o = canvas.origin(); o.task) {
        x += o.x;
        y += o.y;
        if (o.width != 0) {  // the radius stays what it is
            const auto screenW = static_cast<float>(services_.width), screenH = static_cast<float>(services_.height);
            const auto taskW = static_cast<float>(o.width), taskH = static_cast<float>(o.height);
            x = screenW * x / taskW;
            y = screenH * y / taskH;
            w = screenW * w / taskW;
            h = screenH * h / taskH;
        }
    }
    if (!canvas.selectFill(kModeNormal)) return;
    // Two lines for each row, from the upper and the lower edge inwards.
    const uint32_t offset = canvas.allocate(sizeof(FillVertex) * 4 * static_cast<size_t>(radius));
    const float z = canvas.baseZ() / 60000.0f;
    const float right = x + w, bottom = ((y + r) + h) + r;
    for (int row = 0; row < radius; ++row) {
        const int from = radius - row;
        const float half = std::sqrt(static_cast<float>(radius * radius - from * from));
        const auto down = static_cast<float>(row);
        const float left = x - half, end = right + half, upper = (down + y) + 1.0f, lower = bottom - down;
        const uint32_t at = offset + static_cast<uint32_t>(row) * uint32_t{4 * sizeof(FillVertex)};
        canvas.put(at, FillVertex{color, left, upper, z});
        canvas.put(at + uint32_t{sizeof(FillVertex)}, FillVertex{color, end, upper, z});
        canvas.put(at + uint32_t{2 * sizeof(FillVertex)}, FillVertex{color, left, lower, z});
        canvas.put(at + uint32_t{3 * sizeof(FillVertex)}, FillVertex{color, end, lower, z});
    }
    canvas.drawLines(offset, radius * 2);
}

Parts::Rectangles::Rectangles(Canvas& canvas, int count) : canvas_(canvas) {
    if (count <= 0 || !canvas.selectFill(kModeNormal)) return;
    room_ = count * 4;
    offset_ = canvas.allocate(sizeof(FillVertex) * static_cast<size_t>(room_));
}

void Parts::Rectangles::add(float x, float y, float w, float h, const std::array<uint32_t, 4>& corners) {
    if (used_ + 4 > room_) return;  // the exe would write past its room
    if (canvas_.origin().task) {
        x += canvas_.origin().x;
        y += canvas_.origin().y;
    }
    const float z = canvas_.baseZ();
    const FillVertex points[4] = {{corners[0], x, y, z}, {corners[1], x + w, y, z}, {corners[2], x, y + h, z}, {corners[3], x + w, y + h, z}};
    for (const FillVertex& v : points) canvas_.put(offset_ + static_cast<uint32_t>(used_++) * uint32_t{sizeof(FillVertex)}, v);
}

void Parts::Rectangles::end() {
    if (used_ > 0) canvas_.drawQuads(offset_, used_ / 4);
    used_ = room_ = 0;
}

// ---- The indicator --------------------------------------------------------------------------------------------------

Parts::Cell Parts::Indicator::cell() const {
    if (cellWidth <= 0) return {};
    int row = now, column = 0;
    if (const int perRow = picture.place().canvasWidth / cellWidth; perRow > 1) {
        row = now / perRow;
        column = now % perRow;
    }
    return {static_cast<int16_t>(column * cellWidth), static_cast<int16_t>(row * cellHeight), static_cast<int16_t>(cellWidth),
            static_cast<int16_t>(cellHeight)};
}

void Parts::Indicator::step(double time) {
    if (changed != 0.0 && !(std::fabs(time - changed) >= kCellTime)) return;
    if (first < last) {
        if (++now > last) now = first;
    } else if (first > last) {
        if (--now < last) now = first;
    }
    changed = time;
}

void Parts::indicator(int number, Language language, int right, int alpha) {
    Indicator& i = indicators_[static_cast<size_t>(language)][static_cast<size_t>(number)];
    if (!i.picture) return;
    if (i.frame != services_.clock->counter()) {
        i.frame = services_.clock->counter();
        i.shown = i.cell();
        i.step(services_.clock->now());
    }
    const Cell c = i.shown;
    const auto w = static_cast<float>(c.width), h = static_cast<float>(c.height);
    drawPart(i.picture, static_cast<float>(i.x) + static_cast<float>(right), static_cast<float>(i.y), w, h, c.x, c.y, w, h, alpha);
}

}  // namespace nyan::luca
