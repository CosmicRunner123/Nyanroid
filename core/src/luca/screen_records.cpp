#include "nyan/luca/screen_records.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <type_traits>
#include <utility>

#include "nyan/common/error.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/save_stream.hpp"

namespace nyan::luca {

namespace {

// A record's bytes as a C struct lies in memory: every value at a multiple of its own size, gaps are 0.
class Packer {
public:
    Bytes bytes;

    template <typename T>
    void operator()(T& value) {
        align(sizeof(T));
        const auto bits = std::bit_cast<Raw<T>>(value);
        for (size_t i = 0; i < sizeof(T); ++i) bytes.push_back(static_cast<uint8_t>(bits >> (8 * i)));
    }
    void align(size_t to) { bytes.resize((bytes.size() + to - 1) / to * to); }
    size_t at() const { return bytes.size(); }

    template <typename T>
    using Raw = std::conditional_t<sizeof(T) == 1, uint8_t, std::conditional_t<sizeof(T) == 2, uint16_t, std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>>>;
};

class Unpacker {
public:
    explicit Unpacker(ByteSpan bytes) : bytes_(bytes) {}

    template <typename T>
    void operator()(T& value) {
        align(sizeof(T));
        using Raw = Packer::Raw<T>;
        Raw bits = 0;
        for (size_t i = 0; i < sizeof(T); ++i) bits = static_cast<Raw>(bits | static_cast<Raw>(static_cast<Raw>(bytes_[at_ + i]) << (8 * i)));
        value = std::bit_cast<T>(bits);
        at_ += sizeof(T);
    }
    void align(size_t to) { at_ = (at_ + to - 1) / to * to; }

private:
    ByteSpan bytes_;
    size_t at_ = 0;
};

template <typename Walk, typename T, size_t N>
void each(Walk& walk, std::array<T, N>& values) {
    for (T& value : values) walk(value);
}

template <typename Walk>
void customMove(Walk& walk, CustomMoveRecord& custom, CustomMoveRecord& second, const RecordForm& form) {
    walk.align(form.wideCustomMoves ? 8 : 4);
    if (form.twoCustomMoves) {
        for (CustomMoveRecord* one : {&custom, &second}) {
            walk.align(4);
            walk(one->id);
            for (uint64_t* pair : {&one->data, &one->more}) {
                auto low = static_cast<uint32_t>(*pair), high = static_cast<uint32_t>(*pair >> 32);
                walk(low), walk(high);
                *pair = static_cast<uint64_t>(high) << 32 | low;
            }
        }
        return;
    }
    walk(custom.id);
    if (form.wideCustomMoves) {
        walk(custom.data);
    } else {
        uint32_t data = static_cast<uint32_t>(custom.data);
        walk(data);
        custom.data = data;
    }
}

// Both directions at once: `walk` writes each field, or fills it.
template <typename Walk>
void fields(Walk& walk, PictureRecord& r, const RecordForm& form) {
    for (PictureMotion& m : r.motion) {
        walk(m.a), walk(m.b);
        walk(m.kind), walk(m.frames);
        walk(m.x), walk(m.y);
        walk(m.unused);
    }
    each(walk, r.x);
    each(walk, r.y);
    each(walk, r.level);
    walk(r.picture), walk(r.turn), walk(r.delay);
    customMove(walk, r.custom, r.custom2, form);
    if (form.keepsScaleCentre) walk(r.scaleCentreX), walk(r.scaleCentreY);
    walk(r.order);
    if (form.sourceAsFloats) {
        each(walk, r.source);
    } else {
        for (size_t i = form.sourceAsShorts ? 0 : 2; i < 4; ++i) {
            auto whole = static_cast<int16_t>(r.source[i]);
            walk(whole);
            r.source[i] = whole;
        }
    }
    walk(r.scaleX), walk(r.scaleY);
    each(walk, r.tone);
    walk(r.saturation), walk(r.contrast);
    walk(r.alpha), walk(r.layer), walk(r.mask), walk(r.sepia);
    each(walk, r.scissor);
    for (int i = 0; i < form.unknownBytes; ++i) walk(r.unknown[static_cast<size_t>(i)]);

    auto look = static_cast<uint8_t>((r.flip & 0x1f) | r.blend << 5);
    walk(look);
    r.flip = look & 0x1f, r.blend = look >> 5;
    auto modes = static_cast<uint8_t>((r.maskGroup & 0x0f) | r.centreMode << 4);
    walk(modes);
    r.maskGroup = modes & 0x0f, r.centreMode = modes >> 4;

    const std::pair<int, bool*> flags[] = {{0, &r.negative}, {form.shownBit, &r.shown}, {form.scrollBit, &r.scrolls}, {form.scrollBit + 1, &r.maskKind}, {form.scrollBit + 2, &r.updated}};
    uint8_t named = 0, bits = 0;
    for (const auto& [bit, flag] : flags) {
        named = static_cast<uint8_t>(named | 1 << bit);
        if (*flag) bits = static_cast<uint8_t>(bits | 1 << bit);
    }
    bits = static_cast<uint8_t>(bits | (r.otherFlags & ~named));
    walk(bits);
    for (const auto& [bit, flag] : flags) *flag = (bits >> bit & 1) != 0;
    r.otherFlags = static_cast<uint8_t>(bits & ~named);
    walk(r.curve), walk(r.shaken);
}

template <typename Walk>
void fields(Walk& walk, LayerRecord& r, const RecordForm& form) {
    walk(r.picture);
    for (LayerMotion& m : r.motion) {
        walk(m.kind), walk(m.frames);
        walk(m.a), walk(m.b);
        walk(m.x), walk(m.y);
    }
    walk(r.x), walk(r.y);
    walk(r.baseX), walk(r.baseY);
    walk(r.width), walk(r.height);
    walk(r.unknown);
    walk(r.alpha), walk(r.spinFrames);
    each(walk, r.turn);
    each(walk, r.scissor);
    walk(r.scaleX), walk(r.scaleY);
    walk(r.scaleCentreX), walk(r.scaleCentreY);
    customMove(walk, r.custom, r.custom2, form);
    auto bits = static_cast<uint8_t>((r.centreMode & 0x0f) | (r.shown ? 0x10 : 0) | (r.negative ? 0x20 : 0) | r.otherFlags << 6);
    walk(bits);
    r.centreMode = bits & 0x0f, r.shown = (bits & 0x10) != 0, r.negative = (bits & 0x20) != 0, r.otherFlags = bits >> 6;
    walk(r.saturation), walk(r.contrast);
    walk(r.sepia), walk(r.shaken);
}

// ---- LITBUS_WIN32.exe

constexpr int kEarlyPicture = 0x3c, kEarlyLayer = 0x5c;

template <typename Walk, typename T>
void asShort(Walk& walk, T& value, float times = 1.0f) {
    auto whole = static_cast<int16_t>(std::lround(static_cast<float>(value) * times));
    walk(whole);
    value = static_cast<T>(static_cast<float>(whole) / times);
}

template <typename Walk, typename Motion>
void earlyMotion(Walk& walk, Motion& m) {
    walk(m.kind), walk(m.frames);
    asShort(walk, m.x), asShort(walk, m.y);
    asShort(walk, m.a), asShort(walk, m.b);
}

// 0x4924f0 (what each field starts with), 0x4bc830 (what each is for).
template <typename Walk>
void earlyFields(Walk& walk, PictureRecord& r) {
    walk(r.picture), walk(r.layer);
    auto flip = static_cast<int8_t>(r.flip);
    walk(flip);
    r.flip = static_cast<uint8_t>(flip);
    for (size_t slot = 0; slot < 2; ++slot) asShort(walk, r.x[slot]), asShort(walk, r.y[slot]);
    asShort(walk, r.scaleX, 100.0f), asShort(walk, r.scaleY, 100.0f);
    walk(r.turn), walk(r.alpha);
    each(walk, r.tint);
    for (PictureMotion& m : r.motion) earlyMotion(walk, m);
    walk(r.unknownByte), walk(r.blend), walk(r.parent);
    uint8_t mask = r.maskGroup == 15 ? uint8_t{0xff} : r.maskGroup;
    walk(mask);
    r.maskGroup = mask == 0xff ? uint8_t{15} : mask;
    walk(r.delay);
    walk(r.scaleAskedX), walk(r.scaleAskedY);
}

// 0x492490, 0x4bc830.
template <typename Walk>
void earlyFields(Walk& walk, LayerRecord& r) {
    walk(r.x), walk(r.y), walk(r.baseX), walk(r.baseY);
    asShort(walk, r.scaleX, 100.0f);
    int16_t gap = 0;
    walk(gap);
    walk(r.alpha), walk(r.spinFrames);
    each(walk, r.turn);
    for (LayerMotion& m : r.motion) earlyMotion(walk, m);
    each(walk, r.scissor);
    walk(r.picture), walk(r.width), walk(r.height);
    asShort(walk, r.scaleY, 100.0f);
    uint8_t shown = r.shown ? 1 : 0, used = r.used ? 1 : 0;
    walk(shown);
    r.shown = shown != 0;
    walk(r.scaleCentreX), walk(r.scaleCentreY);
    walk(used);
    r.used = used != 0;
    int32_t homeX = r.homeX, homeY = r.homeY;
    walk(homeX), walk(homeY);
    r.homeX = static_cast<int16_t>(homeX), r.homeY = static_cast<int16_t>(homeY);
    int32_t end[2] = {};
    walk(end[0]), walk(end[1]);
}

template <typename Record>
Bytes earlyMemory(Record record, int size) {
    Packer packer;
    earlyFields(packer, record);
    if (packer.at() != static_cast<size_t>(size)) fail("Luca System: a screen record is not as long as its game's");
    return std::move(packer.bytes);
}

template <typename Record>
void setEarlyMemory(Record& record, ByteSpan bytes, int size) {
    Bytes whole = earlyMemory(record, size);
    std::copy_n(bytes.begin(), std::min(bytes.size(), whole.size()), whole.begin());
    Unpacker unpacker(whole);
    earlyFields(unpacker, record);
}

template <typename Record>
Bytes pack(Record record, const RecordForm& form, int size) {
    if (form.early) {
        Bytes bytes = earlyMemory(record, std::is_same_v<Record, PictureRecord> ? kEarlyPicture : kEarlyLayer);
        bytes.resize(static_cast<size_t>(size));
        return bytes;
    }
    Packer packer;
    fields(packer, record, form);
    if (packer.at() > static_cast<size_t>(size)) fail("Luca System: a screen record is longer than its game's");
    packer.bytes.resize(static_cast<size_t>(size));
    return std::move(packer.bytes);
}

template <typename Record>
void unpack(Record& record, ByteSpan bytes, const RecordForm& form, int size) {
    if (form.early) {
        setEarlyMemory(record, bytes.first(std::min(bytes.size(), static_cast<size_t>(size))), std::is_same_v<Record, PictureRecord> ? kEarlyPicture : kEarlyLayer);
        return;
    }
    Bytes whole = pack(record, form, size);
    std::copy_n(bytes.begin(), std::min(bytes.size(), whole.size()), whole.begin());
    Unpacker unpacker(whole);
    fields(unpacker, record, form);
}

// Kanon.exe 0x1402f8890, CARTAGRA.exe 0x14035bd60, LUNARiA.exe 0x1402e4bd0, AIR.exe 0x1402f78c0: only what they do to the record.
template <typename Record>
void putCustomMove(Record& record, int slot, uint16_t id, const RecordForm& form, int size, size_t narrowAt, size_t wideAt) {
    if (slot < 0) fail("Luca System: a custom move without a slot");
    if (form.twoCustomMoves) {
        // KOUSAI_TOSHI.exe 0x140337aa0: taken away, with its data; the exe writes outside the slots for any other.
        if (slot > 1) fail("Luca System: a custom move in a slot that no record has");
        CustomMoveRecord& custom = slot == 0 ? record.custom : record.custom2;
        if (custom.id != 0 && id == 0) custom.data = custom.more = 0;
        custom.id = id;
        return;
    }
    Bytes bytes = pack(record, form, size);
    const size_t at = form.wideCustomMoves ? wideAt + 16 * static_cast<size_t>(slot) : narrowAt + 8 * static_cast<size_t>(slot);
    if (at + 8 > bytes.size()) fail("Luca System: a custom move in a slot that no record has");
    const bool had = bytes[at] != 0 || bytes[at + 1] != 0;
    bytes[at] = static_cast<uint8_t>(id);
    bytes[at + 1] = static_cast<uint8_t>(id >> 8);
    if (id == 0 && had && form.customEndClearsData) std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(at) + 4, 4, uint8_t{0});
    unpack(record, bytes, form, size);
}

// The CUSTOMMOVE command itself writes the data down, before the id.
template <typename Record>
void putCustomData(Record& record, int slot, uint64_t data, uint64_t more, const RecordForm& form) {
    if (slot != 0 && !(slot == 1 && form.twoCustomMoves)) return;
    CustomMoveRecord& custom = slot == 0 ? record.custom : record.custom2;
    custom.data = data;
    custom.more = form.twoCustomMoves ? more : 0;
}

}  // namespace

