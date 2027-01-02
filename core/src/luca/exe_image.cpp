#include "nyan/luca/exe_image.hpp"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>

#include "nyan/common/error.hpp"
#include "nyan/luca/pak_archive.hpp"

namespace nyan::luca {

namespace {

constexpr uint16_t kMachineX64 = 0x8664, kMachineX86 = 0x14C;
constexpr uint16_t kPe32Plus = 0x20B, kPe32 = 0x10B;
constexpr size_t kDirectoryResources = 2;
constexpr int kMaxDirectories = 10000;  // far more than any of the exes has; stops at damaged ones that go in circles
constexpr std::string_view kVersionType = "#16";
constexpr std::string_view kPakType = "PAK";
constexpr std::string_view kShaderPak = "#134";

uint64_t readLE64(const uint8_t* p) {
    return readLE32(p) | static_cast<uint64_t>(readLE32(p + 4)) << 32;
}

std::u16string units(ByteSpan data) {
    std::u16string out(data.size() / 2, u'\0');
    for (size_t i = 0; i < out.size(); ++i) out[i] = static_cast<char16_t>(readLE16(data.data() + 2 * i));
    return out;
}

// One node of a version resource: {u16 length, u16 value length, u16 type, key, padding, value, padding, children}.
struct VersionNode {
    std::string key;
    bool text = false;
    ByteSpan value;
    ByteSpan children;
};

size_t align4(size_t n) {
    return (n + 3) & ~size_t{3};
}

// Takes the node at the start of `data` off it. Offsets inside a node are aligned from the resource's start, which is
// why every span handed on starts at a multiple of 4.
VersionNode takeVersionNode(ByteSpan& data) {
    if (data.size() < 6) fail("Damaged version resource");
    const size_t length = readLE16(data.data());
    size_t valueLength = readLE16(data.data() + 2);
    VersionNode node;
    node.text = readLE16(data.data() + 4) == 1;
    if (length < 6 || length > data.size()) fail("Damaged version resource (length)");
    const ByteSpan all = data.first(length);
    size_t at = 6;
    while (at + 2 <= length && readLE16(&all[at]) != 0) at += 2;
    if (at + 2 > length) fail("Damaged version resource (key)");
    node.key = utf16ToUtf8(units(all.subspan(6, at - 6)));
    at = std::min(align4(at + 2), length);
    if (node.text) valueLength *= 2;  // counted in characters
    valueLength = std::min(valueLength, length - at);
    node.value = all.subspan(at, valueLength);
    at = std::min(align4(at + valueLength), length);
    node.children = all.subspan(at);
    data = data.subspan(std::min(align4(length), data.size()));
    return node;
}

std::array<uint16_t, 4> versionNumbers(const uint8_t* p) {
    // Two dwords, each with its high word first.
    return {readLE16(p + 2), readLE16(p), readLE16(p + 6), readLE16(p + 4)};
}

struct KnownExe {
    LucaGame game;
    std::string_view product;
    uint32_t timestamp;
    bool shadersInside = true;  // the resource isLucaExe() looks for
    std::span<const ExeMove> moves{};  // for a second build: where the first one's places are
    bool secondEdition = false;
};

constexpr ExeMove kAirMoves[] = {
#include "exe_moves_air.inc"
};

// The three below are other games, but what the port's tables name stands in them, too.
constexpr ExeMove kHarmoniaMoves[] = {
#include "exe_moves_harmonia.inc"
};
constexpr ExeMove kSnowGlobeMoves[] = {
#include "exe_moves_planet.inc"
};
constexpr ExeMove kKousaiMoves[] = {
#include "exe_moves_kousai.inc"
};

// The newer builds of Summer Pockets. Their code is encrypted on disk and was not read: these are the texts and tables of their plain
// sections that are the same as in the first build.
constexpr ExeMove kSummerPockets2423Moves[] = {
#include "exe_moves_summer2423.inc"
};
constexpr ExeMove kSummerPockets1421Moves[] = {
#include "exe_moves_summer1421.inc"
};
constexpr ExeMove kSummerPockets1422Moves[] = {
#include "exe_moves_summer1422.inc"
};

constexpr KnownExe kKnownExes[] = {
    {LucaGame::Kanon, "Kanon", 0x68352FDE},                                   // Kanon.exe 1.5.0.6
    {LucaGame::Cartagra, "CARTAGRA", 0x6A5725B0},                             // CARTAGRA.exe 1.0.0.2
    {LucaGame::SummerPocketsRB, "SummerPockets ReflectionBlue", 0x685D7A52},  // SummerPocketsRB.exe 1.0.0.0
    {LucaGame::SummerPocketsRB, "SummerPockets REFLECTION BLUE", 0x6937B191, true, kSummerPockets2423Moves, true},  // 2.4.2.3, "RGver v1.4.2.1"
    {LucaGame::SummerPocketsRB, "SummerPockets REFLECTION BLUE", 0x69A03889, true, kSummerPockets1421Moves},  // 1.4.2.1
    {LucaGame::SummerPocketsRB, "SummerPockets REFLECTION BLUE", 0x6AE1DE36, true, kSummerPockets1422Moves},   // 1.4.2.2
    {LucaGame::Air, "AIR", 0x6AA91F68},                                       // AIR.exe 1.2.1.4
    {LucaGame::Air, "AIR", 0x6853A287, true, kAirMoves},                      // AIR.exe 1.2.1.3, also as "RGver v25.06.19"
    {LucaGame::Lunaria, "LUNARiA", 0x66CDAF19},                               // LUNARiA.exe 1.0.0.0
    {LucaGame::Loopers, "LOOPERS", 0x667BC590},                               // LOOPERS.exe 1.1.0.1
    {LucaGame::Harmonia, "Harmonia Full HD Edition", 0x65E9C005, true, kHarmoniaMoves},  // HarmoniaFHD.exe 1.0.0.0
    {LucaGame::SnowGlobe, "planetarian～雪圏球～", 0x6811C3BD, true, kSnowGlobeMoves},  // planetarian_SnowGlobe.exe 1.0.0.0
    {LucaGame::KousaiToshi, "虹彩都市", 0x6B273129, true, kKousaiMoves},  // KOUSAI_TOSHI.exe 1.0.0.0
    // LITBUS_WIN32.exe 1.2.4.0; its shaders are loose files.
    {LucaGame::LittleBusters, "Little Busters! English Edition", 0x5AB8E714, false},
};

}  // namespace

std::string utf16ToUtf8(std::u16string_view text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        uint32_t c = text[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + (static_cast<uint32_t>(text[++i]) - 0xDC00);
        } else if (c >= 0xD800 && c < 0xE000) {
            c = 0xFFFD;
        }
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | c >> 6);
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | c >> 12);
            out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | c >> 18);
            out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
            out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

