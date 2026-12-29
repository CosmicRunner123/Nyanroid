// Pictures on their way to the renderer: loading, the texture store, movies as pictures, renders, masks, wipes and
// transitions. Everything here is made up. The numbers that drawing is checked against were worked out by hand from the
// exes' arithmetic (notes: render.md 8.2 to 8.5, screen.md 15.10, 15.11).

#include <thread>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "nyan/common/error.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/cz_image.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/moving_pictures.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/png_cache.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/texture_store.hpp"
#include "nyan/luca/thumbnail.hpp"
#include "nyan/luca/webm_packets.hpp"

using namespace nyan;
using namespace nyan::luca;
using luca_tests::throws;

namespace {

// ---- made-up files --------------------------------------------------------------------------------------------------

class MemoryFile final : public RandomAccessFile {
public:
    explicit MemoryFile(Bytes data) : data_(std::move(data)) {}
    uint64_t size() const override { return data_.size(); }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset > data_.size() || length > data_.size() - offset) fail("Read past the end");
        if (length) std::memcpy(dst, data_.data() + offset, length);
    }

private:
    Bytes data_;
};

class MemoryFolder final : public GameFolder {
public:
    std::map<std::string, Bytes> files;

    std::vector<std::string> list() const override { return namesIn(""); }
    std::vector<std::string> listDir(const std::string& sub) const override { return namesIn(sub + "/"); }
    std::unique_ptr<RandomAccessFile> open(const std::string& name) const override {
        const auto it = files.find(name);
        return it == files.end() ? nullptr : std::make_unique<MemoryFile>(it->second);
    }
    std::string displayName() const override { return "memory"; }

private:
    std::vector<std::string> namesIn(const std::string& folder) const {
        std::vector<std::string> out;
        for (const auto& [path, data] : files) {
            if (path.starts_with(folder) && path.find('/', folder.size()) == std::string::npos) out.push_back(path.substr(folder.size()));
        }
        return out;
    }
};

void put16(Bytes& out, int v) { out.push_back(static_cast<uint8_t>(v)), out.push_back(static_cast<uint8_t>(v >> 8)); }
void put32(Bytes& out, uint32_t v) { put16(out, static_cast<int>(v & 0xffff)), put16(out, static_cast<int>(v >> 16)); }
void append(Bytes& out, const Bytes& more) {
    for (const uint8_t b : more) out.push_back(b);
}

using NamedFile = std::pair<std::string, Bytes>;

// An archive; a file without data is an id without a file.
Bytes archive(uint32_t firstId, const std::vector<NamedFile>& files, const std::string& prefix = "") {
    constexpr size_t kBlock = 16;
    Bytes out, names;
    for (const auto& [name, data] : files) names.insert(names.end(), name.begin(), name.end()), names.push_back(0);
    const size_t namesAt = 36 + 8 * files.size(), prefixAt = namesAt + names.size();
    const size_t header = prefixAt + (prefix.empty() ? 0 : prefix.size() + 1);
    put32(out, static_cast<uint32_t>(header));
    put32(out, static_cast<uint32_t>(files.size()));
    put32(out, firstId);
    put32(out, kBlock);
    put32(out, prefix.empty() ? 0 : static_cast<uint32_t>(prefixAt));
    out.resize(32);
    out.push_back(0), out.push_back(2), out.push_back(0), out.push_back(0);
    Bytes records, data;
    const size_t start = (header + 4 + kBlock - 1) / kBlock;
    for (const auto& [name, content] : files) {
        put32(records, content.empty() ? 0 : static_cast<uint32_t>(start + data.size() / kBlock));
        put32(records, static_cast<uint32_t>(content.size()));
        append(data, content);
        data.resize((data.size() + kBlock - 1) / kBlock * kBlock);
    }
    put32(out, static_cast<uint32_t>(namesAt + 4));
    out[0] = static_cast<uint8_t>(header + 4), out[1] = static_cast<uint8_t>((header + 4) >> 8);
    if (!prefix.empty()) {
        out[16] = static_cast<uint8_t>(prefixAt + 4), out[17] = static_cast<uint8_t>((prefixAt + 4) >> 8);
    }
    append(out, records);
    append(out, names);
    if (!prefix.empty()) out.insert(out.end(), prefix.begin(), prefix.end()), out.push_back(0);
    out.resize(start * kBlock);
    append(out, data);
    return out;
}

// A picture that is not packed: R G B A, or numbers with a palette for 8 bits. Every byte is `seed` and more.
Bytes cz0(int width, int height, int depth, int seed, bool canvas = true) {
    Bytes out{'C', 'Z', '0', 0};
    put32(out, 0x24);
    put16(out, width), put16(out, height);
    out.push_back(static_cast<uint8_t>(depth)), out.push_back(0), out.push_back(3), out.push_back(0);
    for (const int v : {-3, 4, width - 1, height, canvas ? 640 : 0, canvas ? 480 : 0, 320, -240, 0, 0}) put16(out, v);
    if (depth == 8) {
        for (int i = 0; i < 256 * 4; ++i) out.push_back(static_cast<uint8_t>(i * 3 + seed));
    }
    for (int i = 0; i < width * height * depth / 8; ++i) out.push_back(static_cast<uint8_t>(i + seed));
    return out;
}

// An element of a WebM file.
Bytes element(uint32_t id, const Bytes& content, bool unknownSize = false) {
    Bytes out;
    for (int shift = 24; shift >= 0; shift -= 8) {
        if (id >> shift) out.push_back(static_cast<uint8_t>(id >> shift));
    }
    if (unknownSize) {
        out.push_back(0xff);
    } else {
        out.push_back(0x10 | static_cast<uint8_t>(content.size() >> 24));
        for (int shift = 16; shift >= 0; shift -= 8) out.push_back(static_cast<uint8_t>(content.size() >> shift));
    }
    append(out, content);
    return out;
}

struct WebmTrack {
    int width = 8, height = 4;
    const char* codec = "V_VP9";
    double rate = 30.0;
    uint32_t duration = 0;
};

Bytes simpleBlock(int track, const Bytes& packet) {
    Bytes b{static_cast<uint8_t>(0x80 | track), 0, 0, 0x80};
    append(b, packet);
    return element(0xa3, b);
}

// Each packet is one byte, which the decoder below makes a picture of.
Bytes webm(const std::vector<uint8_t>& packets, const WebmTrack& track = {}) {
    const auto number = [](uint32_t v) { return Bytes{static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)}; };
    Bytes video = element(0xb0, number(static_cast<uint32_t>(track.width)));
    append(video, element(0xba, number(static_cast<uint32_t>(track.height))));
    if (track.rate != 0.0) {
        uint64_t bits;
        std::memcpy(&bits, &track.rate, 8);
        Bytes b;
        for (int shift = 56; shift >= 0; shift -= 8) b.push_back(static_cast<uint8_t>(bits >> shift));
        append(video, element(0x2383e3, b));
    }
    // A sound track in front, which is passed over.
    Bytes sound = element(0xd7, {1});
    append(sound, element(0x83, {2}));
    append(sound, element(0x86, {'A'}));
    Bytes entry = element(0xd7, {2});
    append(entry, element(0x83, {1}));
    append(entry, element(0x86, Bytes(track.codec, track.codec + std::strlen(track.codec))));
    if (track.duration) append(entry, element(0x23e383, number(track.duration)));
    append(entry, element(0xe0, video));
    Bytes tracks = element(0xae, sound);
    append(tracks, element(0xae, entry));

    Bytes segment = element(0x1654ae6b, tracks);
    // The packets in two clusters, the second one of an unknown size.
    const size_t half = packets.size() / 2;
    Bytes one = element(0xe7, {0}), two = element(0xe7, {1});
    for (size_t i = 0; i < packets.size(); ++i) {
        Bytes& cluster = i < half ? one : two;
        append(cluster, simpleBlock(1, {0x77}));
        append(cluster, simpleBlock(2, {packets[i]}));
    }
    append(segment, element(0x1f43b675, one));
    append(segment, element(0x1f43b675, two, true));
    Bytes out = element(0x1a45dfa3, element(0x4282, {'w', 'e', 'b', 'm'}));
    append(out, element(0x18538067, segment));
    return out;
}

struct SmallMovie {
    Bytes movie;
    int width = 0, height = 0;
};

Bytes movieFile(const Bytes& movie, bool loop, bool keepLast, int layout = 0, int option = 0, const SmallMovie& small = {}, int width = 8) {
    Bytes f{'M', 'V', 'T', 0};
    for (const int v : {width, 4, 16, 8, 5, 6, 0, 0, 30}) put16(f, v);
    append(f, Bytes{static_cast<uint8_t>(loop), static_cast<uint8_t>(layout), static_cast<uint8_t>(option), static_cast<uint8_t>(keepLast)});
    put32(f, 0);
    put32(f, static_cast<uint32_t>(movie.size()));
    append(f, movie);
    if (!small.movie.empty()) {
        put32(f, static_cast<uint32_t>(small.movie.size()));
        append(f, small.movie);
        put16(f, small.width), put16(f, small.height);
    }
    return f;
}

constexpr int kFirstPicture = 100;  // 24 pictures 16 x 8, then a damaged one, one that is no picture, two movies
constexpr int kDamaged = 124, kNoPicture = 125, kLoop = 126, kOnce = 127, kKeeps = 128, kTwoSizes = 129, kTwoSizesAlpha = 130;
constexpr int kSheet = 200;

MemoryFolder makeGame() {
    MemoryFolder f;
    const Bytes x{'x'};
    f.files["files/SCRIPT.PAK"] = archive(1, {{"a", x}});
    f.files["files/PARAM.PAK"] = archive(900, {{"b", x}});
    f.files["files/image/PARTS.PAK"] = archive(64000, {{"p0", cz0(8, 8, 8, 9)}, {"p1", cz0(8, 8, 32, 9)}}, "PARTS/");
    f.files["files/font_win32_1280/FONT__INFO.PAK"] = archive(0, {{"info16", x}});
    f.files["files/font_win32_1280/FONT_GOTHIC1.PAK"] = archive(kSheet, {{"g16", cz0(16, 16, 8, 1, false)}});
    f.files["files/fontzc_win32_1280/FONTZC0__INFO.PAK"] = archive(1000, {{"zc_info16", x}});
    std::vector<NamedFile> pictures;
    for (int i = 0; i < 24; ++i) pictures.push_back({"pic" + std::to_string(i), cz0(16, 8, i % 2 ? 8 : 32, i)});
    Bytes damaged = cz0(16, 8, 32, 1);
    damaged.resize(100);
    pictures.push_back({"damaged", damaged});
    pictures.push_back({"none", x});
    pictures.push_back({"loop", movieFile(webm({10, 20, 30}), true, false, 1, 1)});
    pictures.push_back({"once", movieFile(webm({40, 50}), false, false)});
    pictures.push_back({"keeps", movieFile(webm({60, 70}), false, true, 2, 2)});
    pictures.push_back({"sizes", movieFile(webm({10, 20, 30}), true, false, 0, 0, {webm({110, 120, 130}, {.width = 6, .height = 2}), 6, 2})});
    // The picture beside its alpha: the header has the half of it, 4 x 4, and the small movie's whole width.
    pictures.push_back({"alpha", movieFile(webm({10, 20, 30}), true, false, 1, 0, {webm({110, 120, 130}, {.width = 4, .height = 2}), 4, 2}, 4)});
    f.files["files/image/BGCG.PAK"] = archive(kFirstPicture, pictures);
    std::vector<NamedFile> voices;
    for (int i = 0; i < 6; ++i) voices.push_back({"v" + std::to_string(i), Bytes(1000, static_cast<uint8_t>(i))});
    f.files["files/voice/VOICE.PAK"] = archive(1, voices);
    return f;
}

// ---- what stands around the engine ------------------------------------------------------------------------------------

// Knows what is alive and what was asked of it, and complains about anything that can't be right.
class RecordingHost final : public EngineHost {
public:
    struct Made {
        int width = 0, height = 0;
        int8_t format = 0;
        Bytes pixels;
        int movies = 0;
    };
    std::map<uint32_t, Made> pictures;
    std::map<uint32_t, RenderTarget> targets;
    std::vector<uint8_t> shown;  // the first Y of every movie picture
    std::vector<std::string> lines;
    std::vector<DrawPass> passes;
    int made = 0, wrong = 0;
    TextureStore* prepares = nullptr;  // it is told of passes first

    size_t aFrame = 0;  // bytes of pictures
    std::map<uint32_t, Bytes> read;  // what readTarget() gives

    bool preparesPictures() const override { return prepares != nullptr; }
    size_t pictureBytesAFrame() const override { return aFrame; }
    void createPicture(uint32_t id, int width, int height, int8_t format, const uint8_t* pixels) override {
        if (id == 0 || pictures.count(id) || targets.count(id)) ++wrong;
        Made& m = pictures[id];
        m.width = width, m.height = height, m.format = format;
        m.pixels.assign(static_cast<size_t>(width * height * (format == kFormatColor ? 4 : 1)), 0);
        if (pixels) std::memcpy(m.pixels.data(), pixels, m.pixels.size());
        ++made;
    }
    void updatePicture(uint32_t id, int x, int y, int width, int height, const uint8_t* pixels, int pitch) override {
        const auto it = pictures.find(id);
        if (it == pictures.end()) return void(++wrong);
        const int pixel = it->second.format == kFormatColor ? 4 : 1;
        for (int row = 0; row < height; ++row)
            std::memcpy(it->second.pixels.data() + ((y + row) * it->second.width + x) * pixel, pixels + row * pitch, static_cast<size_t>(width * pixel));
    }
    void updateMoviePicture(uint32_t id, const MoviePlanes& planes) override {
        const auto it = pictures.find(id);
        if (it == pictures.end() || planes.width > it->second.width || planes.height > it->second.height) return void(++wrong);
        ++it->second.movies;
        shown.push_back(planes.y[0]);
    }
    void destroyPicture(uint32_t id) override { wrong += pictures.erase(id) != 1; }
    void createTarget(const RenderTarget& target) override {
        if (target.id == 0 || target.texture.id == 0 || targets.count(target.id) || pictures.count(target.id)) ++wrong;
        targets[target.id] = target;
        pictures[target.texture.id] = {target.width, target.height, kFormatColor, Bytes(static_cast<size_t>(target.width * target.height * 4)), 0};
    }
    void destroyTarget(const RenderTarget& target) override {
        wrong += targets.erase(target.id) != 1;
        wrong += pictures.erase(target.texture.id) != 1;
    }
    void run(const std::vector<DrawPass>& more) override {
        if (prepares) prepares->prepare(more);
        for (const DrawPass& p : more) {
            if (p.target && !targets.count(p.target)) ++wrong;
            for (const DrawCommand& c : p.commands) {
                for (const uint32_t t : c.texture) wrong += t != 0 && !pictures.count(t);
            }
            passes.push_back(p);
        }
    }
    std::vector<uint8_t> readTarget(uint32_t id) override { return read.contains(id) ? read.at(id) : Bytes{}; }
    SoundOutput& soundOutput() override { fail("no sound here"); }
    void log(const std::string& line) override { lines.push_back(line); }
    int64_t wallClock() override { return 0; }
    void quit() override {}
    void vibrate(float) override {}
    void setWindowTitle(const std::string&) override {}