// Its reset 0x14017d420, UVWH 0x140199ea0; the states' writer 0x14017d9a0.
RecordForm RecordForm::harmonia() {
    RecordForm form;
    form.pictureSize = 0x8c;
    form.sourceAsShorts = true;
    return form;
}

// planetarian_SnowGlobe.exe: its reset 0x14018c630, UVWH 0x1401a9340; the states' writer 0x14018cbb0, CUSTOMMOVE 0x140300690.
RecordForm RecordForm::snowGlobe() {
    RecordForm form;
    form.pictureSize = 0x8c;
    form.keepsScaleCentre = true;
    form.customEndClearsData = true;
    form.customUsesLayer = true;
    return form;
}

// Its reset 0x1401c2bb0; the states' writer 0x1401c3200, CUSTOMMOVE 0x140337aa0.
RecordForm RecordForm::kousaiToshi() {
    RecordForm form = cartagra();
    form.layerSize = 0x80;
    form.pictureSize = 0xb8;
    form.twoCustomMoves = true;
    return form;
}

RecordForm RecordForm::cartagra() {
    RecordForm form;
    form.pictureSize = 0x98;
    form.keepsScaleCentre = true;
    form.sourceAsFloats = true;
    form.customEndClearsData = true;
    form.customUsesLayer = true;
    return form;
}

