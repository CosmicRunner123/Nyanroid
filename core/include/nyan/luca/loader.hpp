#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "nyan/luca/bgmovie.hpp"
#include "nyan/luca/cz_image.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

// A picture that is made in the renderer before anything opens it, some rows a frame (TextureStore::makeAhead()). It goes with
// the last file that holds it, unless the store has taken it over. The engine's thread's own.
struct PictureAhead {
    PictureAhead() = default;
    ~PictureAhead();
    PictureAhead(const PictureAhead&) = delete;
    PictureAhead& operator=(const PictureAhead&) = delete;

    TextureStore* store = nullptr;
    std::weak_ptr<const bool> alive;  // the store
    uint64_t losses = 0;              // of the device's pictures when it was begun: it is gone after another one
    uint32_t id = 0, palette = 0;     // of the renderer
    int8_t format = 0;
    CzHeader header;
    int rows = 0;  // that are there
    bool taken = false;

    bool complete() const { return rows >= header.height; }
};

// A file the loader has read. It stays as long as somebody holds it, whatever the loader does.
struct LoadedFile {
    FileKind kind = FileKind::Images;
    int id = 0;
    Bytes data;  // empty for a movie of BGMOVIE.PAK, which is read while it plays, and for a CZ picture, which is:
    std::shared_ptr<const Bytes> packed;  // the loader keeps it on when the file goes
    // A CZ picture that has been decoded ahead. With little room left files stay packed: use image().
    std::optional<CzImage> picture;
    // It is being made in the renderer, or is there; then `picture` is empty, and image() decodes `packed` for whoever asks.
    mutable std::shared_ptr<PictureAhead> ahead;
    std::optional<BgMovie> movie;
    CzRules rules;  // how a CZ picture is read
    std::shared_ptr<const RandomAccessFile> file;  // for a movie
    std::string error;  // why it could not be decoded

    // The picture, decoded into `into` if that has not been done yet; nullptr if it is no CZ picture. Throws nyan::Error if
    // it is damaged.
    const CzImage* image(CzImage& into) const;

    bool decoded() const { return picture.has_value() || (ahead && ahead->complete()); }
    size_t bytes() const {
        if (!picture && decoded()) return static_cast<size_t>(ahead->header.width) * static_cast<size_t>(ahead->header.height) * (ahead->palette ? 1 : 4);
        return data.size() + (picture ? picture->pixels.size() + picture->palette.size() : packed ? packed->size() : 0);
    }
};

// The files that are read before they are used (Kanon.exe's file managers with their loader thread, 0x1400d1f10 and
// 0x1400cd060 to 0x1400d1220; CARTAGRA.exe 0x14012aa60; notes files.md 4 and 11). A task asks for what it needs and waits
// some frames until all of it is there.
//
// Threads read and decode and touch nothing of the engine; what they have made is handed over in frame(), once a frame.
// Everything else here belongs to the engine's thread.
//
// Decoding ahead is this loader's own: the exe's thread only reads, and its engine decodes when it opens a picture. Files a
// task keeps are never given up, so they are only decoded ahead while there is room for it.
class Loader final : public FileLoader {
public:
    struct Setup {
        // 0: no threads. request() only notes a file and frame() reads all of them: what a frame sees is the same as with
        // very fast threads.
        unsigned threads = 2;
        // Room for files nobody has asked to keep. The exe's caches hold 256 MiB of pictures, 100 MB of sounds and 10 MB
        // of voices, packed; here pictures count decoded.
        size_t pictureBytes = size_t(48) << 20, soundBytes = size_t(24) << 20;
        // Of the pictures' files as they are in the archives: what was read once is there at once when a page opens it again,
        // as in the exe.
        size_t packedBytes = size_t(64) << 20;
    };

    Loader(Services& services, Setup setup);
    explicit Loader(Services& services) : Loader(services, Setup{}) {}
    ~Loader() override;

    // ---- FileLoader: what a task's list uses. Files of archives that stay in memory in the exe are always there; they are
    // read when they are used. So are pictures the texture store still has.

    // True if the file exists, there or not yet (Kanon.exe 0x1400d1220 says 1 as soon as it is in the queue).
    bool request(FileKind kind, int id) override;
    // Also true for a file that does not exist: the exe's lists leave those out (0x1400e85f0), nothing may wait for them.
    // A kept file stays loaded until it is let go, whatever else happens.
    bool loaded(FileKind kind, int id) override;
    void queue(FileKind kind, int id) override;
    void keep(FileKind kind, int id) override;
    std::vector<int> filesOf(FileKind kind, int id) override;
    void release(FileKind kind, int id) override;

    // ---- pictures and what goes with them

    // All files a picture needs (GameFiles::pictureFiles). request: Kanon.exe 0x1400d10a0; loaded: 0x1400cdae0.
    bool requestPicture(int id);
    bool pictureLoaded(int id);

