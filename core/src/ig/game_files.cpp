#include "nyan/ig/game_files.hpp"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <list>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "nyan/common/error.hpp"

namespace nyan::ig {

namespace {

bool endsWith(const std::string& s, std::string_view suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace

const char* volumeName(Volume volume) {
    switch (volume) {
    case Volume::Printemps: return "Printemps";
    case Volume::Ete: return "Ete";
    case Volume::Automne: return "Automne";
    case Volume::Hiver: return "Hiver";
    }
    return "unknown";
}

std::optional<Volume> identifyScriptDll(const PeImage& script) {
    switch (script.timestamp()) {
    case 0x53362fbc: return Volume::Printemps;
    case 0x55129944: return Volume::Ete;
    case 0x57271576: return Volume::Automne;
    case 0x599f3338: return Volume::Hiver;
    default: return std::nullopt;
    }
}

bool isGameFolder(const GameFolder& folder, const std::vector<std::string>& names) {
    std::string script;
    for (const auto& n : names) {
        if (toLowerAscii(n) == "script.iga") script = n;
    }
    if (script.empty()) return false;
    bool dll = false;
    for (const auto& n : folder.listDir("plugin")) {
        if (toLowerAscii(n) == "script.dll") dll = true;
    }
    if (!dll) return false;
    auto f = folder.open(script);
    return f && isIgaArchive(*f);
}

GameFiles::GameFiles(std::unique_ptr<GameFolder> folder) : folder_(std::move(folder)) {
    std::vector<std::string> names = folder_->list();
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
        return toLowerAscii(a) < toLowerAscii(b);
    });
    for (const auto& n : names) {
        if (!endsWith(toLowerAscii(n), ".iga")) continue;
        std::shared_ptr<RandomAccessFile> f = folder_->open(n);
        // C: the host's file access (a listed archive that does not open), before any game runs.
        if (!f) fail("Cannot open " + n);
        archives_.push_back(std::make_unique<IgaArchive>(std::move(f), n));
    }
    if (auto dll = folder_->open("plugin/Script.dll")) {
        scriptDll_ = PeImage::parse(dll->readAll());
        if (scriptDll_) volume_ = identifyScriptDll(*scriptDll_);
    }
}

const IgaArchive* GameFiles::archive(std::string_view name) const {
    std::string want(name);
    if (endsWith(toLowerAscii(want), ".iga")) want.resize(want.size() - 4);
    for (const auto& a : archives_) {
        const std::string& n = a->name();
        if (n.size() == want.size() + 4 && n.compare(0, want.size(), want) == 0) return a.get();
    }
    return nullptr;
}

namespace {

// Himorogi's path normalizer (FUN_100185c0; streams.md 2): "/" put in front of a path that does not start with
// one (0x10018664..0x100186cb), every '\\' made '/' (0x1001877c..0x1001879e; its Shift-JIS lead-byte skip never
// stops one), the path split on '/' after its first character (0x100187ef..0x10018872). The part after the last
// '/' starts the result unless it is "." or "..", which join the list (0x100188a0..0x10018958). The list is then
// walked from its end (0x100189e0..0x10018c2c): empty parts and "." are dropped, ".." drops itself and the one
// part before it, whatever that is ("/a/b/../../c" is "/a/b/c"; with nothing before it the walk ends), and any
// other part is put in front as part + "/". A leading "/" is ensured (0x10018cc8).
std::string vfsNormalize(std::string_view path) {
    std::string p(path);
    if (p.empty() || p.front() != '/') p.insert(p.begin(), '/');
    for (char& c : p) {
        if (c == '\\') c = '/';
    }
    std::vector<std::string> parts;
    size_t at = 1;
    for (size_t slash; (slash = p.find('/', at)) != std::string::npos; at = slash + 1)
        parts.push_back(p.substr(at, slash - at));
    std::string out = p.substr(at);
    if (out == "." || out == "..") {
        parts.push_back(out);
        out.clear();
    }
    for (size_t i = parts.size(); i-- > 0;) {
        const std::string& part = parts[i];
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            if (i == 0) break;
            --i;
            continue;
        }
        out = part + "/" + out;
    }
    return "/" + out;
}

std::optional<GameFiles::Found> resolve(const GameFiles& files, const std::string& vfsPath, std::string* disk) {
    // FUN_100184a0 after the normalizer: the longest mounted folder that starts the path takes it (FUN_10019260: the
    // prefix up to each '/' from the last, the mount map compared with case, 0x1000cc00). InitializeStream
    // (0x1000a580) mounts "/" (memory), "/boot/" (the game folder on disk), "/data/" and "/temp/" (memory) and
    // "/data/<stem>/" for each archive. The memory trees hold no file a read can open: only folders, and
    // CreateFromBackBuffer_Tmp.bmp, Himorogi's own capture file in "/temp/" (the thread loop's GetFrameImage work,
    // 0x10009831..0x100098b8), which Nyanroid keeps as a texture.
    for (size_t slash = vfsPath.rfind('/'); slash != std::string::npos && slash > 0;
         slash = vfsPath.rfind('/', slash - 1)) {
        const std::string_view prefix = std::string_view(vfsPath).substr(0, slash + 1);
        const std::string_view rel = std::string_view(vfsPath).substr(slash + 1);
        if (prefix == "/boot/") {
            if (disk) *disk = std::string(rel);
            return std::nullopt;
        }
        if (prefix == "/data/" || prefix == "/temp/") return std::nullopt;
        if (prefix.size() > 7 && prefix.substr(0, 6) == "/data/") {
            // The mount point is the archive's name without its ".iga" (any case), compared with case.
            const std::string_view stem = prefix.substr(6, prefix.size() - 7);
            const IgaArchive* a = nullptr;
            for (const auto& each : files.archives()) {
                const std::string& n = each->name();
                if (n.size() == stem.size() + 4 && std::string_view(n).substr(0, stem.size()) == stem) {
                    a = each.get();
                    break;
                }
            }
            if (a) {
                // The archive's lookup (_wcsicmp, 0x1001b3c0) of the rest, folder and all: an entry has no folder,
                // so "<archive>/sub/<name>" finds nothing.
                const IgaEntry* e = a->find(rel);
                if (!e) return std::nullopt;
                return GameFiles::Found{a, e};
            }
        }
    }
    return std::nullopt;  // "/" (memory)
}

}  // namespace