    // The device's pictures are gone.
    void lose() {
        pictures.clear();
        targets.clear();
    }
};

class HandTime final : public TimeSource {
public:
    double now = 1000.0;
    double milliseconds() override { return now; }
    void sleep(int ms) override { now += ms; }
};

// Makes a grey picture of the packet's only byte; 0xee can't be read, 0xdd shows nothing.
class GreyDecoder final : public VideoDecoder {
public:
    GreyDecoder(int width, int height) : width_(width), height_(height), plane_(static_cast<size_t>(width * height)) {}
    const EngineHost::MoviePlanes* decode(ByteSpan packet) override {
        if (packet.size() != 1 || packet[0] == 0xee) fail("damaged");
        if (packet[0] == 0xdd) return nullptr;
        std::fill(plane_.begin(), plane_.end(), packet[0]);
        picture_ = {width_, height_, plane_.data(), plane_.data(), plane_.data(), width_, (width_ + 1) / 2, (width_ + 1) / 2};
        return &picture_;
    }
    void restart() override {}

private:
    int width_, height_;
    Bytes plane_;
    EngineHost::MoviePlanes picture_;
};

VideoDecoderMaker greyDecoders() {
    return [](VideoCodec, int width, int height) { return std::make_unique<GreyDecoder>(width, height); };
}

struct Bench {
    MemoryFolder folder;
    GameFiles files;
    RecordingHost host;
    HandTime time;
    FrameClock clock{time};
    Canvas canvas;
    Services services;

    explicit Bench(int width = 1280, int height = 720)
        : folder(makeGame()), files(std::make_shared<MemoryFolder>(folder), nullptr, FileRules{}), canvas(width, height, DrawRules{}) {
        services.host = &host;
        services.files = &files;
        services.canvas = &canvas;
        services.clock = &clock;
        services.width = width, services.height = height;
    }
    void run() { host.run(canvas.takePasses()); }
};

// ---- loader ---------------------------------------------------------------------------------------------------------

