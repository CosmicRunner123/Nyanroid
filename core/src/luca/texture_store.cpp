#include "nyan/luca/texture_store.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <iterator>
#include <mutex>
#include <span>
#include <string>
#include <thread>

#include "nyan/common/error.hpp"
#include "nyan/luca/cz_image.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/png_cache.hpp"
#include "nyan/luca/render_picture.hpp"
#include "stb_image.h"

namespace nyan::luca {

TextureRules textureRulesFor(LucaGame game) {
    TextureRules r;
    switch (game) {
    case LucaGame::Unknown: break;
    case LucaGame::LittleBusters: r.toneTableName = 0x76885c, r.toneFormula = false, r.threeSolids = true; break;
    case LucaGame::Harmonia:
        r.toneTableName = ExeImage::kHere | 0x140473750, r.toneSource = ExeImage::kHere | 0x14047ebb8, r.toneFormula = false;
        break;
    case LucaGame::Kanon: r.toneTableName = 0x14048a1c0, r.toneFileNames = 0x140497e10; break;
    case LucaGame::KousaiToshi:
        r.toneTableName = ExeImage::kHere | 0x140503b40, r.toneTableFrom = 1, r.toneFormula = false;
        break;
    case LucaGame::Cartagra: r.solidRed = 0xff0000aa, r.toneFileNames = 0x140507f30; break;
    case LucaGame::SnowGlobe:
        r.toneTableName = ExeImage::kHere | 0x1404963d8, r.toneFileNames = ExeImage::kHere | 0x1404a4890;
        break;
    case LucaGame::Air: r.toneTableName = 0x140482360, r.toneFileNames = 0x140490220; break;
    case LucaGame::Lunaria: r.toneTableName = 0x1404871f0, r.toneFileNames = 0x140493720; break;
    // The strings are in the plain sections of both; the rest as LUNARiA.exe and Kanon.exe have it.
    case LucaGame::Loopers: r.toneTableName = 0x140412e78, r.toneFileNames = 0x14043a0d0; break;
    case LucaGame::SummerPocketsRB: r.toneTableName = 0x1406e5590, r.toneTableFirst = true; break;
    }
    return r;
}

// ---- TextureRef

struct TextureRef::Record {
    int picture = 0;  // 0: made here
    bool sheet = false;
    bool promised = false;  // promiseGlyphs()
    uint32_t id = 0, palette = 0;  // of the renderer
    int width = 0, height = 0;
    int8_t format = kFormatColor;
    PicturePlace place;
    uint64_t bytes = 0;  // +0x10
    int refs = 0;        // +0xc
    uint64_t askedAt = 0;  // the frame in which somebody was last told that it is there
    Bytes pixels, colors;  // of one made here, in case it must be made again
    std::list<std::shared_ptr<Record>>::iterator at;  // in order_, with an id
};

void TextureRef::dropMargins(bool canvas) {
    if (!held_) return;
    PicturePlace& p = held_->place;
    p.left = p.top = 0;
    if (canvas) p.canvasWidth = static_cast<int16_t>(width()), p.canvasHeight = static_cast<int16_t>(height());
}

const PicturePlace& TextureRef::place() const {
    static const PicturePlace kNone;
    return held_ ? held_->place : kNone;
}

bool TextureRef::playsOnce() const { return moving() && !held_->alive.expired() && held_->store->movies().playsOnce(held_->movie); }
void TextureRef::holdMovie() const {
    if (moving() && !held_->alive.expired()) held_->store->movies().pause(held_->movie);
}

void TextureRef::close() {
    if (!held_) return;
    if (!held_->alive.expired()) held_->store->letGo(*held_);
    held_.reset();
}

// ---- TextureStore

// Reads the promised glyph sheets, one after another, on a thread of its own. The loader has no part in it: what waits there
// is seen by the engine (Loader::resting() and others).
class TextureStore::SheetReader {
public:
    SheetReader(const GameFiles& files, bool threads) : files_(files), threads_(threads) {}
    ~SheetReader() {
        {
            std::lock_guard hold(lock_);
            stop_ = true;
        }
        wake_.notify_all();
        if (thread_.joinable()) thread_.join();
    }

    void ask(int sheet) {
        if (!threads_) return;
        {
            std::lock_guard hold(lock_);
            asked_.push_back(sheet);
        }
        if (!thread_.joinable()) thread_ = std::thread([this] { work(); });
        wake_.notify_one();
    }
    // What has been asked for, if it is there.
    std::shared_ptr<const CzImage> take(int sheet) {
        std::lock_guard hold(lock_);
        return taken(sheet);
    }
    // The sheet, whatever it takes. One that can't be read has no pixels.
    std::shared_ptr<const CzImage> now(int sheet) {
        {
            std::unique_lock hold(lock_);
            std::erase(asked_, sheet);
            done_.wait(hold, [&] { return reading_ != sheet; });
            if (auto image = taken(sheet)) return image;
        }
        return read(sheet, std::max(2u, std::thread::hardware_concurrency() / 2));
    }
    // Nobody wants it any more.
    void forget(int sheet) {
        std::unique_lock hold(lock_);
        std::erase(asked_, sheet);
        done_.wait(hold, [&] { return reading_ != sheet; });
        read_.erase(sheet);
    }

private:
    std::shared_ptr<const CzImage> taken(int sheet) {
        const auto it = read_.find(sheet);
        if (it == read_.end()) return nullptr;
        auto image = std::move(it->second);
        read_.erase(it);
        return image;
    }
    std::shared_ptr<const CzImage> read(int sheet, unsigned threads) const {
        auto image = std::make_shared<CzImage>();
        try {
            CzRules rules;
            rules.early = files_.rules().earlyPictures;
            decodeCz(files_.read(FileKind::Fonts, sheet), *image, threads, rules);
        } catch (const std::exception&) {
            image->pixels.clear();
        }
        return image;
    }
    void work() {
        std::unique_lock hold(lock_);
        for (;;) {
            wake_.wait(hold, [&] { return stop_ || !asked_.empty(); });
            if (stop_) return;
            const int sheet = reading_ = asked_.front();
            asked_.pop_front();
            hold.unlock();
            auto image = read(sheet, 1);
            hold.lock();
            read_[sheet] = std::move(image);
            reading_ = 0;
            done_.notify_all();
        }
    }