std::string ExeVersion::text(std::string_view key) const {
    for (const auto& [k, v] : strings)
        if (k == key) return v;
    return {};
}

std::string ExeVersion::fileText() const {
    return std::to_string(file[0]) + "." + std::to_string(file[1]) + "." + std::to_string(file[2]) + "." +
           std::to_string(file[3]);
}

ExeVersion readExeVersion(ByteSpan data) {
    ExeVersion version;
    const VersionNode root = takeVersionNode(data);
    if (root.key != "VS_VERSION_INFO") fail("Damaged version resource (no VS_VERSION_INFO)");
    // VS_FIXEDFILEINFO: signature, structure version, then the file's and the product's numbers.
    if (root.value.size() >= 24 && readLE32(root.value.data()) == 0xFEEF04BD) {
        version.file = versionNumbers(root.value.data() + 8);
        version.product = versionNumbers(root.value.data() + 16);
    }
    for (ByteSpan parts = root.children; parts.size() >= 6;) {
        const VersionNode part = takeVersionNode(parts);
        if (part.key != "StringFileInfo" || part.children.size() < 6 || !version.strings.empty()) continue;
        ByteSpan tables = part.children;
        const VersionNode table = takeVersionNode(tables);
        for (ByteSpan strings = table.children; strings.size() >= 6;) {
            const VersionNode s = takeVersionNode(strings);
            std::u16string value = units(s.value);
            value.resize(std::min(value.find(u'\0'), value.size()));
            version.strings.emplace_back(s.key, utf16ToUtf8(value));
        }
    }
    return version;
}