void loaderTests() {
    using enum FileKind;
    for (const unsigned threads : {0u, 1u, 3u}) {
        Bench b;
        Loader loader(b.services, {.threads = threads});
        for (int i = 0; i < 24; ++i) CHECK(loader.request(Images, kFirstPicture + i));
        for (int i = 0; i < 6; ++i) loader.queue(Voices, 1 + i);
        int missing = 0;
        loader.onMissing = [&](FileKind kind, int id) { missing = kind == Images ? id : -1; };
        CHECK(!loader.request(Images, 5000));
        CHECK_EQ(missing, 5000);
        CHECK(loader.loaded(Images, 5000));  // nothing waits for a file that is not there
        CHECK(loader.request(Images, 64000));
        CHECK(loader.loaded(Images, 64000));  // the small parts are always there
        CHECK(!loader.loaded(Images, kFirstPicture));  // never before the next frame, however fast
        if (threads == 0) CHECK(!loader.settled());    // nobody has read anything
        CHECK(loader.get(Images, kFirstPicture) == nullptr);
        loader.finish();
        CHECK(loader.settled() && loader.idle());
        for (int i = 0; i < 24; ++i) {
            const int id = kFirstPicture + i;
            CHECK(loader.loaded(Images, id));
            const auto file = loader.get(Images, id);
            CHECK(file != nullptr);
            if (!file) continue;
            const CzImage expected = decodeCz(cz0(16, 8, i % 2 ? 8 : 32, i));
            CzImage into;
            const CzImage* image = file->image(into);
            CHECK(image && image->pixels == expected.pixels && image->palette == expected.palette);
        }
        for (int i = 0; i < 6; ++i) CHECK(loader.loaded(Voices, 1 + i) && loader.get(Voices, 1 + i)->data == Bytes(1000, static_cast<uint8_t>(i)));

        // Damaged files count as loaded, and the log says so.
        CHECK(loader.request(Images, kDamaged) && loader.request(Images, kNoPicture) && loader.request(Images, kLoop));
        loader.finish();
        CHECK(loader.loaded(Images, kDamaged));
        CHECK_EQ(b.host.lines.size(), size_t(1));
        const auto movie = loader.get(Images, kLoop);
        CHECK(movie && movie->movie && movie->file && movie->movie->loop && movie->data.empty());

        // What is kept stays; what goes when it is let go goes.
        const size_t before = loader.files();
        loader.keep(Images, kFirstPicture);
        loader.keep(Images, kFirstPicture);
        loader.keep(Voices, 2);
        loader.dropUnused();
        CHECK_EQ(loader.files(), size_t(2));
        CHECK(before > 2);
        loader.release(Images, kFirstPicture);
        CHECK(loader.loaded(Images, kFirstPicture));
        loader.release(Images, kFirstPicture);
        CHECK(loader.loaded(Images, kFirstPicture));  // a picture stays until its room is wanted
        loader.release(Voices, 2);
        CHECK(!loader.loaded(Voices, 2));

        // Read at once, whatever the threads do.
        for (int i = 0; i < 6; ++i) loader.queue(Voices, 1 + i);
        for (int i = 6; i-- > 0;) {
            const auto file = loader.read(Voices, 1 + i);
            CHECK(file && file->data[0] == i);
        }
        CHECK(loader.read(Voices, 77) == nullptr);
        loader.finish();

        // Forgetting what waits.
        loader.dropUnused();
        CHECK(loader.resting());
        for (int i = 0; i < 24; ++i) loader.queue(Images, kFirstPicture + i);
        if (threads == 0) CHECK(loader.resting() && !loader.idle());  // what is queued ahead may wait on
        loader.cancel();
        loader.finish();
        CHECK(!loader.urgentOpen());
        CHECK(loader.request(Images, kFirstPicture + 3));
        if (threads == 0) CHECK(loader.urgentOpen());  // asked for and not there yet
        loader.finish();
        CHECK(!loader.urgentOpen());
        CHECK(loader.loaded(Images, kFirstPicture + 3));
        CHECK_EQ(b.host.wrong, 0);
    }

    // Room: files nobody keeps go, the one used longest ago first. A picture of 32 bits takes 16 * 8 * 4 + its palette.
    Bench b;
    const size_t one = 16 * 8 * 4 + 0x400;
    Loader loader(b.services, {.threads = 0, .pictureBytes = 4 * one, .packedBytes = 0});
    for (int i = 0; i < 24; i += 2) {
        loader.request(FileKind::Images, kFirstPicture + i);
        loader.frame();
        loader.frame();
        loader.frame();
    }
    CHECK(loader.bytes() <= 4 * one);
    CHECK(!loader.loaded(FileKind::Images, kFirstPicture));
    CHECK(loader.loaded(FileKind::Images, kFirstPicture + 22));

    // The story further ahead than there is room for decoded waits packed, and is decoded as those before it are used.
    {
        Loader story(b.services, {.threads = 2, .pictureBytes = 8 * one});
        for (int i = 0; i < 24; i += 2) story.queue(FileKind::Images, kFirstPicture + i);
        const auto settle = [&] {
            for (int i = 0; i < 30; ++i) {
                story.frame();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            story.finish();
        };
        settle();
        CHECK(story.bytes() <= 8 * one);
        CHECK(story.loaded(FileKind::Images, kFirstPicture + 22));  // read, though there was no room for it
        CHECK(story.resting() && !story.emptying());
        // Asked for, it is still there, and a thread decodes it before what is nearer; whoever opens it meanwhile gets it, too.
        CHECK(story.request(FileKind::Images, kFirstPicture + 22));
        CHECK(story.loaded(FileKind::Images, kFirstPicture + 22) && !story.urgentOpen());
        story.finish();
        CHECK(story.get(FileKind::Images, kFirstPicture + 22)->decoded());
        for (int i = 0; i < 24; i += 2) {
            CzImage into;
            const auto file = story.read(FileKind::Images, kFirstPicture + i);
            CHECK(file && file->image(into) && file->image(into)->pixels.size() == 16 * 8 * 4);
            story.opened(FileKind::Images, kFirstPicture + i);
            settle();
            CHECK(story.bytes() <= 8 * one);
        }
        story.cancel();
        settle();
        CHECK(!story.emptying());
    }

    // Pictures that were asked for and not opened are only kept decoded while they are few; the others stay packed and are
    // decoded again when a page may open.
    {
        Loader pages(b.services, {.threads = 2, .pictureBytes = 16 * one});
        for (int i = 0; i < 24; i += 2) pages.request(FileKind::Images, kFirstPicture + i);
        pages.finish();
        const size_t all = pages.bytes();
        CHECK(all > 11 * one);
        for (int i = 0; i < 200; ++i) pages.frame();
        CHECK(pages.bytes() <= 4 * one);
        for (int i = 0; i < 24; i += 2) CHECK(pages.loaded(FileKind::Images, kFirstPicture + i));
        pages.expectPage();
        CHECK(!pages.idle());
        CHECK(pages.resting() && !pages.urgentWaiting());  // nothing the engine would notice
        pages.finish();
        CHECK_EQ(pages.bytes(), all);
        for (int i = 0; i < 200; ++i) pages.frame();
        CHECK(pages.bytes() <= 4 * one);
        pages.expectPage();
        for (int i = 0; i < 24; i += 2) {
            CzImage into;
            const auto file = pages.read(FileKind::Images, kFirstPicture + i);  // while a thread has it, or not
            CHECK(file && file->image(into) && file->image(into)->pixels.size() == 16 * 8 * 4);
        }
        pages.finish();
        CHECK(pages.bytes() <= all);  // those that were read before a thread had them are there as they are packed
        pages.expectPage();
        pages.dropUnused();
        CHECK(pages.idle());
    }

    // With room for the files as they are packed, what was read once is there at once.
    Loader keeper(b.services, {.threads = 0, .pictureBytes = 4 * one});
    CHECK(!keeper.loaded(FileKind::Images, kFirstPicture));
    for (int i = 0; i < 24; i += 2) {
        keeper.request(FileKind::Images, kFirstPicture + i);
        for (int frame = 0; frame < 3; ++frame) keeper.frame();
    }
    CHECK(keeper.bytes() <= 4 * one);
    CHECK(keeper.loaded(FileKind::Images, kFirstPicture));
    CzImage into;
    const auto again = keeper.get(FileKind::Images, kFirstPicture);
    CHECK(again && again->image(into) != nullptr);
    keeper.forget(FileKind::Images, kFirstPicture + 2);
    CHECK(!keeper.loaded(FileKind::Images, kFirstPicture + 2));
    keeper.dropUnused();
    CHECK(!keeper.loaded(FileKind::Images, kFirstPicture));

    // The saves' pictures stay, whatever room there is, until one is forgotten for its new file.
    const auto thumbnail = [](size_t size) { return std::make_shared<MemoryFile>(Bytes(size, 1)); };
    b.files.setSavePicture(1, thumbnail(8 * one));
    b.files.setSavePicture(2, thumbnail(8 * one));
    for (const int slot : {1, 2}) CHECK(keeper.request(FileKind::Images, GameFiles::kFirstSavePicture + slot));
    for (int frame = 0; frame < 5; ++frame) keeper.frame();
    keeper.opened(FileKind::Images, GameFiles::kFirstSavePicture + 2);
    keeper.dropUnused();
    for (int frame = 0; frame < 5; ++frame) keeper.frame();
    for (const int slot : {1, 2}) CHECK(keeper.loaded(FileKind::Images, GameFiles::kFirstSavePicture + slot));
    CHECK(keeper.bytes() <= 4 * one);  // and take none of it from the others
    keeper.forget(FileKind::Images, GameFiles::kFirstSavePicture + 1);
    CHECK(!keeper.loaded(FileKind::Images, GameFiles::kFirstSavePicture + 1));
    b.files.setSavePicture(1, nullptr);
    b.files.setSavePicture(2, nullptr);
    // More queued ahead than there is room for: the threads read a part of it and rest, whether or not a frame comes, and
    // go on once frame() has taken what they have finished.
    Loader ahead(b.services, {.threads = 2, .pictureBytes = 16 * one, .packedBytes = 0});
    for (int i = 0; i < 24; ++i) ahead.queue(FileKind::Images, kFirstPicture + i);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!ahead.settled() && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(ahead.settled());
    CHECK(!ahead.idle());  // the finished files wait for frame()
    ahead.finish();
    CHECK(ahead.idle());
    int read = 0;
    for (int i = 0; i < 24; ++i) read += ahead.loaded(FileKind::Images, kFirstPicture + i) ? 1 : 0;
    CHECK(read >= 4 && read < 24);
    CHECK(ahead.bytes() <= 16 * one);
    // What is asked for comes all the same, and decoded.
    CHECK(ahead.request(FileKind::Images, kFirstPicture + 23));
    ahead.finish();
    CHECK(ahead.loaded(FileKind::Images, kFirstPicture + 23));
    CHECK(ahead.get(FileKind::Images, kFirstPicture + 23)->picture.has_value());

    // What was read ahead for a story that has been left makes way for what comes now.
    ahead.dropUnused();
    ahead.cancel();
    for (int i = 0; i < 24; ++i) ahead.queue(FileKind::Images, kFirstPicture + i);
    ahead.finish();
    CHECK(ahead.bytes() >= 8 * one);  // no more is read ahead
    CHECK(!ahead.loaded(FileKind::Images, kFirstPicture + 22));
    ahead.cancel();
    for (int i = 20; i < 23; ++i) ahead.queue(FileKind::Images, kFirstPicture + i);
    ahead.finish();
    for (int i = 20; i < 23; ++i) CHECK(ahead.loaded(FileKind::Images, kFirstPicture + i));

    // If there is too much, the first of what is ahead stays: it is needed next.
    Loader full(b.services, {.threads = 2, .pictureBytes = 8 * one, .packedBytes = 0});
    for (int i = 0; i < 4; ++i) full.queue(FileKind::Images, kFirstPicture + i);
    full.finish();
    for (int i = 10; i < 16; ++i) CHECK(full.request(FileKind::Images, kFirstPicture + i));
    for (int i = 0; i < 4; ++i) full.finish(), full.frame();
    CHECK(full.loaded(FileKind::Images, kFirstPicture));
    CHECK(!full.loaded(FileKind::Images, kFirstPicture + 3));
    for (int i = 10; i < 16; ++i) CHECK(full.loaded(FileKind::Images, kFirstPicture + i));

    // A picture the story uses twice: when its texture has gone after the first time it is read again, after the last not.
    Loader twice(b.services, {.threads = 2, .packedBytes = 0});
    for (const int i : {0, 1, 0, 2}) twice.queue(FileKind::Images, kFirstPicture + i);
    twice.finish();
    twice.opened(FileKind::Images, kFirstPicture);
    CHECK(!twice.loaded(FileKind::Images, kFirstPicture));
    twice.textureGone(kFirstPicture);
    twice.finish();
    CHECK(twice.loaded(FileKind::Images, kFirstPicture));
    twice.opened(FileKind::Images, kFirstPicture);
    twice.opened(FileKind::Images, kFirstPicture + 2);
    twice.textureGone(kFirstPicture);
    twice.finish();
    CHECK(!twice.loaded(FileKind::Images, kFirstPicture));

    // With the room full when it is read again it waits as it is stored, and is decoded as soon as there is room.
    Loader reused(b.services, {.threads = 2, .pictureBytes = 4 * one});
    for (const int i : {0, 1, 0}) reused.queue(FileKind::Images, kFirstPicture + i);
    reused.finish();
    reused.opened(FileKind::Images, kFirstPicture);
    for (int i = 10; i < 18; ++i) {
        CHECK(reused.request(FileKind::Images, kFirstPicture + i));
        reused.finish();
        reused.keep(FileKind::Images, kFirstPicture + i);
    }
    reused.forget(FileKind::Images, kFirstPicture);
    reused.textureGone(kFirstPicture);
    reused.finish();
    const auto decoded = [&] {
        const std::string list = reused.list();
        const size_t at = list.find("file 1:" + std::to_string(kFirstPicture) + " ");
        return at != std::string::npos && list.substr(at, list.find('\n', at) - at).find(" decoded") != std::string::npos;
    };
    CHECK(reused.loaded(FileKind::Images, kFirstPicture) && !decoded());
    for (int i = 10; i < 18; ++i) reused.opened(FileKind::Images, kFirstPicture + i), reused.release(FileKind::Images, kFirstPicture + i);
    reused.opened(FileKind::Images, kFirstPicture + 1);
    for (int i = 0; i < 4; ++i) reused.finish(), reused.frame();
    CHECK(decoded());
}

// Pictures are made in the renderer before they are opened, a piece in each frame.
void aheadTests() {
    const auto pixelsOf = [](int i) { return decodeCz(cz0(16, 8, i % 2 ? 8 : 32, i)).pixels; };
    const auto wait = [] { std::this_thread::sleep_for(std::chrono::milliseconds(1)); };
    Bench b;
    b.host.aFrame = 2 * 16 * 4;  // two rows of a colour picture; half of that for what nobody waits for
    {
        auto loader = std::make_unique<Loader>(b.services, Loader::Setup{.threads = 2});
        TextureStore store(b.services, {}, greyDecoders(), false);
        b.services.textures = &store;
        b.services.loader = loader.get();
        const auto settle = [&] {
            for (int i = 0; i < 5000 && !loader->settled(); ++i) wait();
        };
        const auto rowsOf = [&](uint32_t id, int i) {
            const Bytes &now = b.host.pictures.at(id).pixels, all = pixelsOf(i);
            size_t same = 0;
            while (same < all.size() && now[same] == all[same]) ++same;
            return same / (i % 2 ? 16 : 64);
        };

        // Asked for: it counts as loaded when all of it is there, and opening it makes nothing more.
        CHECK(loader->request(FileKind::Images, kFirstPicture + 2));
        settle();
        int frames = 0;
        for (; frames < 50 && !loader->loaded(FileKind::Images, kFirstPicture + 2); ++frames) {
            CHECK(!loader->urgentOpen() && !loader->resting());  // no thread owes anything; it is on its way in all the same
            CHECK(!loader->idle() && (frames == 0 || loader->settled()));
            loader->frame();
        }
        CHECK_EQ(frames, 4);
        CHECK(!loader->urgentOpen() && loader->resting());
        CHECK_EQ(b.host.made, 1);
        TextureRef a, c;
        CHECK(store.open(a, kFirstPicture + 2));
        CHECK_EQ(b.host.made, 1);
        CHECK(b.host.pictures.at(a.texture()->id).pixels == pixelsOf(2));
        CHECK_EQ(a.place().left, -3);
        CHECK_EQ(store.bytes(), uint64_t(0x10000));

        // The story ahead, the next one first; opened half way the rest is made at once.
        loader->queue(FileKind::Images, kFirstPicture + 4);
        loader->queue(FileKind::Images, kFirstPicture + 5);
        settle();
        for (int i = 0; i < 4; ++i) loader->frame();
        CHECK_EQ(b.host.made, 2);
        CHECK(store.open(c, kFirstPicture + 4));
        CHECK_EQ(b.host.made, 2);
        CHECK_EQ(rowsOf(c.texture()->id, 4), size_t(8));
        for (int i = 0; i < 3; ++i) loader->frame();
        CHECK_EQ(b.host.made, 4);  // with its palette
        CHECK(store.open(c, kFirstPicture + 5));
        CHECK_EQ(b.host.made, 4);
        CHECK(b.host.pictures.at(c.texture()->id).pixels == pixelsOf(5));
        CHECK_EQ(c.texture()->format, kFormatIndexed);
        CHECK(b.host.pictures.at(c.texture()->palette).pixels.size() == 0x400);

        // Whoever wants the pixels of one that is in the renderer gets them all the same.
        loader->queue(FileKind::Images, kFirstPicture + 6);
        settle();
        for (int i = 0; i < 12; ++i) loader->frame();
        const auto file = loader->get(FileKind::Images, kFirstPicture + 6);
        CzImage into;
        CHECK(file && !file->picture && file->decoded() && file->image(into) && into.pixels == pixelsOf(6));
        CHECK_EQ(file->bytes(), size_t(16 * 8 * 4));

        // What is let go unopened goes from the renderer, too.
        const size_t before = b.host.pictures.size();
        loader->queue(FileKind::Images, kFirstPicture + 8);
        settle();
        for (int i = 0; i < 12; ++i) loader->frame();
        CHECK_EQ(b.host.pictures.size(), before + 1);
        loader->cancel();
        loader->dropUnused();
        store.endFrame();
        CHECK_EQ(b.host.pictures.size(), before);  // without the 8th; the 6th is held here

        // The device's pictures are lost with one there, one half there: both come back whole.
        loader->queue(FileKind::Images, kFirstPicture + 10);
        loader->queue(FileKind::Images, kFirstPicture + 12);
        settle();
        for (int i = 0; i < 10; ++i) loader->frame();
        b.host.lose();
        store.restore();
        CHECK(b.host.pictures.at(a.texture()->id).pixels == pixelsOf(2));
        CHECK(store.open(a, kFirstPicture + 12));
        CHECK(b.host.pictures.at(a.texture()->id).pixels == pixelsOf(12));
        for (int i = 0; i < 12; ++i) loader->frame(), settle();
        CHECK(store.open(a, kFirstPicture + 10));
        CHECK(b.host.pictures.at(a.texture()->id).pixels == pixelsOf(10));

        // What was drawn into a render is kept when the app goes to the background.
        RenderPicture kept(b.services, 4, 2), lost(b.services, 4, 2);
        for (RenderPicture* r : {&kept, &lost}) r->begin(), r->end();
        b.host.read[kept.target().id] = Bytes(4 * 2 * 4, 0x77);
        store.keepRenders();
        b.host.lose();
        store.restore();
        CHECK(kept.filled() && !lost.filled());
        CHECK(b.host.targets.contains(kept.target().id));
        CHECK(b.host.pictures.at(kept.texture()->id).pixels == Bytes(4 * 2 * 4, 0x77));
        store.keepRenders();
        store.dropKept();
        b.host.lose();
        store.restore();
        CHECK(!kept.filled());
        CHECK_EQ(b.host.wrong, 0);
        a.close(), c.close();
        loader.reset();
        b.services.loader = nullptr;
    }
    b.services.textures = nullptr;
    CHECK_EQ(b.host.wrong, 0);
    CHECK(b.host.pictures.empty());
}

// ---- texture store ----------------------------------------------------------------------------------------------------

void storeTests() {
    CHECK_EQ(TextureStore::limitFor(1280, 720, false), uint64_t(128) << 20);
    CHECK_EQ(TextureStore::limitFor(1920, 1080, false), uint64_t(288) << 20);
    CHECK_EQ(TextureStore::limitFor(1280, 720, true), uint64_t(32) << 20);

    for (const bool withLoader : {false, true}) {
        Bench b;
        {
            TextureStore store(b.services, {}, greyDecoders(), false);
            b.services.textures = &store;
            std::unique_ptr<Loader> loader;
            if (withLoader) {
                loader = std::make_unique<Loader>(b.services, Loader::Setup{.threads = 0});
                b.services.loader = loader.get();
            }
            TextureRef a, c;
            CHECK(!a && a.texture() == nullptr && a.width() == 0);
            if (withLoader) {
                CHECK(!store.open(a, kFirstPicture));  // not read yet
                loader->requestPicture(kFirstPicture);
                loader->frame();
            }
            CHECK(store.open(a, kFirstPicture));
            CHECK(!store.open(c, 5000));
            CHECK_EQ(a.picture(), kFirstPicture);
            CHECK_EQ(a.width(), 16);
            CHECK_EQ(a.texture()->format, kFormatColor);
            CHECK_EQ(a.place().left, -3);
            CHECK_EQ(a.place().top, 4);
            CHECK_EQ(a.place().shownWidth, 15);
            CHECK_EQ(a.place().canvasWidth, 640);
            CHECK(a.place().hasAnchor);
            CHECK_EQ(a.place().anchorX, 320);
            CHECK_EQ(a.place().anchorY, -240);
            CHECK(b.host.pictures.at(a.texture()->id).pixels == decodeCz(cz0(16, 8, 32, 0)).pixels);
            CHECK_EQ(store.bytes(), uint64_t(0x10000));  // the least that one counts

            // Two that show the same picture share it, but not the number the state cache goes by.
            CHECK(store.openNow(c, kFirstPicture));
            CHECK_EQ(c.texture()->id, a.texture()->id);
            CHECK(c.texture()->use != a.texture()->use);
            CHECK_EQ(b.host.made, 1);
            const uint32_t id = a.texture()->id;
            a.close();
            c.close();
            CHECK_EQ(store.unused(), size_t(1));
            CHECK(store.openNow(a, kFirstPicture));  // it was still there
            CHECK_EQ(a.texture()->id, id);

            // A palette of its own.
            CHECK(store.openNow(c, kFirstPicture + 1));
            CHECK_EQ(c.texture()->format, kFormatIndexed);
            CHECK(c.texture()->palette != 0);
            CHECK_EQ(b.host.pictures.at(c.texture()->palette).pixels.size(), size_t(1024));

            // A row of pictures.
            TextureRef row, copy;
            CHECK(store.openNow(row, kFirstPicture + 2, 4));
            CHECK_EQ(row.count(), 4);
            CHECK(!store.show(row, 4));
            CHECK(store.show(row, 3));
            CHECK_EQ(row.picture(), kFirstPicture + 2);
            CHECK_EQ(row.shown(), kFirstPicture + 5);
            CHECK(b.host.pictures.at(row.texture()->id).pixels == decodeCz(cz0(16, 8, 8, 5)).pixels);
            store.copy(copy, row);
            CHECK_EQ(copy.count(), 4);
            if (withLoader) CHECK(b.host.pictures.at(copy.texture()->id).pixels == decodeCz(cz0(16, 8, 32, 2)).pixels);  // the first again
            row = std::move(copy);
            CHECK(!copy && row);

            // Nothing to show, and nothing to wait for.
            CHECK(store.openNow(copy, kDamaged) && !copy);
            CHECK(store.openNow(copy, kNoPicture) && !copy);
            CHECK(!b.host.lines.empty());

            // A glyph sheet blends its numbers, and goes with its last holder.
            TextureRef glyphs, more;
            if (withLoader) {
                CHECK(!store.openGlyphs(glyphs, kSheet));
                loader->request(FileKind::Fonts, kSheet);
                loader->frame();
            }
            CHECK(store.openGlyphs(glyphs, kSheet));
            CHECK(store.openGlyphs(more, kSheet));
            CHECK_EQ(glyphs.texture()->format, kFormatAlpha);
            CHECK_EQ(glyphs.texture()->id, more.texture()->id);
            CHECK(!glyphs.place().hasAnchor);
            const uint32_t sheet = glyphs.texture()->id;
            glyphs.close();
            CHECK(b.host.pictures.count(sheet) == 1);
            // In an open pass nothing is destroyed: it may have been drawn.
            b.canvas.beginPass(nullptr);
            more.close();
            CHECK(b.host.pictures.count(sheet) == 1);
            store.endFrame();
            CHECK(b.host.pictures.count(sheet) == 1);
            b.canvas.endPass();
            store.endFrame();
            CHECK(b.host.pictures.count(sheet) == 0);

            // One made here, and written into.
            TextureRef own;
            store.create(own, 4, 2, kFormatColor, nullptr);
            CHECK(own && own.picture() == 0);
            const Bytes red(4 * 2, 0x55);
            store.write(own, 1, 1, 2, 1, red.data(), 8);
            CHECK_EQ(b.host.pictures.at(own.texture()->id).pixels[4 * 4 + 4], 0x55);
            CHECK_EQ(b.host.pictures.at(own.texture()->id).pixels[4 * 4 + 3], 0);
            CHECK(throws([&] { store.write(own, 3, 1, 2, 1, red.data(), 8); }));
            CHECK(throws([&] { store.write(a, 0, 0, 1, 1, red.data(), 4); }));
            CHECK(throws([&] { store.create(copy, 0, 2, kFormatColor, nullptr); }));
            store.copy(copy, own);
            CHECK(!copy);
            CHECK(store.createFromFile(copy, cz0(8, 8, 8, 1)));
            CHECK_EQ(copy.texture()->format, kFormatIndexed);
            CHECK(!store.createFromFile(copy, Bytes{1, 2, 3}) && !copy);

            // The room: what nobody holds goes, the one used longest ago first; what is held never does.
            store.dropUnused();
            store.setLimit(6 * 0x10000);
            TextureRef t;
            for (int i = 10; i < 22; ++i) CHECK(store.openNow(t, kFirstPicture + i));
            CHECK(store.bytes() < store.limit() + 0x10000);
            CHECK(store.hasPicture(kFirstPicture + 21));
            CHECK(!store.hasPicture(kFirstPicture + 10));
            CHECK(store.hasPicture(kFirstPicture) && store.hasPicture(kFirstPicture + 1));

            // One somebody has just been told of stays for this frame and the next: its file has been given back.
            CHECK(store.hasPicture(kFirstPicture + 20));
            for (int i = 10; i < 20; ++i) CHECK(store.openNow(t, kFirstPicture + i));
            store.endFrame();
            CHECK(store.openNow(t, kFirstPicture + 22) && store.hasPicture(kFirstPicture + 20));
            for (int i = 0; i < 3; ++i) store.endFrame();
            for (int i = 10; i < 20; ++i) CHECK(store.openNow(t, kFirstPicture + i));
            CHECK(!store.hasPicture(kFirstPicture + 20));
            CHECK(store.openNow(t, kFirstPicture + 21));

            // A save's picture that was written anew.
            const uint32_t old = t.texture()->id;
            store.forget(kFirstPicture + 21);
            CHECK(!store.hasPicture(kFirstPicture + 21) && b.host.pictures.count(old) == 1);
            TextureRef anew;
            CHECK(store.openNow(anew, kFirstPicture + 21));
            CHECK(anew.texture()->id != old);
            t.close();
            store.endFrame();
            CHECK(b.host.pictures.count(old) == 0);

            // The device lost everything: the same numbers mean the same pictures afterwards.
            const uint32_t first = a.texture()->id, made = own.texture()->id;
            b.host.lose();
            store.restore();
            CHECK(b.host.pictures.at(first).pixels == decodeCz(cz0(16, 8, 32, 0)).pixels);
            CHECK_EQ(b.host.pictures.at(made).pixels[4 * 4 + 4], 0x55);
            CHECK_EQ(store.losses(), uint64_t(1));

            // Tone curve 3 is made by a formula: (int)(sqrt(i) * 255 / sqrt(255)).
            store.loadToneCurves();
            CHECK(store.toneCurve(1) == nullptr && store.toneCurve(3) != nullptr && store.toneCurve(300) == nullptr);
            CHECK_EQ(store.toneCurveBytes(3)[0], 0);
            CHECK_EQ(store.toneCurveBytes(3)[64], 127);
            CHECK_EQ(store.toneCurveBytes(3)[256 + 255], 255);

            store.addSolids(b.canvas);
            a.close();
            b.services.textures = nullptr;
            // The rest is let go in whatever order: a ref may outlive the store.
            if (withLoader) b.services.loader = nullptr;
            copy = std::move(c);
        }
        CHECK_EQ(b.host.wrong, 0);
        CHECK_EQ(b.host.pictures.size(), size_t(0));
        CHECK_EQ(b.host.targets.size(), size_t(0));
    }
    // One that outlives the store does nothing any more.
    Bench b;
    TextureRef last;
    {
        TextureStore store(b.services, {}, {}, false);
        CHECK(store.openNow(last, kFirstPicture));
    }
    last.close();
    CHECK_EQ(b.host.wrong, 0);
    CHECK_EQ(b.host.pictures.size(), size_t(0));

    // A promised glyph sheet: its number and size are there at once, its pixels when a pass uses it or when it was expected.
    for (const bool threads : {false, true}) {
        for (const bool expected : {false, true}) {
            Bench p;
            TextureStore store(p.services, {}, {}, threads);
            TextureRef glyphs, more;
            CHECK(!store.promiseGlyphs(glyphs, kSheet) && !glyphs);  // a host that doesn't prepare
            p.host.prepares = &store;
            CHECK(!store.promiseGlyphs(glyphs, 9999));
            CHECK(store.promiseGlyphs(glyphs, kSheet));
            CHECK_EQ(glyphs.width(), 16);
            CHECK_EQ(glyphs.height(), 16);
            CHECK_EQ(glyphs.texture()->format, kFormatAlpha);
            CHECK(glyphs.texture()->palette != 0);
            CHECK(store.openGlyphs(more, kSheet) && more.texture()->id == glyphs.texture()->id);
            CHECK_EQ(store.bytes(), uint64_t(0x10000));
            CHECK_EQ(p.host.made, 0);
            const uint32_t id = glyphs.texture()->id;
            const auto right = [&] { return p.host.pictures.count(id) == 1 && p.host.pictures.at(id).pixels == decodeCz(cz0(16, 16, 8, 1, false)).pixels; };
            const auto draw = [&] {
                p.canvas.beginPass(nullptr);
                p.canvas.glyph(glyphs.texture(), kModeNormal, {~0u, ~0u, ~0u, ~0u}, 0, 0, 16, 16, 0, 0, 16, 16);
                p.canvas.endPass();
                p.host.run(p.canvas.takePasses());
            };
            if (expected) store.expectGlyphs(kSheet), store.expectGlyphs(kSheet);
            for (int i = 0; expected && threads && i < 5000 && p.host.made == 0; ++i) {
                store.endFrame();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            CHECK_EQ(p.host.made, expected && threads ? 2 : 0);  // with its palette
            draw();
            CHECK(right());
            CHECK_EQ(p.host.made, 2);
            draw();
            CHECK_EQ(p.host.made, 2);
            // The device's pictures are lost, and those that had been made come back.
            p.host.lose();
            store.restore();
            draw();
            CHECK(right());
            glyphs.close(), more.close();
            store.endFrame();
            CHECK(p.host.pictures.empty());
            // One that nobody has drawn goes without a trace.
            CHECK(store.promiseGlyphs(glyphs, kSheet));
            store.expectGlyphs(kSheet);
            glyphs.close();
            store.endFrame();
            CHECK_EQ(store.bytes(), uint64_t(0));
            CHECK_EQ(p.host.wrong, 0);
            p.host.prepares = nullptr;
        }
    }

    CHECK_EQ(textureRulesFor(LucaGame::Cartagra).solidRed, 0xff0000aau);
    CHECK_EQ(textureRulesFor(LucaGame::Kanon).solidRed, 0xff0000ffu);
}

// ---- movies ---------------------------------------------------------------------------------------------------------

void packetTests() {
    const auto open = [](Bytes data) {
        // Not at the start of the file.
        Bytes file(33, 0x5a);
        const size_t size = data.size();
        append(file, data);
        file.push_back(1);
        return WebmPackets(std::make_shared<MemoryFile>(std::move(file)), 33, size);
    };
    WebmPackets p = open(webm({1, 2, 3, 4, 5}, {.width = 640, .height = 360, .codec = "V_VP8", .rate = 23.976, .duration = 41708333}));
    CHECK(p.codec() == VideoCodec::Vp8);
    CHECK_EQ(p.width(), 640);
    CHECK_EQ(p.height(), 360);
    CHECK_EQ(p.frameRate(), 23.976);
    CHECK_EQ(p.defaultDuration(), uint64_t(41708333));
    for (int round = 0; round < 2; ++round) {
        Bytes packet;
        for (int i = 1; i <= 5; ++i) CHECK(p.next(packet) && packet == Bytes{static_cast<uint8_t>(i)});
        CHECK(!p.next(packet));
        CHECK(!p.next(packet));
        p.rewind();
    }

    // Several packets in one block: sizes written out one after another (Xiph), and all of one size.
    Bytes file = webm({});
    file = Bytes();
    {
        Bytes entry = element(0xd7, {1});
        append(entry, element(0x83, {1}));
        append(entry, element(0x86, {'V', '_', 'V', 'P', '9'}));
        Bytes size = element(0xb0, {8});
        append(size, element(0xba, {4}));
        append(entry, element(0xe0, size));
        Bytes segment = element(0x1654ae6b, element(0xae, entry));
        Bytes cluster = element(0xa3, {0x81, 0, 0, 0x02, 2, 1, 2, 7, 8, 8, 9, 9, 9});
        append(cluster, element(0xa0, element(0xa1, {0x81, 0, 0, 0x04, 1, 5, 5, 6, 6})));
        append(segment, element(0x1f43b675, cluster));
        file = element(0x1a45dfa3, {});
        append(file, element(0x18538067, segment));
    }
    WebmPackets laced = open(file);
    std::vector<Bytes> got;
    Bytes packet;
    while (laced.next(packet)) got.push_back(packet);
    CHECK_EQ(got, (std::vector<Bytes>{{7}, {8, 8}, {9, 9, 9}, {5, 5}, {6, 6}}));
    CHECK_EQ(laced.frameRate(), 0.0);

    CHECK(throws([&] { open(Bytes(100, 0)); }));
    CHECK(throws([&] { open(webm({1}, {.codec = "V_AV1"})); }));
    CHECK(throws([&] { open({}); }));
    // Cut off anywhere it still ends.
    const Bytes good = webm({1, 2, 3});
    for (size_t n = 0; n < good.size(); ++n) {
        try {
            WebmPackets cut = open(Bytes(good.begin(), good.begin() + static_cast<ptrdiff_t>(n)));
            int count = 0;
            while (cut.next(packet) && count < 100) ++count;
            CHECK(count <= 3);
        } catch (const std::exception&) {
        }
    }
}

void movieTests() {
    CHECK(movieRateRuleFor(LucaGame::Kanon) == MovieRateRule::Thirty);
    CHECK(movieRateRuleFor(LucaGame::Air) == MovieRateRule::FrameDuration);

    for (const bool threads : {false, true}) {
        Bench b;
        {
            TextureStore store(b.services, {}, greyDecoders(), threads);
            b.services.textures = &store;
            MovingPictures& movies = store.movies();
            const auto frame = [&](double ms) {
                b.run();
                store.endFrame();
                b.time.now += ms;
                b.clock.step();
            };
            // A thread that is late would make a picture late.
            const auto settle = [&] { movies.waitForPictures(); };

            // The picture that is not shown yet is the first one at once, whatever the time.
            TextureRef a;
            CHECK(store.openNow(a, kLoop));
            CHECK(a.moving());
            CHECK_EQ(a.movieBlend(), 1);
            CHECK_EQ(a.width(), 8);
            CHECK_EQ(a.place().shownWidth, 16);
            CHECK_EQ(a.place().canvasWidth, 8);
            CHECK_EQ(a.place().anchorX, 5);
            CHECK(!a.place().hasAnchor);
            CHECK_EQ(movies.shownPictures(0), int64_t(1));
            CHECK_EQ(movies.state(0), 1);
            // 30 pictures a second at 60 frames: a new one every second frame, and round and round.
            for (int i = 0; i < 12; ++i) {
                settle();
                CHECK(store.update(a));
                frame(1000.0 / 60);
            }
            CHECK_EQ(movies.state(0), 2);
            CHECK_EQ(movies.shownPictures(0), int64_t(6));
            CHECK_EQ(b.host.shown[0], 10);
            CHECK_EQ(b.host.shown[1], 20);
            CHECK_EQ(b.host.shown[3], 10);

            // Not shown by anything: it stands still, and goes on where it was.
            a.setInUse(false);
            frame(1000.0 / 60);
            for (int i = 0; i < 30; ++i) frame(1000.0 / 60);
            a.setInUse(true);
            const int64_t before = movies.shownPictures(0);
            settle();
            CHECK(store.update(a));
            CHECK(movies.shownPictures(0) <= before + 1);

            // Held while a page stands over it: nobody says that it isn't shown, but it goes on from where it was, too, a new
            // picture every second frame and not one in every frame until it has caught up.
            const auto shownIn = [&](int frames) {
                const int64_t from = movies.shownPictures(0);
                for (int i = 0; i < frames; ++i) {
                    settle();
                    CHECK(store.update(a));
                    frame(1000.0 / 60);
                }
                return movies.shownPictures(0) - from;
            };
            shownIn(4);
            for (int i = 0; i < 30; ++i) {
                a.holdMovie();
                frame(1000.0 / 60);
            }
            const int64_t held = shownIn(8);
            CHECK(held >= 3 && held <= 5);

            // Another place that shows it joins; a third movie finds no player.
            TextureRef c, d, e;
            CHECK(store.openNow(c, kLoop));
            CHECK_EQ(c.texture()->id, a.texture()->id);
            CHECK(store.openNow(d, kOnce));
            CHECK(!store.openNow(e, kKeeps));
            CHECK(!e);

            // One that ends: 2 pictures of 33.3 ms. While a looping one plays its player is not given up (Kanon.exe
            // 0x14005e790), so its last picture is still there; it goes when a new movie asks.
            for (int i = 0; i < 6; ++i) {
                settle();
                CHECK(store.update(d));
                frame(1000.0 / 60);
            }
            CHECK_EQ(movies.state(1), -2);
            CHECK(d && b.host.pictures.count(d.texture()->id) == 1);
            CHECK(store.openNow(e, kKeeps));
            CHECK(!store.update(d) && !d);
            CHECK_EQ(e.movieBlend(), 2);
            for (int i = 0; i < 10; ++i) {
                settle();
                CHECK(store.update(e));
                frame(1000.0 / 60);
            }
            CHECK_EQ(movies.state(1), -1);  // over, but its last picture stays
            CHECK(e && b.host.shown.back() != 0);

            // Lost pictures come back with what they showed.
            b.host.lose();
            store.restore();
            b.run();
            CHECK(b.host.pictures.count(a.texture()->id) == 1 && b.host.targets.size() == 2);

            // Without a looping one the players are given up in two steps.
            a.close();
            c.close();
            CHECK_EQ(movies.state(0), -2);
            e.close();
            frame(1000.0 / 60);
            CHECK_EQ(movies.state(0), -4);
            frame(1000.0 / 60);
            CHECK_EQ(movies.state(0), 0);
            CHECK_EQ(movies.state(1), 0);
            CHECK(b.host.targets.empty());

            // The smaller movie, chosen while the big one plays: it begins again and fills a part of the render.
            Options options;
            b.services.options = &options;
            CHECK(store.openNow(a, kTwoSizes));
            CHECK(store.openNow(c, kTwoSizesAlpha));
            const auto lastQuad = [&](const TextureRef& ref) {
                std::array<float, 4> q{};  // the right and lower end, on the render and in the movie
                for (const DrawPass& p : b.host.passes) {
                    if (p.target != ref.texture()->render->id || p.commands.empty()) continue;
                    TextureVertex v;
                    std::memcpy(&v, p.vertices.data() + p.commands.back().offset + 3 * sizeof v, sizeof v);
                    q = {v.x, v.y, v.u, v.v};
                }
                return q;
            };
            frame(1000.0 / 60);
            CHECK_EQ(b.host.shown.back(), 10);
            CHECK(a.texture()->scaleX == 1.0f && a.texture()->scaleY == 1.0f);
            CHECK_EQ(lastQuad(a), (std::array{8.0f, 4.0f, 1.0f, 4.0f / 5}));
            CHECK_EQ(lastQuad(c), (std::array{4.0f, 4.0f, 0.5f, 4.0f / 5}));
            options.lowResolutionMovies = 1;
            settle();
            CHECK(store.update(a));
            CHECK(store.update(c));
            frame(1000.0 / 60);
            CHECK_EQ(b.host.shown.back(), 110);
            CHECK(a.texture()->scaleX == 0.75f && a.texture()->scaleY == 0.5f);
            CHECK(c.texture()->scaleX == 0.5f && c.texture()->scaleY == 0.5f);
            CHECK_EQ(lastQuad(a), (std::array{6.0f, 2.0f, 1.0f, 2.0f / 3}));
            CHECK_EQ(lastQuad(c), (std::array{2.0f, 2.0f, 0.5f, 2.0f / 3}));
            CHECK_EQ(a.width(), 8);
            // Two frames later the second picture, as from the start.
            for (int i = 0; i < 3; ++i) {
                settle();
                CHECK(store.update(a));
                frame(1000.0 / 60);
            }
            CHECK_EQ(movies.shownPictures(0), int64_t(2));
            CHECK_EQ(b.host.shown[b.host.shown.size() - 2], 120);  // and the third is ready
            a.close(), c.close();
            options.lowResolutionMovies = 0;
            for (int i = 0; i < 3; ++i) frame(1000.0 / 60);
            CHECK_EQ(movies.state(0) + movies.state(1), 0);

            // With nothing that loops a movie that ends goes by itself.
            CHECK(store.openNow(d, kOnce));
            int steps = 0;
            while (d && steps < 20) {
                settle();
                store.update(d);
                frame(1000.0 / 60);
                ++steps;
            }
            CHECK(!d && steps >= 4 && steps <= 8);

            // Closed in the frame it was opened in: gone at once.
            CHECK(store.openNow(a, kOnce));
            a.close();
            CHECK_EQ(movies.state(0), 0);
            CHECK(store.openNow(a, kLoop));
        }
        CHECK_EQ(b.host.wrong, 0);
        CHECK_EQ(b.host.pictures.size(), size_t(0));
        CHECK_EQ(b.host.targets.size(), size_t(0));
        CHECK(b.host.lines.empty());
    }

    // Packets that can't be read or show nothing are passed over; a movie without a single picture is not waited for.
    Bench b;
    MovingPictures movies(b.services, [n = 0u]() mutable { return ++n; }, greyDecoders(), false);
    const auto movie = [](const std::vector<uint8_t>& packets, bool loop) {
        MovingPictures::Movie m;
        m.picture = 1;
        const Bytes file = movieFile(webm(packets), loop, false);
        m.header = readBgMovie(ByteSpan(file));
        m.file = std::make_shared<MemoryFile>(file);
        return m;
    };
    MovieUser user;
    CHECK(movies.open(user, movie({0xee, 0xdd, 5, 6}, true)));
    CHECK_EQ(b.host.shown.back(), 5);
    CHECK_EQ(b.host.lines.size(), size_t(1));
    movies.close(user);
    CHECK(movies.open(user, movie({0xee, 0xdd}, true)));
    CHECK_EQ(movies.shownPictures(0), int64_t(0));
    movies.close(user);
}

// ---- what was drawn ---------------------------------------------------------------------------------------------------

struct Quad {
    uint32_t target = 0, texture = 0, mask = 0;
    uint16_t pair = 0;
    float x = 0, y = 0, w = 0, h = 0, u = 0, v = 0, uw = 0, vh = 0, maskU = 0, maskV = 0, maskUw = 0, maskVh = 0;
    uint32_t color = 0;
    int alpha() const { return static_cast<int>(color >> 24); }
};

template <typename V>
V vertexAt(const DrawPass& pass, uint32_t at) {
    V v;
    std::memcpy(&v, pass.vertices.data() + at, sizeof v);
    return v;
}

template <typename V>
Quad quadOf(const DrawPass& pass, uint32_t at, uint32_t last) {
    const V a = vertexAt<V>(pass, at), d = vertexAt<V>(pass, at + last * static_cast<uint32_t>(sizeof(V)));
    Quad q;
    q.x = a.x, q.y = a.y, q.w = d.x - a.x, q.h = d.y - a.y;
    if (last == 1) {  // a line runs through the middles of its pixels
        if (q.h == 0.0f) q.y -= 0.5f, q.h = 1.0f;
        else q.x -= 0.5f, q.w = 1.0f;
    }
    q.color = a.color;
    if constexpr (requires { a.u; }) q.u = a.u, q.v = a.v, q.uw = d.u - a.u, q.vh = d.v - a.v;
    if constexpr (requires { a.maskU; }) q.maskU = a.maskU, q.maskV = a.maskV, q.maskUw = d.maskU - a.maskU, q.maskVh = d.maskV - a.maskV;
    return q;
}

// One that is not there is one of no size.
struct Quads : std::vector<Quad> {
    const Quad& operator[](size_t i) const {
        static const Quad kNone;
        return i < size() ? at(i) : kNone;
    }
};

// Every rectangle and every line of the passes, in order.
Quads quads(const std::vector<DrawPass>& passes) {
    Quads out;
    for (const DrawPass& pass : passes) {
        for (const DrawCommand& c : pass.commands) {
            if (c.kind != DrawCommand::Kind::Draw || (c.topology != Topology::Quads && c.topology != Topology::Lines)) continue;
            const uint32_t corners = c.topology == Topology::Quads ? 4 : 2;
            const VertexProgram program = shaderPair(c.pair).vertex;
            const uint32_t stride = static_cast<uint32_t>(vertexStride(program));
            for (uint32_t i = 0; i < std::max(c.count, 1u); ++i) {
                const uint32_t at = c.offset + corners * i * stride;
                Quad q;
                switch (program) {
                case VertexProgram::Fill: q = quadOf<FillVertex>(pass, at, corners - 1); break;
                case VertexProgram::Texture: q = quadOf<TextureVertex>(pass, at, corners - 1); break;
                case VertexProgram::ColorLevel: q = quadOf<LevelVertex>(pass, at, corners - 1); break;
                case VertexProgram::Sepia: q = quadOf<SepiaVertex>(pass, at, corners - 1); break;
                case VertexProgram::AlphaMask: q = quadOf<AlphaMaskVertex>(pass, at, corners - 1); break;
                case VertexProgram::Mask: q = quadOf<MaskVertex>(pass, at, corners - 1); break;
                }
                q.target = pass.target, q.texture = c.texture[0], q.mask = c.texture[1], q.pair = c.pair;
                out.push_back(q);
            }
        }
    }
    return out;
}

bool near(float a, float b, float by = 1e-3f) { return std::fabs(a - b) <= by; }
bool at(const Quad& q, float x, float y, float w, float h) { return near(q.x, x) && near(q.y, y) && near(q.w, w) && near(q.h, h); }

struct Stage : Bench {
    TextureStore store;
    PictureEffects effects;
    explicit Stage(LucaGame game = LucaGame::Kanon, int width = 1280, int height = 720)
        : Bench(width, height), store(services, {}, {}, false), effects(services, effectRulesFor(game)) {
        services.game = game;
        services.textures = &store;
    }
    // Draws in a pass of the back buffer and gives what came of it.
    Quads draw(const std::function<void()>& f) {
        run();
        canvas.beginPass(nullptr);
        f();
        canvas.endPass();
        std::vector<DrawPass> passes = canvas.takePasses();
        host.run(passes);
        return quads(passes);
    }
};

// A picture for the effects, of its own size, at x, y.
EffectPicture picture(const Texture& t, float x = 0.0f, float y = 0.0f) {
    EffectPicture p;
    p.params.texture = &t;
    p.x = p.firstX = p.movesX = p.stillX = x;
    p.y = p.firstY = p.movesY = p.stillY = y;
    p.width = p.sourceWidth = t.width, p.height = p.sourceHeight = t.height;
    p.canvasWidth = t.width, p.canvasHeight = t.height;
    return p;
}

// ---- renders --------------------------------------------------------------------------------------------------------

void renderPictureTests() {
    Stage s;
    {
        RenderPicture r(s.services, 200, 100);
        CHECK_EQ(r.width(), 200);
        CHECK(!r.filled());
        CHECK(s.host.targets.empty());  // nothing before it is wanted
        CHECK(s.draw([&] { r.draw(); }).empty());
        r.begin();
        s.canvas.fillRect(0, 0, 10, 10, 0xffffffff, kModeNormal);
        r.end();
        CHECK(r.filled());
        CHECK(r.stamp() != 0);
        CHECK_EQ(s.host.targets.size(), size_t(1));
        r.setPosition(30.0f, 40.0f);
        Quads q = s.draw([&] { r.draw(128); });
        CHECK(q.size() == 1 && at(q[0], 30, 40, 200, 100) && near(q[0].u, 0) && near(q[0].uw, 1) && q[0].alpha() == 128);
        CHECK_EQ(q[0].texture, r.texture()->id);

        // Part of it; a negative corner keeps the one there is, without its fraction.
        r.setPart(5.0f, 6.0f, 50.5f, 25.0f, 100.0f, 50.0f);
        q = s.draw([&] { r.drawPlain(); });
        CHECK(q.size() == 1 && at(q[0], 5, 6, 100, 50) && near(q[0].u, 50.5f / 200) && near(q[0].v, 0.25f) && near(q[0].uw, 0.5f));
        r.setSource(-1.0f, -1.0f, 20.0f, 20.0f);
        CHECK(r.sourceX == 50.0f && r.sourceY == 25.0f && r.shownWidth == 20.0f);

        // Larger about its middle: (30 - 130) * 1.5 + 130 = -20.
        r.begin();
        r.end();
        r.setPosition(30.0f, 40.0f);
        r.setScale(1.5f, 100.0f, 50.0f);
        q = s.draw([&] { r.draw(); });
        CHECK(q.size() == 1 && at(q[0], -20, 15, 300, 150));
        r.setScale(1.0f, 0.0f, 0.0f);
        // Turned by 60 degrees about its left edge: half as wide, with perspective.
        r.setTurn(60.0f, 0.0f);
        q = s.draw([&] { r.draw(); });
        CHECK(q.size() == 1 && at(q[0], 30, 40, 100, 100) && shaderPair(q[0].pair).is3D);
        r.setTurn(0.0f, 0.0f);

        // Below the screen's edge nothing is drawn.
        r.setPosition(0.0f, 720.0f);
        CHECK(s.draw([&] { r.draw(); }).empty());

        r.resize(64, 64);
        CHECK(!r.filled());
        r.begin(), r.end();
        CHECK(r.filled());
        s.run();
        s.host.lose();
        s.store.restore();
        CHECK(!r.filled());
        r.begin(), r.end();
        CHECK(r.filled());
        CHECK(throws([&] { r.resize(40000, 1); }));
    }
    s.run();
    s.store.endFrame();
    CHECK(s.host.targets.empty());
    CHECK_EQ(s.host.wrong, 0);

    // One that outlives the store.
    auto b = std::make_unique<Bench>();
    auto store = std::make_unique<TextureStore>(b->services, TextureRules{}, VideoDecoderMaker{}, false);
    b->services.textures = store.get();
    RenderPicture last(b->services);
    CHECK_EQ(last.width(), 1280);
    last.begin(), last.end();
    b->run();
    store.reset();
}

// ---- masks ----------------------------------------------------------------------------------------------------------

void maskTests() {
    const std::array<uint32_t, 4> white{0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff};
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria, LucaGame::Cartagra}) {
        Stage s(game);
        TextureRef faceRef, maskRef, bigRef;
        s.store.create(faceRef, 600, 700, kFormatColor, nullptr);
        s.store.create(maskRef, 256, 720, kFormatIndexed, nullptr);
        const Texture face = *faceRef.texture(), mask = *maskRef.texture();
        const EffectPicture m = picture(mask);

        // A face at 100, 50 under the window's mask: merged, then one rectangle from 0, 0 to where both end, every point of
        // the render at its own place.
        const EffectPicture p = picture(face, 100, 50);
        MergedPicture merged;
        PictureEffects::MergeDraw how;
        s.run();
        CHECK(s.effects.mergeForMask(merged, p, m, MaskKind::Below, [&](const PictureEffects::MergeDraw& d) {
            how = d;
            return std::array<float, 2>{100.0f - d.left, 50.0f - d.top};
        }));
        CHECK(how.moved && how.left == 0.0f);
        CHECK_EQ(how.shakesOff, game == LucaGame::Lunaria);
        Quads q = s.draw([&] { s.effects.drawMasked(p, white, m, MaskKind::Below, merged); });
        CHECK_EQ(q.size(), size_t(1));
        if (q.size() == 1) {
            CHECK(at(q[0], 0, 0, 256, 720));
            CHECK(near(q[0].uw, 256.0f / 1280) && near(q[0].vh, 1.0f) && near(q[0].maskUw, 1.0f) && near(q[0].maskVh, 1.0f));
            CHECK_EQ(q[0].texture, merged.render->texture()->id);
            CHECK_EQ(q[0].mask, mask.id);
        }

        // Not merged (no render was free): it stands at its place and the mask is taken from there.
        q = s.draw([&] { s.effects.drawMasked(p, white, m, MaskKind::Below, {}); });
        CHECK(q.size() == 1 && at(q[0], 100, 50, 256, 700) && near(q[0].maskU, 100.0f / 256) && near(q[0].maskV, 50.0f / 720));

        // Only pictures with colours are taken by their red.
        CHECK(shaderPair(q[0].pair).pixel == PixelProgram::AlphaMask);
        q = s.draw([&] { s.effects.drawMasked(p, white, picture(face), MaskKind::Below, {}); });
        CHECK(q.size() == 1 && shaderPair(q[0].pair).pixel == PixelProgram::AlphaMask2);
        EffectPicture none = m;
        none.params.texture = nullptr;
        CHECK(s.draw([&] { s.effects.drawMasked(p, white, none, MaskKind::Below, {}); }).empty());

        // A mask larger than the screen: only CARTAGRA.exe treats it as one.
        s.store.create(bigRef, 1600, 900, kFormatColor, nullptr);
        s.run();
        CHECK(s.effects.mergeForMask(merged, p, picture(*bigRef.texture(), -100, -80), MaskKind::Item, [&](const PictureEffects::MergeDraw& d) {
            how = d;
            return std::array<float, 2>{d.moved ? 200.0f : 100.0f, d.moved ? 130.0f : 50.0f};
        }));
        CHECK_EQ(how.moved, game != LucaGame::Cartagra);
        CHECK_EQ(how.shakesOff, game != LucaGame::Kanon);
        CHECK_EQ(merged.x, 100);
        CHECK_EQ(merged.y, 50);
        if (game == LucaGame::Cartagra) {
            // x: the whole render, the mask from 100 on. y: h = 700 + 50, minus where it began was cut before (Y0 is 0 now); the mask's
            // source height counts as the render's, 900 is not less.
            q = s.draw([&] { s.effects.drawMasked(p, white, picture(*bigRef.texture(), -100, -80), MaskKind::Item, merged); });
            CHECK(q.size() == 1 && at(q[0], 0, 0, 1280, 750) && near(q[0].maskU, 100.0f / 1600) && near(q[0].maskV, 80.0f / 900) &&
                  near(q[0].maskUw, 0.8f));
        }
        // Kind 3 is never merged, and there are ten renders for a frame.
        CHECK(!s.effects.mergeForMask(merged, p, m, MaskKind::Fixed, [](const auto&) { return std::array<float, 2>{}; }));
        int more = 0;
        while (s.effects.nextRender()) ++more;
        CHECK_EQ(more, 8);
        s.effects.endFrame();
        CHECK(s.effects.nextRender() != nullptr);

        // Extra parts: the piece on the screen.
        PictureEffects::PartsPlace place = s.effects.partsPlace(picture(face, -50.5f, 100), 0.5f, 0.5f);
        CHECK(place.x == 0 && place.y == 100 && place.width == 550 && place.height == 620);
        CHECK_EQ(place.scaleLater, game != LucaGame::Cartagra);
        CHECK(!s.effects.partsPlace(picture(face), 1.0f, 0.5f).scaleLater);
        RenderPicture* parts = s.effects.mergeParts(place, [](const auto&) {}, {});
        CHECK(parts && parts->y == 100.0f && parts->sourceY == 100.0f && parts->shownWidth == 550.0f);
        parts = s.effects.mergeParts(place, [](const auto&) {}, [] { return true; });
        CHECK(parts && parts->y == 0.0f && parts->shownWidth == 1280.0f);

        // The window's mask: open, then 60 columns that close.
        s.run();
        s.host.passes.clear();
        RenderPicture faces(s.services, 1, 1);
        s.effects.drawFaceMask(faces, 1920, 1080);
        CHECK_EQ(faces.width(), 384);
        s.run();
        q = quads(s.host.passes);
        CHECK_EQ(q.size(), size_t(62));
        if (q.size() == 62) {
            const float open = game == LucaGame::Lunaria ? 300.0f : 180.0f;
            CHECK(at(q[1], 0, 0, open, 1080) && q[1].color == 0xffffffff);
            CHECK(at(q[2], open, 0, 1, 1080));
            // K: 255, 255 - 144/576*128 = 223, 127 ; then 127 - (1 - 31*31/1024)*127 = 119.  C: 255 (sine 1), 217, 127 ; 120.
            const auto grey = [&](size_t i) { return static_cast<int>(q[2 + i].color & 0xff); };
            const bool sine = game == LucaGame::Cartagra;
            CHECK_EQ(grey(0), 255);
            CHECK_EQ(grey(12), sine ? 217 : 223);
            CHECK_EQ(grey(24), 127);
            CHECK_EQ(grey(25), sine ? 120 : 119);
            CHECK_EQ(q[2].color & 0xffffff, 0xffffffu);
        }
        CHECK_EQ(s.host.wrong, 0);
    }

    // Kanon.exe, a scaled picture under a mask as large as the screen: the whole mask. AIR.exe the same with a shake on top.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Air}) {
        Stage s(game);
        TextureRef a, b;
        s.store.create(a, 1280, 720, kFormatColor, nullptr);
        s.store.create(b, 1280, 720, kFormatColor, nullptr);
        EffectPicture p = picture(*a.texture());
        p.scaleX = p.scaleY = 0.5f;
        p.shakeX = {3.0f, 4.0f};
        p.shakeY = {5.0f, 0.0f};
        p.inLayer = true;
        p.layerShakeX = 100.0f;
        const Quads q = s.draw([&] { s.effects.drawMasked(p, white, picture(*b.texture()), MaskKind::Item, {}); });
        // AIR.exe adds the layer's sideways shake once for each direction.
        if (game == LucaGame::Kanon) CHECK(q.size() == 1 && at(q[0], 0, 0, 1280, 720));
        else CHECK(q.size() == 1 && at(q[0], 207, 5, 1280, 720));
    }
}

