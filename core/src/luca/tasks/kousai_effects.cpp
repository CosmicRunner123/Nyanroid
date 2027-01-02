#include "nyan/luca/tasks/kousai_effects.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>

#include "../siglus_parts.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/siglus_particle.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

// Every address here is KOUSAI_TOSHI.exe's.

using namespace siglus;

// ---- AllFadeOut

namespace {
constexpr int kBlack = 65001;  // a picture of one colour, made by the engine
constexpr int kFileGroups = 8, kGroupSize = 10;
}  // namespace

AllFadeOut::AllFadeOut(Engine& engine) : ImageLinkedTask(engine) {}

// What both ways come to: nothing is left but, if it isn't black, the colour.
void AllFadeOut::emptyScene(Context& context) {
    ScriptCommands& commands = engine_.script().commands();
    for (int group = -1; group < kFileGroups; ++group) commands.initPictures(context, group, -1);
    if (colour_ != kBlack) commands.loadPicture(context, 0, 0, colour_, 0, 0, 0.0f, 0.0f, 0, false);
    commands.draw(context, 0, 0, -1, -1, -1, -1, false);
    engine_.messageWin().clear(0, false);
}

void AllFadeOut::startFromScript(ScriptVm& script) {
    Context& context = *script.asContext();
    colour_ = context.operands().u16();
    if (colour_ == 0) colour_ = kBlack;
    frames_ = context.operands().u16() * 60 / 1000;
    mode_ = context.operands().i16(1);

    int group = 0, index = 0;
    for (int g = 0; g < kFileGroups; ++g) {
        for (int i = 0; i < kGroupSize; ++i) {
            if (context.records.picture(g, i).picture != 0) continue;
            group = g, index = i;
            break;
        }
    }
    if (engine_.motion.replay > 0 || engine_.motion.quiet || engine_.script().mayShorten()) {
        emptyScene(context);
        return;
    }
    putAt(context, group, index, 0);
    engine_.screen().takeChangeAt(numbers[0], numbers[1]);
    visible = true;
    leaveWithPicture = 0;
    alpha_.put(255);
    alpha_.rise(frames_, engine_.motionRules);
    context.notAtEnd = false;  // the script stands still until the end of main()
}

void AllFadeOut::main() {
    Script& script = engine_.script();
    for (bool waited = false;; waited = true) {
        alpha_.look(engine_.motion, engine_.motionRules);
        if (!alpha_.busy()) break;
        if (waited) Fiber::yield();
        if (!script.hasFocus() && !engine_.messageWin().hasFocus()) continue;
        const bool next = engine_.input->keys.isPressed(Action::NextWholeMessage);
        if (next || engine_.input->keys.isPressed(Action::GoOn) || engine_.input->pointers.tapped() || script.mayShorten()) {
            if (next) script.setRunMode(RunMarks::kNextWhole);
            break;
        }
        engine_.messageWin().runsDuring[1] = true;
    }
    Context& context = script.context();
    emptyScene(context);
    context.notAtEnd = true;
}

void AllFadeOut::draw(DrawStep step) {
    if (step != DrawStep::MessageOver) return;
    const int alpha = alpha_.value();
    const Canvas::Solid* solid = alpha != 0 ? engine_.canvas->solid(colour_) : nullptr;
    if (!solid) return;
    const uint32_t strength = (solid->color >> 24) * static_cast<uint32_t>(alpha) / 0xff;
    engine_.canvas->fillRect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), strength << 24 | (solid->color & 0xffffff), mode_);
}

// ---- Flash

namespace {
constexpr int kWhite = 65000;
}

KousaiFlash::KousaiFlash(Engine& engine) : ImageLinkedTask(engine), list_(engine) {}

void KousaiFlash::startFromScript(ScriptVm& script) {
    readPlace(script);
    OperandReader& operands = script.operands();
    red_ = operands.u8(0xff);
    green_ = operands.u8(0xff);
    blue_ = operands.u8(0xff);
    strength_ = operands.u8(0xc0);
    ms_ = operands.i32(300);
    easing_ = operands.u8(0);
    step_ = operands.u8(static_cast<int>(DrawStep::InPicture));
    added_ = operands.u8(0);
}