ExeImage::ExeImage(std::shared_ptr<RandomAccessFile> file, std::string name, std::span<const ExeMove> moves)
    : file_(std::move(file)), name_(std::move(name)), moves_(moves) {
    const uint64_t fileSize = file_->size();
    auto part = [&](uint64_t offset, size_t length) {
        if (offset > fileSize || length > fileSize - offset) fail(name_ + ": its headers run past the end of the file");
        return file_->readAt(offset, length);
    };
    const Bytes dos = part(0, 0x40);
    if (dos[0] != 'M' || dos[1] != 'Z') fail(name_ + " is not an exe");
    const uint64_t pe = readLE32(&dos[0x3C]);
    const Bytes head = part(pe, 24);
    if (std::memcmp(head.data(), "PE\0\0", 4) != 0) fail(name_ + " is not a Windows exe");
    const uint16_t machine = readLE16(&head[4]);
    if (machine != kMachineX64 && machine != kMachineX86) fail(name_ + " is not an exe for x86 or x64");
    const size_t sectionCount = readLE16(&head[6]);
    timestamp_ = readLE32(&head[8]);
    const size_t optionalSize = readLE16(&head[20]);
    // The 64-bit header has no address of the data and wider sizes, so its list of directories starts 16 bytes later.
    pointerSize_ = machine == kMachineX64 ? 8 : 4;
    const size_t list = pointerSize_ == 8 ? 112 : 96;
    if (optionalSize < list) fail(name_ + ": damaged headers");
    const Bytes optional = part(pe + 24, optionalSize);
    if (readLE16(optional.data()) != (pointerSize_ == 8 ? kPe32Plus : kPe32)) fail(name_ + ": its headers don't fit its processor");
    base_ = pointerSize_ == 8 ? readLE64(&optional[24]) : readLE32(&optional[28]);
    const size_t directories = std::min<size_t>(readLE32(&optional[list - 4]), (optionalSize - list) / 8);

    const Bytes table = part(pe + 24 + optionalSize, 40 * sectionCount);
    for (size_t i = 0; i < sectionCount; ++i) {
        const uint8_t* p = &table[40 * i];
        ExeSection s;
        const char* label = reinterpret_cast<const char*>(p);
        s.name.assign(label, strnlen(label, 8));
        s.size = readLE32(p + 8);
        s.address = base_ + readLE32(p + 12);
        s.fileSize = readLE32(p + 16);
        s.fileOffset = readLE32(p + 20);
        if (s.fileOffset > fileSize || s.fileSize > fileSize - s.fileOffset)
            fail(name_ + ": section " + s.name + " runs past the end of the file");
        // The file rounds a section up; the rest is not part of it.
        s.fileSize = std::min(s.fileSize, s.size);
        sections_.push_back(std::move(s));
    }

    for (const KnownExe& known : kKnownExes)
        if (moves_.empty() && known.timestamp == timestamp_) moves_ = known.moves;
    if (directories > kDirectoryResources) {
        const uint8_t* p = &optional[list + 8 * kDirectoryResources];
        const uint32_t size = readLE32(p + 4);
        if (readLE32(p) != 0 && size != 0) readResources(base_ + readLE32(p), size);
    }
    for (const ExeResource& r : resources_) {
        if (r.type != kVersionType) continue;
        version_ = readExeVersion(read(r));
        break;
    }
}