// A merged picture is taken again while everything the exes compare is as it was.
void mergeAgainTests() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra, LucaGame::Lunaria, LucaGame::Air}) {
        const bool cartagra = game == LucaGame::Cartagra;
        Stage s(game);
        TextureRef faceRef, maskRef;
        s.store.create(faceRef, 600, 700, kFormatColor, nullptr);
        s.store.create(maskRef, 256, 720, kFormatIndexed, nullptr);
        const EffectPicture p = picture(*faceRef.texture(), 100, 50), m = picture(*maskRef.texture());
        MergeOf of;
        of.picture = 11, of.mask = 12, of.tone = 3, of.language = 2, of.versions = true;
        int drawn = 0;
        MergedPicture merged;
        // Merges and says whether it was drawn for that.
        const auto draws = [&](const EffectPicture& a, const EffectPicture& under, const MergeOf& by) {
            const int before = drawn;
            CHECK(s.effects.mergeForMask(merged, a, under, MaskKind::Below, [&](const PictureEffects::MergeDraw& d) {
                ++drawn;
                return std::array<float, 2>{a.x - d.left, a.y - d.top};
            }, by));
            return drawn != before;
        };

        CHECK(draws(p, m, of));
        RenderPicture* const first = merged.render;
        s.effects.endFrame();
        CHECK(!draws(p, m, of));
        CHECK(merged.render == first && merged.x == 100 && merged.y == 50 && first->merge.again);
        // In that frame nobody else gets it, but the users that do not look.
        CHECK(s.effects.nextRender() != first);
        s.effects.endFrame();
        CHECK(!first->merge.again);
        CHECK(!draws(p, m, of));
        CHECK(s.effects.nextRender(false) == first);
        s.effects.endFrame();
        int others = 0;
        CHECK(!draws(p, m, of));
        while (s.effects.nextRender()) ++others;
        CHECK_EQ(others, 9);
        // Without a free one the picture stays unmerged, even if it could be taken again.
        CHECK(!s.effects.mergeForMask(merged, p, m, MaskKind::Below, [](const auto&) { return std::array<float, 2>{}; }, of));
        s.effects.endFrame();

        // Whatever is compared makes another one of it.
        const auto other = [&](const EffectPicture& a, const EffectPicture& under, const MergeOf& by) {
            s.effects.endFrame();
            draws(p, m, of);
            s.effects.endFrame();
            return draws(a, under, by);
        };
        CHECK(!other(p, m, of));
        EffectPicture a = p;
        a.x += 1.0f;
        CHECK(other(a, m, of));
        a = p, a.y += 0.5f;  // the place that is kept has no fraction
        CHECK(other(a, m, of));
        a = p, a.scaleX = 1.25f;
        CHECK(other(a, m, of));
        a = p, a.params.color2 ^= 0xff;
        CHECK(other(a, m, of));
        a = p, a.scaling = true;
        CHECK(other(a, m, of));
        a = p, a.sourceX = 4.0f;
        CHECK_EQ(other(a, m, of), cartagra);
        EffectPicture under = m;
        under.width -= 1.0f;
        CHECK(other(p, under, of));
        MergeOf by = of;
        by.picture = 13;
        CHECK(other(p, m, by));
        by = of, by.mask = -1;
        CHECK(other(p, m, by));
        by = of, by.tone = 4;
        CHECK(other(p, m, by));
        by = of, by.language = 1;
        CHECK(other(p, m, by));
        by = of, by.steady = false;
        CHECK(other(p, m, by));
        by = of, by.maskIsTask = true, by.maskStamp = 5;
        CHECK(other(p, m, by));
        // A picture without versions keeps the language 0, so in another language it is always drawn.
        by = of, by.versions = false;
        draws(p, m, of), s.effects.endFrame();
        for (int i = 0; i < 2; ++i) {
            CHECK(other(picture(*faceRef.texture(), 7, 7), m, by));
            s.effects.endFrame();
            CHECK(draws(picture(*faceRef.texture(), 7, 7), m, by));
        }
        // A picture without a number is never the same one.
        s.effects.endFrame();
        CHECK(draws(p, m, {}));
        s.effects.endFrame();
        CHECK(draws(p, m, {}));

        // A mask that is not at 0, 0: CARTAGRA.exe keeps the place to the mask, the others the one on the screen (exe).
        under = m, under.x = 40.0f;
        s.effects.endFrame();
        CHECK(draws(p, under, of));
        s.effects.endFrame();
        CHECK_EQ(draws(p, under, of), !cartagra);

        // It goes with the next begin, and when somebody draws into the next free one.
        s.effects.endFrame();
        draws(p, m, of);
        merged.render->begin(), merged.render->end();
        CHECK_EQ(merged.render->merge.picture, 0);
        s.effects.endFrame();
        for (int i = 0; i < 10; ++i) {
            if (RenderPicture* r = s.effects.nextRender()) r->merge = {};
        }
        s.effects.endFrame();
        CHECK(draws(p, m, of));
        s.effects.endFrame();
        s.effects.forgetNextRender();
        CHECK(draws(p, m, of));
        // Lost with the device.
        s.run();
        s.host.lose();
        s.store.restore();
        s.effects.endFrame();
        CHECK(draws(p, m, of));
        s.run();
        CHECK_EQ(s.host.wrong, 0);
    }
}