// --- Read-ahead -------------------------------------------------------------------------------------------------------

namespace {

// An archive entry's bytes held in memory: reads as the entry's EntryFile does (iga_archive.cpp), the same bounds test.
class HeldEntry final : public RandomAccessFile {
public:
    explicit HeldEntry(std::shared_ptr<const Bytes> bytes) : bytes_(std::move(bytes)) {}
    uint64_t size() const override { return bytes_->size(); }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset > bytes_->size() || length > bytes_->size() - offset) fail("Read past the end of an archive entry");
        std::copy_n(bytes_->data() + offset, length, static_cast<uint8_t*>(dst));
    }

private:
    std::shared_ptr<const Bytes> bytes_;
};

}  // namespace

struct GameFiles::ReadAhead {
    enum class State { Queued, Reading, Ready, Failed };
    struct Item {
        State state = State::Queued;
        const IgaArchive* archive = nullptr;
        std::shared_ptr<const Bytes> bytes;
        std::list<const IgaEntry*>::iterator lru;  // with Ready: its place in `order`
    };

    std::mutex m;
    std::condition_variable cv;    // the worker's queue, and a read finished
    std::unordered_map<const IgaEntry*, Item> items;
    std::deque<const IgaEntry*> queue;
    std::list<const IgaEntry*> order;  // the Ready items, least recently opened first
    size_t held = 0, budget = 0;
    uint64_t hits = 0;
    bool stop = false;
    std::thread thread;

    explicit ReadAhead(size_t b) : budget(b) {
        thread = std::thread([this] { run(); });
    }
    ~ReadAhead() {
        {
            std::lock_guard lock(m);
            stop = true;
        }
        cv.notify_all();
        thread.join();
    }

    void add(const IgaArchive* archive, const IgaEntry* entry) {
        std::lock_guard lock(m);
        if (entry->size > budget / 4 || items.count(entry)) return;
        constexpr size_t kQueueMax = 64;
        if (queue.size() >= kQueueMax) return;
        Item& it = items[entry];
        it.archive = archive;
        queue.push_back(entry);
        cv.notify_all();
    }

