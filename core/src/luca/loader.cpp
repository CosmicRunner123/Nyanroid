#include "nyan/luca/loader.hpp"

#include <algorithm>

#include "nyan/common/error.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

namespace {

// Letting go of a file of these kinds drops it at once (state 9 instead of 8 in Kanon.exe 0x1400cd5c0).
bool goesAtOnce(FileKind kind) { return kind == FileKind::Fonts || kind == FileKind::Voices; }

// The saves' pictures lie in a cache of their own, with room for all of them, that nothing empties: Kanon.exe 0x141048700
// (0x1402b6a40), CARTAGRA.exe 0x1410fc980 (0x14031a9a0), LUNARiA.exe 0x14109c2c0 (0x1402a0b00), AIR.exe 0x1410a0960
// (0x1402b5fe0). The save page counts on it: it asks for a file only once and around the page it opens with. They are
// few and as small as they are in the save folder.
bool staysForGood(const GameFiles& files, FileKind kind, int id) {
    return kind == FileKind::Images && id >= GameFiles::kFirstSavePicture && id < GameFiles::kFirstSavePicture + files.rules().savePictures;
}

// What was asked for so many frames ago or less is about to be used.
constexpr uint64_t kStillWanted = 120;

}  // namespace

Loader::Loader(Services& services, Setup setup) : services_(services), setup_(setup) {
    for (unsigned i = 0; i < setup_.threads; ++i) threads_.emplace_back([this] { work(); });
}

Loader::~Loader() {
    {
        std::lock_guard hold(lock_);
        stop_ = true;
    }
    work_.notify_all();
    for (std::thread& t : threads_) t.join();
}

bool Loader::isSound(FileKind kind) {
    return kind == FileKind::Voices || kind == FileKind::Music || kind == FileKind::Effects || kind == FileKind::SystemSounds;
}

bool Loader::hasTexture(Key key) const {
    return key.kind == FileKind::Images && services_.textures && services_.textures->hasPicture(key.id);
}

// ---- reading: the only part that runs on other threads. It uses nothing but GameFiles' reading.

const CzImage* LoadedFile::image(CzImage& into) const {
    if (picture) return &*picture;
    if (!isCz(data)) return nullptr;
    decodeCz(data, into, std::max(2u, std::thread::hardware_concurrency() / 2), rules);
    return &into;
}

std::shared_ptr<const LoadedFile> Loader::make(Key key, bool decode) const {
    auto out = std::make_shared<LoadedFile>();
    out->kind = key.kind;
    out->id = key.id;
    try {
        const GameFiles& files = *services_.files;
        out->rules.early = files.rules().earlyPictures;
        const bool pictures = key.kind == FileKind::Images || key.kind == FileKind::Fonts;
        if (key.kind == FileKind::Images) {
            std::shared_ptr<const RandomAccessFile> file = files.open(key.kind, key.id);
            if (file->size() >= 4 && isBgMovie(file->readAt(0, 4))) {
                out->movie = readBgMovie(*file);
                out->file = std::move(file);
                return out;
            }
            out->data = file->readAll();
        } else {
            out->data = files.read(key.kind, key.id);
        }
        if (decode && pictures && isCz(out->data)) {
            out->picture.emplace();
            decodeCz(out->data, *out->picture, 1, out->rules);
            out->packed = std::make_shared<const Bytes>(std::move(out->data));
            Bytes().swap(out->data);
        }
    } catch (const std::exception& e) {
        out->picture.reset();
        out->error = e.what();
    }
    return out;
}