// ---- wipes ----------------------------------------------------------------------------------------------------------

void wipeTests() {
    Stage s;
    TextureRef ref;
    s.store.create(ref, 1280, 720, kFormatColor, nullptr);
    const EffectPicture p = picture(*ref.texture());
    Quads q;

    // Strips 40 wide, half the time left: ((32 + 40) * 30 / 60 + 2) * 10 = 380, 8 less for each.
    q = s.draw([&] { s.effects.columnsFromLeft(p, 30.0f, 60, false); });
    CHECK_EQ(q.size(), size_t(32));  // the 33rd is beside the screen
    CHECK(at(q[0], 0, 0, 38, 720) && at(q[1], 40, 0, 37, 720) && at(q[5], 200, 0, 34, 720) && at(q[31], 1240, 0, 13, 720));
    CHECK(near(q[5].u, 200.0f / 1280) && q[5].alpha() == 255);
    q = s.draw([&] { s.effects.columnsFromLeft(p, 30.0f, 60, true); });
    CHECK(at(q[0], 2, 0, 38, 720) && near(q[0].u, 2.0f / 1280));
    // From the right: the one beside the screen has the first turn.
    q = s.draw([&] { s.effects.columnsFromRight(p, 30.0f, 60, false); });
    CHECK(q.size() == 32 && at(q[0], 1243, 0, 37, 720));
    {
        // AIR.exe: strips of 32, 40 of them, the time for 1.8 times as many: ((72 + 32) * 30 / 60 + 2) * 10 = 540, 16 less for each.
        Stage air(LucaGame::Air);
        TextureRef r;
        air.store.create(r, 1280, 720, kFormatColor, nullptr);
        const EffectPicture a = picture(*r.texture());
        q = air.draw([&] { air.effects.columnsFromRight(a, 30.0f, 60, false); });
        CHECK(q.size() == 33 && at(q[0], 1248, 0, 32, 720) && at(q[13], 833, 0, 31, 720) && at(q[32], 255, 0, 1, 720));
    }
    // The middle: 16 strips to each side, ((16 + 40) / 2 + 2) * 10 = 300.
    q = s.draw([&] { s.effects.columnsFromMiddle(p, 30.0f, 60); });
    CHECK(at(q[0], 0, 0, 30, 720) && at(q[15], 600, 0, 18, 720));
    CHECK(q.size() == 32 && at(q[16], 1280 - 29.2f, 0, 29, 720));
    // Rows of 30: ((24 + 30) / 2 + 2) * 10 = 290.
    q = s.draw([&] { s.effects.rowsFromTop(p, 30.0f, 60, false); });
    CHECK(q.size() == 24 && at(q[0], 0, 0, 1280, 29) && at(q[1], 0, 30, 1280, 28));
    q = s.draw([&] { s.effects.rowsFromBottom(p, 30.0f, 60, false); });
    CHECK(q.size() == 24 && at(q[0], 0, 692, 1280, 28));
    EffectPicture wide = p;
    wide.steps = 100;
    q = s.draw([&] { s.effects.allColumns(wide, 15.0f, 60, true); });
    CHECK(q.size() == 13 && at(q[0], 75, 0, 25, 720));
    q = s.draw([&] { s.effects.allRows(p, 30.0f, 60, false); });
    CHECK(q.size() == 21 && at(q[1], 0, 34, 1280, 17));
    q = s.draw([&] { s.effects.allRows(p, 30.0f, 60, true); });
    CHECK(q.size() == 21 && at(q[0], 0, 680 + 17, 1280, 17));

    // Soft edges: 200 wide, (1280 + 200) * 50 / 100 - 200 = 540 solid, then alpha 255 - i * 255 / 200.
    q = s.draw([&] { s.effects.softFromLeft(p, 50.0f, 100); });
    CHECK(q.size() == 201 && at(q[0], 0, 0, 540, 720) && at(q[1], 540, 0, 1, 720));
    CHECK(q[1].alpha() == 255 && q[101].alpha() == 128 && q[200].alpha() == 2);
    q = s.draw([&] { s.effects.softFromRight(p, 50.0f, 100); });
    CHECK(q.size() == 201 && at(q[0], 740, 0, 540, 720) && at(q[1], 740, 0, 1, 720) && at(q[200], 541, 0, 1, 720));
    // At a tenth of the time nothing is solid yet: (920 * 10) / 100 - 200 = -108, 92 lines from 92 * 255 / 200 = 117 on.
    q = s.draw([&] { s.effects.softFromTop(p, 10.0f, 100); });
    CHECK(q.size() == 92 && at(q[0], 0, 0, 1280, 1) && q[0].alpha() == 117 && q[91].alpha() == 1);
    // Near the end: 920 * 95 / 100 - 200 = 674 solid, 46 lines of 200 fit; from below they keep the edge's far end:
    // (46 * 255) / 200 = 58, so 255 - 58 + 58 - i.
    q = s.draw([&] { s.effects.softFromBottom(p, 95.0f, 100); });
    CHECK(q.size() == 47 && at(q[0], 0, 46, 1280, 674) && at(q[46], 0, 1, 1280, 1) && q[1].alpha() == 255 && q[46].alpha() == 198);
    // Both halves: (360 + 200) / 2 - 200 = 80; the lower solid part is half a screen too high and cut by the screen.
    q = s.draw([&] { s.effects.softFromBothEnds(p, 50.0f, 100); });
    CHECK(q.size() == 402 && at(q[0], 0, 0, 1280, 80) && at(q[201], 0, 640, 1280, 80) && at(q[202], 0, 640, 1280, 1));
    q = s.draw([&] { s.effects.softAppear(p, 50.0f, 100); });
    CHECK(q.size() == 201 && at(q[0], 0, 0, 1280, 260) && q[200].alpha() == 2);
    {
        // The corner of the source: only CARTAGRA.exe starts there.
        for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra}) {
            Stage g(game);
            TextureRef r;
            g.store.create(r, 1000, 100, kFormatColor, nullptr);
            EffectPicture part = picture(*r.texture());
            part.sourceX = 100.0f, part.width = part.sourceWidth = 400.0f;
            q = g.draw([&] { g.effects.softFromLeft(part, 100.0f, 100); });
            CHECK(!q.empty() && near(q[0].u, game == LucaGame::Kanon ? 0.0f : 0.1f));
            q = g.draw([&] { g.effects.softFromRight(part, 50.0f, 100); });
            CHECK(!q.empty() && near(q[0].u, game == LucaGame::Kanon ? 0.3f : 0.4f));
        }
    }

    // Lines in a random order: half of them, each once, the same every time, more of them later.
    const auto lines = [&](float time) { return s.draw([&] { s.effects.randomRows(p, time, 100); }); };
    const Quads half = lines(50.0f), again = lines(50.0f), third = lines(25.0f);
    CHECK(half.size() == 360 && third.size() == 180);
    std::vector<bool> seen(720);
    bool same = again.size() == half.size(), once = true;
    for (size_t i = 0; i < half.size(); ++i) {
        same = same && half[i].y == again[i].y && (i >= third.size() || half[i].y == third[i].y);
        const size_t row = static_cast<size_t>(half[i].y);
        once = once && !seen[row] && near(half[i].v, (half[i].y + 0.5f) / 720) && at(half[i], 0, half[i].y, 1280, 1);
        seen[row] = true;
    }
    CHECK(same && once);
    q = s.draw([&] { s.effects.randomColumns(p, 100.0f, 100); });
    CHECK(q.size() == 1280 && near(q[0].h, 720));

    // Frames: reach (360 + 80) * 50 / 100 = 220: the row at the edge is as strong as can be, row 200 has 63 of 255.
    // K: 1 - 192 * 192 / 255 / 255 = 0.4330 -> 110; C: sin(63 * pi / 510) = 0.3785 -> 96.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra}) {
        Stage g(game);
        TextureRef r;
        g.store.create(r, 1280, 720, kFormatColor, nullptr);
        q = g.draw([&] { g.effects.framesFromEdge(picture(*r.texture()), 50.0f, 100); });
        CHECK_EQ(q.size(), size_t(2 * 220 + 2 * 391));  // columns: 220 - x * 720 / 1280 > 80 / 255, x up to 390
        CHECK(at(q[0], 0.5f, 0, 1280, 1) && q[0].alpha() == 255);
        CHECK(near(q[200].y, 200) && q[200].alpha() == (game == LucaGame::Kanon ? 110 : 96));
        q = g.draw([&] { g.effects.framesFromMiddle(picture(*r.texture()), 50.0f, 100); });
        CHECK(near(q[0].y, 360) && near(q[0].x, 640.5f) && near(q[0].w, 1));  // no width is a width of 1
        q = g.draw([&] { g.effects.framesFromEdge(picture(*r.texture()), 0.0f, 100); });
        CHECK(q.size() == 1 && at(q[0], 0, 0, 1280, 720));
    }

    // The diagonal: at the start the whole picture and the triangles, at the end nothing.
    CHECK(!s.draw([&] { s.effects.diagonal(p, 0.0f, 100); }).empty());
    s.run();
    s.host.passes.clear();
    s.draw([&] { s.effects.diagonal(p, 100.0f, 100); });
    CHECK(s.host.passes.back().commands.empty());

    // Nothing for a length of 0, or beside the screen.
    CHECK(s.draw([&] { s.effects.columnsFromLeft(p, 0.0f, 0, false); }).empty());
    CHECK(s.draw([&] { s.effects.softFromLeft(picture(*ref.texture(), 1280, 0), 50.0f, 100); }).empty());
    CHECK(s.draw([&] { s.effects.strip(picture(*ref.texture(), 0, 720), 255, 0, 0, 0, 0, 10, 10); }).empty());
    CHECK_EQ(s.host.wrong, 0);
}