int KousaiFlash::strengthAt(int now, int ms, int strength, int easing) {
    const int half = ms / 2;
    if (now <= half) return SiglusDraw::between(now, 0, half, 0, strength, easing);
    if (now <= ms) return SiglusDraw::between(now, half, ms, strength, 0, easing);
    return -1;
}

void KousaiFlash::main() {
    Image& picture = addPicture(list_);
    while (!picture.open(kWhite)) Fiber::yield();
    picture.setColor(0, red_, green_, blue_);
    if (added_ == 1) picture.params.mode = kModeAdd;
    picture.show();
    const double began = engine_.clock->now();
    for (;;) {
        const int strength = strengthAt(std::max(static_cast<int>(engine_.clock->now() - began), 0), ms_, strength_, easing_);
        if (strength < 0 || engine_.script().mayShorten()) return;
        picture.setColor(strength, red_, green_, blue_);
        Fiber::yield();
    }
}

void KousaiFlash::draw(DrawStep step) {
    if (static_cast<int>(step) == step_) list_.draw();
}

// ---- TimeDisp

namespace {
constexpr int kPlate = 0x61d6, kDigits = 0x61d7;
constexpr int kColon = 10, kDigitColumns = 12;
constexpr int kTimeOutside = 1920, kTimeX = 1431, kTimeY = 179;
}  // namespace

TimeDisp::TimeDisp(Engine& engine) : ImageLinkedTask(engine), list_(engine), timeline_(engine) {}

void TimeDisp::listFiles(FileList& files) {
    files.add(FileKind::Images, kPlate);
    files.add(FileKind::Images, kDigits);
}

void TimeDisp::startFromScript(ScriptVm& script) {
    readPlace(script);
    script.operands().i32(0);
    const std::u16string text = script.operands().text().str();
    // (The exe reads on behind a text that is too short.)
    for (size_t i = 0; i < digits_.size(); ++i) digits_[i] = i < text.size() ? text[i] - u'0' : 0;
}

void TimeDisp::main() {
    std::array<Image*, 6> pictures{};
    for (Image*& picture : pictures) picture = &addPicture(list_);
    for (Image* picture : pictures) {
        while (!picture->open(picture == pictures[0] ? kPlate : kDigits)) Fiber::yield();
        picture->show();
    }
    const std::array<int, 5> cells = {kColon, digits_[0], digits_[1], digits_[2], digits_[3]};
    constexpr std::array<int, 5> kAcross = {143, 65, 110, 181, 226};
    for (Image* picture : pictures) picture->place[1].put(static_cast<float>(kTimeOutside), static_cast<float>(kTimeY));
    for (size_t i = 0; i < cells.size(); ++i) {
        showCell(*pictures[i + 1], cells[i], kDigitColumns, 1);
        pictures[i + 1]->place[2].put(static_cast<float>(kAcross[i]), 35.0f);
    }

    timeline_.clear();
    for (Image* picture : pictures) {
        timeline_.addAlpha(list_, *picture, 0, 0xff, 800, 0, SiglusDraw::SlowEnd);
        SiglusDraw::Event slides;
        slides.kind = SiglusDraw::MoveX;
        slides.target = SiglusDraw::Picture;
        slides.number = -1;
        slides.image = list_.track(*picture);
        slides.from = kTimeOutside;
        slides.to = kTimeX;
        slides.length = 800;
        slides.easing = SiglusDraw::SlowEnd;
        slides.centreX = slides.centreY = SiglusDraw::kMiddle;
        timeline_.add(std::move(slides), 0);
        timeline_.addAlpha(list_, *picture, 0xff, 0, 1000, 2800, SiglusDraw::SlowEnd);
    }
    for (;;) Fiber::yield();
}

void TimeDisp::prepareDraw() { timeline_.step(false); }

void TimeDisp::draw(DrawStep step) {
    if (step == DrawStep::InPicture) list_.draw();
}

// After a load nobody knows the time any more.
bool TimeDisp::rebuild() {
    const bool again = ImageLinkedTask::rebuild();
    if (std::all_of(digits_.begin(), digits_.end(), [](int digit) { return digit == 0; })) end();
    return again;
}