void Loader::work() {
    std::unique_lock hold(lock_);
    for (;;) {
        work_.wait(hold, [&] { return stop_ || !urgent_.empty() || canUnpack() || laterGoesOn(); });
        if (stop_) return;
        if (urgent_.empty() && canUnpack()) {
            const Unpack job = std::move(unpack_.front());
            unpack_.pop_front();
            unpacking_.push_back(job.key);
            hold.unlock();
            auto file = std::make_shared<LoadedFile>();
            file->kind = job.key.kind;
            file->id = job.key.id;
            file->rules.early = services_.files->rules().earlyPictures;
            file->packed = job.bytes;
            try {
                file->picture.emplace();
                decodeCz(*job.bytes, *file->picture, 1, file->rules);
            } catch (const std::exception&) {
                file.reset();  // whoever opens it says so
            }
            hold.lock();
            if (file) {
                finishedBytes_ += file->bytes();
                unpacked_.push_back({job.key, std::move(file), false, job.turn});
            }
            unpacking_.erase(std::find(unpacking_.begin(), unpacking_.end(), job.key));
            done_.notify_all();
            continue;
        }
        std::deque<Key>& from = !urgent_.empty() ? urgent_ : !history_.empty() ? history_ : later_;
        const Key key = from.front();
        from.pop_front();
        reading_.push_back(key);
        const bool further = &from != &urgent_ && !roomForLater_;
        if (further) readingFurther_.push_back(key);
        // What is asked for or comes next is on the screen soon: decoded here, it costs the frame that opens it nothing (a
        // picture of 3840 x 2160 would hold a tablet up for a quarter of a second).
        // With the room full it stays packed: makeRoom() lets others go for it.
        const bool decode = !further && heldBytes_ + finishedBytes_ < setup_.pictureBytes;
        hold.unlock();
        std::shared_ptr<const LoadedFile> file = make(key, decode);
        hold.lock();
        finishedBytes_ += file->bytes();
        finished_.push_back({key, std::move(file), further, 0});
        reading_.erase(std::find(reading_.begin(), reading_.end(), key));
        if (further) readingFurther_.erase(std::find(readingFurther_.begin(), readingFurther_.end(), key));
        done_.notify_all();
    }
}

// ---- the engine's thread

void Loader::keepPacked(Key key, std::shared_ptr<const Bytes> bytes) {
    if (key.kind != FileKind::Images || !bytes || bytes->empty() || bytes->size() > setup_.packedBytes / 4) return;
    forgetPacked(key);
    packedBytes_ += bytes->size();
    packed_[key] = {std::move(bytes), packedOrder_.insert(packedOrder_.end(), key)};
    // Those the story is still to come to go last.
    const auto ahead = [this](const Key& k) { return std::any_of(further_.begin(), further_.end(), [&](const Further& o) { return o.key == k; }); };
    while (packedBytes_ > setup_.packedBytes) {
        const auto at = std::find_if_not(packedOrder_.begin(), packedOrder_.end(), ahead);
        forgetPacked(at == packedOrder_.end() ? packedOrder_.front() : Key(*at));
    }
}

void Loader::forgetPacked(Key key) {
    const auto it = packed_.find(key);
    if (it == packed_.end()) return;
    packedBytes_ -= it->second.bytes->size();
    packedOrder_.erase(it->second.place);
    packed_.erase(it);
}

void Loader::keepPackedOf(Key key, const Entry& entry) {
    if (key.kind == FileKind::Images && entry.file && !entry.file->data.empty() && !hasPacked(key))
        keepPacked(key, std::make_shared<const Bytes>(entry.file->data));
}

void Loader::touch(Entry& entry) {
    entry.left = false;
    entry.askedAt = frame_;
    if (entry.state == State::Loaded) order_.splice(order_.end(), order_, entry.place);
}

void Loader::setFile(Key key, Entry& entry, std::shared_ptr<const LoadedFile> file) {
    // The saves' pictures take nothing from the room of the others, as their cache is another one in the exes.
    size_t ownCache = 0;
    size_t& bytes = staysForGood(*services_.files, key.kind, key.id) ? ownCache : room(key.kind);
    if (entry.file) bytes -= entry.file->bytes();
    entry.file = std::move(file);
    if (entry.file) bytes += entry.file->bytes();
}

void Loader::drop(std::map<Key, Entry>::iterator it) {
    setFile(it->first, it->second, nullptr);
    if (it->second.state == State::Loaded) order_.erase(it->second.place);
    entries_.erase(it);
}