void ruleTests() {
    Stage s;
    TextureRef ref, soft, sheet;
    s.store.create(ref, 1280, 720, kFormatColor, nullptr);
    s.store.create(soft, 1400, 720, kFormatIndexed, nullptr);
    s.store.create(sheet, 2560, 1440, kFormatIndexed, nullptr);  // 2 x 2 cells
    const EffectPicture p = picture(*ref.texture());
    EffectPicture rule = picture(*soft.texture());
    rule.sourceX = 70.0f, rule.sourceWidth = 1280.0f;

    Quads q = s.draw([&] { s.effects.ruleWipe(p, rule, 100.5f, kModeMask1); });
    CHECK(q.size() == 1 && at(q[0], 0, 0, 1280, 720) && q[0].alpha() == 155);
    CHECK(near(q[0].maskU, 0.05f) && near(q[0].maskUw, 1280.0f / 1400) && shaderPair(q[0].pair).pixel == PixelProgram::Mask1);

    // Cells, one hard step each: (255 - 100.1) * 4 / 255 = 2 + 109.6 / 255: the last, and number 2 with 255 - 109.
    const EffectPicture cells = picture(*sheet.texture());
    q = s.draw([&] { s.effects.ruleWipe(p, cells, 100.1f, kModeMask1); });
    CHECK(q.size() == 2 && q[0].alpha() == 255 && near(q[0].maskU, 0.5f) && near(q[0].maskV, 0.5f));
    CHECK(q[1].alpha() == 255 - 109 && near(q[1].maskU, 0.0f) && near(q[1].maskV, 0.5f));
    q = s.draw([&] { s.effects.ruleWipe(p, cells, 255.0f, kModeMask1); });
    CHECK(q.size() == 1 && q[0].mask == 0);

    // One soft mask of them: q = 80 * 4 / 255 = 1.2549, a = 4 / q * 80 = 255,
    // b = (335 + 1020 / 80 / 2) * (3 / q) / 255 * 155 = 495.5 : 255 - 495.5 + i * 203.2 -> only cells 2 (165) and 3 (255).
    CHECK(s.effects.sheetMask(p, rule, 100.0f) == nullptr);
    CHECK(s.effects.sheetMask(p, cells, 255.0f) == nullptr);
    s.run();
    s.host.passes.clear();
    RenderPicture* made = s.effects.sheetMask(p, cells, 100.0f);
    CHECK(made != nullptr);
    s.run();
    q = quads(s.host.passes);
    CHECK(q.size() == 3 && q[0].color == 0xff000000 && (q[1].color & 0xff) == 165 && q[2].color == 0xffffffff);
    CHECK(near(q[1].u, 0.0f) && near(q[1].v, 0.5f));
    if (made) {
        q = s.draw([&] { s.effects.drawThrough(p, made->view()); });
        CHECK(q.size() == 1 && q[0].mask == made->texture()->id && near(q[0].maskUw, 1.0f));
    }
    CHECK_EQ(s.host.wrong, 0);
}

