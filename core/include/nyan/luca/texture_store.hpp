#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <set>
#include <unordered_map>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/moving_pictures.hpp"
#include "nyan/luca/services.hpp"

namespace nyan::luca {

struct CzHeader;
struct CzImage;
struct LoadedFile;
struct PictureAhead;
class PngCache;
class RenderPicture;
class TextureStore;

// What the exes do differently with textures.
struct TextureRules {
    // The plain picture 65002, a red. CARTAGRA.exe 0x1403571e0 has a darker one than Kanon.exe 0x1402f42b0, LUNARiA.exe
    // 0x1402dfc10 and AIR.exe 0x1402f2ef0.
    uint32_t solidRed = 0xff0000ff;
    // Where the exe keeps the names of its tone curves: of a table of them (Kanon.exe 0x140093c20) and of the two files with
    // one each, night and evening (a table of two pointers, 0x1402d5510). 0 = it has none. Good for the build whose code was
    // read only (LucaExe::knownBuild).
    uint64_t toneTableName = 0, toneFileNames = 0;
    // Curve 3 is made by a formula unless the table of curves has one. SummerPocketsRB.exe has the table and no names of
    // files, so whether its number 3 is made at all is not known (guess: the table's counts).
    bool toneTableFirst = false;
    // Curve 3 is made by that formula where the table has none. LITBUS_WIN32.exe has the table's curves only (0x42e090 is the
    // one place that writes them).
    bool toneFormula = true;
    // The first curve of that table is number 1, not 0. KOUSAI_TOSHI.exe 0x140310190. (It also keeps a number behind each
    // curve, +0x340, that nothing reads.)
    int toneTableFrom = 0;
    // The name of a file whose first 256 bytes HarmoniaFHD.exe 0x1402b6b00 makes seven curves of; it has no other files.
    uint64_t toneSource = 0;
    // Of the plain pictures only 65000, 65001 and 65004. LITBUS_WIN32.exe 0x513980.
    bool threeSolids = false;
};
// SummerPocketsRB.exe and LOOPERS.exe: taken from their nearest neighbours (not checked in SummerPocketsRB.exe, not checked
// in LOOPERS.exe).
TextureRules textureRulesFor(LucaGame game);

// Where a picture sits in its canvas, from its file (cTexture +0x5c..+0x72 and +0xa8..+0xae; images.md 2.1).
struct PicturePlace {
    int16_t left = 0, top = 0;                  // +0x5c, +0x5e
    int16_t shownWidth = 0, shownHeight = 0;    // +0x60, +0x62: the size to show
    int16_t canvasWidth = 0, canvasHeight = 0;  // +0x6c, +0x6e
    // The point placing counts from. Images take it only when `hasAnchor` (+0xa8 and +0xaa are not 0: a CZ picture with
    // a canvas; never a PNG or a movie).
    bool hasAnchor = false;
    int16_t anchorX = 0, anchorY = 0;  // +0xac, +0xae
};

// A picture in use (class cTexture). It keeps the picture in the renderer as long as it holds it; two that show the same
// file share it. Everything about it is set by TextureStore. The addresses of texture() and place() stay valid until the
// next open(), close() or the end of the object, also when the TextureRef itself moves.
class TextureRef {
public:
    TextureRef() = default;
    ~TextureRef() { close(); }
    TextureRef(TextureRef&& other) noexcept = default;
    TextureRef& operator=(TextureRef&& other) noexcept {
        if (this != &other) {
            close();
            held_ = std::move(other.held_);
        }
        return *this;
    }
    TextureRef(const TextureRef&) = delete;
    TextureRef& operator=(const TextureRef&) = delete;

    // True while it has a picture (+0x30 != 0).
    explicit operator bool() const { return held_ != nullptr; }
    // What Canvas draws; nullptr if there is none.
    const Texture* texture() const { return held_ ? &held_->texture : nullptr; }
    const PicturePlace& place() const;
    int width() const { return held_ ? held_->texture.width : 0; }  // of the texture itself
    int height() const { return held_ ? held_->texture.height : 0; }

    // The file's id (+0x5a), of a row of pictures always the first; 0 for one that is made here.
    int picture() const { return held_ ? held_->picture : 0; }
    // A row of pictures, one after another (+0x58), and the one shown now, as an id (+0xd8; 0 = the first, never changed).
    int count() const { return held_ ? held_->count : 0; }
    int shown() const { return held_ ? held_->shown : 0; }