// False if there is no such file.
bool Loader::ask(Key key, Rank rank) {
    ++turn_;
    if (rank == Rank::Later && key.kind == FileKind::Images) coming_[key.id].push_back(turn_);
    auto it = entries_.find(key);
    if (it == entries_.end()) {
        if (!services_.files->has(key.kind, key.id)) {
            if (onMissing) onMissing(key.kind, key.id);
            return false;
        }
        if (hasTexture(key)) return true;
        if (rank == Rank::Later && hasPacked(key) && !threads_.empty()) {
            if (std::none_of(further_.begin(), further_.end(), [&](const Further& o) { return o.key == key; })) further_.push_back({key, turn_});
            return true;
        }
        if (rank == Rank::Urgent && !threads_.empty() && hasPacked(key)) {
            if (awaited(key)) return true;
            const auto next = std::find_if(further_.begin(), further_.end(), [&](const Further& o) { return o.key == key; });
            std::lock_guard hold(lock_);
            const bool begun = std::any_of(unpack_.begin(), unpack_.end(), [&](const Unpack& job) { return job.key == key; }) ||
                               std::find(unpacking_.begin(), unpacking_.end(), key) != unpacking_.end();
            if (begun || (next != further_.end() && heldBytes_ + finishedBytes_ < setup_.pictureBytes)) {
                // The frame that opens it is not held up by the decoding: it comes when a thread has done it.
                if (!begun) {
                    unpack_.push_front({key, packed_.find(key)->second.bytes, next->turn});
                    further_.erase(next);
                }
                awaited_.insert(key);
                work_.notify_one();
                return true;
            }
        }
        it = entries_.emplace(key, Entry{}).first;
        it->second.rank = rank;
        it->second.turn = turn_;
    } else {
        Entry& e = it->second;
        touch(e);
        if (e.state == State::Loaded) {
            if (e.file || e.again || hasTexture(key)) return true;
            e.again = true;  // kept, but the picture made of it has been given up meanwhile
        } else {
            if (e.rank >= rank) return true;
            std::lock_guard hold(lock_);
            std::deque<Key>& from = waiting(e.rank);
            e.rank = rank;
            const auto at = std::find(from.begin(), from.end(), key);
            if (at == from.end()) return true;  // being read already
            from.erase(at);
            waiting(rank).push_back(key);
            work_.notify_one();
            return true;
        }
    }
    it->second.askedAt = frame_;
    {
        std::lock_guard hold(lock_);
        waiting(rank).push_back(key);
    }
    work_.notify_one();
    return true;
}

bool Loader::request(FileKind kind, int id) {
    if (services_.files->inMemory(kind, id)) return true;
    return ask({kind, id}, Rank::Urgent);
}

void Loader::queue(FileKind kind, int id) {
    if (!services_.files->inMemory(kind, id)) ask({kind, id}, Rank::Later);
}

void Loader::queueHistory(FileKind kind, int id) {
    if (!services_.files->inMemory(kind, id)) ask({kind, id}, Rank::History);
}

bool Loader::awaited(Key key) {
    const auto it = awaited_.find(key);
    if (it == awaited_.end()) return false;
    {
        std::lock_guard hold(lock_);
        const auto same = [&](const auto& job) { return job.key == key; };
        if (std::any_of(unpack_.begin(), unpack_.end(), same) || std::any_of(unpacked_.begin(), unpacked_.end(), same) ||
            std::find(unpacking_.begin(), unpacking_.end(), key) != unpacking_.end())
            return true;
    }
    awaited_.erase(it);  // it is there, or there was no room for it: who opens it decodes it
    return false;
}

bool Loader::loaded(FileKind kind, int id) {
    const Key key{kind, id};
    const auto it = entries_.find(key);
    if (it != entries_.end() && it->second.state == State::Loaded) return true;
    if (awaited(key)) return false;
    return hasTexture(key) || hasPacked(key) || services_.files->inMemory(kind, id) || !services_.files->has(kind, id);
}

// Kanon.exe 0x1400d0da0: only counts for a file that is there.
void Loader::keep(FileKind kind, int id) {
    if (!loaded(kind, id) || !services_.files->has(kind, id)) return;
    auto [it, fresh] = entries_.try_emplace({kind, id});
    Entry& e = it->second;
    if (e.state != State::Loaded) {  // the texture store has it, or it lies in an archive that is always there
        if (!fresh) {
            std::lock_guard hold(lock_);
            eraseWaiting(it->first);
        }
        e.state = State::Loaded;
        e.place = order_.insert(order_.end(), it->first);
    }
    ++e.uses;
    touch(e);
}