    std::shared_ptr<RandomAccessFile> take(const IgaEntry* entry) {
        std::unique_lock lock(m);
        auto it = items.find(entry);
        if (it == items.end()) return nullptr;
        if (it->second.state == State::Queued) {
            // Not started: the caller reads it now, and the worker skips it.
            queue.erase(std::find(queue.begin(), queue.end(), entry));
            items.erase(it);
            return nullptr;
        }
        // Looked up again after the wait: the worker may have dropped it for the budget meanwhile.
        cv.wait(lock, [&] {
            it = items.find(entry);
            return it == items.end() || it->second.state != State::Reading;
        });
        if (it == items.end()) return nullptr;
        if (it->second.state == State::Failed) {
            items.erase(it);
            return nullptr;  // read as usual, which meets the same error
        }
        order.splice(order.end(), order, it->second.lru);
        ++hits;
        return std::make_shared<HeldEntry>(it->second.bytes);
    }

    void run() {
        std::unique_lock lock(m);
        for (;;) {
            cv.wait(lock, [&] { return stop || !queue.empty(); });
            if (stop) return;
            const IgaEntry* entry = queue.front();
            queue.pop_front();
            Item& item = items[entry];
            item.state = State::Reading;
            const IgaArchive* archive = item.archive;
            lock.unlock();
            std::shared_ptr<const Bytes> bytes;
            try {
                bytes = std::make_shared<const Bytes>(archive->read(*entry));
            } catch (const std::exception&) {
            }
            lock.lock();
            Item& done = items[entry];
            if (bytes) {
                done.state = State::Ready;
                done.bytes = std::move(bytes);
                held += done.bytes->size();
                done.lru = order.insert(order.end(), entry);
                // Over the budget: the least recently opened go (never the one just read).
                while (held > budget && order.front() != entry) {
                    auto old = items.find(order.front());
                    held -= old->second.bytes->size();
                    order.pop_front();
                    items.erase(old);
                }
            } else {
                done.state = State::Failed;
            }
            cv.notify_all();
        }
    }
};

std::optional<GameFiles::Found> GameFiles::locate(std::string_view path) const {
    // OpenStream's mode 1 first try (0x1000b205..0x1000b30c): "/data/" + path.
    return resolve(*this, vfsNormalize("/data/" + std::string(path)), nullptr);
}

std::shared_ptr<RandomAccessFile> GameFiles::open(std::string_view path) const {
    // Mode 1: "/data/" + path (0x1000b272), then, when that gave nothing, "/boot/" + path (0x1000b470). The second try
    // first makes the path's folders on disk (0x1000b405), even for a read that misses; nothing here reads a folder,
    // so that is not done.
    for (const char* mount : {"/data/", "/boot/"}) {
        std::string disk;
        if (auto found = resolve(*this, vfsNormalize(mount + std::string(path)), &disk)) {
            if (ReadAhead* ahead = readAheadShown_.load(std::memory_order_acquire)) {
                if (std::shared_ptr<RandomAccessFile> held = ahead->take(found->entry)) return held;
            }
            return found->archive->open(*found->entry);
        }
        if (disk.empty()) continue;
        if (std::unique_ptr<RandomAccessFile> f = folder_->open(disk))
            return std::shared_ptr<RandomAccessFile>(std::move(f));
    }
    return nullptr;
}

GameFiles::~GameFiles() = default;

GameFiles::ReadAhead& GameFiles::readAhead() const {
    if (ReadAhead* ahead = readAheadShown_.load(std::memory_order_acquire)) return *ahead;
    std::lock_guard make(readAheadMake_);
    if (!readAhead_) {
        readAhead_ = std::make_unique<ReadAhead>(prefetchBudget_);
        readAheadShown_.store(readAhead_.get(), std::memory_order_release);
    }
    return *readAhead_;
}

void GameFiles::prefetch(std::string_view path) const {
    // Only what the archives hold (mode 1's "/data/" try), read with pread on the archive's own file.
    const std::optional<Found> found = locate(path);
    if (!found) return;
    readAhead().add(found->archive, found->entry);
}

void GameFiles::setPrefetchBudget(size_t budgetBytes) {
    prefetchBudget_ = budgetBytes;
    if (ReadAhead* ahead = readAheadShown_.load(std::memory_order_acquire)) {
        std::lock_guard lock(ahead->m);
        ahead->budget = budgetBytes;
    }
}

size_t GameFiles::prefetchedBytes() const {
    ReadAhead* ahead = readAheadShown_.load(std::memory_order_acquire);
    if (!ahead) return 0;
    std::lock_guard lock(ahead->m);
    return ahead->held;
}

uint64_t GameFiles::prefetchHits() const {
    ReadAhead* ahead = readAheadShown_.load(std::memory_order_acquire);
    if (!ahead) return 0;
    std::lock_guard lock(ahead->m);
    return ahead->hits;
}

}  // namespace nyan::ig