    // A picture that is a movie (BGMOVIE.PAK). An image that loads one takes place().anchorX, anchorY as its centre and the
    // canvas size as the size of its source, whatever hasAnchor says (Kanon.exe 0x140108240, LUNARiA.exe 0x140102af0,
    // AIR.exe 0x140106e40; not in CARTAGRA.exe 0x140161780, which has no such files).
    bool moving() const { return held_ && held_->movie.slot >= 0; }
    // What the same functions then give the image as if by BMODE: 0 nothing, 1 add, 2 screen (texture +0x81).
    int movieBlend() const { return held_ ? held_->movieBlend : 0; }
    // It is a movie that plays once and has not ended: WAIT waits for it. Kanon.exe 0x1402a0220.
    bool playsOnce() const;
    // Whether something shows it (+0x110); a movie that nobody shows stands still. An image says so every frame
    // (Kanon.exe 0x14011fd80: true once it is loaded).
    void setInUse(bool used) {
        if (held_) held_->movie.inUse = used;
    }
    // It stands still until it is shown again (Kanon.exe 0x1402aa740).
    void holdMovie() const;

    // The texture repeats beyond its edges (+0x7c).
    void setWrap(bool wrap) {
        if (held_) held_->texture.wrap = wrap;
    }

    // The picture lies at the corner of its canvas from now on, for this holder and whoever copies it; canvas: that is only as big as the
    // picture itself. What KOUSAI_TOSHI.exe 0x140372300 writes into the textures of its title's entries.
    void dropMargins(bool canvas);

    void close();  // Kanon.exe 0x14029fb50

private:
    friend class TextureStore;

    struct Record;
    struct Held {
        TextureStore* store = nullptr;
        std::weak_ptr<const bool> alive;  // the store
        Texture texture;
        PicturePlace place;
        std::shared_ptr<Record> record;  // nullptr for a movie
        int picture = 0, count = 0, shown = 0;
        bool kept = false;  // +0x77: the row's files stay with the loader
        MovieUser movie;
        int movieBlend = 0;
    };
    std::unique_ptr<Held> held_;
};

// The pictures in the renderer (Kanon.exe 0x1402a0be0, 0x1402a1120, 0x14029d050 and around; CARTAGRA.exe 0x140305510,
// 0x140305aa0, 0x140301500).
//
// A picture nobody holds any more stays until its room is wanted: showing it again then costs nothing. The room is the
// exe's: 128 MiB at 1280 x 720, 288 MiB at 1920 x 1080, a quarter of it on a device with little memory.
//
// Everything here runs on the engine's thread. Services::host and ::files must be there; without a ::loader the files are
// read at once.
class TextureStore {
public:
    // threads: movies are decoded ahead (MovingPictures).
    explicit TextureStore(Services& services, TextureRules rules = {}, VideoDecoderMaker decoders = {}, bool threads = true);
    ~TextureStore();
    TextureStore(const TextureStore&) = delete;
    TextureStore& operator=(const TextureStore&) = delete;

    const TextureRules& rules() const { return rules_; }

    // ---- pictures of the game's files

    // Opens a picture whose file has been read, or a row of `count` pictures with ids one after another (the first is shown).
    // False if one of the files is not there yet (ask the loader) or, for a movie, if no player is free: try again in the
    // next frame. True with an empty ref if the file is no picture or is damaged, which the host's log then says: there is
    // nothing to wait for. Kanon.exe 0x14029c870, CARTAGRA.exe 0x140300c80.
    bool open(TextureRef& ref, int picture, int count = 1);
    // The same, but reads what is missing now, without letting a frame pass. False if there is no such file.
    // Kanon.exe 0x14029cd40, CARTAGRA.exe 0x1403011a0.
    bool openNow(TextureRef& ref, int picture, int count = 1);
    // The same for a glyph sheet (FileKind::Fonts); it is gone as soon as nobody holds it. Kanon.exe 0x14029cca0 and
    // 0x1400f1710, which makes its format kFormatAlpha.
    bool openGlyphs(TextureRef& ref, int sheet);
    // The same for a sheet that is only made when something is drawn with it (prepare()) or expected to be: it has its number,
    // its size and its place among bytes() at once. False if the host can't do that or the file is no plain sheet:
    // openGlyphs() then. The exes hold every size of every language from the start, up to 290 MB; a tablet shouldn't.
    bool promiseGlyphs(TextureRef& ref, int sheet);
    // A promised sheet will be drawn soon: it is read by a thread and made bit by bit in the next frames.
    void expectGlyphs(int sheet);
    // For the host, before it runs passes: makes the promised sheets they use.
    void prepare(const std::vector<DrawPass>& passes);
    // Shows number `number` (from 0) of a row of pictures. Kanon.exe 0x14029f9c0, CARTAGRA.exe 0x140304220.
    bool show(TextureRef& ref, int number);
    // One more holder of the picture, of a row the first one. A picture that was made here can't be shared: `to` is empty then.
    // Kanon.exe 0x14029fe00.
    void copy(TextureRef& to, const TextureRef& from);
    // To be called for each picture that is drawn, once a frame, before its passes: a movie goes on. False when a movie has
    // ended and its picture goes away (MovingPictures::step); the ref is closed then. Kanon.exe 0x1402a0100, CARTAGRA.exe 0x1403049f0.
    bool update(TextureRef& ref);
    // True if opening the picture takes no decoding: the loader asks. Whoever is told so may open it in this frame or the next:
    // until then it doesn't make room for another.
    bool hasPicture(int picture) const;