// Kanon.exe 0x1400cd6e0, 0x1400cd5c0.
void Loader::release(FileKind kind, int id) {
    const auto it = entries_.find({kind, id});
    if (it == entries_.end() || it->second.state != State::Loaded) return;
    if (it->second.uses > 0 && --it->second.uses > 0) return;
    if (goesAtOnce(kind) || !it->second.file) drop(it);
}

std::vector<int> Loader::filesOf(FileKind kind, int id) {
    if (kind == FileKind::Images) return services_.files->pictureFiles(id);
    return services_.files->has(kind, id) ? std::vector<int>{id} : std::vector<int>{};
}

bool Loader::requestPicture(int id) {
    if (id < 0) return true;
    bool all = true;
    for (const int file : services_.files->pictureFiles(id)) all &= request(FileKind::Images, file);
    return all;
}

bool Loader::pictureLoaded(int id) {
    for (const int file : services_.files->pictureFiles(id)) {
        if (!loaded(FileKind::Images, file)) return false;
    }
    return true;
}

std::shared_ptr<const LoadedFile> Loader::get(FileKind kind, int id) {
    const auto it = entries_.find({kind, id});
    if (it != entries_.end() && it->second.state == State::Loaded) return read(kind, id);
    if (services_.files->inMemory(kind, id)) return read(kind, id);
    if (hasTexture({kind, id}) || hasPacked({kind, id})) return read(kind, id);
    request(kind, id);
    return nullptr;
}

std::shared_ptr<const LoadedFile> Loader::read(FileKind kind, int id) {
    const Key key{kind, id};
    const auto it = entries_.find(key);
    if (it != entries_.end() && it->second.file) {
        touch(it->second);
        return it->second.file;
    }
    if (!services_.files->has(kind, id)) return nullptr;
    std::shared_ptr<const LoadedFile> file;
    {
        // A thread may have it in hand.
        std::unique_lock hold(lock_);
        eraseWaiting(key);
        const auto free = [&](const std::vector<Key>& keys) { return std::find(keys.begin(), keys.end(), key) == keys.end(); };
        done_.wait(hold, [&] { return free(reading_) && free(unpacking_); });
        for (std::vector<Done>* from : {&finished_, &unpacked_}) {
            const auto at = std::find_if(from->begin(), from->end(), [&](const Done& d) { return d.key == key; });
            if (file || at == from->end()) continue;
            file = std::move(at->file);
            finishedBytes_ -= file->bytes();
            from->erase(at);
        }
    }
    if (const auto packed = packed_.find(key); !file && packed != packed_.end()) {
        auto again = std::make_shared<LoadedFile>();
        again->kind = kind;
        again->id = id;
        again->data = *packed->second.bytes;
        file = std::move(again);
        packedOrder_.splice(packedOrder_.end(), packedOrder_, packed->second.place);
    }
    if (!file) file = make(key, false);
    accept({key, file, false, 0});
    // One of the story ahead that was there packed: it has come this far.
    if (const auto next = std::find_if(further_.begin(), further_.end(), [&](const Further& o) { return o.key == key; }); next != further_.end()) {
        entries_.find(key)->second.turn = next->turn;
        further_.erase(next);
    }
    return file;
}

void Loader::opened(FileKind kind, int id) {
    const auto it = entries_.find({kind, id});
    if (it == entries_.end() || !it->second.file || it->second.file->movie || staysForGood(*services_.files, kind, id)) return;
    if (it->second.rank == Rank::Later) reached_ = std::max(reached_, it->second.turn);
    keepPackedOf(it->first, it->second);
    if (it->second.uses == 0) drop(it);
    else setFile(it->first, it->second, nullptr);
}