RecordForm RecordForm::lunaria() {
    RecordForm form;
    form.groups = 10;
    form.layerSize = 0x68;
    form.pictureSize = 0xa8;
    form.keepsScaleCentre = true;
    form.sourceAsFloats = true;
    form.wideCustomMoves = true;
    form.customUsesLayer = true;
    return form;
}

RecordForm RecordForm::air() {
    RecordForm form;
    form.groups = 10;
    return form;
}

// Data: the sizes, the scale's place, the byte of flags and the two flags it has in use. guess: the rest, which is CARTAGRA.exe's (not
// checked in SummerPocketsRB.exe). No save at hand has a value other than the reset one in any of the fields that are guessed.
RecordForm RecordForm::summerPockets() {
    RecordForm form = cartagra();
    form.pictureSize = 0x9c;
    form.unknownBytes = 4;
    form.shownBit = 3;
    form.scrollBit = 4;
    return form;
}

// guess: LUNARiA.exe's, the nearest in age (not checked in LOOPERS.exe, no save of it at hand).
RecordForm RecordForm::loopers() {
    RecordForm form = lunaria();
    form.groups = 9;     // Data: the table of its groups ends with 7 (ScreenRules::listed), and the faces are 8
    form.perGroup = 40;  // Data: the highest number its scripts give a picture is 39, in several groups
    return form;
}