void TimeDisp::resetFields() {
    ImageLinkedTask::resetFields();
    digits_.fill(0);
}

// ---- WeatherC

namespace {
constexpr int kPieces = 0x61d2, kPieceCells = 4;
constexpr float kTurn = 6.2831854820251465f;  // [0x140514a10]
constexpr int kComes = 1000;                  // ms to come up and to go

// Their strength goes up, or down, in that time.
int strengthOf(const KousaiDrift::Piece& piece) {
    const int part = piece.time <= 0 ? 0 : piece.time < piece.length ? piece.time * 0xff / piece.length : 0xff;
    return piece.state == 1 ? part : piece.state == 3 ? 0xff - part : 0xff;
}

int swayed(int age, int time, int size) {
    if (time <= 0 || size <= 0) return 0;
    const float at = static_cast<float>(static_cast<uint32_t>(age) % static_cast<uint32_t>(time));
    return whole(std::sin(at * kTurn / static_cast<float>(time)) * static_cast<float>(size));
}

// Round the screen. At the edge itself it is `size`, not 0 (exe).
int around(int at, int size) { return at < 1 ? size - -at % size : at % size; }
}  // namespace

void KousaiDrift::begin(Image* const* pictures, int count, int cell, int periodX, int periodY, int swayTime, int sway, int scale) {
    pictures_.assign(pictures, pictures + count);
    cell_ = cell;
    periodX_ = periodX, periodY_ = periodY;
    swayTime_ = swayTime, sway_ = sway;
    scale_ = scale;
    // (The exe also marks the old ones to go, which only those with a life of more than three seconds look at.)
    for (int i = static_cast<int>(pieces_.size()); i < count; ++i) {
        pieces_.emplace_back();
        roll(i, 0);
    }
    if (count > 0) roll(0, 0);
}

void KousaiDrift::roll(int number, int state) {
    Piece& piece = pieces_[static_cast<size_t>(number)];
    const auto about = [&](int value) { return (siglusRand(services_) % 20 + 90) * value / 100; };
    piece.state = state;
    piece.x = siglusRand(services_) % services_.width;
    piece.y = siglusRand(services_) % services_.height;
    piece.periodX = about(periodX_);
    piece.periodY = about(periodY_);
    piece.age = siglusRand(services_);
    piece.swayTimeX = about(swayTime_);
    piece.swayTimeY = about(0);
    piece.swayX = about(sway_);
    piece.swayY = about(0);
    piece.swayAge = siglusRand(services_);
    piece.scale = scale_;
    siglusRand(services_);
    piece.life = 0;  // the lot times nothing
    piece.length = state == 0 ? siglusRand(services_) % 3000 : piece.life;
    piece.time = 0;
}

void KousaiDrift::step(float ms) {
    const int passed = static_cast<int>(ms);
    for (size_t i = 0; i < pictures_.size(); ++i) {
        Piece& piece = pieces_[i];
        piece.age += passed;
        piece.swayAge += passed;
        int time = piece.time + passed;
        piece.time = time;
        while (time - piece.length > 0) {
            time -= piece.length;
            piece.state = (piece.state + 1) % 4;
            if (piece.state == 0) roll(static_cast<int>(i), 1);
            if (piece.state == 1) piece.age = time;
            piece.length = piece.state == 2 ? piece.life : kComes;
            piece.time = time;
        }
    }
}

void KousaiDrift::place() {
    for (size_t i = 0; i < pictures_.size(); ++i) {
        const Piece& piece = pieces_[i];
        if (piece.state <= 0) continue;
        Image& image = *pictures_[i];
        const auto drifted = [&](int period) {
            return period == 0 ? 0 : whole(1000.0f / static_cast<float>(period) * static_cast<float>(static_cast<uint32_t>(piece.age)));
        };
        const int x = piece.x + drifted(piece.periodX) + swayed(piece.swayAge, piece.swayTimeX, piece.swayX);
        const int y = piece.y + drifted(piece.periodY) + swayed(piece.swayAge, piece.swayTimeY, piece.swayY);
        showCell(image, cell_, kPieceCells, 1);
        image.place[1].put(static_cast<float>(around(x, services_.width)), static_cast<float>(around(y, services_.height)));
        SiglusDraw::scaleBoth(image, piece.scale);
        setStrength(image, strengthOf(piece));
        image.show();
    }
}