const ExeSection* ExeImage::sectionOf(uint64_t address, uint64_t length) const {
    for (const ExeSection& s : sections_)
        if (address >= s.address && address - s.address <= s.size && length <= s.size - (address - s.address))
            return &s;
    return nullptr;
}

std::optional<uint64_t> ExeImage::own(uint64_t address, uint64_t length) const {
    if (moves_.empty()) return address;
    if (address & kHere) return address & ~kHere;
    const auto after = std::upper_bound(moves_.begin(), moves_.end(), address,
                                        [](uint64_t a, const ExeMove& m) { return a < m.first; });
    if (after == moves_.begin()) return std::nullopt;
    const ExeMove& move = *std::prev(after);
    if (address >= move.last || length > move.last - address) return std::nullopt;
    return address + static_cast<uint64_t>(move.shift);
}

bool ExeImage::contains(uint64_t address, uint64_t length) const {
    const std::optional<uint64_t> at = own(address, length);
    return at && sectionOf(*at, length) != nullptr;
}

namespace {
std::string hexText(uint64_t v) {
    char out[20];
    std::snprintf(out, sizeof out, "0x%llx", static_cast<unsigned long long>(v));
    return out;
}
}  // namespace

Bytes ExeImage::read(uint64_t address, size_t length) const {
    const std::optional<uint64_t> place = own(address, length);
    if (!place) fail(name_ + ": a place that isn't known in this build of it (" + hexText(address) + ")");
    address = *place;
    const ExeSection* s = sectionOf(address, length);
    if (!s) fail(name_ + ": no section holds the bytes asked for");
    Bytes out(length);
    const uint64_t offset = address - s->address;
    if (offset < s->fileSize) {
        const size_t stored = static_cast<size_t>(std::min<uint64_t>(length, s->fileSize - offset));
        if (stored) file_->readAt(s->fileOffset + offset, out.data(), stored);
    }
    return out;
}

uint64_t ExeImage::u64(uint64_t address) const {
    return readLE64(read(address, 8).data());
}

uint64_t ExeImage::pointer(uint64_t address) const {
    return here(pointerSize_ == 8 ? u64(address) : u32(address));
}

float ExeImage::f32(uint64_t address) const {
    return std::bit_cast<float>(u32(address));
}

double ExeImage::f64(uint64_t address) const {
    return std::bit_cast<double>(u64(address));
}

std::string ExeImage::string(uint64_t address) const {
    if (address == 0) return {};
    // Only its start has to be in the list: a text may be longer in another build.
    const std::optional<uint64_t> place = own(address, 1);
    if (!place) fail(name_ + ": a text that isn't known in this build of it (" + hexText(address) + ")");
    std::string out;
    for (uint64_t at = *place;;) {
        const ExeSection* s = sectionOf(at, 1);
        if (!s) fail(name_ + ": a string doesn't end in its section");
        const size_t n = static_cast<size_t>(std::min<uint64_t>(64, s->address + s->size - at));
        const Bytes part = read(here(at), n);
        const auto end = std::find(part.begin(), part.end(), uint8_t{0});
        out.append(part.begin(), end);
        if (end != part.end()) return out;
        at += n;
    }
}

std::string ExeImage::wideString(uint64_t address) const {
    if (address == 0) return {};
    const std::optional<uint64_t> place = own(address, 2);
    if (!place) fail(name_ + ": a text that isn't known in this build of it (" + hexText(address) + ")");
    std::u16string out;
    for (uint64_t at = here(*place);; at += 2) {
        const char16_t c = static_cast<char16_t>(u16(at));
        if (c == 0) return utf16ToUtf8(out);
        out += c;
    }
}