    // The file if it is there; else asks for it and gives nullptr (Kanon.exe 0x1400cd060 without waiting).
    std::shared_ptr<const LoadedFile> get(FileKind kind, int id);
    // Reads it now if need be; nullptr if there is no such file (Kanon.exe 0x1400cd060 with waiting: no frame passes).
    std::shared_ptr<const LoadedFile> read(FileKind kind, int id);
    // The texture store has made a picture of the file: its decoded pixels are not needed twice. The file still counts as
    // loaded for those who keep it.
    void opened(FileKind kind, int id);
    // The texture store has let a picture go. If the story ahead was going to use it, it is read again.
    void textureGone(int picture);

    // ---- the engine's side

    // Between two frames: takes over what the threads have finished. This is the only place where loaded() turns true by
    // itself, so all tasks of a frame see the same files.
    void frame();
    // The file has changed (a save's picture): the next one who asks gets it read anew.
    void forget(FileKind kind, int id);
    // Forgets what queue() and queueHistory() have left waiting (Kanon.exe 0x1400cf700: 0x140633c9c = 1, which the thread
    // 0x1400d1f10 answers by emptying its queues 1, 3, 4 and 5). What tasks have asked for, the queue 2, stays, and so do files
    // that are kept.
    void cancel();
    // The next ones for the script (tasks/script_*.cpp).
    // As queue(), in a queue of its own that is read before that one: the pictures and music of earlier messages. Kanon.exe
    // 0x1400d0e90, the thread's queue 5.
    void queueHistory(FileKind kind, int id);
    // That queue alone is forgotten: 0x140633c9c = 5, in Kanon.exe 0x1402068c0.
    void cancelHistory();
    // Files that tasks have asked for wait to be read: the queue 2 isn't empty. Kanon.exe 0x1400d5000.
    bool urgentWaiting();
    // The same with those that are being read: for runs that don't go by real time. (Not with those that are read and wait for
    // frame(): whoever waited for them before the next frame() would wait for ever.)
    bool urgentOpen();
    // cancel() was called, and a thread is still at a file from before it. Kanon.exe 0x1400d50e0 (0x140633c9c, 0x140633c94).
    bool emptying();
    // Nothing urgent waits and no thread is at a file; what is only queued ahead may wait on. In Kanon.exe 0x1402d2580 (the queue 2,
    // 0x140633c7c, 0x140633c9c and 0x140633c94).
    bool resting();
    // queue() takes more: the exe's queue 1 has 8000 places, and more than 500 have to be free. Kanon.exe 0x1400d5190 says the
    // opposite. (Its second condition is about the queue 3, which has no part here.)
    bool roomToQueue();
    // Lets go of everything nobody keeps but the saves' pictures: at a new scenario and at Android's wish for memory. The exe has
    // room for more and lets nothing go there (0x1400cf7e0 only moves its files together), so who asks once must ask after it.
    void dropUnused();
    // The player has pressed something, and a page may open: the pictures that letIdleGo() has let go are decoded again, so
    // that opening them costs that frame nothing. From a press on the title to its page there are some thirty frames.
    void expectPage();
    // True when nothing is waiting or being read.
    bool idle();
    // Nothing is being read or waits to be; what has been read may still have to be taken over by the next frame().
    bool settled();
    // Waits until that is so and takes everything over.
    void finish();

    // Told of a file that somebody has asked for and that the game doesn't have. For nyan-cli's `playall`.
    std::function<void(FileKind, int)> onMissing;

    size_t bytes() const { return pictureBytes_ + soundBytes_; }
    size_t files() const { return entries_.size(); }
    // For logs: every file it holds, one a line, the largest first, with who wants it and how much it takes.
    std::string list();

private:
    enum class State : uint8_t { Asked, Loaded };
    enum class Rank : uint8_t { Later, History, Urgent };
    struct Key {
        FileKind kind;
        int id;
        auto operator<=>(const Key&) const = default;
    };
    struct Entry {
        State state = State::Asked;
        int uses = 0;  // +2 of the exe's record
        Rank rank = Rank::Later;
        bool again = false;     // loaded, its pixels let go, and on its way once more
        bool left = false;      // loaded for something that cancel() has ended, and not wanted since
        uint64_t turn = 0;      // in which order files were asked for first: that of the story, for what is ahead
        uint64_t askedAt = 0;   // the frame somebody last wanted it
        std::shared_ptr<const LoadedFile> file;  // nullptr when loaded: opened()
        std::list<Key>::iterator place;          // in order_, when loaded
    };
    struct Done {
        Key key;
        std::shared_ptr<const LoadedFile> file;
        bool further = false;  // read ahead, with no room to decode it yet
        uint64_t turn = 0;     // of one that is decoded later
    };
    struct Unpack {
        Key key;
        std::shared_ptr<const Bytes> bytes;
        uint64_t turn = 0;  // 0: expectPage()'s
        bool asked = false;  // by a task
    };
    struct Further {
        Key key;
        uint64_t turn = 0;
    };