    const GameFiles& files_;
    const bool threads_;
    std::mutex lock_;
    std::condition_variable wake_, done_;
    std::deque<int> asked_;
    std::unordered_map<int, std::shared_ptr<const CzImage>> read_;
    int reading_ = 0;
    bool stop_ = false;
    std::thread thread_;
};

TextureStore::TextureStore(Services& services, TextureRules rules, VideoDecoderMaker decoders, bool threads)
    : services_(services), rules_(rules), limit_(limitFor(services.width, services.height, littleMemory())),
      movies_(services, [this] { return newNumber(); }, std::move(decoders), threads), threads_(threads) {}

TextureStore::~TextureStore() {
    sheetReader_.reset();
    for (TextureRef& t : tones_) t.close();
    alive_.reset();
    for (const auto& r : order_) destroyLater(r->id), destroyLater(r->palette);
    for (const auto& [id, r] : sheets_)
        if (made(*r)) destroyLater(r->id), destroyLater(r->palette);
    for (const auto& weak : others_) {
        if (const auto r = weak.lock()) destroyLater(r->id), destroyLater(r->palette);
    }
    for (const uint32_t id : doomed_) services_.host->destroyPicture(id);
    for (const RenderTarget& t : doomedTargets_) services_.host->destroyTarget(t);
}

void TextureStore::log(const std::string& line) const {
    if (services_.host) services_.host->log("Luca System: " + line);
}

// Kanon.exe 0x1402b6740 (GlobalMemoryStatusEx: less than 1024 MiB of ullAvailPhys). Linux and Android say the same in kB.
bool TextureStore::littleMemory() {
    std::ifstream in("/proc/meminfo");
    std::string name, unit;
    uint64_t kilobytes = 0;
    while (in >> name >> kilobytes) {
        if (name == "MemAvailable:") return kilobytes >> 10 < 0x400;
        std::getline(in, unit);
    }
    return false;
}

uint64_t TextureStore::limitFor(int width, int height, bool littleMemory) {
    const uint64_t unit = littleMemory ? 0x40000 : 0x100000;
    return unit * static_cast<uint64_t>(((width << 7) / 0x500 * height) / 0x2d0);
}

// ---- records (Kanon.exe 0x1402a0be0, 0x1402a1120)

// A picture that was drawn in a pass must stay until the pass has been run.
void TextureStore::destroyLater(uint32_t id) {
    if (id) doomed_.push_back(id);
}

void TextureStore::destroyLater(const RenderTarget& target) {
    if (!target.id) return;
    doomedTargets_.push_back(target);
    doomedTargets_.back().texture.render = nullptr;  // it pointed into the owner
}

void TextureStore::sweep() {
    if (doomed_.empty() && doomedTargets_.empty()) return;
    if (services_.canvas) {
        if (services_.canvas->inPass()) return;
        services_.host->run(services_.canvas->takePasses());
    }
    for (const uint32_t id : doomed_) services_.host->destroyPicture(id);
    doomed_.clear();
    for (const RenderTarget& t : doomedTargets_) services_.host->destroyTarget(t);
    doomedTargets_.clear();
}

// A promised sheet is in the renderer from its first rows on.
bool TextureStore::made(const Record& r) const {
    const auto it = late_.find(r.id);
    return it == late_.end() || it->second.rows > 0;
}

void TextureStore::drop(const std::shared_ptr<Record>& r) {
    const std::shared_ptr<Record> hold = r;
    bytes_ -= hold->bytes;
    if (made(*hold)) destroyLater(hold->id), destroyLater(hold->palette);
    if (hold->sheet) {
        if (late_.erase(hold->id) != 0 && sheetReader_) sheetReader_->forget(hold->picture);
        if (const auto it = sheets_.find(hold->picture); it != sheets_.end() && it->second == hold) sheets_.erase(it);
    } else if (hold->picture) {
        order_.erase(hold->at);
        if (const auto it = byPicture_.find(hold->picture); it != byPicture_.end() && it->second == hold) byPicture_.erase(it);
        if (services_.loader) services_.loader->textureGone(hold->picture);
    }
}

bool TextureStore::hasPicture(int picture) const {
    const auto it = byPicture_.find(picture);
    if (it == byPicture_.end()) return false;
    it->second->askedAt = frame_;
    return true;
}

// (The exe needs no such care: the file of a texture that goes is still there. The port's loader has given it back.)
void TextureStore::makeRoom(uint64_t bytes) {
    if (limit_ == 0) return;
    for (auto at = order_.begin(); at != order_.end() && bytes_ + bytes >= limit_;) {
        const std::shared_ptr<Record> r = *at++;
        if (r->refs == 0 && r->askedAt + 1 < frame_) drop(r);
    }
    sweep();
}

void TextureStore::upload(const Record& r, const uint8_t* pixels, const uint8_t* palette) {
    services_.host->createPicture(r.id, r.width, r.height, r.format, pixels);
    if (r.palette) services_.host->createPicture(r.palette, 256, 1, kFormatColor, palette);
}

std::shared_ptr<TextureStore::Record> TextureStore::make(int picture, int width, int height, int8_t format, const uint8_t* pixels,
                                                         const uint8_t* palette, bool later) {
    if (width <= 0 || height <= 0 || width > 0x7fff || height > 0x7fff) fail("Luca System: a texture of a wrong size");
    const int bits = format < 0 ? -format : format;
    uint64_t bytes = static_cast<uint64_t>(width) * static_cast<uint64_t>(bits) * static_cast<uint64_t>(height) / 8;
    if (palette) bytes += 0x400;
    bytes = std::max<uint64_t>(bytes, 0x10000);
    makeRoom(bytes);

    auto r = std::make_shared<Record>();
    r->picture = picture;
    r->id = newNumber();
    if (palette) r->palette = newNumber();
    r->width = width, r->height = height, r->format = format;
    r->place.shownWidth = r->place.canvasWidth = static_cast<int16_t>(width);
    r->place.shownHeight = r->place.canvasHeight = static_cast<int16_t>(height);
    r->bytes = bytes;
    r->promised = later;
    if (!later) upload(*r, pixels, palette);
    bytes_ += bytes;
    if (!picture) {
        const size_t size = static_cast<size_t>(width) * static_cast<size_t>(height) * (format == kFormatColor ? 4 : 1);
        if (pixels) r->pixels.assign(pixels, pixels + size);
        else r->pixels.assign(size, 0);
        if (palette) r->colors.assign(palette, palette + 0x400);
        std::erase_if(others_, [](const auto& weak) { return weak.expired(); });
        others_.push_back(r);
    }
    return r;
}

// Kanon.exe 0x14029e9a0, CARTAGRA.exe 0x1403031e0.
std::shared_ptr<TextureStore::Record> TextureStore::make(int picture, const CzImage& image, int8_t format) {
    const CzHeader& h = image.header;
    auto r = make(picture, h.width, h.height, format, image.pixels.data(),
                  image.format == CzFormat::Color ? nullptr : image.palette.data());
    r->place = placeOf(h);
    return r;
}

PicturePlace TextureStore::placeOf(const CzHeader& h) {
    PicturePlace p;
    p.left = static_cast<int16_t>(h.left), p.top = static_cast<int16_t>(h.top);
    p.shownWidth = static_cast<int16_t>(h.shownWidth), p.shownHeight = static_cast<int16_t>(h.shownHeight);
    p.canvasWidth = static_cast<int16_t>(h.canvasWidth), p.canvasHeight = static_cast<int16_t>(h.canvasHeight);
    p.hasAnchor = h.canvasWidth != 0 && h.canvasHeight != 0;
    p.anchorX = static_cast<int16_t>(h.anchorX), p.anchorY = static_cast<int16_t>(h.anchorY);
    return p;
}

// ---- holders

// Whether a picture nobody holds any more goes at once.
bool TextureStore::goesAtOnce(const Record& r) const {
    if (r.picture == 0 || r.sheet || limit_ == 0) return true;
    const auto it = byPicture_.find(r.picture);  // forget() has taken its id
    return it == byPicture_.end() || it->second.get() != &r;
}

void TextureStore::letGo(Held& held) {
    movies_.close(held.movie);
    if (held.record) {
        const std::shared_ptr<Record> r = std::move(held.record);
        held.record.reset();
        if (--r->refs == 0 && goesAtOnce(*r)) drop(r);
    }
    if (held.kept && services_.loader) {
        for (int i = 0; i < held.count; ++i) services_.loader->release(FileKind::Images, held.picture + i);
    }
    held.kept = false;
}

TextureStore::Held& TextureStore::fresh(TextureRef& ref) {
    ref.close();
    ref.held_ = std::make_unique<Held>();
    ref.held_->store = this;
    ref.held_->alive = alive_;
    return *ref.held_;
}

void TextureStore::assign(Held& held, std::shared_ptr<Record> r) {
    ++r->refs;
    if (r->picture && !r->sheet) order_.splice(order_.end(), order_, r->at);
    if (held.record) {
        const std::shared_ptr<Record> old = std::move(held.record);
        if (--old->refs == 0 && goesAtOnce(*old)) drop(old);
    }
    Texture& t = held.texture;
    t = {};
    t.id = r->id;
    t.use = newNumber();
    t.palette = r->palette;
    t.width = static_cast<int16_t>(r->width), t.height = static_cast<int16_t>(r->height);
    t.format = r->format;
    held.place = r->place;
    held.record = std::move(r);
}

// ---- files

std::shared_ptr<const LoadedFile> TextureStore::read(FileKind kind, int id) {
    if (services_.loader) return services_.loader->read(kind, id);
    if (!services_.files || !services_.files->has(kind, id)) return nullptr;
    auto file = std::make_shared<LoadedFile>();
    file->kind = kind;
    file->id = id;
    std::shared_ptr<const RandomAccessFile> stored = services_.files->open(kind, id);
    if (kind == FileKind::Images && stored->size() >= 4 && isBgMovie(stored->readAt(0, 4))) {
        file->movie = readBgMovie(*stored);
        file->file = std::move(stored);
    } else {
        file->data = stored->readAll();
    }
    return file;
}

// What the exe makes of a decoded PNG (Kanon.exe 0x14029d050): without an alpha channel it is opaque, a palette's alpha is
// the file's.
static Bytes toRgba(const ThumbnailImage& image) {
    const size_t count = static_cast<size_t>(image.width) * static_cast<size_t>(image.height);
    Bytes out(count * 4);
    const uint8_t* from = image.pixels.data();
    for (size_t i = 0; i < count; ++i, from += image.channels) {
        uint8_t* to = &out[i * 4];
        if (image.channels == 1) {
            const size_t place = *from;
            const std::array<uint8_t, 4> color = place < image.palette.size() ? image.palette[place] : std::array<uint8_t, 4>{0, 0, 0, 255};
            std::copy(color.begin(), color.end(), to);
        } else {
            std::copy(from, from + 3, to);
            to[3] = image.channels == 4 ? from[3] : 255;
        }
    }
    return out;
}

// ---- made before they are opened

static int8_t formatOf(const CzImage& image) {
    const int8_t format = static_cast<int8_t>(image.format);
    return format != kFormatColor && format != kFormatAlpha ? kFormatIndexed : format;  // 4 bits have become 8
}

PictureAhead::~PictureAhead() {
    if (store && !taken && !alive.expired()) store->destroyAhead(*this);
}

uint64_t TextureStore::aheadLosses(const PictureAhead& ahead) { return ahead.losses; }

void TextureStore::destroyAhead(const PictureAhead& ahead) {
    if (!stillThere(ahead)) return;
    destroyLater(ahead.id);
    destroyLater(ahead.palette);
}

void TextureStore::aheadRows(PictureAhead& ahead, const CzImage& image, int rows) {
    const size_t pitch = static_cast<size_t>(ahead.header.width) * image.bytesPerPixel();
    services_.host->updatePicture(ahead.id, 0, ahead.rows, ahead.header.width, rows, image.pixels.data() + static_cast<size_t>(ahead.rows) * pitch, static_cast<int>(pitch));
    ahead.rows += rows;
}

bool TextureStore::makeAhead(std::shared_ptr<const LoadedFile>& file, size_t& bytes) {
    if (!file->picture || !file->packed) return true;
    const CzImage& image = *file->picture;
    const CzHeader& h = image.header;
    if (h.width <= 0 || h.height <= 0 || h.width > 0x7fff || h.height > 0x7fff) return true;  // opening it says so
    const size_t pitch = static_cast<size_t>(h.width) * image.bytesPerPixel();
    if (image.pixels.size() != pitch * static_cast<size_t>(h.height)) return true;
    if (bytes == 0) return false;
    if (!file->ahead || !stillThere(*file->ahead)) {
        auto ahead = std::make_shared<PictureAhead>();
        ahead->store = this;
        ahead->alive = alive_;
        ahead->losses = losses_;
        ahead->format = formatOf(image);
        ahead->header = h;
        ahead->id = newNumber();
        services_.host->createPicture(ahead->id, h.width, h.height, ahead->format, nullptr);
        if (image.format != CzFormat::Color) {
            ahead->palette = newNumber();
            services_.host->createPicture(ahead->palette, 256, 1, kFormatColor, image.palette.data());
        }
        file->ahead = std::move(ahead);
    }
    PictureAhead& ahead = *file->ahead;
    const int rows = static_cast<int>(std::min<size_t>(std::max<size_t>(bytes / pitch, 1), static_cast<size_t>(h.height - ahead.rows)));
    aheadRows(ahead, image, rows);
    bytes -= std::min(bytes, static_cast<size_t>(rows) * pitch);
    if (!ahead.complete()) return false;
    auto made = std::make_shared<LoadedFile>();
    made->kind = file->kind;
    made->id = file->id;
    made->packed = file->packed;
    made->rules = file->rules;
    made->ahead = file->ahead;
    file = std::move(made);
    return true;
}

// Takes over what has been made of it, and makes the rest. nullptr if nothing has been.
std::shared_ptr<TextureStore::Record> TextureStore::fromAhead(int id, const LoadedFile& file) {
    if (!file.ahead || file.ahead->taken || !stillThere(*file.ahead)) return nullptr;
    PictureAhead& ahead = *file.ahead;
    if (!ahead.complete()) aheadRows(ahead, *file.picture, ahead.header.height - ahead.rows);
    static constexpr uint8_t kNoPalette[0x400] = {};
    auto r = make(id, ahead.header.width, ahead.header.height, ahead.format, nullptr, ahead.palette ? kNoPalette : nullptr, true);
    r->promised = false;
    r->id = ahead.id;
    r->palette = ahead.palette;
    r->place = placeOf(ahead.header);
    ahead.taken = true;
    return r;
}

// Kanon.exe 0x14029d050, CARTAGRA.exe 0x140301500, without the movies. nullptr if it is no picture.
std::shared_ptr<TextureStore::Record> TextureStore::fromFile(int id, const LoadedFile& file, FileKind kind) {
    if (!file.error.empty()) return nullptr;  // the loader has said so
    if (kind == FileKind::Images && id > 0) {
        if (auto r = fromAhead(id, file)) return r;
    }
    CzImage decoded;
    const auto began = std::chrono::steady_clock::now();
    const CzImage* image = file.image(decoded);
    decodingTime_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    if (image) {
        int8_t format = formatOf(*image);
        if (kind == FileKind::Fonts && format == kFormatIndexed) format = kFormatAlpha;
        return make(id, *image, format);
    }
    static constexpr uint8_t kPng[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    if (file.data.size() < sizeof kPng || !std::equal(kPng, kPng + sizeof kPng, file.data.begin())) return nullptr;
    if (const auto image = pngCache_ && id > 0 ? pngCache_->take(id) : nullptr)
        return make(id, image->width, image->height, kFormatColor, toRgba(*image).data(), nullptr);
    int width = 0, height = 0, channels = 0;
    const std::unique_ptr<uint8_t, void (*)(void*)> pixels(
        stbi_load_from_memory(file.data.data(), static_cast<int>(file.data.size()), &width, &height, &channels, 4), stbi_image_free);
    if (!pixels) return nullptr;
    return make(id, width, height, kFormatColor, pixels.get(), nullptr);
}

std::shared_ptr<TextureStore::Record> TextureStore::picture(int id, const LoadedFile* file) {
    if (const auto it = byPicture_.find(id); it != byPicture_.end()) return it->second;
    std::shared_ptr<Record> r;
    try {
        if (file) r = fromFile(id, *file, FileKind::Images);
    } catch (const std::exception& e) {
        log("picture " + std::to_string(id) + ": " + e.what());
    }
    if (!r) return nullptr;
    r->at = order_.insert(order_.end(), r);
    byPicture_[id] = r;
    if (services_.loader) services_.loader->opened(FileKind::Images, id);
    return r;
}

void TextureStore::scaleMovie(Held& held) {
    const std::array<float, 2> scale = movies_.scale(held.movie);
    held.texture.scaleX = scale[0], held.texture.scaleY = scale[1];
}

bool TextureStore::openMovie(TextureRef& ref, const LoadedFile& file, bool copy) {
    Held& held = fresh(ref);
    const BgMovie& h = *file.movie;
    if (!movies_.open(held.movie, {file.id, h, file.file}, copy)) {
        ref.close();
        return false;
    }
    held.picture = file.id;
    held.count = 1;
    held.movieBlend = h.option;
    const RenderTarget* target = movies_.target(held.movie);
    held.texture = target->texture;
    held.texture.render = target;
    scaleMovie(held);
    PicturePlace& p = held.place;
    p.shownWidth = static_cast<int16_t>(h.shownWidth), p.shownHeight = static_cast<int16_t>(h.shownHeight);
    p.canvasWidth = static_cast<int16_t>(h.width), p.canvasHeight = static_cast<int16_t>(h.height);
    p.anchorX = static_cast<int16_t>(h.anchorX), p.anchorY = static_cast<int16_t>(h.anchorY);
    return true;
}

bool TextureStore::openFiles(TextureRef& ref, int id, int count, bool now, bool copyMovie) {
    if (!services_.files) return false;
    const GameFiles& files = *services_.files;
    if (id <= 0 || id > 0xffff) return false;
    count = std::max(count, 1);
    for (int i = 0; i < count; ++i) {
        if (!files.has(FileKind::Images, id + i)) return false;
        if (!now && services_.loader && !services_.loader->loaded(FileKind::Images, id + i)) return false;
    }
    if (ref && ref.picture() == id) return true;

    // The row's files are kept before the old one's are let go: they may be the same.
    const bool kept = count > 1 && services_.loader;
    if (kept) {
        for (int i = 0; i < count; ++i) {
            if (now) services_.loader->read(FileKind::Images, id + i);
            services_.loader->keep(FileKind::Images, id + i);
        }
    }
    const auto letFilesGo = [&] {
        for (int i = 0; kept && i < count; ++i) services_.loader->release(FileKind::Images, id + i);
    };
    std::shared_ptr<const LoadedFile> file;
    try {
        if (!hasPicture(id)) file = read(FileKind::Images, id);
        if (file && file->movie) {
            const bool opened = openMovie(ref, *file, copyMovie);
            letFilesGo();
            return opened;
        }
    } catch (const std::exception& e) {
        log("picture " + std::to_string(id) + ": " + e.what());
        file = nullptr;
    }
    const std::shared_ptr<Record> r = picture(id, file.get());
    if (!r) {
        // As the exe has it: there is nothing to wait for, and nothing to show.
        if (file && file->error.empty()) log("picture " + std::to_string(id) + " can't be opened");
        ref.close();
        letFilesGo();
        return true;
    }
    Held& held = fresh(ref);
    held.picture = id;
    held.count = count;
    held.kept = kept;
    assign(held, r);
    return true;
}

bool TextureStore::open(TextureRef& ref, int picture, int count) { return openFiles(ref, picture, count, false, false); }
bool TextureStore::openNow(TextureRef& ref, int picture, int count) { return openFiles(ref, picture, count, true, false); }

bool TextureStore::openGlyphs(TextureRef& ref, int sheet) {
    if (ref && ref.held_->record && ref.held_->record->sheet && ref.picture() == sheet) return true;
    if (!services_.files || !services_.files->has(FileKind::Fonts, sheet)) return false;
    std::shared_ptr<Record> r;
    if (const auto it = sheets_.find(sheet); it != sheets_.end()) {
        r = it->second;
    } else {
        if (services_.loader && !services_.loader->loaded(FileKind::Fonts, sheet)) return false;
        try {
            if (const auto file = read(FileKind::Fonts, sheet)) r = fromFile(sheet, *file, FileKind::Fonts);
        } catch (const std::exception& e) {
            log("glyph sheet " + std::to_string(sheet) + ": " + e.what());
        }
        if (!r) return false;
        r->sheet = true;
        sheets_[sheet] = r;
        if (services_.loader) services_.loader->opened(FileKind::Fonts, sheet);
    }
    Held& held = fresh(ref);
    held.picture = sheet;
    held.count = 1;
    assign(held, std::move(r));
    return true;
}

bool TextureStore::promiseGlyphs(TextureRef& ref, int sheet) {
    if (!services_.files || !services_.host->preparesPictures() || sheets_.contains(sheet) || !services_.files->has(FileKind::Fonts, sheet)) return false;
    CzHeader h;
    try {
        const std::shared_ptr<const RandomAccessFile> file = services_.files->open(FileKind::Fonts, sheet);
        h = readCzHeader(file->readAt(0, static_cast<size_t>(std::min<uint64_t>(file->size(), 0x40))));
    } catch (const std::exception&) {
        return false;
    }
    if ((h.bitsPerPixel() != 8 && h.bitsPerPixel() != 4) || h.width <= 0 || h.height <= 0) return false;
    static constexpr uint8_t kNoPalette[0x400] = {};
    const std::shared_ptr<Record> r = make(sheet, h.width, h.height, kFormatAlpha, nullptr, kNoPalette, true);
    r->place = placeOf(h);
    r->sheet = true;
    sheets_[sheet] = r;
    late_[r->id] = {r.get(), false, nullptr, 0};
    Held& held = fresh(ref);
    held.picture = sheet;
    held.count = 1;
    assign(held, r);
    return true;
}

void TextureStore::expectGlyphs(int sheet) {
    const auto it = sheets_.find(sheet);
    if (it == sheets_.end()) return;
    const auto late = late_.find(it->second->id);
    if (late == late_.end() || late->second.expected) return;
    late->second.expected = true;
    if (!sheetReader_) sheetReader_ = std::make_unique<SheetReader>(*services_.files, threads_);
    sheetReader_->ask(sheet);
}

// Up to `rows` more rows of it. One that can't be read stays empty, as its characters then are.
void TextureStore::makeLate(Late& late, int rows) {
    const Record& r = *late.record;
    const bool good = late.image->pixels.size() == static_cast<size_t>(r.width) * static_cast<size_t>(r.height);
    if (late.rows == 0) {
        if (!good) log("glyph sheet " + std::to_string(r.picture) + " can't be read");
        services_.host->createPicture(r.palette, 256, 1, kFormatColor, late.image->palette.data());
        services_.host->createPicture(r.id, r.width, r.height, r.format, nullptr);
    }
    rows = std::min(rows, r.height - late.rows);
    if (good && rows > 0)
        services_.host->updatePicture(r.id, 0, late.rows, r.width, rows, late.image->pixels.data() + static_cast<size_t>(late.rows) * static_cast<size_t>(r.width), r.width);
    late.rows = good ? late.rows + rows : r.height;
}

void TextureStore::prepare(const std::vector<DrawPass>& passes) {
    if (late_.empty()) return;
    for (const DrawPass& pass : passes) {
        for (const DrawCommand& c : pass.commands) {
            const auto it = late_.find(c.texture[0]);
            if (it == late_.end()) continue;
            if (!sheetReader_) sheetReader_ = std::make_unique<SheetReader>(*services_.files, threads_);
            Late& late = it->second;
            if (!late.image) late.image = sheetReader_->now(late.record->picture);
            makeLate(late, late.record->height);
            late_.erase(it);
        }
    }
}

// Of what a thread has read, as much in each frame as the frame doesn't feel.
void TextureStore::makeExpected() {
    constexpr int64_t kBytes = 3 << 20;
    int64_t left = kBytes;
    for (auto at = late_.begin(); at != late_.end() && left > 0;) {
        const auto it = at++;
        Late& late = it->second;
        if (!late.expected) continue;
        if (!late.image) late.image = sheetReader_->take(late.record->picture);
        if (!late.image) continue;
        const int rows = std::max<int>(1, static_cast<int>(left / late.record->width)), before = late.rows;
        makeLate(late, rows);
        left -= static_cast<int64_t>(late.rows - before) * late.record->width;
        if (late.rows >= late.record->height) late_.erase(it);
    }
}

bool TextureStore::show(TextureRef& ref, int number) {
    if (!ref || number < 0 || number >= ref.held_->count) return false;
    Held& held = *ref.held_;
    const int id = held.picture + number;
    if (held.shown == id) return false;
    held.shown = id;
    if (!held.record || held.record->picture == id) return false;
    std::shared_ptr<const LoadedFile> file;
    if (!hasPicture(id)) file = read(FileKind::Images, id);
    if (auto r = picture(id, file.get())) {
        assign(held, std::move(r));
        return true;
    }
    return false;
}

void TextureStore::copy(TextureRef& to, const TextureRef& from) {
    if (&to == &from) return;
    if (!from || from.picture() == 0) return to.close();
    const Held& source = *from.held_;
    if (from.moving()) {
        const auto file = read(FileKind::Images, source.picture);
        if (!file || !file->movie || !openMovie(to, *file, true)) to.close();
        return;
    }
    if (source.kept && services_.loader) {
        for (int i = 0; i < source.count; ++i) services_.loader->keep(FileKind::Images, source.picture + i);
    }
    // The new one is held before the old one goes.
    const std::shared_ptr<Record> r = source.kept ? picture(source.picture, read(FileKind::Images, source.picture).get()) : source.record;
    const int id = source.picture, count = source.count, shown = source.kept ? 0 : source.shown;
    const bool kept = source.kept, wrap = !kept && source.texture.wrap;
    Held& held = fresh(to);
    held.picture = id;
    held.count = count;
    held.shown = shown;
    held.kept = kept;
    if (!r) return to.close();
    assign(held, r);
    if (!kept) held.place = from.place();  // as it is now: dropMargins()
    held.texture.wrap = wrap;
}

bool TextureStore::update(TextureRef& ref) {
    if (!ref.moving()) return bool(ref);
    if (movies_.step(ref.held_->movie)) {
        scaleMovie(*ref.held_);
        return true;
    }
    ref.close();
    return false;
}

// ---- made here

void TextureStore::create(TextureRef& ref, int width, int height, int8_t format, const uint8_t* pixels, const uint8_t* palette) {
    const auto r = make(0, width, height, format, pixels, palette);
    Held& held = fresh(ref);
    held.count = 1;
    assign(held, r);
}

void TextureStore::create(TextureRef& ref, const CzImage& image) {
    const auto r = make(0, image, static_cast<int8_t>(image.format));
    Held& held = fresh(ref);
    held.count = 1;
    assign(held, r);
}

bool TextureStore::createFromFile(TextureRef& ref, ByteSpan data) {
    LoadedFile file;
    file.data.assign(data.begin(), data.end());
    std::shared_ptr<Record> r;
    try {
        r = fromFile(0, file, FileKind::Images);
    } catch (const std::exception& e) {
        log(std::string("a picture: ") + e.what());
    }
    if (!r) {
        ref.close();
        return false;
    }
    Held& held = fresh(ref);
    held.count = 1;
    assign(held, r);
    return true;
}

void TextureStore::write(TextureRef& ref, int x, int y, int width, int height, const uint8_t* pixels, int pitch) {
    if (!ref || !ref.held_->record || ref.held_->record->picture != 0) fail("Luca System: only a picture made here can be written into");
    Record& r = *ref.held_->record;
    if (x < 0 || y < 0 || width <= 0 || height <= 0 || x + width > r.width || y + height > r.height)
        fail("Luca System: writing outside of a texture");
    if (services_.canvas) services_.host->run(services_.canvas->takePasses());
    services_.host->updatePicture(r.id, x, y, width, height, pixels, pitch);
    const size_t pixel = r.format == kFormatColor ? 4 : 1;
    for (int row = 0; row < height; ++row) {
        const uint8_t* from = pixels + static_cast<ptrdiff_t>(row) * pitch;
        std::copy(from, from + static_cast<size_t>(width) * pixel,
                  r.pixels.begin() + static_cast<ptrdiff_t>((static_cast<size_t>(y + row) * static_cast<size_t>(r.width) + static_cast<size_t>(x)) * pixel));
    }
}

// ---- tone curves

void TextureStore::setTone(int index, const Bytes& curves) {
    Bytes texels(256 * 4);
    for (size_t i = 0; i < 256; ++i) {
        for (size_t c = 0; c < 3; ++c) texels[i * 4 + c] = curves[c * 256 + i];
        texels[i * 4 + 3] = 255;
    }
    create(tones_[static_cast<size_t>(index)], 256, 1, kFormatColor, texels.data());
    toneBytes_[static_cast<size_t>(index)] = curves;
}

void TextureStore::loadToneCurves() {
    constexpr int kSize = 256, kCurves = 3 * kSize;
    const auto file = [this](uint64_t address) {
        try {
            const std::string name = services_.exe->string(address);
            if (const auto id = services_.files->find(FileKind::Images, name)) return services_.files->read(FileKind::Images, *id);
        } catch (const std::exception& e) {
            log(std::string("tone curves: ") + e.what());
        }
        return Bytes();
    };
    const bool known = services_.exe && services_.files && identifyExe(*services_.exe).knownBuild;
    if (known && rules_.toneTableName) {
        // i32 number of offsets, i32 number of curves, the offsets; the engine looks at the first 256.
        const Bytes data = file(rules_.toneTableName);
        for (size_t i = 0; i < 256 && 8 + 4 * i + 4 <= data.size(); ++i) {
            const uint32_t at = readLE32(data.data() + 8 + 4 * i);
            if (at == 0 || at > data.size() || data.size() - at < 0x40 + kCurves) continue;
            const int number = static_cast<int>(i) + rules_.toneTableFrom;
            if (number < 256) setTone(number, Bytes(data.begin() + at + 0x40, data.begin() + at + 0x40 + kCurves));
        }
    }
    if (known && rules_.toneFileNames) {
        for (int i = 0; i < 2; ++i) {
            const Bytes data = file(services_.exe->pointer(rules_.toneFileNames + static_cast<uint64_t>(i) * services_.exe->pointerSize()));
            if (data.size() >= kCurves) setTone(1 + i, Bytes(data.begin(), data.begin() + kCurves));
        }
    }
    if (known && rules_.toneSource) {
        const Bytes data = file(rules_.toneSource);
        constexpr struct {
            int number;
            double exponent, most;
        } kMade[] = {{1, 0.9, 255.0}, {10, 10.0, 28.0}, {11, 1.5, 64.0}, {12, 1.0, 96.0}, {13, 1.0, 108.0}, {14, 1.0, 108.0}, {15, 0.9, 200.0}};
        for (const auto& made : kMade) {
            if (data.size() < kSize) break;
            Bytes curves(kCurves);
            for (int i = 0; i < kSize; ++i) {
                const double v = std::pow(static_cast<double>(data[static_cast<size_t>(i)]), made.exponent);
                const auto level = static_cast<uint8_t>(static_cast<int>(v * made.most / std::pow(255.0, made.exponent)));
                for (int c = 0; c < 3; ++c) curves[static_cast<size_t>(c * kSize + i)] = level;
                if (made.number == 10) curves[static_cast<size_t>(i)] = level >> 1;  // the red
            }
            setTone(made.number, curves);
        }
    }
    if (!rules_.toneFormula || (rules_.toneTableFirst && tones_[3])) return;
    Bytes brighter(kCurves);
    for (int i = 0; i < kSize; ++i) {
        const int v = static_cast<int>(std::pow(static_cast<double>(i), 0.5) * 255.0 / std::pow(255.0, 0.5));
        for (int c = 0; c < 3; ++c) brighter[static_cast<size_t>(c * kSize + i)] = static_cast<uint8_t>(v);
    }
    setTone(3, brighter);
}

const Texture* TextureStore::toneCurve(int index) const {
    return index >= 0 && index < 256 ? tones_[static_cast<size_t>(index)].texture() : nullptr;
}

const Bytes& TextureStore::toneCurveBytes(int index) const {
    static const Bytes kNone;
    return index >= 0 && index < 256 ? toneBytes_[static_cast<size_t>(index)] : kNone;
}

// ---- plain colours

void TextureStore::addSolids(Canvas& canvas) const {
    const struct {
        int32_t id;
        uint32_t color;
    } kSolids[] = {{65000, 0xffffffff}, {65001, 0xff000000}, {65004, 0xff4b4b4b}, {65002, rules_.solidRed}, {65005, 0x00000000}, {65006, 0xfffcfffd}};
    // The three that every exe has stand first.
    for (const auto& s : std::span(kSolids).first(rules_.threeSolids ? 3 : std::size(kSolids))) canvas.addSolid({s.id, s.color, services_.width, services_.height});
}

// ---- upkeep

void TextureStore::endFrame(const MovingPictures::Upkeep& upkeep) {
    ++frame_;
    sweep();
    if (!late_.empty()) makeExpected();
    movies_.endFrame(upkeep);
}

void TextureStore::dropUnused() {
    for (auto at = order_.begin(); at != order_.end();) {
        const std::shared_ptr<Record> r = *at++;
        if (r->refs == 0) drop(r);
    }
    sweep();
}

void TextureStore::forget(int picture) {
    if (services_.loader) services_.loader->forget(FileKind::Images, picture);
    const auto it = byPicture_.find(picture);
    if (it == byPicture_.end()) return;
    const std::shared_ptr<Record> r = it->second;
    if (r->refs == 0) return drop(r);
    // It lives on without its id, like one that was made here.
    byPicture_.erase(it);
}

size_t TextureStore::unused() const {
    return static_cast<size_t>(std::count_if(order_.begin(), order_.end(), [](const auto& r) { return r->refs == 0; }));
}

std::string TextureStore::list() const {
    std::vector<std::pair<uint64_t, std::string>> lines;
    const auto add = [&](const Record& r, const char* what) {
        lines.push_back({r.bytes, std::string(what) + " " + std::to_string(r.picture) + " " + std::to_string(r.width) + "x" + std::to_string(r.height) +
                                      " " + std::to_string(r.bytes) + " held " + std::to_string(r.refs)});
    };
    for (const auto& r : order_) add(*r, "picture");
    for (const auto& [id, r] : sheets_) add(*r, late_.contains(r->id) ? "glyphs (not made)" : "glyphs");
    for (const auto& weak : others_) {
        if (const auto r = weak.lock()) add(*r, "made");
    }
    std::sort(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string out = "textures: " + std::to_string(bytes_) + " of " + std::to_string(limit_) + ", " + std::to_string(unused()) + " unused, " +
                      std::to_string(late_.size()) + " sheets not made\n";
    for (const auto& line : lines) out += "  " + line.second + "\n";
    return out;
}

void TextureStore::restore() {
    for (auto at = order_.begin(); at != order_.end();) {
        const std::shared_ptr<Record> r = *at++;
        if (r->refs == 0) drop(r);
    }
    doomed_.clear();  // gone with the device
    doomedTargets_.clear();
    ++losses_;
    const auto again = [this](const Record& r, FileKind kind) {
        try {
            const auto file = read(kind, r.picture);
            CzImage decoded;
            if (const CzImage* image = file ? file->image(decoded) : nullptr) {
                upload(r, image->pixels.data(), r.palette ? image->palette.data() : nullptr);
            } else if (file) {
                int w = 0, h = 0, n = 0;
                const std::unique_ptr<uint8_t, void (*)(void*)> pixels(
                    stbi_load_from_memory(file->data.data(), static_cast<int>(file->data.size()), &w, &h, &n, 4), stbi_image_free);
                const bool same = pixels && w == r.width && h == r.height;
                upload(r, same ? pixels.get() : nullptr, nullptr);
            }
        } catch (const std::exception& e) {
            log("picture " + std::to_string(r.picture) + ": " + e.what());
        }
        if (services_.loader) services_.loader->opened(kind, r.picture);
    };
    for (const auto& r : order_) again(*r, FileKind::Images);
    for (const auto& [id, r] : sheets_) {
        if (!r->promised) {
            again(*r, FileKind::Fonts);
            continue;
        }
        // Those that had been made are made again as they were the first time.
        if (const auto it = late_.find(r->id); it != late_.end()) {
            it->second.rows = 0;
            continue;
        }
        late_[r->id] = {r.get(), false, nullptr, 0};
        expectGlyphs(id);
    }
    for (const auto& weak : others_) {
        const auto r = weak.lock();
        if (r && r->refs > 0) upload(*r, r->pixels.data(), r->colors.empty() ? nullptr : r->colors.data());
    }
    for (RenderPicture* render : renders_) render->bringBack();
    movies_.restore();
}

void TextureStore::keepRenders() {
    if (services_.canvas && !services_.canvas->inPass()) services_.host->run(services_.canvas->takePasses());
    for (RenderPicture* render : renders_) render->keepPixels();
}

void TextureStore::dropKept() {
    for (RenderPicture* render : renders_) render->dropPixels();
}

}  // namespace nyan::luca