    // Makes up to `bytes` bytes more of a decoded picture that nobody has opened yet, and takes them off `bytes`. True when it is
    // all there (or can't be made so): `file` is then one without the pixels. Opening it takes no time then.
    bool makeAhead(std::shared_ptr<const LoadedFile>& file, size_t& bytes);
    bool stillThere(const PictureAhead& ahead) const { return aheadLosses(ahead) == losses_; }
    // The time opening pictures has taken so far, in milliseconds: decoding those that weren't. For logs.
    double decodingTime() const { return decodingTime_; }

    // ---- pictures made here

    // One of its own. `format` as Texture::format; pixels tight, top row first; nullptr = all 0. A palette (256 x R, G, B,
    // A) belongs to every format but kFormatColor. Kanon.exe 0x14029e8a0, CARTAGRA.exe 0x1403030e0.
    void create(TextureRef& ref, int width, int height, int8_t format, const uint8_t* pixels, const uint8_t* palette = nullptr);
    // Writes into one of those. Passes that are finished are run first, as they may draw the old pixels; nothing may have been
    // drawn with it in a pass that is still open.
    void write(TextureRef& ref, int x, int y, int width, int height, const uint8_t* pixels, int pitch);
    // A decoded CZ picture as one of its own.
    void create(TextureRef& ref, const CzImage& image);
    // A picture file from memory: CZ or PNG (the thumbnails of saves). Kanon.exe 0x14029d050. False if it is neither.
    bool createFromFile(TextureRef& ref, ByteSpan data);
    // Where to look for a PNG that has been decoded already, before decoding it (Kanon.exe 0x14029d050 goes through the list
    // 0x1415061d0 of such caches; the save page has the only one). nullptr: none. It must outlive its use here.
    void setPngCache(PngCache* cache) { pngCache_ = cache; }
    // The numbers EngineHost knows pictures and targets by; never 0, never twice (Kanon.exe 0x140bd16e0).
    uint32_t newNumber() { return ++lastNumber_; }

    // ---- tone curves: 256 x 1, what R, G and B become (images.md 6.3)

    // Reads the curves the game has: number 1 night, 2 evening, 3 brighter, or all those of a table of curves.
    // Kanon.exe 0x140093c20, 0x1402d5510; CARTAGRA.exe 0x1403388b0; LUNARiA.exe 0x1400939d0, 0x1402b6d50; AIR.exe 0x140094090,
    // 0x1402d4830.
    void loadToneCurves();
    // By the script's number; nullptr if there is none.
    const Texture* toneCurve(int index) const;
    // The same as bytes: R[256], G[256], B[256]. Empty if there is none.
    const Bytes& toneCurveBytes(int index) const;

    // ---- plain colours that stand for pictures

    // Gives the canvas the plain pictures every game has: 65000 white, 65001 black and the rest. Kanon.exe 0x1402f42b0.
    void addSolids(Canvas& canvas) const;

    // ---- renders: pictures that are drawn into (RenderPicture)

    // The same for a picture that was made ahead.
    void destroyAhead(const PictureAhead& ahead);
    // Gives a target back as soon as no pass can use it any more.
    void destroyLater(const RenderTarget& target);
    // Counts how often the device's pictures were lost: a target that was made before is gone.
    uint64_t losses() const { return losses_; }
    // Expires with the store.
    std::weak_ptr<const bool> alive() const { return alive_; }

    // ---- upkeep