// ---- transitions ----------------------------------------------------------------------------------------------------

struct Scenery {
    Stage s;
    TextureRef old, fresh;
    Transition transition;
    TransitionScene scene;
    TransitionState state;
    std::vector<std::string> drawn;

    explicit Scenery(LucaGame game = LucaGame::Kanon) : s(game), transition(s.services, s.effects) {
        s.store.create(old, 1280, 720, kFormatColor, nullptr);
        s.store.create(fresh, 1280, 720, kFormatColor, nullptr);
        const auto list = [this](const TextureRef& r, const char* name) {
            return [this, &r, name] {
                drawn.push_back(name);
                s.effects.drawWhole(picture(*r.texture()));
            };
        };
        scene.oldList = list(old, "old");
        scene.newList = list(fresh, "new");
        scene.everything = list(old, "all");
        scene.tasks = [this] { drawn.push_back("tasks"); };
    }
    void begin(int kind, float length, int param1 = -1, int param2 = -1) {
        state = {};
        state.running = true;
        state.kind = kind;
        state.param1 = param1, state.param2 = param2;
        state.length = length;
        state.oldSide = -1;
        transition.captureScreen(scene);
        transition.begin(state);
    }
    // One frame: what lies over the new screen.
    Quads frame(float passed, bool moves = false) {
        drawn.clear();
        state.passed = passed;
        state.value = state.length != 0.0f ? passed / state.length : 1.0f;
        s.run();
        s.host.passes.clear();
        transition.update(state, scene, 1.0);
        transition.prepare(state, scene, moves);
        Quads q = s.draw([this] { transition.drawOver(state, scene); });
        s.effects.endFrame();
        s.store.endFrame();
        return q;
    }
    uint32_t capture() { return transition.capture().texture()->id; }
};