WeatherC::WeatherC(Engine& engine)
    : ImageLinkedTask(engine), list_(engine), drifts_{KousaiDrift(engine), KousaiDrift(engine), KousaiDrift(engine), KousaiDrift(engine)} {}

void WeatherC::init() {
    constexpr std::array<uint64_t, 5> kNames = {0x14051127c, 0x140511268, 0x140511270, 0x140511284, 0x14051128c};
    for (size_t i = 0; i < kNames.size(); ++i) values_[i] = keepValue(ExeImage::kHere | kNames[i]);
}

void WeatherC::listFiles(FileList& files) { files.add(FileKind::Images, kPieces); }

// (While the script runs quietly the exe puts them aside, and takes them from there.)
void WeatherC::startFromScript(ScriptVm& script) {
    readPlace(script);
    constexpr std::array<int, 5> kUsual = {0, 0, 0, 1, 0xff};
    Context& context = engine_.script().context();
    for (size_t i = 0; i < kUsual.size(); ++i) values_[i]->in(context) = script.operands().i32(kUsual[i]);
}

// Nobody looks at the last two values.
void WeatherC::main() {
    for (Image*& picture : pictures_) picture = list_.open(kPieces);
    if (!pictures_[0]) return;  // not in the exe: a game without the file

    Context& context = engine_.script().context();
    const int amount = values_[0]->in(context), speed = values_[1]->in(context), direction = values_[2]->in(context);
    const int count = amount == 0 ? 6 : amount == 1 ? 12 : amount == 2 ? 18 : 0;
    const int fall = speed == 0 ? 8000 : speed == 1 ? 5000 : speed == 2 ? 2000 : 0;
    const int wind = speed == 0 ? 2 : speed == 1 ? 15 : speed == 2 ? 70 : 0;
    int across = 0, across2 = 0;
    if (direction == 0) across = 25000, across2 = -25000;
    else if (direction == 1 && wind != 0) across = across2 = 50000 / wind;  // (the exe divides by 0 for another speed)
    else if (direction == 2 && wind != 0) across = across2 = -50000 / wind;

    Image* const* const all = pictures_.data();
    const int slant = across - across / 5;
    drifts_[0].begin(all, count, 1, across, fall, 3000, 15, 750);
    drifts_[1].begin(all + count, count, 0, across2 / 2 * 3, fall - (fall >> 3), 3000, 8, 800);
    drifts_[2].begin(all + count * 2, count / 2, 2, slant, fall >> 1, 2000, 10, 2000);
    drifts_[3].begin(all + count * 2 + count / 2, count / 2, 3, slant, fall >> 1, 2000, 10, 2500);
    for (;;) {
        const auto ms = static_cast<float>(1000.0 / 60.0 * engine_.motion.step);
        for (KousaiDrift& drift : drifts_) {
            drift.step(ms);
            drift.place();
        }
        Fiber::yield();
    }
}

void WeatherC::draw(DrawStep step) {
    if (step == DrawStep::InPicture) list_.draw();
}

// ---- DZPlay