    // Once a frame, after its passes have been run: pictures that were given up while a pass was being recorded go now, and
    // the movies' slots are looked after.
    void endFrame(const MovingPictures::Upkeep& upkeep = {});
    MovingPictures& movies() { return movies_; }
    // Lets the unused pictures go now (Kanon.exe 0x1400e84c0, 0x1401e28c0 do it for single ones).
    void dropUnused();
    // A single one whose file has changed, with what the loader has of it: a save's thumbnail that has been written anew.
    // Who still holds the old one keeps it.
    void forget(int picture);
    // How many bytes the pictures nobody holds may fill the store up to.
    void setLimit(uint64_t bytes) { limit_ = bytes; }
    uint64_t limit() const { return limit_; }
    // Kanon.exe 0x1402b6740: by the design size, a quarter with less than 1 GiB of free memory.
    static uint64_t limitFor(int width, int height, bool littleMemory);
    static bool littleMemory();  // now
    // The device's pictures are lost (Android: the app was in the background): makes all of them again.
    void restore();
    // The app goes to the background, and the device's pictures may be lost there. What was drawn into renders can't be made
    // again from files (the scene behind a page, half of a wipe): it is read back, for restore(). dropKept(): nothing was lost.
    void keepRenders();
    void dropKept();
    void addRender(RenderPicture* render) { renders_.insert(render); }
    void forgetRender(RenderPicture* render) { renders_.erase(render); }

    // As the exe counts them, held ones included.
    uint64_t bytes() const { return bytes_; }
    size_t pictures() const { return order_.size(); }  // with an id
    size_t unused() const;
    // For logs: every picture in the renderer, one a line, the largest first.
    std::string list() const;

private:
    friend class TextureRef;
    using Record = TextureRef::Record;

    using Held = TextureRef::Held;

    std::shared_ptr<Record> make(int picture, int width, int height, int8_t format, const uint8_t* pixels, const uint8_t* palette,
                                 bool later = false);
    std::shared_ptr<Record> make(int picture, const CzImage& image, int8_t format);
    static PicturePlace placeOf(const CzHeader& header);
    void upload(const Record& record, const uint8_t* pixels, const uint8_t* palette);
    void makeRoom(uint64_t bytes);
    void drop(const std::shared_ptr<Record>& record);
    bool goesAtOnce(const Record& record) const;
    void destroyLater(uint32_t id);
    void sweep();
    void letGo(Held& held);
    Held& fresh(TextureRef& ref);
    void assign(Held& held, std::shared_ptr<Record> record);
    bool openFiles(TextureRef& ref, int picture, int count, bool now, bool copyMovie);
    bool openMovie(TextureRef& ref, const LoadedFile& file, bool copy);
    void scaleMovie(Held& held);
    std::shared_ptr<Record> picture(int id, const LoadedFile* file);
    static uint64_t aheadLosses(const PictureAhead& ahead);
    void aheadRows(PictureAhead& ahead, const CzImage& image, int rows);
    std::shared_ptr<Record> fromAhead(int id, const LoadedFile& file);
    std::shared_ptr<Record> fromFile(int id, const LoadedFile& file, FileKind kind);
    std::shared_ptr<const LoadedFile> read(FileKind kind, int id);
    void setTone(int index, const Bytes& curves);
    void log(const std::string& line) const;

    Services& services_;
    TextureRules rules_;
    uint64_t limit_ = 0;
    uint64_t frame_ = 2;
    uint64_t bytes_ = 0;
    uint32_t lastNumber_ = 0;
    std::list<std::shared_ptr<Record>> order_;  // the pictures with an id, the one used longest ago first
    std::list<std::weak_ptr<Record>> others_;   // those without, for restore()
    std::unordered_map<int, std::shared_ptr<Record>> byPicture_, sheets_;
    std::vector<uint32_t> doomed_;
    std::vector<RenderTarget> doomedTargets_;
    std::set<RenderPicture*> renders_;  // that have a target
    uint64_t losses_ = 0;
    double decodingTime_ = 0;
    std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
    std::array<TextureRef, 256> tones_;
    std::array<Bytes, 256> toneBytes_;
    MovingPictures movies_;
    PngCache* pngCache_ = nullptr;
    struct Late {  // a promised sheet that isn't made yet
        Record* record = nullptr;
        bool expected = false;
        std::shared_ptr<const CzImage> image;  // read; its first `rows` rows are in the renderer
        int rows = 0;
    };
    class SheetReader;
    void makeLate(Late& late, int rows);
    bool made(const Record& record) const;
    void makeExpected();
    bool threads_ = true;
    std::unordered_map<uint32_t, Late> late_;  // by the renderer's number
    std::unique_ptr<SheetReader> sheetReader_;
};

}  // namespace nyan::luca