void transitionTests() {
    Scenery t;
    Quads q;

    // A plain fade, also for numbers no exe knows: (int)(255 - 0.25 * 255) = 191.
    for (const int kind : {-1, 0, 6, 44, 99}) {
        t.begin(kind, 60.0f);
        q = t.frame(15.0f);
        CHECK(q.size() == 1 && at(q[0], 0, 0, 1280, 720) && q[0].alpha() == 191 && q[0].texture == t.capture());
    }
    // Something of the old screen moves: it is captured again, from then on in every frame, but not in a replay.
    t.state.oldSide = -2;
    t.frame(16.0f, true);
    CHECK(t.state.oldMoves && t.drawn == (std::vector<std::string>{"old", "tasks"}));
    t.frame(17.0f);
    CHECK(t.drawn.size() == 2);
    t.drawn.clear();
    t.transition.prepare(t.state, t.scene, true, false);
    CHECK(t.drawn.empty());
    t.state.oldSide = 0;
    CHECK(t.frame(18.0f).empty());

    // The strips' size is the first parameter, the side the second.
    t.begin(1, 60.0f, 64, 1);
    q = t.frame(30.0f);  // ((20 + 64) / 2 + 2) * 10 = 440
    CHECK(q.size() == 20 && at(q[0], 20, 0, 44, 720));
    // Two halves. The lower one's rows are turned over and reach up to the middle row (a slip).
    t.begin(12, 60.0f);
    q = t.frame(30.0f);  // rows of 30, 12 of them: ((12 + 30) / 2 + 2) * 10 = 230
    CHECK(q.size() == 23 && at(q[0], 0, 338, 1280, 22) && at(q[12], 0, 390, 1280, -30) && at(q[22], 0, 690, 1280, -330));
    CHECK(near(q[12].v, 390.0f / 720) && near(q[12].vh, -30.0f / 720));

    // Sliding out: the new one beside it.
    t.begin(21, 60.0f);
    q = t.frame(15.0f);
    CHECK(q.size() == 1 && at(q[0], 320, 0, 960, 720));
    Transition::Under u = t.transition.under(t.state);
    CHECK(u.newList && u.clear && near(u.shiftX, -960) && u.shiftY == 0);
    t.begin(24, 60.0f);
    q = t.frame(15.0f);
    CHECK(q.size() == 1 && at(q[0], 0, 0, 1280, 540) && near(q[0].v, 0.25f));
    CHECK(near(t.transition.under(t.state).shiftY, 540));

    // Waves: a quarter of the way in the black is half there, (1 - sin(pi / 4)) * 120 = 35.147 is how far rows go. The phase
    // runs by 100 / 10 a frame.
    t.begin(19, 60.0f);
    q = t.frame(15.0f);
    CHECK_EQ(t.state.wavePhase, 10);
    CHECK_EQ(q.size(), size_t(721));
    CHECK(near(q[0].x, 35.147f * std::cos(10.0f * 3.14159265f / 180.0f), 0.01f) && near(q[0].w, 1280) && q[720].color == 127u << 24);
    CHECK(t.state.waveState == 0 && t.transition.under(t.state).black && !t.transition.under(t.state).newList);
    // Half way the new screen takes the place of the old one: 120 - 0 * 120, and all is black.
    q = t.frame(30.0f);
    CHECK(t.state.waveState == 1 && t.state.oldSide == -1 && t.drawn == (std::vector<std::string>{"new", "tasks"}));
    CHECK(q.size() == 721 && q[720].alpha() == 255 && near(q[0].x, 120.0f * std::cos(20.0f * 3.14159265f / 180.0f), 0.01f));
    t.begin(20, 60.0f, 0);
    q = t.frame(15.0f);  // (1 - sin(pi / 4)) * 60 * 720 / 544 = 23.259
    CHECK(q.size() == 1281 && near(q[0].y, 23.259f, 0.01f) && near(q[7].x, 7) && near(q[7].u, 7.5f / 1280));

    // Echoes of the new screen: 12 of them at half time, on top of the mix.
    t.begin(27, 60.0f);
    q = t.frame(15.0f);  // alpha of the mix: sin(191.25 * pi / 510) = 0.9239
    CHECK(q[0].alpha() == 235);
    CHECK_EQ(q.size(), size_t(5));  // t = 15, 10, 5 and 0, which shows nothing but is drawn
    CHECK(near(q[1].w, 1280 * (15.0f * 0.35f / 30 + 1), 0.05f));
    CHECK_EQ(q[1].alpha(), 107);  // sin(sin(15 pi / 60) pi / 2) = 0.8960
    q = t.frame(45.0f);
    CHECK_EQ(q.size(), size_t(4));  // 15, 10, 5
    t.begin(28, 60.0f);
    q = t.frame(15.0f);
    CHECK(q.size() == 1 && q[0].alpha() == 191 && q[0].texture != t.capture());

    // The page: left half turned by 45 degrees about the middle, right half still; then the new screen's right half.
    t.begin(29, 60.0f);
    q = t.frame(15.0f);
    CHECK(t.drawn == (std::vector<std::string>{"all"}));
    CHECK(q.size() == 2 && near(q[0].x, 640 - 640 * std::cos(3.14159265f / 4), 0.01f) && at(q[1], 640, 0, 640, 720));
    q = t.frame(45.0f);
    CHECK(q.size() == 2 && at(q[0], 640, 0, 640, 720) && near(q[1].w, 640 * std::cos(3.14159265f / 4), 0.01f));
    CHECK(q[1].texture != t.capture() && near(q[1].u, 0.5f));

    // Mosaics. Kind 31 half way: e = min((int)(15 + 12), 30) = 27, 0.1 of the time is left, (int)(1280 - 0.999 * 1264) = 17
    // columns; stepping down from 640 by 5 the first below that is 15, and 15 * 720 / 1280 = 8 rows.
    t.begin(31, 60.0f);
    q = t.frame(30.0f);
    CHECK(q.size() == 1 && q[0].texture == t.capture() && q[0].alpha() == 255);
    Quads before = quads(t.s.host.passes);
    CHECK(std::any_of(before.begin(), before.end(), [](const Quad& a) { return at(a, 0, 0, 15, 8) && near(a.uw, 1); }));
    CHECK(std::any_of(before.begin(), before.end(), [](const Quad& a) { return at(a, 0, 0, 1280, 720) && near(a.uw, 15.0f / 1280, 1e-6f); }));
    CHECK(!t.transition.under(t.state).newList);
    // With a second parameter the width goes smoothly.
    t.begin(31, 60.0f, -1, 1);
    t.frame(30.0f);
    before = quads(t.s.host.passes);
    CHECK(std::any_of(before.begin(), before.end(), [](const Quad& a) { return at(a, 0, 0, 17, 9); }));
    // Kind 38, all in floats: v = 9 + 24 = 33, q = 0.45, 1280 - (1 - 0.041006) * 1264 = 67.83, stepped to 67, 37.6875 rows.
    t.begin(38, 60.0f);
    q = t.frame(30.0f);
    before = quads(t.s.host.passes);
    CHECK(std::any_of(before.begin(), before.end(), [](const Quad& a) { return at(a, 0, 0, 67, 37.6875f); }));
    CHECK(q.size() == 1 && q[0].alpha() == 127);
    for (const int kind : {32, 35, 36, 37, 39}) {
        for (const float passed : {0.0f, 20.0f, 31.0f, 59.0f}) {
            t.begin(kind, 60.0f);
            q = t.frame(passed);
            CHECK(!q.empty() && q.back().alpha() <= 255);
        }
    }
    t.begin(36, 60.0f);
    q = t.frame(15.0f);  // the new screen's mosaic, then the old one: 1 - sin(63.75 * pi / 510) = 0.6173
    CHECK(q.size() == 2 && q[1].texture == t.capture() && q[1].alpha() == 157);
    for (const int mode : {1, 2}) {
        t.begin(36, 60.0f);
        t.state.mosaicMode = mode;
        q = t.frame(15.0f);
        CHECK(q.size() == 2 && q[1].alpha() == 157 && q[1].texture != t.capture());
        CHECK_EQ(q[0].texture == t.fresh.texture()->id, mode == 1);
    }
    t.begin(37, 60.0f);
    q = t.frame(15.0f);  // (191.25 - 128) * 2
    CHECK(q.size() == 2 && q[1].alpha() == 126);

    // Zoom blur: 6 more pictures, the last as it is.
    t.begin(43, 60.0f);
    q = t.frame(15.0f);
    CHECK_EQ(q.size(), size_t(9));
    CHECK(near(q[1].w, 1280 * 1.24f, 0.01f) && q[1].alpha() == 255 && q[2].alpha() == 80 && near(q[7].w, 1280));
    t.begin(42, 60.0f);
    CHECK_EQ(t.frame(15.0f).size(), size_t(1));

    // The rule picture.
    TextureRef rule;
    t.s.store.create(rule, 1400, 900, kFormatIndexed, nullptr);
    t.begin(18, 60.0f, 5);
    t.state.hasRule = true;
    t.state.rule = picture(*rule.texture());
    t.state.scrollX = 50.0f, t.state.scrollY = 60.0f;
    q = t.frame(15.0f);  // the scroll counts only for the picture's first part, which is never shown (a slip)
    CHECK(q.size() == 1 && near(q[0].maskU, 0.0f) && near(q[0].maskV, 5.0f / 900) && q[0].alpha() == 64);
    t.begin(18, 60.0f, -1);
    t.state.hasRule = true;
    t.state.rule = picture(*rule.texture());
    t.state.scrollY = 60.0f;
    q = t.frame(15.0f);
    CHECK(q.size() == 1 && near(q[0].maskV, 59.0f / 900));
    CHECK_EQ(t.s.canvas.rules().maskWidth, 2.0f);

    // Transitions of no length and all kinds at odd times: nothing breaks.
    for (int kind = -1; kind <= 45; ++kind) {
        for (const float length : {0.0f, 1.0f, 3.0f, 60.0f}) {
            t.begin(kind, length, kind % 3 == 0 ? 1000 : -1, kind % 2);
            t.state.hasRule = true;
            t.state.rule = picture(*rule.texture());
            for (const float passed : {0.0f, 0.5f, 1.0f, 2.0f, 59.5f, 60.0f}) {
                if (passed > length) break;
                // (Kinds 20 and up of no length divide by it, as the exe does: a part without a place, which shows nothing.)
                for (const Quad& a : t.frame(passed)) CHECK(length == 0.0f || (std::isfinite(a.x) && std::isfinite(a.w) && std::isfinite(a.u)));
            }
            t.transition.under(t.state);
        }
    }
    t.transition.rest();
    CHECK_EQ(t.s.host.wrong, 0);

    // AIR.exe's slats, a quarter of the way: 76 * 45 / 60 = 57 of the first one's rows are left, at its lower edge.
    Scenery air(LucaGame::Air);
    air.begin(44, 60.0f, 1);
    q = air.frame(15.0f);
    CHECK(q.size() == 9 && at(q[0], 0, 667, 1280, 53) && at(q[8], 0, 18, 1280, 53));
    // Its rule picture's edge: 1 / (param2 / 255), from the next pass on.
    air.begin(18, 60.0f, 0, 51);
    air.frame(1.0f);
    CHECK(near(air.s.canvas.rules().maskWidth, 5.0f));
    CHECK_EQ(air.s.host.wrong, 0);
}

// ---- the saves' pictures, decoded ahead --------------------------------------------------------------------------------

void pngCacheTests() {
    Bench b;
    constexpr int kFirst = GameFiles::kFirstSavePicture;
    const auto saved = [](int width, int height, uint8_t start) {
        ThumbnailImage image;
        image.width = width, image.height = height;
        for (int i = 0; i < width * height * 3; ++i) image.pixels.push_back(static_cast<uint8_t>(start + i));
        return std::make_shared<MemoryFile>(writeThumbnail(image));
    };
    b.files.setSavePicture(0, saved(3, 2, 10));
    b.files.setSavePicture(1, std::make_shared<MemoryFile>(Bytes(40, 7)));
    b.files.setSavePicture(3, saved(2, 2, 50));

    PngCache cache(b.files);
    CHECK(!cache.decode(kFirst));  // closed
    cache.open(kFirst, 3);
    CHECK(!cache.take(kFirst));
    CHECK(cache.decode(kFirst));
    CHECK(cache.decode(kFirst));
    CHECK(!cache.decode(kFirst + 1));  // no PNG
    CHECK(!cache.decode(kFirst + 2));  // no file
    CHECK(!cache.decode(kFirst + 3));  // no room for it
    CHECK(!cache.decode(kFirst - 1));
    const auto image = cache.take(kFirst);
    CHECK(image && image->width == 3 && image->height == 2 && image->channels == 3 && image->pixels[17] == 27);
    CHECK(!cache.take(kFirst + 1) && !cache.take(kFirst + 3));
    CHECK(!cache.take(kFirst));  // only once
    CHECK(cache.decode(kFirst));

    // The store takes it from there; else it decodes the file itself. The picture is the same.
    TextureStore store(b.services, {}, greyDecoders(), false);
    TextureRef first, second;
    CHECK(store.openNow(first, kFirst));
    b.files.setSavePicture(0, saved(3, 2, 99));
    store.forget(kFirst);
    store.setPngCache(&cache);
    CHECK(store.openNow(second, kFirst));
    CHECK_EQ(second.width(), 3);
    CHECK_EQ(b.host.pictures.size(), 2u);
    const Bytes expected{10, 11, 12, 255, 13, 14, 15, 255, 16, 17, 18, 255, 19, 20, 21, 255, 22, 23, 24, 255, 25, 26, 27, 255};
    CHECK(b.host.pictures[first.texture()->id].pixels == expected);
    CHECK(b.host.pictures[second.texture()->id].pixels == expected);  // the cache had the old file

    // A save that is written while the page is open: the store and the cache have nothing left of the picture before.
    first.close(), second.close();
    store.forget(kFirst);
    CHECK(store.openNow(first, kFirst));
    CHECK_EQ(b.host.pictures[first.texture()->id].pixels[0], 99);
    CHECK(cache.decode(kFirst));
    cache.close();
    CHECK(!cache.take(kFirst));
    CHECK(image->width == 3);
    store.forget(kFirst);
    CHECK(store.openNow(first, kFirst + 3) && first.width() == 2);
    CHECK_EQ(b.host.wrong, 0);
}

}  // namespace

namespace luca_tests {

void texturesTests() {
    pngCacheTests();
    loaderTests();
    aheadTests();
    storeTests();
    packetTests();
    movieTests();
    renderPictureTests();
    maskTests();
    mergeAgainTests();
    wipeTests();
    ruleTests();
    transitionTests();
}

}  // namespace luca_tests
