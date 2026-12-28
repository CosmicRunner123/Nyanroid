// A picture on the screen (image.cpp): how it gets its files, what it takes over from the script, its setters, copies and
// colours. The files are made up; the numbers are small enough to follow the exes' sums by hand, and each block names the
// function whose rule it is. The same functions run in an interpreter on random pictures, for all four exes:
// private/tests/luca/image_game_tests.cpp.

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "nyan/common/error.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/texture_store.hpp"

namespace {

using namespace nyan;
using namespace nyan::luca;

// ---- made-up files --------------------------------------------------------------------------------------------------

struct MemoryFile final : RandomAccessFile {
    Bytes data;
    explicit MemoryFile(Bytes bytes) : data(std::move(bytes)) {}
    uint64_t size() const override { return data.size(); }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset > data.size() || length > data.size() - offset) fail("Read past the end");
        if (length) std::memcpy(dst, data.data() + offset, length);
    }
};

struct MemoryFolder final : GameFolder {
    std::map<std::string, Bytes> files;

    std::vector<std::string> list() const override { return namesIn(""); }
    std::vector<std::string> listDir(const std::string& sub) const override { return namesIn(sub + "/"); }
    std::unique_ptr<RandomAccessFile> open(const std::string& name) const override {
        const auto it = files.find(name);
        return it == files.end() ? nullptr : std::make_unique<MemoryFile>(it->second);
    }
    std::string displayName() const override { return "memory"; }
    std::vector<std::string> namesIn(const std::string& folder) const {
        std::vector<std::string> out;
        for (const auto& [path, data] : files) {
            if (path.starts_with(folder) && path.find('/', folder.size()) == std::string::npos) out.push_back(path.substr(folder.size()));
        }
        return out;
    }
};

void put16(Bytes& out, int v) { out.push_back(static_cast<uint8_t>(v)), out.push_back(static_cast<uint8_t>(v >> 8)); }
void put32(Bytes& out, size_t v) { put16(out, static_cast<int>(v & 0xffff)), put16(out, static_cast<int>(v >> 16)); }