    bool hasTexture(Key key) const;
    bool hasPacked(Key key) const { return packed_.contains(key); }
    void keepPacked(Key key, std::shared_ptr<const Bytes> bytes);
    void forgetPacked(Key key);
    // A file that is let go stays as it was read.
    void keepPackedOf(Key key, const Entry& entry);
    bool ask(Key key, Rank rank);
    std::deque<Key>& waiting(Rank rank) { return rank == Rank::Urgent ? urgent_ : rank == Rank::History ? history_ : later_; }
    void forgetWaiting(std::deque<Key>& queue);
    void letLeftGo();
    // The story has come past this turn. Pictures of one scene are not opened quite in the order they were asked for in.
    static constexpr uint64_t kOutOfOrder = 8;
    bool passed(uint64_t turn) const { return turn <= left_ || turn + kOutOfOrder <= reached_; }
    // Read ahead for the story and not used yet.
    bool isAhead(const Entry& e) const { return e.rank == Rank::Later && !e.left && e.uses == 0 && !passed(e.turn); }
    // And what the story has passed without it, or left.
    bool isBehind(const Entry& e) const { return e.uses == 0 && (e.left || (e.rank == Rank::Later && passed(e.turn))); }
    void eraseWaiting(const Key& key);  // with lock_ held
    void accept(Done done);
    void touch(Entry& entry);
    void setFile(Key key, Entry& entry, std::shared_ptr<const LoadedFile> file);
    void drop(std::map<Key, Entry>::iterator it);
    void makeRoom();
    void letIdleGo();
    void makeAhead(size_t bytes);
    bool arriving();  // with lock_ held
    void decodeFurther();
    void nearestFirst();
    void readAgain(Key key, uint64_t turn);
    bool roomNow() const { return heldBytes_ - aheadBytes_ + finishedBytes_ < setup_.pictureBytes; }  // for such a file; with lock_ held
    bool canUnpack() const;  // with lock_ held
    bool laterGoesOn() const;  // with lock_ held
    bool quiet() const;  // with lock_ held: nothing is waiting or being read
    static bool isSound(FileKind kind);
    size_t& room(FileKind kind) { return isSound(kind) ? soundBytes_ : pictureBytes_; }
    std::shared_ptr<const LoadedFile> make(Key key, bool decode) const;
    void work();

    Services& services_;
    Setup setup_;
    std::map<Key, Entry> entries_;
    std::list<Key> order_;  // loaded files, the one used longest ago first
    std::map<int, std::vector<uint64_t>> coming_;  // where the story ahead uses each picture (Entry::turn)
    uint64_t reached_ = 0;                         // and how far it has come, by the last file that was opened
    uint64_t turn_ = 0;
    uint64_t left_ = 0;  // turn_ at the last cancel(): nothing from before it is ahead
    size_t pictureBytes_ = 0, soundBytes_ = 0;
    uint64_t frame_ = 0;
    struct Packed {
        std::shared_ptr<const Bytes> bytes;
        std::list<Key>::iterator place;  // in packedOrder_
    };
    std::map<Key, Packed> packed_;
    std::list<Key> packedOrder_;  // the one used longest ago first
    size_t packedBytes_ = 0;

    std::mutex lock_;  // everything below
    std::condition_variable work_, done_;
    std::deque<Key> urgent_, history_, later_;
    std::vector<Key> reading_;
    std::vector<Key> readingFurther_;  // those of them that go beyond what there is room to decode
    std::vector<Key> cancelled_;  // in reading_ when cancel() was called
    std::vector<Done> finished_;
    size_t finishedBytes_ = 0;
    size_t heldBytes_ = 0;      // pictureBytes_ as of the last frame
    size_t aheadBytes_ = 0;     // what of it makes way for a file a task waits for: makeRoom()
    bool roomForLater_ = true;  // files of queue() are only decoded while they don't push others out,
    bool roomFurther_ = true;   // and read while there is room for them packed
    bool stop_ = false;
    std::vector<std::thread> threads_;
    // The engine's thread's own: pictures of the story ahead that are there packed, the next one first. They are decoded as
    // those before them are used.
    std::deque<Further> further_;
    std::set<Key> idleGone_;  // the engine's thread's own: what letIdleGo() has let go
    // With lock_ held: expectPage(). Apart from what is read, which the engine asks about (resting(), emptying()).
    std::deque<Unpack> unpack_;
    std::vector<Key> unpacking_;
    std::vector<Done> unpacked_;
};

}  // namespace nyan::luca