void ExeImage::readResources(uint64_t address, uint32_t size) {
    // Three levels: type, id, language. Offsets count from the start of the resource data.
    address = here(address);
    if (!contains(address, size)) fail(name_ + ": its resources lie outside its sections");
    // The directories come first and the data after them, so the names and entries can be read in small pieces.
    auto label = [&](uint32_t value) {
        if (!(value >> 31)) return "#" + std::to_string(value);
        const uint64_t at = address + (value & 0x7FFFFFFF);
        return utf16ToUtf8(units(read(at + 2, 2 * size_t{u16(at)})));
    };
    struct Entry {
        std::string label;
        uint32_t number, child;
    };
    int directories = 0;
    auto directory = [&](uint32_t offset) {
        if (++directories > kMaxDirectories) fail(name_ + ": damaged resources");
        const Bytes head = read(address + offset, 16);
        const size_t count = size_t{readLE16(&head[12])} + readLE16(&head[14]);
        const Bytes list = read(address + offset + 16, 8 * count);
        std::vector<Entry> entries;
        for (size_t i = 0; i < count; ++i) {
            const uint32_t number = readLE32(&list[8 * i]);
            entries.push_back({label(number), number, readLE32(&list[8 * i + 4])});
        }
        return entries;
    };
    auto isDirectory = [](const Entry& e) { return e.child >> 31 != 0; };
    for (const Entry& type : directory(0)) {
        if (!isDirectory(type)) continue;
        for (const Entry& id : directory(type.child & 0x7FFFFFFF)) {
            if (!isDirectory(id)) continue;
            for (const Entry& language : directory(id.child & 0x7FFFFFFF)) {
                if (isDirectory(language)) continue;
                const Bytes leaf = read(address + language.child, 16);
                ExeResource r;
                r.type = type.label;
                r.id = id.label;
                r.language = static_cast<uint16_t>(language.number);
                r.address = here(base_ + readLE32(leaf.data()));
                r.size = readLE32(&leaf[4]);
                resources_.push_back(std::move(r));
            }
        }
    }
}

const ExeResource* ExeImage::resource(std::string_view type, std::string_view id) const {
    const std::string wantedType = toLowerAscii(std::string(type)), wantedId = toLowerAscii(std::string(id));
    for (const ExeResource& r : resources_)
        if (toLowerAscii(r.type) == wantedType && toLowerAscii(r.id) == wantedId) return &r;
    return nullptr;
}

std::shared_ptr<RandomAccessFile> ExeImage::open(const ExeResource& resource) const {
    const uint64_t address = own(resource.address, resource.size).value_or(0);
    const ExeSection* s = sectionOf(address, resource.size);
    if (!s || address - s->address + resource.size > s->fileSize)
        fail(name_ + ": a resource is not in the file");
    return openPart(file_, s->fileOffset + (address - s->address), resource.size);
}

LucaExe identifyExe(const ExeImage& exe) {
    const std::string product = exe.version().text("ProductName");
    LucaExe found;
    for (const KnownExe& known : kKnownExes) {
        if (product != known.product) continue;
        found = {known.game, exe.timestamp() == known.timestamp};
        if (!found.knownBuild) continue;
        found.secondEdition = known.secondEdition;
        found.newerPictures = known.game == LucaGame::SummerPocketsRB && !known.moves.empty();
        break;
    }
    return found;
}

bool isLucaExe(const ExeImage& exe) {
    if (exe.resource(kPakType, kShaderPak)) return true;
    const std::string product = exe.version().text("ProductName");
    return std::any_of(std::begin(kKnownExes), std::end(kKnownExes),
                       [&](const KnownExe& known) { return !known.shadersInside && product == known.product; });
}

std::string findLucaExe(const GameFolder& folder) {
    for (const std::string& name : folder.list()) {
        if (!toLowerAscii(name).ends_with(".exe")) continue;
        try {
            std::shared_ptr<RandomAccessFile> file = folder.open(name);
            if (file && isLucaExe(ExeImage(file, name))) return name;
        } catch (const Error&) {
            // A damaged exe, or one for another processor, is not the game's.
        }
    }
    return {};
}

}  // namespace nyan::luca