void Loader::textureGone(int picture) {
    const auto coming = coming_.find(picture);
    if (coming == coming_.end()) return;
    std::vector<uint64_t>& turns = coming->second;
    turns.erase(turns.begin(), std::upper_bound(turns.begin(), turns.end(), reached_));
    if (turns.empty()) {
        coming_.erase(coming);
        return;
    }
    const uint64_t turn = turns.front();
    const Key key{FileKind::Images, picture};
    if (entries_.contains(key) || !ask(key, Rank::Urgent)) return;
    // Read at once, but as one of those ahead, at the place it had among them.
    if (const auto it = entries_.find(key); it != entries_.end()) it->second.rank = Rank::Later, it->second.turn = turn;
}

void Loader::forget(FileKind kind, int id) {
    const Key key{kind, id};
    forgetPacked(key);
    {
        std::unique_lock hold(lock_);
        eraseWaiting(key);
        const auto free = [&](const std::vector<Key>& keys) { return std::find(keys.begin(), keys.end(), key) == keys.end(); };
        done_.wait(hold, [&] { return free(reading_) && free(unpacking_); });
        for (std::vector<Done>* from : {&finished_, &unpacked_}) {
            std::erase_if(*from, [&](const Done& d) {
                if (d.key != key) return false;
                finishedBytes_ -= d.file->bytes();
                return true;
            });
        }
    }
    const auto it = entries_.find(key);
    if (it == entries_.end()) return;
    it->second.again = false;
    if (it->second.uses == 0) drop(it);
    else setFile(key, it->second, nullptr);
}

void Loader::accept(Done done) {
    if (!done.file->error.empty() && services_.host) {
        services_.host->log("Luca System: file " + std::to_string(done.key.id) + " of kind " +
                            std::to_string(static_cast<int>(done.key.kind)) + ": " + done.file->error);
    }
    auto [it, fresh] = entries_.try_emplace(done.key);
    Entry& e = it->second;
    if (done.further && done.key.kind == FileKind::Images && e.state != State::Loaded && e.rank != Rank::Urgent && isCz(done.file->data)) {
        const Further next{done.key, e.turn};
        const bool story = e.rank == Rank::Later;
        keepPacked(done.key, std::make_shared<const Bytes>(done.file->data));
        if (hasPacked(done.key)) {
            entries_.erase(it);
            if (story) further_.push_back(next);
            return;
        }
    }
    if (fresh) e.askedAt = frame_;
    if (e.state != State::Loaded) {
        e.state = State::Loaded;
        e.place = order_.insert(order_.end(), done.key);
    }
    e.again = false;
    if (done.file->packed) keepPacked(done.key, done.file->packed);
    setFile(done.key, e, std::move(done.file));
}

