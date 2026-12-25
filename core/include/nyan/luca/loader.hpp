#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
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

// A file the loader has read. It stays as long as somebody holds it, whatever the loader does.
struct LoadedFile {
    FileKind kind = FileKind::Images;
    int id = 0;
    Bytes data;  // empty for a movie of BGMOVIE.PAK, which is read while it plays
    // A CZ picture that has been decoded ahead; the data is then no longer kept. With little room left files stay packed:
    // use image().
    std::optional<CzImage> picture;
    std::optional<BgMovie> movie;
    std::shared_ptr<const RandomAccessFile> file;  // for a movie
    std::string error;  // why it could not be decoded

    // The picture, decoded into `into` if that has not been done yet; nullptr if it is no CZ picture. Throws nyan::Error if
    // it is damaged.
    const CzImage* image(CzImage& into) const;

    size_t bytes() const { return data.size() + (picture ? picture->pixels.size() + picture->palette.size() : 0); }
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
        size_t pictureBytes = size_t(96) << 20, soundBytes = size_t(24) << 20;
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

    // ---- the engine's side

    // Between two frames: takes over what the threads have finished. This is the only place where loaded() turns true by
    // itself, so all tasks of a frame see the same files.
    void frame();
    // The file has changed (a save's picture): the next one who asks gets it read anew.
    void forget(FileKind kind, int id);
    // Forgets what is waiting (Kanon.exe 0x1400cf700: a scene is left). Files that are kept stay.
    void cancel();
    // Lets go of everything nobody keeps (0x1400cf7e0; also for Android's wish for memory).
    void dropUnused();
    // True when nothing is waiting or being read.
    bool idle();
    // Waits until that is so and takes everything over.
    void finish();

    size_t bytes() const { return pictureBytes_ + soundBytes_; }
    size_t files() const { return entries_.size(); }

private:
    enum class State : uint8_t { Asked, Loaded };
    struct Key {
        FileKind kind;
        int id;
        auto operator<=>(const Key&) const = default;
    };
    struct Entry {
        State state = State::Asked;
        int uses = 0;  // +2 of the exe's record
        bool urgent = false;
        bool again = false;     // loaded, its pixels let go, and on its way once more
        uint64_t askedAt = 0;   // the frame somebody last wanted it
        std::shared_ptr<const LoadedFile> file;  // nullptr when loaded: opened()
        std::list<Key>::iterator place;          // in order_, when loaded
    };
    struct Done {
        Key key;
        std::shared_ptr<const LoadedFile> file;
    };

    bool hasTexture(Key key) const;
    bool ask(Key key, bool urgent);
    void accept(Done done);
    void touch(Entry& entry);
    void setFile(Key key, Entry& entry, std::shared_ptr<const LoadedFile> file);
    void drop(std::map<Key, Entry>::iterator it);
    void makeRoom();
    bool quiet() const;  // with lock_ held: nothing is waiting or being read
    static bool isSound(FileKind kind);
    size_t& room(FileKind kind) { return isSound(kind) ? soundBytes_ : pictureBytes_; }
    std::shared_ptr<const LoadedFile> make(Key key, bool decode) const;
    void work();

    Services& services_;
    Setup setup_;
    std::map<Key, Entry> entries_;
    std::list<Key> order_;  // loaded files, the one used longest ago first
    size_t pictureBytes_ = 0, soundBytes_ = 0;
    uint64_t frame_ = 0;

    std::mutex lock_;  // everything below
    std::condition_variable work_, done_;
    std::deque<Key> urgent_, later_;
    std::vector<Key> reading_;
    std::vector<Done> finished_;
    size_t finishedBytes_ = 0;
    size_t heldBytes_ = 0;      // pictureBytes_ as of the last frame
    bool roomForLater_ = true;  // files of queue() are only read while they don't push others out
    bool stop_ = false;
    std::vector<std::thread> threads_;
};

}  // namespace nyan::luca