// An archive of ids from `firstId` on; no data = an id without a file.
Bytes archive(size_t firstId, const std::vector<Bytes>& files) {
    constexpr size_t kBlock = 16;
    Bytes names, records, data, out;
    for (size_t i = 0; i < files.size(); ++i) names.push_back(static_cast<uint8_t>('a' + i)), names.push_back(0);
    const size_t namesAt = 40 + 8 * files.size(), header = namesAt + names.size(), start = (header + kBlock - 1) / kBlock;
    for (const Bytes& f : files) {
        put32(records, f.empty() ? 0 : start + data.size() / kBlock), put32(records, f.size());
        data.insert(data.end(), f.begin(), f.end());
        data.resize((data.size() + kBlock - 1) / kBlock * kBlock);
    }
    for (const size_t v : {header, files.size(), firstId, kBlock, size_t{0}}) put32(out, v);
    out.resize(32);
    for (const uint8_t v : {0, 2, 0, 0}) out.push_back(v);
    put32(out, namesAt);
    out.insert(out.end(), records.begin(), records.end()), out.insert(out.end(), names.begin(), names.end());
    out.resize(start * kBlock);
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

// A picture of w x h pixels in a canvas of 640 x 480, with an anchor in it; without a canvas it has none.
Bytes picture(int w, int h, int anchorX, int anchorY, bool canvas = true) {
    Bytes out{'C', 'Z', '0', 0};
    put32(out, 0x24), put16(out, w), put16(out, h);
    for (const int v : {32, 0, 3, 0}) out.push_back(static_cast<uint8_t>(v));
    for (const int v : {30, 40, w, h, canvas ? 640 : 0, canvas ? 480 : 0, anchorX, anchorY, 0, 0}) put16(out, v);
    out.resize(out.size() + static_cast<size_t>(w * h * 4), 9);
    return out;
}

// The pictures, by id.
constexpr int kPlain = 100, kPart = 101, kWithPart = 102, kWithTwo = 103, kVersions = 104, kNone = 107, kBare = 108, kRow = 109, kOneLanguage = 112, kColour = 65001;

struct Host final : EngineHost {
    void createPicture(uint32_t, int, int, int8_t, const uint8_t*) override {}
    void updatePicture(uint32_t, int, int, int, int, const uint8_t*, int) override {}
    void updateMoviePicture(uint32_t, const MoviePlanes&) override {}
    void destroyPicture(uint32_t) override {}
    void createTarget(const RenderTarget&) override {}
    void destroyTarget(const RenderTarget&) override {}
    void run(const std::vector<DrawPass>&) override {}
    std::vector<uint8_t> readTarget(uint32_t) override { return {}; }
    SoundOutput& soundOutput() override { std::abort(); }
    void log(const std::string&) override {}
    int64_t wallClock() override { return 0; }
    void quit() override {}
    void vibrate(float) override {}
    void setWindowTitle(const std::string&) override {}
};

struct Tasks final : TaskHost {
    FileLoader& files() override { std::abort(); }
};

// An engine with these files, a loader that reads when a frame begins, and a task.
struct Stage {
    Host host;
    SystemTime time;
    FrameClock clock{time};
    Services services;
    std::unique_ptr<GameFiles> files;
    std::unique_ptr<Canvas> canvas;
    std::unique_ptr<ImageWorld> world;
    std::unique_ptr<TextureStore> store;
    std::unique_ptr<Loader> loader;
    Tasks taskHost;
    std::unique_ptr<TaskList> tasks;
    std::unique_ptr<FiberTask> task;

    explicit Stage(LucaGame game = LucaGame::Kanon, void (*change)(FileRules&) = nullptr) {
        FileRules rules = fileRulesFor(game);
        if (change) change(rules);
        rules.verticalFonts = rules.systemFonts = false;
        const Bytes x{'x'};
        auto folder = std::make_shared<MemoryFolder>();
        const std::string width = std::to_string(rules.baseWidth);
        folder->files["files/SCRIPT.PAK"] = archive(1, {x});
        folder->files["files/PARAM.PAK"] = archive(900, {x});
        folder->files["files/image/PARTS.PAK"] = archive(64000, {x});
        folder->files["files/font_win32_" + width + "/FONT__INFO.PAK"] = archive(0, {x});
        folder->files["files/fontzc_win32_" + width + "/FONTZC0__INFO.PAK"] = archive(1000, {x});
        folder->files["files/image/BGCG.PAK"] =
            archive(kPlain, {picture(6, 4, 320, -240), picture(16, 10, 1, 2), picture(8, 12, 50, 60), picture(3, 5, 70, 80), picture(7, 7, 11, 12), picture(9, 9, 13, 14),
                             picture(5, 3, 15, 16), {}, picture(10, 20, 33, 44, false), picture(2, 2, 21, 22), picture(4, 4, 23, 24), picture(6, 6, 25, 26), picture(2, 3, 5, 6)});
        services.game = game, services.host = &host, services.clock = &clock;
        services.width = 1280, services.height = 720;
        services.motionRules = game == LucaGame::Cartagra ? MotionRules::cartagra() : MotionRules::kanon();
        services.motion.now = 1000.0;
        files = std::make_unique<GameFiles>(folder, nullptr, rules);
        files->setValue(FileKind::Images, image_value::kBase, kWithPart, kPart);
        files->setValue(FileKind::Images, image_value::kBase, kWithTwo, kWithPart);
        files->setValue(FileKind::Images, image_value::kLanguages, kVersions, 3);
        if (rules.signedLanguages) files->setValue(FileKind::Images, image_value::kLanguages, kOneLanguage, -2);
        services.files = files.get();
        canvas = std::make_unique<Canvas>(services.width, services.height, drawRulesFor(game));
        canvas->addSolid({kColour, 0xff102030, 300, 200});
        services.canvas = canvas.get();
        world = std::make_unique<ImageWorld>(services, imageRulesFor(game));
        store = std::make_unique<TextureStore>(services, TextureRules{}, VideoDecoderMaker{}, false);
        services.textures = store.get();
        loader = std::make_unique<Loader>(services, Loader::Setup{.threads = 0});
        services.loader = loader.get();
        tasks = std::make_unique<TaskList>(taskHost, services.width, services.height);
        task = std::make_unique<FiberTask>(*tasks);
        tasks->setCurrent(task.get());
        services.tasks = tasks.get();
    }
    // The picture, once its files have been read.
    void show(Image& i, int id) {
        if (i.open(id)) return;
        loader->frame();
        CHECK(i.load());
    }
};

// ---- its files

void loading() {
    // Kanon.exe 0x140107800, 0x140107b40, 0x140108240.
    Stage s;
    Image i(s.services);
    CHECK(!Image::filesReady(s.services, kWithTwo));
    CHECK(!i.open(kPlain));  // asked for now, there after the next frame
    CHECK_EQ(i.picture, kPlain);
    CHECK_EQ(i.stateNow(), -1);
    s.loader->frame();
    CHECK(i.load());
    CHECK_EQ(i.stateNow(), 5);
    CHECK(i.texture == &i.textures[0]);
    CHECK_EQ(i.ownWidth, 6);
    CHECK_EQ(i.width, 6.0f);
    CHECK_EQ(i.sourceHeight, 4.0f);
    CHECK_EQ(i.centreX[0], 320.0f);
    CHECK_EQ(i.centreY[0], -240.0f);
    CHECK(!i.visible);  // nothing was asked for: whoever opens it shows it
    CHECK(static_cast<ObjectLink&>(i).linked());

    CHECK(i.open(kPlain));   // the same again
    CHECK(!i.open(kNone));   // the old one is gone all the same
    CHECK_EQ(i.stateNow(), -1);
    CHECK_EQ(i.picture, 0);
    CHECK(!Image::filesReady(s.services, kNone));

    // No canvas, no anchor.
    s.show(i, kBare);
    CHECK_EQ(i.centreX[0], 0.0f);
    CHECK_EQ(i.width, 10.0f);

    // One part, two parts: they come first. The size is the first one's, the anchor the picture's.
    s.show(i, kWithPart);
    CHECK_EQ(i.extra, kPart);
    CHECK_EQ(i.textures[0].picture(), kPart);
    CHECK_EQ(i.textures[1].picture(), kWithPart);
    CHECK_EQ(i.ownWidth, 16);
    CHECK_EQ(i.centreX[0], 50.0f);
    s.show(i, kWithTwo);
    CHECK_EQ(i.textures[0].picture(), kPart);
    CHECK_EQ(i.textures[1].picture(), kWithPart);
    CHECK_EQ(i.textures[2].picture(), kWithTwo);
    CHECK_EQ(i.centreY[0], 80.0f);
    CHECK(Image::filesReady(s.services, kWithTwo));

    // Its versions for three languages; at once it has only the first.
    s.show(i, kVersions);
    CHECK_EQ(i.languages, 3);
    CHECK_EQ(i.textures[2].picture(), kVersions + 2);
    CHECK(i.open(kPlain, true));
    Image j(s.services);
    CHECK(j.open(kVersions, true));
    CHECK_EQ(j.languages, 0);
    CHECK(!j.textures[1]);

    // A plain colour has no file and no texture.
    CHECK(i.open(kColour));
    CHECK_EQ(i.stateNow(), 5);
    CHECK(i.texture == nullptr);
    CHECK_EQ(i.width, 300.0f);
    CHECK_EQ(i.sourceHeight, 200.0f);
    i.locked = true;
    CHECK(i.open(kPlain));  // nothing changes a locked one
    CHECK_EQ(i.picture, kColour);
}

void oneLanguage() {
    // CARTAGRA.exe 0x140161780: a number below 0 says in which language alone it is shown.
    Stage s(LucaGame::Cartagra);
    Image i(s.services);
    s.show(i, kOneLanguage);
    CHECK_EQ(i.languages, 0);
    CHECK_EQ(i.onlyLanguage, 1);
    for (const float x : i.centreX) CHECK_EQ(x, 5.0f);  // an anchor for each language
}

void rows() {
    // Kanon.exe 0x140107fa0, 0x14010cbe0, 0x14010ce20.
    Stage s;
    Image i(s.services);
    CHECK(!i.openFrames(kRow, 3, 5.9f, true));
    for (int id = kRow; id < kRow + 3; ++id) s.loader->request(FileKind::Images, id);
    s.loader->frame();
    CHECK(i.openFrames(kRow, 3, 5.9f, true));
    CHECK_EQ(i.frames.count, 3);
    CHECK_EQ(i.frames.now, 0);
    CHECK_EQ(i.frames.frames, 5);
    CHECK(i.playsFrames());
    CHECK_EQ(i.textures[0].count(), 3);
    CHECK_EQ(i.width, 2.0f);

    // While a state is put back, one that runs once is at its end at once, with that picture's size and anchor.
    Image once(s.services);
    s.services.motion.restoring = true;
    CHECK(once.openFrames(kRow, 3, 4.0f, false));
    s.services.motion.restoring = false;
    CHECK_EQ(once.frames.now, 2);
    CHECK_EQ(once.textures[0].shown(), kRow + 2);
    CHECK_EQ(once.width, 6.0f);
    CHECK_EQ(once.centreX[0], 25.0f);
    CHECK_EQ(once.ownHeight, 6);

    // Its task stands still: the device's pictures go, and come back as they were.
    once.pause();
    CHECK(!once.textures[0]);
    CHECK_EQ(once.stateNow(), 5);
    once.resume();
    CHECK_EQ(once.textures[0].picture(), kRow);
    CHECK_EQ(once.textures[0].shown(), kRow + 2);

    // One the exe knows as a row (LUNARiA.exe 0x140102420, 0x1402e0be0) is one however it is asked for.
    Stage known(LucaGame::Kanon, [](FileRules& rules) { rules.pictureRows = {{kRow, {3, 2.0f, true}}}; });
    Image asked(known.services);
    CHECK(!asked.open(kRow));
    known.loader->frame();
    CHECK(asked.load());
    CHECK_EQ(asked.frames.count, 3);
    CHECK_EQ(asked.frames.frames, 2);
    CHECK(asked.playsFrames());
    CHECK_EQ(asked.textures[0].count(), 3);
}

// ---- what the script asks for

void asked() {
    // Kanon.exe 0x14010d430: with the picture everything that is asked for is taken over, and it is shown.
    Stage s;
    Image i(s.services);
    CHECK(!i.drawWaits());
    i.asked.picture = kPlain;
    CHECK(i.drawWaits());
    CHECK(!i.anythingAsked());
    CHECK(!i.load());
    Image::askForFiles(s.services, i.picture);
    s.loader->frame();
    i.asked.x[0] = 25, i.asked.y[2] = -7, i.asked.order = 12, i.asked.alphaNow = 100, i.asked.mode = 1, i.asked.source = {1.0f, 2.0f, 3.0f, 4.0f};
    i.asked.saturation = 40, i.asked.shown = 0, i.asked.level = true, i.asked.levelColor = 0x11223344;
    CHECK(i.anythingAsked());
    CHECK(i.load());
    CHECK(i.visible);
    CHECK_EQ(i.place[0].x.value(), 25.0f);
    CHECK_EQ(i.place[2].y.value(), -7.0f);
    CHECK_EQ(i.order, 12);
    CHECK_EQ(i.alpha.value(), 100);
    CHECK_EQ(i.params.mode, kModeAdd);
    CHECK_EQ(i.sourceX, 1.0f);
    CHECK_EQ(i.height, 4.0f);
    CHECK_EQ(i.saturation, 40);
    CHECK(!i.shown);
    CHECK_EQ(i.params.color2, 0x11223344u);
    CHECK(!i.drawWaits());
    i.asked.source = {9.0f, 9.0f, 0.0f, 0.0f};  // no width: all of it
    i.apply();
    CHECK_EQ(i.sourceX, 0.0f);
    CHECK_EQ(i.width, 6.0f);

    // IMAGEUPDATE: another picture, and it goes on where it is, with its moves. Without it a new one starts at 0, 0.
    i.moveTo(200, 100, 30, -1);
    i.asked.picture = kBare, i.asked.update = true;
    Image::askForFiles(s.services, kBare), s.loader->frame();
    CHECK(i.load());
    CHECK_EQ(i.place[0].x.value(), 25.0f);
    CHECK(i.move[0].running());
    CHECK_EQ(i.ownWidth, 10);
    i.asked.picture = kPlain;
    CHECK(i.load());
    CHECK_EQ(i.place[0].x.value(), 0.0f);
    CHECK(!i.move[0].running());

    // A zoom asked for twice starts where the first was to go (0x140124120).
    i.askZoom(10, 2.0f, 3.0f, 0, 4, 5, 0, 1, kUnset);
    i.askZoom(20, 1.5f, 1.25f, 0, 6, 7, 0, 1, 2);
    CHECK_EQ(i.asked.zoom.fromX, 2.0f);
    CHECK_EQ(i.asked.zoom.fromCentreY, 5.0f);
    i.apply();
    CHECK_EQ(i.scale.from.y, 3.0f);
    CHECK_EQ(i.scale.to.x, 1.5f);
    CHECK_EQ(i.scale.centreMode, 2);
    CHECK_EQ(i.asked.zoom.x, -1.0f);

    // STOP: the shakes are off; where only the picture is replaced they swing out (0x140139090).
    const auto shaken = [&](bool updating) {
        i.shake[0].set(true, 40, 4, 10.0f, 0.0f, 0.0f, 0, 0);
        i.shake[0].x = 5.0f, i.asked.updating = updating, i.asked.stop = 2;
        i.apply();
        return i.shake[0].dying;
    };
    CHECK(!shaken(false));
    CHECK_EQ(i.shake[0].state, Shake::Off);
    CHECK(shaken(true));
    CHECK_EQ(i.shake[0].dieLength, 4);  // 5 of 10 in 10 frames, four fifths of that

    // INIT without a picture, and with one.
    i.asked.alpha = 9;
    i.init();
    CHECK(!i.anythingAsked());
    CHECK_EQ(i.stateNow(), -1);
    i.asked.picture = kPlain, i.asked.alpha = 9;
    i.init();
    CHECK_EQ(i.asked.alpha, 9);
}

void sourceInParts() {
    // CARTAGRA.exe 0x1401671f0: UVWH in parts of the texture; a plain colour's of its size now. A flip needs no new picture.
    Stage s(LucaGame::Cartagra);
    Image i(s.services);
    s.show(i, kWithPart);
    i.asked.source = {0.25f, 0.5f, 0.5f, 0.5f}, i.asked.flip = 3;
    CHECK(i.anythingAsked());
    i.apply();
    CHECK_EQ(i.sourceX, 4.0f);
    CHECK_EQ(i.sourceY, 5.0f);
    CHECK_EQ(i.width, 8.0f);
    CHECK_EQ(i.flip, 3);
    CHECK_EQ(i.asked.flip, -1);
    i.asked.source = {0.0f, 0.0f, 0.5f, 0.5f};
    i.apply();
    CHECK_EQ(i.width, 8.0f);
    i.open(kColour);
    for (int k = 0; k < 2; ++k) i.asked.source = {0.0f, 0.0f, 0.5f, 0.5f}, i.apply();
    CHECK_EQ(i.width, 75.0f);

    Stage k;
    Image j(k.services);
    k.show(j, kPlain);
    j.asked.flip = 3;
    CHECK(!j.anythingAsked());
    j.apply();
    CHECK_EQ(j.flip, 0);
}

// ---- setters

void setters() {
    Stage s;
    Image i(s.services);
    s.show(i, kPlain);
    // Kanon.exe 0x140112c80: the middle, by the canvas while the picture has its own size, else by the size.
    i.setPlace(Image::kMiddle, 5);
    CHECK_EQ(i.place[0].x.value(), 320.0f);
    i.setSize(100, 50);
    i.setPlace(Image::kMiddle, Image::kMiddle);
    CHECK_EQ(i.place[0].x.value(), 590.0f);
    CHECK_EQ(i.place[0].y.value(), 335.0f);
    i.setSize(Image::kOwnSize, 9);
    CHECK_EQ(i.width, 6.0f);

    // In a task that counts in pixels of its own; the middle needs no such thing.
    s.task->ownWidth = 640, s.task->ownHeight = 360;
    i.setPlace(10, 21);
    CHECK_EQ(i.place[0].x.value(), 20.0f);
    CHECK_EQ(i.place[0].y.value(), 42.0f);
    i.setPlace(0.25f, 1.5f);
    CHECK_EQ(i.place[0].x.value(), 0.5f);
    i.setPlace(Image::kMiddle, 0);
    CHECK_EQ(i.place[0].x.value(), 320.0f);
    i.moveTo(100, 50, 10, -1);
    CHECK_EQ(i.move[0].fromX, 320.0f);
    CHECK_EQ(i.move[0].toX, 200.0f);
    CHECK_EQ(i.move[0].toY, 100.0f);
    s.task->ownWidth = s.task->ownHeight = 0;
    i.finishMove();
    CHECK_EQ(i.place[0].x.value(), 200.0f);
    CHECK(!i.move[0].running());
    i.moveSlotTo(2, 7.5f, 8.5f, 10, 3);
    CHECK_EQ(i.move[2].delay, 3.0f);
    i.undoMove(2);
    CHECK_EQ(i.place[2].x.value(), 0.0f);

    // Colours: below 0 as it is, above 255 all of it (0x140112b80); R in the lowest byte.
    i.setColor(300, -1, 0, 128);
    for (const uint32_t c : i.color) CHECK_EQ(c, 0xff8000ffu);
    i.setAlpha(16);
    CHECK_EQ(i.color[3], 0x108000ffu);

    // CONTRAST -0.5 (0x1401236a0): 127 for the whole of it and 128 in the middle, cut.
    i.askContrast(-0.5f);
    CHECK_EQ(i.asked.contrast, 64);
    i.askContrast(3.0f);
    CHECK_EQ(i.asked.contrast, 255);

    // Hiding, and letting go at the end (0x140119af0).
    i.show();
    i.fadeOut(12);
    CHECK(i.visible);
    CHECK(i.fadesOut());
    i.fadeOut(0);
    CHECK(!i.visible);
    CHECK_EQ(i.stateNow(), 5);
    i.show(), i.leavesAtEnd = true, i.fadeOut(0);
    CHECK_EQ(i.stateNow(), -1);
}

// ---- tone and colour

// The centre a task writes itself is the current language's where there is one for each (Summer Pockets' waiting sign, which
// stood off its place in Japanese and Chinese).
void centres() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::SummerPocketsRB}) {
        Stage s(game);
        Image i(s.services);
        s.show(i, kPlain);
        const size_t before = i.centreIndex();
        s.services.language = Language::Chinese;
        const bool each = s.world->rules.anchorPerLanguage;
        CHECK_EQ(each, game == LucaGame::SummerPocketsRB);
        CHECK_EQ(i.centreIndex(), each ? 2u : before);
        i.setCentre(12.0f, 34.0f);
        CHECK_EQ(i.centreX[each ? 2 : 0], 12.0f);
        CHECK_EQ(i.centreY[each ? 2 : 0], 34.0f);
        if (each) CHECK_EQ(i.centreX[0], 320.0f);
    }
}