// The limits of the exe's caches (Kanon.exe 0x1402b69e0): files nobody keeps go, the one used longest ago first. One that was
// asked for in this frame or the last stays: its task is still waiting for others.
// Of what was read ahead for the story, which is still to come, the last goes first: the first is what is needed next.
void Loader::makeRoom() {
    const auto tooMuch = [&] { return pictureBytes_ > setup_.pictureBytes || soundBytes_ > setup_.soundBytes; };
    const auto letGo = [&](Key key, bool ahead, uint64_t frames) {
        const auto it = entries_.find(key);
        const Entry& e = it->second;
        if (isAhead(e) != ahead || e.uses > 0 || !e.file || e.askedAt + frames >= frame_ || staysForGood(*services_.files, key.kind, key.id)) return;
        if (isSound(key.kind) ? soundBytes_ > setup_.soundBytes : pictureBytes_ > setup_.pictureBytes) {
            const uint64_t turn = e.turn;
            keepPackedOf(key, e);
            drop(it);
            if (!ahead || isSound(key.kind)) return;
            // Once more when there is room again.
            if (hasPacked(key) && !threads_.empty()) return void(further_.push_front({key, turn}));
            readAgain(key, turn);
        }
    };
    for (auto at = order_.begin(); at != order_.end() && tooMuch();) letGo(*at++, false, kStillWanted);
    if (!tooMuch()) return;
    std::vector<std::pair<uint64_t, Key>> ahead;
    for (const Key& key : order_) {
        if (const Entry& e = entries_.find(key)->second; isAhead(e)) ahead.push_back({e.turn, key});
    }
    std::sort(ahead.begin(), ahead.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (auto at = ahead.begin(); at != ahead.end() && tooMuch(); ++at) letGo(at->second, true, 1);
    for (auto at = order_.begin(); at != order_.end() && tooMuch();) letGo(*at++, false, 1);
}

// Pictures nobody has opened before what they were read for ended (a title's, another branch's of the story) would take the room
// that is needed to read ahead for ever: they stay as they are in the archives, and the ones used longest ago go first.
void Loader::letLeftGo() {
    const size_t enough = setup_.pictureBytes / 2;
    if (pictureBytes_ < enough || (history_.empty() && later_.empty())) return;
    for (auto at = order_.begin(); at != order_.end() && pictureBytes_ >= enough;) {
        const auto it = entries_.find(*at++);
        const Entry& e = it->second;
        if (!isBehind(e) || !e.file || isSound(it->first.kind) || staysForGood(*services_.files, it->first.kind, it->first.id)) continue;
        keepPackedOf(it->first, e);
        drop(it);
    }
}

// The title asks for the pictures of every page it leads to (180 MB of Summer Pockets' at once), and most are not opened for
// long: a quarter of the room holds the last ones decoded, the others are there as the exe has them, packed.
void Loader::letIdleGo() {
    const auto idle = [&](Key key, const Entry& e) {
        return e.file && e.file->picture && e.uses == 0 && !isAhead(e) && e.askedAt + kStillWanted < frame_ && !staysForGood(*services_.files, key.kind, key.id);
    };
    const size_t enough = setup_.pictureBytes / 4;
    if (pictureBytes_ <= enough) return;
    size_t bytes = 0;
    for (const Key& key : order_) {
        const Entry& e = entries_.find(key)->second;
        if (idle(key, e)) bytes += e.file->bytes();
    }
    for (auto at = order_.begin(); at != order_.end() && bytes > enough;) {
        const auto it = entries_.find(*at++);
        if (!idle(it->first, it->second) || !hasPacked(it->first)) continue;
        bytes -= it->second.file->bytes();
        idleGone_.insert(it->first);
        drop(it);
    }
}

// Read ahead once, and gone since: once more when there is room again.
void Loader::readAgain(Key key, uint64_t turn) {
    Entry& again = entries_[key];
    again.turn = turn;
    again.askedAt = frame_;
    std::lock_guard hold(lock_);
    later_.push_front(key);
}

void Loader::decodeFurther() {
    size_t packed = 0;
    std::erase_if(further_, [&](const Further& next) {
        const auto it = packed_.find(next.key);
        if (entries_.contains(next.key) || hasTexture(next.key) || next.turn <= reached_) return true;
        if (it == packed_.end()) {
            readAgain(next.key, next.turn);
            return true;
        }
        packed += it->second.bytes->size();
        return false;
    });
    // Sounds that were played already make room for the others (makeRoom()).
    size_t sounds = 0;
    for (const auto& [key, e] : entries_) {
        if (e.file && isSound(key.kind) && (e.uses > 0 || isAhead(e))) sounds += e.file->bytes();
    }
    std::lock_guard hold(lock_);
    roomFurther_ = packed < setup_.packedBytes / 2 && sounds < setup_.soundBytes / 2;
    while (!further_.empty() && pictureBytes_ < setup_.pictureBytes / 2 && unpack_.size() + unpacking_.size() < threads_.size()) {
        const Further next = further_.front();
        further_.pop_front();
        if (std::find(unpacking_.begin(), unpacking_.end(), next.key) == unpacking_.end())
            unpack_.push_back({next.key, packed_.find(next.key)->second.bytes, next.turn});
    }
}

void Loader::expectPage() {
    if (idleGone_.empty() || threads_.empty()) return;
    std::lock_guard hold(lock_);
    for (const Key& key : std::exchange(idleGone_, {})) {
        if (const auto it = packed_.find(key); it != packed_.end() && !entries_.contains(key) && !hasTexture(key))
            unpack_.push_back({key, it->second.bytes, 0});
    }
    work_.notify_all();
}

bool Loader::canUnpack() const { return !unpack_.empty() && heldBytes_ + finishedBytes_ < setup_.pictureBytes; }

void Loader::frame() {
    ++frame_;
    std::vector<Done> done, unpacked;
    if (threads_.empty()) {
        // Nothing else reads: all that is wanted, and of the rest as much as there is room for.
        std::deque<Key> urgent;
        urgent.swap(urgent_);
        for (const Key& key : urgent) accept({key, make(key, pictureBytes_ < setup_.pictureBytes / 2), false, 0});
        makeRoom();
        while (!(history_.empty() && later_.empty()) && pictureBytes_ < setup_.pictureBytes / 4 * 3) {
            std::deque<Key>& from = !history_.empty() ? history_ : later_;
            const Key key = from.front();
            from.pop_front();
            accept({key, make(key, pictureBytes_ < setup_.pictureBytes / 2), false, 0});
        }
        makeRoom();
        return;
    }
    {
        std::lock_guard hold(lock_);
        done.swap(finished_);
        unpacked.swap(unpacked_);
        finishedBytes_ = 0;
    }
    for (Done& d : done) accept(std::move(d));
    for (Done& d : unpacked) {
        if (entries_.contains(d.key) || !hasPacked(d.key) || hasTexture(d.key)) continue;
        accept(d);
        Entry& e = entries_.find(d.key)->second;
        if (d.turn != 0) e.turn = d.turn;
        else e.rank = Rank::Urgent;
    }
    makeRoom();
    letIdleGo();
    decodeFurther();
    bool wake = false;
    {
        std::lock_guard hold(lock_);
        letLeftGo();
        heldBytes_ = pictureBytes_;
        if (heldBytes_ >= setup_.pictureBytes) {  // no room for more
            for (auto job = unpack_.rbegin(); job != unpack_.rend(); ++job)
                if (job->turn != 0) further_.push_front({job->key, job->turn});
            unpack_.clear();
        }
        // No further ahead than there is room for them decoded; the others follow as the first ones are used.
        roomForLater_ = pictureBytes_ < setup_.pictureBytes / 2;
        wake = laterGoesOn();
        wake = wake || canUnpack();
    }
    if (wake) work_.notify_all();
}

void Loader::eraseWaiting(const Key& key) {
    for (std::deque<Key>* queue : {&urgent_, &history_, &later_}) std::erase(*queue, key);
    std::erase_if(unpack_, [&](const Unpack& job) { return job.key == key; });
}

void Loader::forgetWaiting(std::deque<Key>& queue) {
    std::deque<Key> waiting;
    {
        std::lock_guard hold(lock_);
        waiting.swap(queue);
    }
    for (const Key& key : waiting) {
        const auto it = entries_.find(key);
        if (it == entries_.end()) continue;
        if (it->second.state == State::Loaded) it->second.again = false;
        else entries_.erase(it);
    }
}

void Loader::cancel() {
    forgetWaiting(later_);
    forgetWaiting(history_);
    for (auto& [key, entry] : entries_) {
        if (entry.state == State::Loaded && entry.uses == 0) entry.left = true;
    }
    coming_.clear();
    further_.clear();
    awaited_.clear();
    reached_ = turn_;
    std::lock_guard hold(lock_);
    cancelled_ = reading_;
    std::erase_if(cancelled_, [this](const Key& key) { return std::find(readingFurther_.begin(), readingFurther_.end(), key) != readingFurther_.end(); });
}

void Loader::cancelHistory() { forgetWaiting(history_); }

bool Loader::urgentWaiting() {
    std::lock_guard hold(lock_);
    return !urgent_.empty();
}

bool Loader::urgentOpen() {
    const std::set<Key> wanted = awaited_;
    if (std::any_of(wanted.begin(), wanted.end(), [this](const Key& key) { return awaited(key); })) return true;
    std::lock_guard hold(lock_);
    const auto asked = [this](const Key& key) {
        const auto it = entries_.find(key);
        return it != entries_.end() && it->second.state != State::Loaded && it->second.rank == Rank::Urgent;
    };
    return !urgent_.empty() || std::any_of(reading_.begin(), reading_.end(), asked);
}

bool Loader::emptying() {
    std::lock_guard hold(lock_);
    std::erase_if(cancelled_, [this](const Key& key) { return std::find(reading_.begin(), reading_.end(), key) == reading_.end(); });
    return !cancelled_.empty();
}

bool Loader::resting() {
    std::lock_guard hold(lock_);
    // Reading further ahead goes on for long, and is not what anybody waits for unless he has asked for that very file.
    return urgent_.empty() && std::none_of(reading_.begin(), reading_.end(), [this](const Key& key) {
        if (std::find(readingFurther_.begin(), readingFurther_.end(), key) == readingFurther_.end()) return true;
        const auto it = entries_.find(key);
        return it != entries_.end() && it->second.rank == Rank::Urgent;
    });
}

bool Loader::roomToQueue() {
    std::lock_guard hold(lock_);
    return later_.size() < 8000 - 500;
}

void Loader::dropUnused() {
    idleGone_.clear();
    further_.clear();
    awaited_.clear();
    {
        std::lock_guard hold(lock_);
        unpack_.clear();
    }
    packed_.clear();
    packedOrder_.clear();
    packedBytes_ = 0;
    for (auto it = entries_.begin(); it != entries_.end();) {
        const auto at = it++;
        if (at->second.state != State::Loaded || at->second.uses != 0) continue;
        if (!staysForGood(*services_.files, at->first.kind, at->first.id)) drop(at);
    }
}

// The threads go on with what is only queued ahead: there is room, and not too much waits for frame() already.
bool Loader::laterGoesOn() const {
    return !(history_.empty() && later_.empty()) && (roomForLater_ || roomFurther_) && finishedBytes_ < setup_.pictureBytes / 4;
}

bool Loader::quiet() const { return urgent_.empty() && reading_.empty() && unpacking_.empty() && !canUnpack() && !laterGoesOn(); }

bool Loader::settled() {
    std::lock_guard hold(lock_);
    return quiet();
}

bool Loader::idle() {
    std::lock_guard hold(lock_);
    return quiet() && finished_.empty() && unpacked_.empty();
}

void Loader::finish() {
    if (threads_.empty()) return frame();
    do {
        {
            std::unique_lock hold(lock_);
            // Results taken over make room for the next ones, so not everything has to be over at once.
            done_.wait(hold, [this] { return quiet() || !finished_.empty() || !unpacked_.empty(); });
        }
        frame();
    } while (!idle());
}

std::string Loader::list() {
    std::vector<std::pair<size_t, std::string>> lines;
    size_t decoded = 0, stored = 0;
    for (const auto& [key, e] : entries_) {
        if (!e.file) continue;
        const size_t pixels = e.file->picture ? e.file->bytes() : 0, bytes = e.file->bytes() - pixels;
        decoded += pixels, stored += bytes;
        std::string line = "file " + std::to_string(static_cast<int>(key.kind)) + ":" + std::to_string(key.id) + " " + std::to_string(pixels + bytes);
        line += pixels != 0 ? " decoded" : " as stored";
        if (e.uses > 0) line += " kept " + std::to_string(e.uses);
        line += e.rank == Rank::Urgent ? " asked" : isAhead(e) ? " ahead" : " behind";
        if (e.left) line += " left";
        lines.push_back({pixels + bytes, line + " " + std::to_string(frame_ - e.askedAt) + " frames ago"});
    }
    std::sort(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    size_t waiting = 0;
    {
        std::lock_guard hold(lock_);
        waiting = urgent_.size() + history_.size() + later_.size();
    }
    waiting += further_.size();
    std::string out = "loader: decoded " + std::to_string(decoded) + ", files " + std::to_string(stored) + ", packed pictures " +
                      std::to_string(packedBytes_) + " (" + std::to_string(packed_.size()) + "), " + std::to_string(waiting) + " wait\n";
    for (const auto& line : lines) out += "  " + line.second + "\n";
    out += "  packed ahead:";
    for (const Further& next : further_) out += " " + std::to_string(next.key.id);
    out += "\n  to be read:";
    {
        std::lock_guard hold(lock_);
        for (const Key& key : later_) out += " " + std::to_string(static_cast<int>(key.kind)) + ":" + std::to_string(key.id);
    }
    return out + "\n";
}

}  // namespace nyan::luca