namespace {

uint32_t le(const uint8_t* p, int bytes) {
    uint32_t v = 0;
    for (int i = 0; i < bytes; ++i) v |= static_cast<uint32_t>(p[i]) << (8 * i);
    return v;
}

// One part. Its bytes: so many numbers mean "copy", "leave as it is" and "again from before", each with its length in it; the last three
// have it behind them.
bool unpackPart(std::span<const uint8_t> in, std::span<uint8_t> out, uint32_t copies, uint32_t leaves, uint32_t repeats) {
    size_t from = 0, to = 0;
    const auto number = [&]() -> std::optional<uint32_t> {  // 7 bits in each byte, four bytes at most
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            if (from >= in.size()) return std::nullopt;
            const uint8_t byte = in[from++];
            v |= static_cast<uint32_t>(i == 3 ? byte : byte & 0x7f) << (7 * i);
            if ((byte & 0x80) == 0) break;
        }
        return v;
    };
    while (to < out.size()) {
        if (from >= in.size()) return false;
        const uint32_t code = in[from++];
        uint32_t length = 0;
        enum { Copy, Leave, Repeat } what = Copy;
        if (code < copies) {
            length = code + 1;
        } else if (code < copies + leaves) {
            what = Leave, length = code - copies + 1;
        } else if (code < copies + leaves + repeats) {
            what = Repeat, length = code - copies - leaves + 4;
        } else {
            if (code < 0xfd) return false;
            const std::optional<uint32_t> more = number();
            if (!more) return false;
            what = code == 0xfd ? Copy : code == 0xfe ? Leave : Repeat;
            length = *more + (what == Repeat ? 4 : 1);
        }
        if (length > out.size() - to) return false;
        if (what == Copy) {
            if (length > in.size() - from) return false;
            std::memcpy(out.data() + to, in.data() + from, length);
            from += length;
        } else if (what == Repeat) {
            const std::optional<uint32_t> back = number();
            if (!back || size_t{*back} + 1 > to) return false;
            const size_t distance = size_t{*back} + 1;
            for (size_t i = 0; i < length; ++i) out[to + i] = out[to + i - distance];
        }
        to += length;
    }
    return true;
}

}  // namespace

bool DzFrame::unpack(std::span<const uint8_t> file, std::span<uint8_t> pixels, std::span<uint8_t> palette) {
    constexpr size_t kHead = 0x12, kPart = 0x10, kPalette = 0x400;
    if (file.size() < kHead || file[0] != 'D' || file[1] != 'Z' || file[2] != '1') return false;
    const uint32_t copies = file[3], leaves = file[4], repeats = file[5];
    if (copies + leaves + repeats >= 0xfe) return false;
    const size_t parts = le(&file[0x10], 2), table = kHead + parts * kPart, data = table + kPalette;
    const uint32_t size = le(&file[10], 4);
    if (parts == 0 || data > file.size() || le(&file[0xe], 2) != data) return false;
    if (palette.size() >= kPalette) std::memcpy(palette.data(), &file[table], kPalette);
    if (size != pixels.size() || uint64_t{le(&file[6], 2)} * le(&file[8], 2) != size) return false;
    bool whole = true;
    for (size_t i = 0; i < parts; ++i) {
        const uint8_t* const part = &file[kHead + i * kPart];
        const uint64_t at = le(part, 4), packed = le(part + 4, 4), to = le(part + 8, 4), length = le(part + 12, 4);
        if (at < data || at + packed + 4 > file.size() || to + length > size) {
            whole = false;
            continue;
        }
        whole &= unpackPart(file.subspan(static_cast<size_t>(at), static_cast<size_t>(packed)),
                            pixels.subspan(static_cast<size_t>(to), static_cast<size_t>(length)), copies, leaves, repeats);
    }
    return whole;
}

DZPlay::DZPlay(Engine& engine) : ImageLinkedTask(engine), list_(engine) {}

void DZPlay::scriptCommand(ScriptVm& script) {
    OperandReader& operands = script.operands();
    operands.s8(0);
    operands.s8(0);
    operands.i16(0);
    const int file = operands.u16();
    if (engine_.loader) engine_.loader->request(FileKind::Images, file);
}

void DZPlay::startFromScript(ScriptVm& script) {
    readPlace(script);
    file_ = script.operands().u16();
    rate_ = script.operands().i32(0);
    stays_ = script.operands().i32(0);
    atEnd_ = false;
}