void tones() {
    // Kanon.exe 0x140124bd0, 0x1401255d0, 0x1401258d0, 0x140125bf0. The entries are R, G, B, A in memory.
    Stage s;
    Image i(s.services);
    const auto at = [&](int n) { return i.toneEntries[static_cast<size_t>(n)]; };
    i.setTone(2.0f, 0.5f, 1.0f);
    CHECK(i.hasToneTable);
    CHECK(i.params.toneOverride != nullptr);
    CHECK_EQ(at(101), 0xff6532cau);
    CHECK_EQ(at(200), 0xffc864ffu);
    CHECK_EQ(i.toneLevelOf(1), 0.5f);
    i.setNegative(true);  // every channel by red's level
    CHECK_EQ(at(200), 0xff6e6e6eu);
    i.setTone(0.5f, 1.0f, 1.0f);
    CHECK_EQ(at(155), 0xff646432u);
    i.setTone(1.0f, 1.0f, 1.0f);
    CHECK(i.hasToneTable);  // still negative, with the old entries
    i.setNegative(false);
    CHECK(!i.hasToneTable);
    CHECK(i.params.toneOverride == nullptr);

    i.addColors(10, 0, 250);
    CHECK_EQ(at(8), 0xffff0812u);
    CHECK_EQ(at(250), 0xfffffaffu);
    CHECK_EQ(i.addKind, 1);
    i.subtractColors(10, 0, 250);
    CHECK_EQ(at(251), 0xff01fbf1u);
    CHECK_EQ(i.addKind, 2);
    // ADDCOLOR by the script says the kind before it adds: the same amounts then count as there already (exe slip, 0x14010d430).
    i.asked.addKind = 1, i.asked.addColor = {10, 0, 250, 0};
    i.apply();
    CHECK_EQ(i.addKind, 1);
    CHECK_EQ(at(251), 0xff01fbf1u);
    i.addColors(0, 0, 0);
    CHECK(!i.hasToneTable);
    CHECK_EQ(i.addKind, 0);
}