RecordForm RecordForm::littleBusters() {
    RecordForm form;
    form.early = true;
    form.savedLayers = 32;
    form.groups = 5;
    form.layerSize = 0x48;
    form.pictureSize = 0x34;
    form.keepsScaleCentre = true;
    return form;
}

RecordForm recordFormFor(LucaGame game) {
    switch (game) {
        case LucaGame::KousaiToshi: return RecordForm::kousaiToshi();
        case LucaGame::Cartagra: return RecordForm::cartagra();
        case LucaGame::Lunaria: return RecordForm::lunaria();
        case LucaGame::SnowGlobe: return RecordForm::snowGlobe();
        case LucaGame::Air: return RecordForm::air();
        case LucaGame::SummerPocketsRB: return RecordForm::summerPockets();
        case LucaGame::Loopers: return RecordForm::loopers();
        case LucaGame::LittleBusters: return RecordForm::littleBusters();
        case LucaGame::Harmonia: return RecordForm::harmonia();
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return RecordForm::kanon();
}

void PictureRecord::reset() {
    PictureRecord fresh;
    for (size_t i = 0; i < 2; ++i) fresh.motion[i].unused = motion[i].unused;
    fresh.source[0] = source[0], fresh.source[1] = source[1];  // these two stay (exe slip)
    fresh.otherFlags = otherFlags;
    fresh.group = group;
    fresh.index = index;
    *this = fresh;
}

void PictureRecord::commit(const RecordForm& form) {
    if (!std::isnan(newScaleX)) scaleX = newScaleX;
    if (!std::isnan(newScaleY)) scaleY = newScaleY;
    if (form.keepsScaleCentre) {
        if (newCentreX != 0.0f) scaleCentreX = static_cast<int16_t>(static_cast<int>(newCentreX));
        if (newCentreY != 0.0f) scaleCentreY = static_cast<int16_t>(static_cast<int>(newCentreY));
    }
    if (newAlpha >= 0) alpha = static_cast<uint8_t>(newAlpha);
    newScaleX = newScaleY = kNotGiven;
    newCentreX = newCentreY = 0.0f;
    newAlpha = -1;
}

void PictureRecord::setCustomMove(int slot, uint16_t id, const RecordForm& form) { putCustomMove(*this, slot, id, form, form.pictureSize, 0x54, 0x58); }

void PictureRecord::setCustomData(int slot, uint64_t data, uint64_t more, const RecordForm& form) { putCustomData(*this, slot, data, more, form); }
void LayerRecord::setCustomData(int slot, uint64_t data, uint64_t more, const RecordForm& form) { putCustomData(*this, slot, data, more, form); }

Bytes PictureRecord::memory() const { return earlyMemory(*this, kEarlyPicture); }
void PictureRecord::setMemory(ByteSpan bytes) { setEarlyMemory(*this, bytes, kEarlyPicture); }
Bytes LayerRecord::memory() const { return earlyMemory(*this, kEarlyLayer); }
void LayerRecord::setMemory(ByteSpan bytes) { setEarlyMemory(*this, bytes, kEarlyLayer); }

Bytes PictureRecord::save(const RecordForm& form) const { return pack(*this, form, form.pictureSize); }

void PictureRecord::load(ByteSpan bytes, const RecordForm& form) { unpack(*this, bytes, form, form.pictureSize); }

void LayerRecord::reset(bool forLoading) {
    LayerRecord fresh;
    fresh.homeX = fresh.x = fresh.baseX = homeX;
    fresh.homeY = fresh.y = fresh.baseY = homeY;
    fresh.unknown = unknown;
    fresh.otherFlags = otherFlags;
    fresh.used = !forLoading && sepia != 0;
    *this = fresh;
}

void LayerRecord::resetLook() {
    LayerRecord fresh;
    fresh.x = x, fresh.y = y, fresh.baseX = baseX, fresh.baseY = baseY;
    fresh.homeX = homeX, fresh.homeY = homeY;
    fresh.unknown = unknown;
    fresh.otherFlags = otherFlags;
    fresh.used = used;
    *this = fresh;
}

void LayerRecord::setCustomMove(int slot, uint16_t id, const RecordForm& form) {
    putCustomMove(*this, slot, id, form, form.layerSize, 0x50, 0x50);
    if (id != 0 && form.customUsesLayer) used = true;
}

Bytes LayerRecord::save(const RecordForm& form) const { return pack(*this, form, form.layerSize); }

void LayerRecord::load(ByteSpan bytes, const RecordForm& form) { unpack(*this, bytes, form, form.layerSize); }

ScreenRecords::ScreenRecords(const RecordForm& form) : form_(form) {
    for (int g = 0; g < form_.groups; ++g) {
        for (int i = 0; i < form_.perGroup; ++i) picture(g, i).group = g, picture(g, i).index = i;
    }
}

const PictureRecord& ScreenRecords::picture(int group, int index) const {
    if (group < 0 || group >= form_.groups || index < 0 || index >= form_.perGroup) fail("Luca System: no such picture on the screen");
    return pictures_[static_cast<size_t>(group)][static_cast<size_t>(index)];
}

PictureRecord& ScreenRecords::picture(int group, int index) { return const_cast<PictureRecord&>(std::as_const(*this).picture(group, index)); }

void ScreenRecords::reset(bool forLoading) {
    for (LayerRecord& layer : layers) layer.reset(forLoading);
    for (int g = 0; g < form_.groups; ++g) {
        for (int i = 0; i < form_.perGroup; ++i) picture(g, i).reset();
    }
}

void ScreenRecords::commit() {
    for (int g = 0; g < form_.groups; ++g) {
        for (int i = 0; i < form_.perGroup; ++i) picture(g, i).commit(form_);
    }
}

void ScreenRecords::takeScales() {
    const auto take = [&](float& scale, float& next, int16_t& centre, float nextCentre) {
        if (std::isnan(next)) return;
        scale = next;
        if (form_.keepsScaleCentre) centre = static_cast<int16_t>(static_cast<int>(nextCentre));
        next = kNotGiven;
    };
    for (int g = 0; g < form_.groups - 1; ++g) {
        for (int i = 0; i < form_.perGroup; ++i) {
            PictureRecord& p = picture(g, i);
            take(p.scaleX, p.newScaleX, p.scaleCentreX, p.newCentreX);
            take(p.scaleY, p.newScaleY, p.scaleCentreY, p.newCentreY);
        }
    }
}

void ScreenRecords::write(SaveWriter& out) const {
    const auto used = std::count_if(layers.begin(), layers.end(), [](const LayerRecord& layer) { return layer.used; });
    int left = std::min(static_cast<int>(used), form_.savedLayers);
    out.u8(static_cast<uint32_t>(left));
    out.u8(static_cast<uint32_t>(form_.layerSize));
    for (size_t i = 0; i < layers.size() && left > 0; ++i) {
        if (!layers[i].used) continue;
        out.u8(static_cast<uint32_t>(i));
        out.bytes(layers[i].save(form_));
        --left;
    }

    uint32_t pictures = 0;
    for (int g = 0; g < form_.groups; ++g) {
        for (int i = 0; i < form_.perGroup; ++i) pictures += picture(g, i).picture != 0;
    }
    out.u8(pictures);
    out.u8(static_cast<uint32_t>(form_.pictureSize));
    for (int g = 0; g < form_.groups; ++g) {
        for (int i = 0; i < form_.perGroup; ++i) {
            const PictureRecord& record = picture(g, i);
            if (record.picture == 0) continue;
            out.u8(static_cast<uint32_t>(g));
            out.u8(static_cast<uint32_t>(i));
            out.bytes(record.save(form_));
        }
    }
}

void ScreenRecords::read(SaveReader& in) {
    reset(true);
    const int layerCount = in.u8();
    const size_t layerSize = in.u8();
    for (int i = 0; i < layerCount; ++i) {
        const size_t at = in.u8(0xff);
        if (in.remaining() < layerSize) continue;
        const ByteSpan bytes = in.bytes(layerSize);
        if (at >= layers.size()) continue;
        layers[at].load(bytes, form_);
        layers[at].used = true;
    }
    const int pictureCount = in.u8();
    const size_t pictureSize = in.u8();
    for (int i = 0; i < pictureCount; ++i) {
        const int group = in.u8(), index = in.u8();
        if (in.remaining() < pictureSize) continue;
        const ByteSpan bytes = in.bytes(pictureSize);
        if (group < form_.groups && index < form_.perGroup) picture(group, index).load(bytes, form_);
    }
}

void ScreenRecords::skip(SaveReader& in) {
    for (const int numbers : {1, 2}) {
        const int count = in.u8();
        const size_t size = in.u8();
        for (int i = 0; i < count; ++i) {
            for (int k = 0; k < numbers; ++k) in.u8();
            in.bytes(size);
        }
    }
}

}  // namespace nyan::luca