void DZPlay::show(int which) {
    const Canvas8& canvas = canvases_[static_cast<size_t>(which)];
    // As a picture of Windows: from below, and blue first. Without any alpha in it all of it can be seen (0x1402d8160).
    std::vector<uint8_t> turned(canvas.pixels.size());
    for (size_t y = 0; y < size_t{kHeight}; ++y) {
        std::memcpy(&turned[y * kWidth], &canvas.pixels[(size_t{kHeight} - 1 - y) * kWidth], kWidth);
    }
    std::array<uint8_t, 1024> colours{};
    bool anyAlpha = false;
    for (size_t i = 0; i < 256; ++i) {
        const uint8_t* const from = &canvas.palette[i * 4];
        colours[i * 4] = from[2], colours[i * 4 + 1] = from[1], colours[i * 4 + 2] = from[0], colours[i * 4 + 3] = from[3];
        anyAlpha |= from[3] != 0;
    }
    if (!anyAlpha) {
        for (size_t i = 0; i < 256; ++i) colours[i * 4 + 3] = 0xff;
    }
    if (shown_ != -1) pictures_[static_cast<size_t>(shown_)]->fadeOut(0);
    shown_ = which;
    Image& picture = *pictures_[static_cast<size_t>(which)];
    picture.openMade(kWidth, kHeight, turned.data(), colours.data());
    picture.show();
}

void DZPlay::main() {
    for (Image*& picture : pictures_) picture = &list_.add();
    for (Canvas8& canvas : canvases_) canvas.pixels.assign(size_t{kWidth} * kHeight, 0), canvas.palette.fill(0);
    shown_ = -1;
    for (;;) {
        std::shared_ptr<const LoadedFile> loaded;
        Bytes direct;
        if (engine_.loader) {
            while (!(loaded = engine_.loader->get(FileKind::Images, file_))) Fiber::yield();
        } else {
            direct = engine_.files->read(FileKind::Images, file_);
        }
        const std::span<const uint8_t> file = loaded ? std::span<const uint8_t>(loaded->data) : std::span<const uint8_t>(direct);
        playing_ = file_;
        // (The exe trusts the file.)
        uint32_t frames = file.size() >= 4 ? le(file.data(), 4) : 0;
        if (file.size() < 4 + (uint64_t{frames} + 1) * 4) frames = 0;
        uint32_t next = atEnd_ && stays_ != 0 && frames != 0 ? frames - 1 : 0;
        atEnd_ = false;
        bool first = true;
        do {
            if (next < frames) {
                const int which = shown_ == -1 ? 0 : 1 - shown_;
                Canvas8& canvas = canvases_[static_cast<size_t>(which)];
                if (shown_ == -1 || first) std::fill(canvas.pixels.begin(), canvas.pixels.end(), uint8_t{0});
                else canvas.pixels = canvases_[static_cast<size_t>(shown_)].pixels;
                first = false;
                const uint32_t from = le(&file[4 + next * 4], 4), to = le(&file[8 + next * 4], 4);
                // (The exe unpacks each part in a thread of its own and waits for them at the end of the frame's time.)
                if (from <= to && to <= file.size()) DzFrame::unpack(file.subspan(from, to - from), canvas.pixels, canvas.palette);
                const double began = engine_.clock->now();
                while (engine_.clock->now() - began < static_cast<double>(1000.0f / static_cast<float>(rate_) * 0.9f)) Fiber::yield();
                if (file_ != playing_) break;
                show(which);
                ++next;
                continue;
            }
            Fiber::yield();
        } while (file_ == playing_);
    }
}

void DZPlay::draw(DrawStep step) {
    if (step == DrawStep::Behind && shown_ >= 0 && pictures_[static_cast<size_t>(shown_)]) pictures_[static_cast<size_t>(shown_)]->draw(0xff);
}

void DZPlay::writeState(Bytes& out) {
    for (const int value : {file_, rate_, stays_}) {
        out.push_back(static_cast<uint8_t>(value));
        out.push_back(static_cast<uint8_t>(value >> 8));
    }
}

void DZPlay::readState(ByteReader& in) {
    const auto two = [&] { return in.remaining() >= 2 ? in.u16() : uint16_t{0}; };
    file_ = two();
    rate_ = static_cast<int16_t>(two());
    stays_ = static_cast<int16_t>(two());
    atEnd_ = stays_ != 0 && (shown_ == -1 || file_ != playing_);
}

void DZPlay::resetFields() {
    ImageLinkedTask::resetFields();
    shown_ = -1;
    for (Canvas8& canvas : canvases_) canvas.pixels.clear();
}

}  // namespace nyan::luca