// ---- copies

void copies() {
    // Kanon.exe 0x140109ea0, 0x14010b5e0, 0x14010c750.
    Stage s;
    std::array<Layer, 2> layers{Layer(s.services), Layer(s.services)};
    Image a(s.services), b(s.services), c(s.services);
    for (Image* i : {&a, &b, &c}) i->layers = layers.data(), i->layerCount = 2;
    s.show(a, kWithPart), s.show(b, kVersions);
    a.show(), b.show();
    a.setPlace(11, 12), a.setTone(0.5f, 1.0f, 1.0f), a.asked.alpha = 77, a.moveTo(50, 60, 9, -1), a.order = 5, a.layerIndex = 1;
    c.copyFrom(a);
    CHECK_EQ(c.stateNow(), 5);
    CHECK_EQ(c.textures[0].picture(), kPart);
    CHECK_EQ(c.textures[1].picture(), kWithPart);
    CHECK(c.texture == &c.textures[0]);
    CHECK_EQ(c.place[0].y.value(), 12.0f);
    CHECK_EQ(c.move[0].toX, 50.0f);
    CHECK_EQ(c.asked.alpha, 77);
    CHECK(c.hasToneTable);
    CHECK(c.params.toneOverride != a.params.toneOverride);  // one of its own
    CHECK_EQ(c.layerIndex, 1);
    CHECK_EQ(c.visible, true);
    c.copyFrom(Image(s.services));
    CHECK_EQ(c.stateNow(), -1);

    b.order = 9, b.layerIndex = 0, b.asked.alpha = -1;
    a.swapWith(b);
    CHECK_EQ(a.picture, kVersions);
    CHECK_EQ(a.languages, 3);
    CHECK_EQ(b.picture, kWithPart);
    CHECK_EQ(b.place[0].x.value(), 11.0f);
    CHECK_EQ(a.order, 5);  // each stays where it is drawn
    CHECK_EQ(b.layerIndex, 0);
    CHECK_EQ(b.asked.alpha, 77);

    // What the one in between was once told stays with it: a NEGA comes out again with the next second one (exe slip).
    Image d(s.services), e(s.services);
    s.show(c, kPlain), s.show(d, kPlain), s.show(e, kPlain);
    c.setNegative(true);
    c.swapWith(d);
    CHECK(d.negative);
    a.swapWith(e);
    CHECK(e.negative);
}

void refs() {
    // Kanon.exe 0x140126000, 0x140126400, 0x1401264c0: another one's picture at a place of its own.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra}) {
        Stage s(game);
        Image i(s.services);
        ImageRef ref(s.services);
        ref.refer(i);
        CHECK_EQ(ref.stateNow(), -1);
        CHECK(!ref.source);
        s.show(i, kPlain);
        i.setPlace(5, 6), i.setSize(60, 40);
        ref.refer(i);
        CHECK_EQ(ref.stateNow(), 5);
        CHECK(ref.texture == &i.textures[0]);
        CHECK(!ref.textures[0]);
        CHECK_EQ(ref.width, 60.0f);
        CHECK_EQ(ref.place[0].x.value(), 5.0f);
        ref.setPlace(70, 80);
        i.setSize(30, 20);
        ref.follow(i);
        CHECK_EQ(ref.width, 30.0f);
        CHECK_EQ(ref.place[0].x.value(), 70.0f);
        i.drop();
        CHECK_EQ(ref.stateNow(), -1);  // its picture is the other one's
        ref.drop();
        CHECK(!ref.source);
        CHECK(ref.texture == nullptr);
    }
}

}  // namespace

namespace luca_tests {

void imageTests() {
    loading();
    oneLanguage();
    rows();
    asked();
    sourceInParts();
    setters();
    centres();
    tones();
    copies();
    refs();
}

}  // namespace luca_tests
