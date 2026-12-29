// nyan-cli's Innocent Grey (Flowers) commands: archives, pictures, sounds and movies.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "commands.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/ig/fault.hpp"
#include "nyan/ig/fonts_wanted.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/game_files.hpp"
#include "nyan/ig/host.hpp"
#include "nyan/ig/image.hpp"
#include "nyan/ig/natives.hpp"
#include "nyan/ig/save_store.hpp"
#include "nyan/ig/screens.hpp"
#include "nyan/ig/script.hpp"
#include "nyan/ig/smooth.hpp"
#include "nyan/common/sjis.hpp"
#include "nyan/media/mpeg_video.hpp"
#include "stb_image_write.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

namespace fs = std::filesystem;
using namespace nyan;
using namespace nyan::ig;

namespace {

void usage() {
    std::puts(
        "  Innocent Grey folders (Flowers):\n"
        "  nyan-cli info    <game-dir>                   The volume, its modules and patches, the archives\n"
        "  nyan-cli list    <game-dir> [filter]          List archive entries (archive/name, size)\n"
        "  nyan-cli extract <game-dir> <out-dir> [filter] [--png]\n"
        "                                                Extract entries, unscrambled, to <out-dir>/<archive>/;\n"
        "                                                --png also writes each picture as PNG\n"
        "  nyan-cli movie   <game-dir> <archive/name> [out-dir] [seconds...]\n"
        "                                                A movie's streams, decoded from the archive; frames at\n"
        "                                                those times as PNG\n"
        "  nyan-cli verify  <game-dir> [--threads N]     Read every entry, check its signature and decode it\n"
        "                                                (pictures, Ogg page CRCs and sound, movie headers)\n"
        "  nyan-cli scripts <game-dir>                   Walk every script as the interpreter steps: each must end\n"
        "                                                at its last byte, jumps at instruction starts; opcode use\n"
        "  nyan-cli dis     <game-dir> <script>          A script's listing\n"
        "  nyan-cli playall <game-dir> [script] [--threads N]\n"
        "                                                Run every script (or one) headless on the virtual clock,\n"
        "                                                clicking through and taking the first choice; report\n"
        "                                                stuck scripts, errors, unhandled opcodes and states,\n"
        "                                                missing files\n"
        "  nyan-cli boot    <game-dir> <frames> [--script NAME] [--click F:X,Y] [--rclick F:X,Y] [--key F:VK]\n"
        "                   [--move F:X,Y] [--wheel F:N] [--ctrl F:N] [--trace] [--draw F] [--saves DIR]\n"
        "                                                Run frame by frame from boot (or a script), printing\n"
        "                                                state changes (--ctrl: hold Ctrl from frame F for N\n"
        "                                                frames; --trace: every instruction; --draw:\n"
        "                                                frame F's draw list and transition, repeatable; --saves:\n"
        "                                                keep config.dat and the saves in DIR, else in memory)\n"
        "  nyan-cli saveround <game-dir> [script] [--every N] [--follow N] [--screen | --resume] [--threads N]\n"
        "                                                Run scripts as playall; every N frames (500) quick-save,\n"
        "                                                load the file into a fresh game (--screen: as the load\n"
        "                                                screen does), check it writes the same blob, and compare\n"
        "                                                both games for N frames (300); --resume: the session's\n"
        "                                                resume file into a fresh game that has run no frame\n"
        "  nyan-cli font    <game-dir> [font-dir...]     The faces the text asks for that the game does not\n"
        "                                                supply, and those the font folders lack (the Android\n"
        "                                                library's missing-font warning)\n"
        "  nyan-cli natives <game-dir>                   Every opcode with its case in this Script.dll, its use and\n"
        "                                                Nyanroid's status; Himorogi's exports; layer methods\n"
        "                                                (tab-separated, for the catalogue)");
}

bool isIgDir(const std::string& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return false;
    try {
        return detectEngine(DirectoryGameFolder(dir)) == Engine::InnocentGrey;
    } catch (const std::exception&) {
        return false;
    }
}

std::string extensionOf(const std::string& name) {
    auto dot = name.rfind('.');
    return dot == std::string::npos ? "" : toLowerAscii(name.substr(dot + 1));
}

std::string stem(const std::string& name) {
    auto dot = name.rfind('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

bool matches(const std::string& name, const std::string& filter) {
    return filter.empty() || toLowerAscii(name).find(toLowerAscii(filter)) != std::string::npos;
}

std::string utcTime(uint32_t t) {
    std::time_t tt = t;
    std::tm tm{};
    gmtime_r(&tt, &tm);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

void writePng(const std::string& path, const Image& img) {
    if (!stbi_write_png(path.c_str(), img.width, img.height, 4, img.rgba.data(), img.width * 4)) {
        fail("cannot write " + path);
    }
}

GameFiles openGame(const std::string& dir) { return GameFiles(std::make_unique<DirectoryGameFolder>(dir)); }

int cmdInfo(const std::string& dir) {
    GameFiles game = openGame(dir);
    const GameFolder& folder = game.folder();
    std::printf("Folder: %s\n", dir.c_str());
    std::printf("Volume: %s\n", game.volume() ? volumeName(*game.volume()) : "unknown (Script.dll is not a known build)");

    std::printf("\nModules:\n");
    auto module = [&](const std::string& path) {
        auto f = folder.open(path);
        if (!f) {
            std::printf("  %-22s missing\n", path.c_str());
            return;
        }
        auto pe = PeImage::parse(f->readAll());
        std::printf("  %-22s %9llu bytes", path.c_str(), static_cast<unsigned long long>(f->size()));
        if (!pe) {
            std::printf("  (not a PE32 file)\n");
            return;
        }
        std::printf("  linked %s UTC", utcTime(pe->timestamp()).c_str());
        std::string added;
        for (const auto& s : pe->sections()) {
            if (s.name == ".patch" || s.name == ".add") added += (added.empty() ? "" : ", ") + s.name;
        }
        if (!added.empty()) std::printf("  added sections: %s", added.c_str());
        std::printf("\n");
    };
    module("FLOWERS.exe");
    // WinMain's start-up as the host models it (host.hpp readExeStartup).
    if (auto f = folder.open("FLOWERS.exe")) {
        const std::optional<PeImage> pe = PeImage::parse(f->readAll());
        if (const std::optional<ExeStartup> st = pe ? readExeStartup(*pe) : std::nullopt) {
            std::printf("  window: \"%s\" %dx%d, one instance (mutex \"%s\"), small-display box \"%s\" (%zu bytes)\n",
                        st->windowTitle.c_str(), st->clientWidth, st->clientHeight, st->mutexName.c_str(),
                        st->warningCaption.c_str(), st->warningText.size());
        } else {
            std::printf("  window: WinMain's start-up not found\n");
        }
    }
    for (const char* m : {"Script.dll", "Himorogi.dll", "D3D9Layer.dll", "D3D9Font.dll", "Movie.dll", "Sound.dll"}) {
        module(std::string("plugin/") + m);
    }
    // Hiver's fan patch as Game reads it (fault.hpp readFanPatch): only the injector's own build is the fan patch.
    if (game.volume() == Volume::Hiver) {
        const FanPatch fp = readFanPatch(game, Volume::Hiver);
        std::string what;
        if (!fp.ends.empty()) {
            what = "the injector's build: it ends the start at injection";
        } else if (fp.injected) {
            // The features as FanPatch lists them, in the injector's order.
            std::string made;
            for (const auto& f : fp.features) made += (made.empty() ? "" : ", ") + f;
            what = "the injector's build: injecting (\"/injector/enable\" true); features made: " +
                   (made.empty() ? std::string("none") : made);
        } else if (fp.present) {
            what = fp.enableFalse ? "the injector's build: \"/injector/enable\" false, no feature made"
                                  : "the injector's build: its start is not settled (below)";
        } else {
            what = folder.resolve("d3d9.dll").empty() ? "none (no d3d9.dll)" : "none (d3d9.dll is not the injector's build)";
        }
        std::printf("\nFan patch (d3d9.dll): %s\n", what.c_str());
        if (!fp.ends.empty()) std::printf("  ends: %s\n", fp.ends.c_str());
        for (const auto& u : fp.unsettled) std::printf("  unsettled: %s\n", u.c_str());
        for (const auto& n : fp.notes) std::printf("  note: %s\n", n.c_str());
    } else {
        std::printf("\nFan patch (d3d9.dll): none (Hiver only)\n");
    }
    std::printf("font/:");
    auto fonts = folder.listDir("font");
    if (fonts.empty()) std::printf(" (none)");
    for (const auto& f : fonts) std::printf(" %s", f.c_str());
    std::printf("\n");

    std::printf("\nArchives:\n  %-14s %7s %8s %14s\n", "Archive", "Version", "Entries", "Bytes");
    size_t total = 0;
    for (const auto& a : game.archives()) {
        uint64_t bytes = 0;
        for (const auto& e : a->entries()) bytes += e.size;
        total += a->entries().size();
        std::printf("  %-14s %7u %8zu %14llu\n", a->name().c_str(), a->version(), a->entries().size(),
                    static_cast<unsigned long long>(bytes));
    }
    std::printf("  %zu entries\n", total);
    return 0;
}

int cmdList(const std::string& dir, const std::string& filter) {
    GameFiles game = openGame(dir);
    for (const auto& a : game.archives()) {
        const std::string folderName = stem(a->name());
        for (const auto& e : a->entries()) {
            const std::string shown = folderName + "/" + e.name;
            if (matches(shown, filter)) std::printf("%-48s %10u\n", shown.c_str(), e.size);
        }
    }
    return 0;
}

int cmdExtract(const std::string& dir, const std::string& outDir, const std::string& filter, bool png) {
    GameFiles game = openGame(dir);
    size_t written = 0, pictures = 0;
    for (const auto& a : game.archives()) {
        const std::string folderName = stem(a->name());
        for (const auto& e : a->entries()) {
            const std::string shown = folderName + "/" + e.name;
            if (!matches(shown, filter)) continue;
            Bytes data = a->read(e);
            const fs::path out = fs::path(outDir) / folderName / e.name;
            fs::create_directories(out.parent_path());
            std::ofstream(out, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
            ++written;
            const std::string ext = extensionOf(e.name);
            if (png && (ext == "bmp" || ext == "png")) {
                try {
                    writePng(out.string() + ".png", decodeImage(data));
                    ++pictures;
                } catch (const std::exception& ex) {
                    std::fprintf(stderr, "%s: %s\n", shown.c_str(), ex.what());
                }
            }
        }
    }
    std::printf("%zu entries extracted to %s", written, outDir.c_str());
    if (png) std::printf(", %zu pictures as PNG", pictures);
    std::printf("\n");
    return 0;
}

// Ogg's CRC (polynomial 0x04c11db7, no reflection, initial value 0) over a page with its CRC field zeroed.
uint32_t oggCrc(const uint8_t* p, size_t n) {
    static const auto table = [] {
        std::vector<uint32_t> t(256);
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t r = i << 24;
            for (int k = 0; k < 8; ++k) r = (r & 0x80000000u) ? (r << 1) ^ 0x04c11db7u : (r << 1);
            t[i] = r;
        }
        return t;
    }();
    uint32_t crc = 0;
    for (size_t i = 0; i < n; ++i) crc = (crc << 8) ^ table[((crc >> 24) ^ p[i]) & 0xff];
    return crc;
}

// Checks every page's CRC; returns a problem or "". Counts the pages.
std::string checkOggPages(Bytes& d, size_t& pages) {
    size_t at = 0;
    while (at < d.size()) {
        if (d.size() - at < 27 || std::memcmp(&d[at], "OggS", 4) != 0) return "no Ogg page at byte " + std::to_string(at);
        const uint8_t segments = d[at + 26];
        if (d.size() - at < 27u + segments) return "page header runs past the end";
        size_t body = 0;
        for (int i = 0; i < segments; ++i) body += d[at + 27 + i];
        const size_t len = 27 + segments + body;
        if (d.size() - at < len) return "page runs past the end";
        const uint32_t want = readLE32(&d[at + 22]);
        std::memset(&d[at + 22], 0, 4);
        const uint32_t got = oggCrc(&d[at], len);
        writeLE32(&d[at + 22], want);
        if (got != want) return "CRC mismatch in the page at byte " + std::to_string(at);
        ++pages;
        at += len;
    }
    return "";
}

// PNG chunk CRCs (zlib's crc32 polynomial, reflected).
std::string checkPngChunks(const Bytes& d) {
    static const auto table = [] {
        std::vector<uint32_t> t(256);
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    size_t at = 8;
    while (at + 12 <= d.size()) {
        const uint32_t len = (uint32_t{d[at]} << 24) | (uint32_t{d[at + 1]} << 16) | (uint32_t{d[at + 2]} << 8) | d[at + 3];
        if (d.size() - at - 12 < len) return "chunk runs past the end";
        uint32_t c = 0xffffffffu;
        for (size_t i = at + 4; i < at + 8 + len; ++i) c = table[(c ^ d[i]) & 0xff] ^ (c >> 8);
        c ^= 0xffffffffu;
        const size_t q = at + 8 + len;
        const uint32_t want = (uint32_t{d[q]} << 24) | (uint32_t{d[q + 1]} << 16) | (uint32_t{d[q + 2]} << 8) | d[q + 3];
        if (c != want) return "chunk CRC mismatch at byte " + std::to_string(at);
        const bool end = std::memcmp(&d[at + 4], "IEND", 4) == 0;
        at = q + 4;
        if (end) return at == d.size() ? "" : std::to_string(d.size() - at) + " bytes after IEND";
    }
    return "no IEND chunk";
}

int cmdVerify(const std::string& dir, unsigned threads) {
    GameFiles game = openGame(dir);
    struct Item {
        const IgaArchive* archive;
        const IgaEntry* entry;
    };
    std::vector<Item> items;
    for (const auto& a : game.archives()) {
        for (const auto& e : a->entries()) items.push_back({a.get(), &e});
    }
    std::printf("Verifying %zu entries in %zu archives with %u threads\n", items.size(), game.archives().size(), threads);

    struct Stats {
        size_t count = 0, bad = 0;
        uint64_t bytes = 0;
        std::map<std::string, size_t> kinds;
    };
    std::map<std::string, Stats> stats;
    std::vector<std::string> failures;
    std::atomic<size_t> next{0};
    std::mutex mu;
    std::atomic<size_t> oggPages{0}, pngFiles{0};
    auto worker = [&] {
        for (size_t i; (i = next.fetch_add(1)) < items.size();) {
            const Item& it = items[i];
            const std::string ext = extensionOf(it.entry->name);
            std::string kind, problem;
            try {
                if (ext == "mpg") {
                    // Movies run to hundreds of MB: the headers here, the pictures in `movie`.
                    Bytes head(std::min<uint32_t>(it.entry->size, 4096));
                    it.archive->readAt(*it.entry, 0, head.data(), head.size());
                    static const uint8_t kPack[4] = {0, 0, 1, 0xba};
                    if (head.size() < 4 || std::memcmp(head.data(), kPack, 4) != 0) problem = "no MPEG pack header";
                    auto movie = media::MpegVideo::open(it.archive->open(*it.entry));
                    if (!movie) {
                        problem = "pl_mpeg cannot open it";
                    } else {
                        char k[96];
                        std::snprintf(k, sizeof k, "MPEG-1 %dx%d %.2f fps, sound %d Hz", movie->width(), movie->height(),
                                      movie->frameRate(), movie->sampleRate());
                        kind = k;
                    }
                } else {
                    Bytes data = it.archive->read(*it.entry);
                    if (ext == "ogg") {
                        size_t pages = 0;
                        problem = checkOggPages(data, pages);
                        oggPages += pages;
                        if (problem.empty()) {
                            int channels = 0, rate = 0;
                            short* pcm = nullptr;
                            const int frames = stb_vorbis_decode_memory(data.data(), static_cast<int>(data.size()), &channels, &rate, &pcm);
                            if (frames <= 0) problem = "Vorbis decode failed";
                            std::free(pcm);
                            kind = "Ogg Vorbis " + std::to_string(channels) + " ch " + std::to_string(rate) + " Hz";
                        }
                    } else if (ext == "bmp" || ext == "png") {
                        if (ext == "png") {
                            problem = checkPngChunks(data);
                            ++pngFiles;
                        }
                        if (problem.empty()) {
                            Image img = decodeImage(data);
                            kind = img.format + " " + std::to_string(img.width) + "x" + std::to_string(img.height);
                            if (ext == "bmp" && !(data[0] == 'B' && data[1] == 'M')) problem = "not a BMP";
                        }
                    } else if (ext == "s") {
                        kind = "script";
                    } else if (ext == "msk") {
                        kind = "mask " + std::to_string(data.size()) + " bytes";
                    } else if (ext == "psd") {
                        kind = data.size() >= 4 && std::memcmp(data.data(), "8BPS", 4) == 0 ? "PSD" : "";
                        if (kind.empty()) problem = "not a PSD";
                    } else {
                        kind = "." + ext;
                    }
                }
            } catch (const std::exception& ex) {
                problem = ex.what();
            }
            std::lock_guard<std::mutex> lock(mu);
            Stats& s = stats[it.archive->name()];
            ++s.count;
            s.bytes += it.entry->size;
            if (!kind.empty()) ++s.kinds[kind];
            if (!problem.empty()) {
                ++s.bad;
                failures.push_back(stem(it.archive->name()) + "/" + it.entry->name + ": " + problem);
            }
        }
    };
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < threads; ++t) pool.emplace_back(worker);
    for (auto& t : pool) t.join();

    size_t bad = 0;
    for (const auto& [name, s] : stats) {
        std::printf("  %-14s %7zu entries %14llu bytes  %zu bad\n", name.c_str(), s.count, static_cast<unsigned long long>(s.bytes), s.bad);
        for (const auto& [kind, n] : s.kinds) std::printf("      %7zu  %s\n", n, kind.c_str());
        bad += s.bad;
    }
    std::sort(failures.begin(), failures.end());
    for (size_t i = 0; i < failures.size() && i < 60; ++i) std::printf("FAIL %s\n", failures[i].c_str());
    std::printf("%zu entries, %zu bad; %zu Ogg pages and %zu PNG files with good CRCs\n", items.size(), bad,
                static_cast<size_t>(oggPages), static_cast<size_t>(pngFiles) - std::count_if(failures.begin(), failures.end(), [](const std::string& f) {
                    return f.find("chunk") != std::string::npos || f.find("IEND") != std::string::npos;
                }));
    return bad ? 1 : 0;
}

int cmdMovie(const std::string& dir, const std::string& path, const std::string& outDir, std::vector<double> times) {
    GameFiles game = openGame(dir);
    auto found = game.locate(path);
    if (!found) fail(path + ": not found (archive/name, e.g. video/xxx.mpg)");
    auto movie = media::MpegVideo::open(found->archive->open(*found->entry));
    if (!movie) fail(path + ": cannot decode");
    std::printf("%s: %dx%d, %.3f fps, sound %d Hz\n", path.c_str(), movie->width(), movie->height(), movie->frameRate(),
                movie->sampleRate());
    std::sort(times.begin(), times.end());
    size_t pictures = 0;
    for (double t = 0; !movie->ended(); t += 1.0 / movie->frameRate()) {
        if (movie->seek(t)) ++pictures;
        while (!times.empty() && times.front() <= t) {
            if (!outDir.empty() && !movie->rgba().empty()) {
                fs::create_directories(outDir);
                char name[64];
                std::snprintf(name, sizeof name, "/%s_%08.3f.png", stem(fs::path(path).filename().string()).c_str(), times.front());
                Image img{movie->width(), movie->height(), movie->rgba(), "movie"};
                writePng(outDir + name, img);
            }
            times.erase(times.begin());
        }
    }
    std::printf("%zu pictures, %.2f s\n", pictures, static_cast<double>(pictures) / movie->frameRate());
    if (movie->hasAudio()) {
        auto pull = movie->audioSource(false);
        std::vector<float> buf(4096 * 2);
        size_t frames = 0;
        double peak = 0;
        for (int n; (n = pull(buf.data(), 4096)) > 0;) {
            frames += static_cast<size_t>(n);
            for (int i = 0; i < n * 2; ++i) peak = std::max(peak, static_cast<double>(std::abs(buf[static_cast<size_t>(i)])));
        }
        std::printf("sound: %.2f s, peak %.3f\n", static_cast<double>(frames) / movie->sampleRate(), peak);
    }
    return 0;
}

// The decoded scripts of script.iga, by name.
std::vector<std::pair<std::string, Bytes>> loadScripts(const GameFiles& game) {
    const IgaArchive* a = game.archive("script");
    if (!a) fail("no script.iga");
    std::vector<std::pair<std::string, Bytes>> out;
    for (const auto& e : a->entries()) {
        if (extensionOf(e.name) == "s") out.emplace_back(e.name, decodeScript(a->read(e)));
    }
    return out;
}

Volume requireVolume(const GameFiles& game) {
    if (!game.volume()) fail("plugin/Script.dll is not one of the four Flowers builds");
    return *game.volume();
}

const char* stringRuleName(StringLength s) {
    switch (s) {
    case StringLength::None: return "-";
    case StringLength::Byte2: return "byte2";
    case StringLength::Byte3: return "byte3";
    case StringLength::Byte7: return "byte7";
    case StringLength::Byte8: return "byte8";
    }
    return "?";
}

const char* flowName(Flow f) {
    switch (f) {
    case Flow::Next: return "next";
    case Flow::Jump: return "jump";
    case Flow::JumpIf: return "jump-if";
    case Flow::JumpTable: return "jump-table";
    case Flow::LoadScript: return "load-script";
    case Flow::Stall: return "stall";
    }
    return "?";
}

// What `scripts` and `natives` count per opcode.
struct OpUse {
    size_t count = 0;
    std::map<std::string, size_t> files;
};

int cmdScripts(const std::string& dir) {
    GameFiles game = openGame(dir);
    const Volume volume = requireVolume(game);
    auto scripts = loadScripts(game);
    const IgaArchive* archive = game.archive("script");
    std::map<uint8_t, OpUse> uses;
    std::vector<std::string> problems;
    size_t exact = 0, instructions = 0, targets = 0, offBoundary = 0, loads = 0, missingLoads = 0, fanPatchDiffers = 0;
    for (const auto& [name, bytes] : scripts) {
        const ByteSpan span(bytes);
        std::vector<bool> starts(bytes.size() + 1, false);
        std::vector<std::pair<size_t, uint32_t>> jumps;
        size_t pc = 0;
        std::string problem;
        try {
            while (pc < bytes.size()) {
                Instruction ins = decodeInstruction(volume, span, pc);
                starts[pc] = true;
                ++instructions;
                OpUse& u = uses[ins.op];
                ++u.count;
                ++u.files[name];
                for (uint32_t t : jumpTargets(ins, span)) jumps.emplace_back(pc, t);
                if (ins.op == 0x02) {
                    ++loads;
                    std::string target(reinterpret_cast<const char*>(&bytes[ins.stringOffset]), ins.stringLength);
                    if (!archive->find(target)) {
                        ++missingLoads;
                        problems.push_back(name + ": loads " + target + ", which script.iga lacks");
                    }
                }
                if (ins.op == 0x00 && ins.length >= 4 && bytes[pc + 3] != ins.stringLength) ++fanPatchDiffers;
                pc = ins.next;
            }
        } catch (const std::exception& e) {
            problem = e.what();
        }
        if (problem.empty() && pc == bytes.size()) {
            ++exact;
        } else {
            problems.push_back(name + ": " + (problem.empty() ? "ends past the file" : problem));
        }
        for (const auto& [from, t] : jumps) {
            ++targets;
            if (t > bytes.size() || !starts[t]) {
                ++offBoundary;
                char b[160];
                std::snprintf(b, sizeof b, "%s: jump at %06zx to %06x, not an instruction start", name.c_str(), from, t);
                problems.push_back(b);
            }
        }
    }
    std::printf("%s: %zu scripts, %zu end exactly at their last byte; %zu instructions\n", volumeName(volume), scripts.size(), exact,
                instructions);
    std::printf("%zu jump targets, %zu not at an instruction start; %zu script loads, %zu of missing scripts\n", targets,
                offBoundary, loads, missingLoads);
    if (volume == Volume::Hiver) {
        std::printf("Text lines whose measured length (the fan patch's) differs from byte 3: %zu\n", fanPatchDiffers);
    }
    std::printf("\nOpcodes used (%zu kinds):\n", uses.size());
    for (const auto& [op, u] : uses) {
        const OpcodeInfo* info = opcodeInfo(volume, op);
        std::printf("  %02x %-22s %8zu in %3zu scripts\n", op, info ? info->name : "?", u.count, u.files.size());
    }
    if (!problems.empty()) {
        std::printf("\nProblems (%zu):\n", problems.size());
        for (size_t i = 0; i < problems.size() && i < 60; ++i) std::printf("  %s\n", problems[i].c_str());
    }
    return problems.empty() ? 0 : 1;
}

// A string operand as the listing shows it: text up to its NUL, as Shift-JIS; names as they are.
std::string shownString(const Instruction& ins, const Bytes& bytes) {
    size_t n = 0;
    while (n < ins.stringLength && bytes[ins.stringOffset + n] != 0) ++n;
    return sjisToUtf8(std::string_view(reinterpret_cast<const char*>(&bytes[ins.stringOffset]), n));
}

int cmdDis(const std::string& dir, const std::string& script) {
    GameFiles game = openGame(dir);
    const Volume volume = requireVolume(game);
    const IgaArchive* a = game.archive("script");
    if (!a) fail("no script.iga");
    std::string name = script;
    if (extensionOf(name) != "s") name += ".s";
    const IgaEntry* e = a->find(name);
    if (!e) fail(name + ": not in script.iga");
    const Bytes bytes = decodeScript(a->read(*e));
    const ByteSpan span(bytes);
    for (size_t pc = 0; pc < bytes.size();) {
        Instruction ins;
        try {
            ins = decodeInstruction(volume, span, pc);
        } catch (const std::exception& ex) {
            std::printf("%06zx  error: %s\n", pc, ex.what());
            return 1;
        }
        std::string head;
        for (size_t i = 0; i < ins.length && pc + i < bytes.size(); ++i) {
            char h[4];
            std::snprintf(h, sizeof h, "%02x ", bytes[pc + i]);
            head += h;
        }
        std::printf("%06zx  %-20s %s", pc, ins.info->name, head.c_str());
        if (ins.stringLength) std::printf("\"%s\"", shownString(ins, bytes).c_str());
        auto targets = jumpTargets(ins, span);
        for (size_t i = 0; i < targets.size(); ++i) std::printf("%s%06x", i ? "," : " -> ", targets[i]);
        std::printf("\n");
        pc = ins.next;
    }
    return 0;
}

// The dispatcher of each volume's Script.dll, and its byte and jump tables as the DLL holds them:
// `CMP r, bound; JA default; MOVZX r, byte [r + bytes]; JMP [r * 4 + jumps]`.
struct Dispatcher {
    uint32_t address = 0, bound = 0, byteTable = 0, jumpTable = 0;
};

uint32_t dispatcherAddress(Volume v) {
    switch (v) {
    case Volume::Printemps: return 0x1001a5d0;
    case Volume::Ete: return 0x1001a170;
    case Volume::Automne: return 0x1001a580;
    case Volume::Hiver: return 0x1001d8f0;
    }
    return 0;
}

std::optional<Dispatcher> findDispatcher(const PeImage& dll, Volume v) {
    Dispatcher d;
    d.address = dispatcherAddress(v);
    auto off = dll.offsetOf(d.address);
    if (!off) return std::nullopt;
    const Bytes& b = dll.bytes();
    for (size_t i = *off; i + 14 < b.size() && i < *off + 0x80; ++i) {
        // MOVZX r32, byte [r32 + disp32] (0F B6, mod 10) then JMP [r32 * 4 + disp32] (FF 24 85..BD)
        if (b[i] == 0x0f && b[i + 1] == 0xb6 && (b[i + 2] & 0xc0) == 0x80 && b[i + 7] == 0xff && b[i + 8] == 0x24) {
            d.byteTable = readLE32(&b[i + 3]);
            d.jumpTable = readLE32(&b[i + 10]);
            // The bound: CMP EAX, imm32 (3D) or CMP r32, imm32 (81 F8+r) before it.
            for (size_t j = i; j > *off && j + 5 > i - 0x20; --j) {
                if (b[j] == 0x3d && j + 5 <= i) {
                    d.bound = readLE32(&b[j + 1]);
                    break;
                }
                if (b[j] == 0x81 && (b[j + 1] & 0xf8) == 0xf8 && j + 6 <= i) {
                    d.bound = readLE32(&b[j + 2]);
                    break;
                }
            }
            if (d.bound == 0 || d.bound > 0xff) return std::nullopt;
            return d;
        }
    }
    return std::nullopt;
}

// The first CALL in a case block: the handler it hands the instruction to. The block is a few
// register moves and pushes (some test a flag first), then the call; a byte scan of its first 40
// bytes takes the first E8 whose target is a function start in .text (the byte before it is
// padding, CC or 90, or a RET's last byte) and after which the case keeps EAX, unless a jump to
// the dispatcher's exit comes first.
// Checked against Ghidra for every case of the four DLLs.
std::optional<uint32_t> firstCall(const PeImage& dll, uint32_t at, uint32_t exit) {
    auto off = dll.offsetOf(at);
    const PeImage::Section* text = dll.section(".text");
    if (!off || !text) return std::nullopt;
    const uint32_t lo = dll.imageBase() + text->virtualAddress, hi = lo + text->virtualSize;
    const Bytes& b = dll.bytes();
    for (size_t i = *off; i + 5 <= b.size() && i < *off + 40; ++i) {
        const uint32_t here = at + static_cast<uint32_t>(i - *off);
        // An inline case ends with a jump to the dispatcher's exit: no call in it.
        if (b[i] == 0xe9 && here + 5 + readLE32(&b[i + 1]) == exit) return std::nullopt;
        if (b[i] == 0xeb && here + 2 + static_cast<int8_t>(b[i + 1]) == exit) return std::nullopt;
        if (b[i] != 0xe8) continue;
        const uint32_t target = at + static_cast<uint32_t>(i - *off) + 5 + readLE32(&b[i + 1]);
        if (target < lo || target >= hi) continue;
        auto before = dll.read8(target - 1);
        // The case keeps the handler's result, the next pc: MOV r32, EAX (8B, mod 11, rm EAX).
        const bool keepsResult = i + 7 <= b.size() && b[i + 5] == 0x8b && (b[i + 6] & 0xc7) == 0xc0;
        if (keepsResult && before && (*before == 0xcc || *before == 0x90 || *before == 0xc3 || *before == 0x00)) return target;
    }
    return std::nullopt;
}

// The English releases' changes to the engine, as the player's files carry them: the localiser's
// code caves (jumps from .text into the added .patch / .add sections, and pushes of data there) in
// Printemps, Ete and Automne; D3D9Font.dll's known sites; Hiver's fan patch (config.json's memory
// patches against Script.dll's bytes, and the hooks its d3d9.dll installs).
// One row of the patch list, with Nyanroid's status for it (natives_localiser.cpp / natives_fanpatch.cpp).
void printPatchRow(Volume volume, const std::string& kind, const std::string& module, uint32_t site, const std::string& what,
                   const std::string& detail) {
    const NativeEntry e = patchStatus(volume, kind, module, site, what);
    char addr[16] = "-";
    if (site) std::snprintf(addr, sizeof addr, "%08x", site);
    std::printf("%s\t%s\t%s\t%s\t%s\t%s\t%s\n", kind.c_str(), module.c_str(), addr, what.c_str(), detail.c_str(), e.status, e.where);
}

void printPatches(const GameFiles& game, Volume volume) {
    std::printf("\n# patch\tmodule\tsite\tkind\tdetail\tstatus\twhere\n");
    for (const char* m : {"plugin/Script.dll", "plugin/D3D9Font.dll", "FLOWERS.exe"}) {
        auto f = game.folder().open(m);
        auto pe = f ? PeImage::parse(f->readAll()) : std::nullopt;
        if (!pe) continue;
        const std::string module = fs::path(m).filename().string();
        std::vector<const PeImage::Section*> added;
        for (const auto& sec : pe->sections()) {
            if (sec.name == ".patch" || sec.name == ".add") added.push_back(&sec);
        }
        const PeImage::Section* text = pe->section(".text");
        if (added.empty() || !text) continue;
        auto inAdded = [&](uint32_t va) -> const PeImage::Section* {
            for (auto* sec : added) {
                if (va >= pe->imageBase() + sec->virtualAddress && va < pe->imageBase() + sec->virtualAddress + sec->virtualSize) return sec;
            }
            return nullptr;
        };
        for (auto* sec : added) {
            printPatchRow(volume, sec->name, module, pe->imageBase() + sec->virtualAddress, "section",
                          std::to_string(sec->virtualSize) + " bytes");
        }
        const Bytes& b = pe->bytes();
        for (size_t i = text->fileOffset; i + 5 <= size_t{text->fileOffset} + text->fileSize && i + 5 <= b.size(); ++i) {
            const uint32_t va = pe->imageBase() + text->virtualAddress + static_cast<uint32_t>(i - text->fileOffset);
            if (b[i] == 0xe9 || b[i] == 0xe8) {
                const uint32_t target = va + 5 + readLE32(&b[i + 1]);
                if (auto* sec = inAdded(target)) {
                    char to[32];
                    std::snprintf(to, sizeof to, "to %s %08x", sec->name.c_str(), target);
                    printPatchRow(volume, "cave", module, va, b[i] == 0xe9 ? "jmp" : "call", to);
                }
            } else if (b[i] == 0x68) {
                const uint32_t imm = readLE32(&b[i + 1]);
                if (auto* sec = inAdded(imm)) {
                    char at[32];
                    std::snprintf(at, sizeof at, "%s %08x", sec->name.c_str(), imm);
                    printPatchRow(volume, "data", module, va, "push", at);
                }
            }
        }
    }
    // D3D9Font.dll's two sites the localiser edits in place (the font's charset, the space advance).
    if (auto f = game.folder().open("plugin/D3D9Font.dll")) {
        if (auto pe = PeImage::parse(f->readAll())) {
            auto charset = pe->read8(0x10001876);
            auto space = pe->read32(0x10001fb6);
            printPatchRow(volume, "site", "D3D9Font.dll", 0x10001876, "CreateFontW charset",
                          !charset ? "?" : *charset == 0x80 ? "0x80 (original)" : (*charset == 0 ? "0 (patched)" : "other"));
            printPatchRow(volume, "site", "D3D9Font.dll", 0x10001fb6, "space advance",
                          !space ? "?" : *space == 0x0bb8 ? "mov eax,0xB (patched in place)" : "size / 2 (original code)");
        }
    }
    // Hiver's fan patch: d3d9.dll (the Universal Injector Framework) and its config.json. A feature runs only when
    // its object has "enable": true (d3d9.dll 0x1002a7c0; nothing for a key that is absent). The injector
    // (0x10023ae0) loads load_modules and finds hook_modules first; every IAT hook below patches the imports of the
    // main module and of those modules (0x10025cc0, Detours' import walk: not delay imports, not GetProcAddress).
    auto cfg = game.folder().open("config.json");
    if (!cfg || volume != Volume::Hiver) return;
    const Bytes raw = cfg->readAll();
    const std::string json(raw.begin(), raw.end());
    // The text of member `key` of the object `obj` (its own members only): an object or array with its brackets, a
    // string with its quotes, else the bare token; "" if absent.
    auto member = [](const std::string& obj, const std::string& key) -> std::string {
        auto skipString = [&](size_t q) {  // the index of the closing quote of the string opening at q
            size_t j = q + 1;
            while (j < obj.size() && obj[j] != '"') j += obj[j] == '\\' ? 2 : 1;
            return std::min(j, obj.size());
        };
        int depth = 0;
        for (size_t i = 0; i < obj.size(); ++i) {
            if (obj[i] == '{' || obj[i] == '[') ++depth;
            else if (obj[i] == '}' || obj[i] == ']') --depth;
            if (obj[i] != '"') continue;
            const size_t j = skipString(i);
            const bool named = depth == 1 && j - i - 1 == key.size() && obj.compare(i + 1, key.size(), key) == 0;
            i = j;
            size_t k = obj.find_first_not_of(" \t\r\n", j + 1);
            if (!named || k == std::string::npos || obj[k] != ':') continue;
            k = obj.find_first_not_of(" \t\r\n", k + 1);
            if (k == std::string::npos) return "";
            if (obj[k] == '"') return obj.substr(k, skipString(k) + 1 - k);
            if (obj[k] != '{' && obj[k] != '[') return obj.substr(k, obj.find_first_of(",}] \t\r\n", k) - k);
            size_t e = k;
            for (int d = 0; e < obj.size(); ++e) {
                if (obj[e] == '"') e = skipString(e);
                else if (obj[e] == '{' || obj[e] == '[') ++d;
                else if ((obj[e] == '}' || obj[e] == ']') && --d == 0) break;
            }
            return obj.substr(k, e + 1 - k);
        }
        return "";
    };
    auto on = [&](const std::string& obj) { return !obj.empty() && obj[0] == '{' && member(obj, "enable") == "true"; };
    auto strings = [](const std::string& arr) {  // the strings of an array, escapes kept
        std::vector<std::string> out;
        for (size_t i = 0; i < arr.size(); ++i) {
            if (arr[i] != '"') continue;
            size_t j = i + 1;
            while (j < arr.size() && arr[j] != '"') j += arr[j] == '\\' ? 2 : 1;
            out.push_back(arr.substr(i + 1, std::min(j, arr.size()) - i - 1));
            i = j;
        }
        return out;
    };
    // config.json memory_patcher (0x1001e500): "Module+offseth": "XX XX ..", written over VirtualProtect at injection.
    const std::string memory = member(json, "memory_patcher");
    if (on(memory) && game.scriptDll()) {
        const std::string patches = member(memory, "patches");
        const PeImage& dll = *game.scriptDll();
        for (size_t at = 0; (at = patches.find("\"Script.dll+", at)) != std::string::npos;) {
            const size_t h = patches.find('h', at);
            if (h == std::string::npos) break;
            const size_t colon = patches.find(':', h);
            const size_t q1 = patches.find('"', colon), q2 = patches.find('"', q1 + 1);
            if (colon == std::string::npos || q1 == std::string::npos || q2 == std::string::npos) break;
            const uint32_t rva = static_cast<uint32_t>(std::stoul(patches.substr(at + 12, h - at - 12), nullptr, 16));
            const std::string bytes = patches.substr(q1 + 1, q2 - q1 - 1);
            std::string original;
            for (size_t k = 0; k < (bytes.size() + 1) / 3; ++k) {
                auto v = dll.read8(dll.imageBase() + rva + static_cast<uint32_t>(k));
                char x[4];
                std::snprintf(x, sizeof x, "%s%02X", k ? " " : "", v ? *v : 0);
                original += x;
            }
            printPatchRow(volume, "memory", "Script.dll", dll.imageBase() + rva, "memory patch", original + " -> " + bytes);
            at = q2;
        }
    }
    // flowers_engine_fixes (0x1001dd70): Detours on functions at fixed addresses in Script.dll and Himorogi.dll.
    if (on(member(json, "flowers_engine_fixes"))) {
        printPatchRow(volume, "hook", "Script.dll", 0x1001efd0, "replace TextCommand", "text length measured (d3d9.dll 0x1001d900)");
        printPatchRow(volume, "hook", "Script.dll", 0x100088f0, "detour AppendTextA",
                      "no auto-wrap, name colour, window type 1 transposed (d3d9.dll 0x1001d780)");
        printPatchRow(volume, "hook", "Script.dll", 0x100252e0, "detour DrawSpinner",
                      "page-end spinner at the text's end (d3d9.dll 0x1001d870)");
        printPatchRow(volume, "hook", "Himorogi.dll", 0x10005bd0, "detour DrawLayerXY",
                      "text layer +25,-10; name layer -25,-10 (d3d9.dll 0x1001dcf0)");
    }
    // The modules the IAT hooks reach (the main module, load_modules, hook_modules; a hook_modules name is a loaded
    // module's: the game folder's or plugin/'s file), and which of them import a gdi32 function.
    const std::string injector = member(json, "injector");
    std::vector<std::pair<std::string, PeImage>> hooked;
    auto addHooked = [&](const std::string& path) {
        const std::string name = fs::path(path).filename().string();
        for (const auto& h : hooked) {
            if (toLowerAscii(h.first) == toLowerAscii(name)) return;
        }
        auto f = game.folder().open(path);
        if (!f && path.find('/') == std::string::npos) f = game.folder().open("plugin/" + path);
        if (auto pe = f ? PeImage::parse(f->readAll()) : std::nullopt) hooked.emplace_back(name, std::move(*pe));
    };
    addHooked("FLOWERS.exe");
    if (on(injector)) {
        for (const auto& m : strings(member(injector, "load_modules"))) addHooked(m);
        for (const auto& m : strings(member(injector, "hook_modules"))) addHooked(m);
    }
    // The hook matches an import by its function name alone, from whichever DLL (0x100256b0's strcmp), so every
    // import descriptor is looked at: directory 1 (20-byte descriptors, the name RVA at +12) and, for the record,
    // directory 13 (32-byte delay descriptors, the name at +4: an RVA when attribute bit 0 is set, else a VA).
    auto names = [](const PeImage& pe, const std::string& fn, bool delayed) {
        const Bytes& b = pe.bytes();
        const uint32_t nt = b.size() >= 0x40 ? readLE32(&b[0x3c]) : 0;
        const size_t entry = size_t{nt} + 24 + 96 + (delayed ? 13 : 1) * 8;
        const uint32_t dir = nt && entry + 4 <= b.size() ? readLE32(&b[entry]) : 0;
        for (uint32_t d = pe.imageBase() + dir; dir; d += delayed ? 32 : 20) {
            const auto attr = pe.read32(d), name = pe.read32(d + (delayed ? 4 : 12));
            if (!attr || !name || *name == 0) break;
            const std::string dll = pe.asciiAt(delayed && !(*attr & 1) ? *name : pe.imageBase() + *name);
            const auto v = delayed ? pe.delayImports(dll) : pe.imports(dll);
            if (std::find(v.begin(), v.end(), fn) != v.end()) return true;
        }
        return false;
    };
    auto importers = [&](const char* fn) {
        std::string by, delay;
        for (const auto& [name, pe] : hooked) {
            if (names(pe, fn, false)) by += (by.empty() ? "" : ", ") + name;
            if (names(pe, fn, true)) delay += (delay.empty() ? "" : ", ") + name;
        }
        std::string s = by.empty() ? "imported by none of the hooked modules" : "imported by " + by;
        if (!delay.empty()) s += "; delay-imported (not hooked) by " + delay;
        return s;
    };
    auto iatHook = [&](const char* fn, uint32_t hook, const std::string& does) {
        char at[32];
        std::snprintf(at, sizeof at, " (d3d9.dll 0x%08x); ", hook);
        printPatchRow(volume, "hook", "gdi32", 0, fn, does + at + importers(fn));
    };
    // character_substitution (0x10005ef0): source_characters[i] drawn as target_characters[i].
    if (on(member(json, "character_substitution"))) {
        iatHook("TextOutA", 0x10005b50, "character substitution");
        iatHook("TextOutW", 0x100059f0, "character substitution");
        iatHook("GetGlyphOutlineA", 0x10005d20, "character substitution");
        iatHook("GetGlyphOutlineW", 0x10005c90, "character substitution");
    }
    // font_manager (0x10021630): resource_files loaded for this process only, then the two spoofs.
    const std::string fonts = member(json, "font_manager");
    if (on(fonts)) {
        const size_t files = strings(member(fonts, "resource_files")).size();
        printPatchRow(volume, "call", "gdi32", 0, "AddFontResourceExA",
                      std::to_string(files) + " resource_files, FR_PRIVATE, at injection (d3d9.dll 0x1002184b)");
        if (on(member(fonts, "spoof_enumeration"))) {
            iatHook("EnumFontFamiliesExA", 0x10021130, "enumeration filtered");
            iatHook("EnumFontFamiliesExW", 0x10021250, "enumeration filtered");
        }
        const std::string creation = member(fonts, "spoof_creation");
        if (on(creation)) {
            // Each override applies only when its key holds a number (override_charset) or a string (override_face).
            const std::string charset = member(creation, "override_charset");
            const std::string face = member(creation, "override_face");
            std::string does;
            if (!charset.empty() && (std::isdigit(static_cast<unsigned char>(charset[0])) || charset[0] == '-'))
                does = "charset -> " + charset;
            if (!face.empty() && face[0] == '"') does += (does.empty() ? "" : ", ") + std::string("face -> override_face");
            if (does.empty()) does = "no override";
            iatHook("CreateFontA", 0x10021350, does);
            iatHook("CreateFontW", 0x100213a0, does);
            iatHook("CreateFontIndirectA", 0x100213f0, does);
            iatHook("CreateFontIndirectW", 0x10021490, does);
            iatHook("CreateFontIndirectExA", 0x10021510, does);
            iatHook("CreateFontIndirectExW", 0x100215a0, does);
        }
    }
}

// Every opcode with its case in the player's Script.dll and its use in the scripts; Himorogi's
// exports and the ones Script.dll imports; the layer methods Script.dll names. Tab-separated, for
// the catalogue generator (private/tools/ig).
int cmdNatives(const std::string& dir) {
    GameFiles game = openGame(dir);
    const Volume volume = requireVolume(game);
    const PeImage& dll = *game.scriptDll();
    auto disp = findDispatcher(dll, volume);
    if (!disp) fail("cannot find the dispatcher's tables in plugin/Script.dll");
    std::printf("volume\t%s\ndispatcher\t%08x\tbound %02x\tbytes %08x\tjumps %08x\n", volumeName(volume), disp->address, disp->bound,
                disp->byteTable, disp->jumpTable);

    // Case addresses; the default (most shared slot) and the empty exit (next most shared).
    std::map<uint32_t, size_t> shared;
    std::vector<uint32_t> cases(disp->bound + 1, 0);
    for (uint32_t op = 0; op <= disp->bound; ++op) {
        auto slot = dll.read8(disp->byteTable + op);
        auto target = slot ? dll.read32(disp->jumpTable + 4 * *slot) : std::nullopt;
        if (!target) fail("dispatcher tables run outside the file");
        cases[op] = *target;
        ++shared[*target];
    }
    std::vector<std::pair<size_t, uint32_t>> bySharing;
    for (const auto& [addr, n] : shared) bySharing.emplace_back(n, addr);
    std::sort(bySharing.rbegin(), bySharing.rend());
    const uint32_t defaultCase = bySharing[0].second, emptyCase = bySharing.size() > 1 ? bySharing[1].second : 0;

    // Nyanroid's status per opcode, from its handler registry.
    Game engine(std::make_shared<GameFiles>(std::make_unique<DirectoryGameFolder>(dir)));
    std::map<uint8_t, OpUse> uses;
    for (const auto& [name, bytes] : loadScripts(game)) {
        const ByteSpan span(bytes);
        try {
            for (size_t pc = 0; pc < bytes.size();) {
                Instruction ins = decodeInstruction(volume, span, pc);
                ++uses[ins.op].count;
                ++uses[ins.op].files[name];
                pc = ins.next;
            }
        } catch (const std::exception&) {
        }
    }

    std::printf("\n# op\tname\tstring\tflow\ttarget\tcase\thandler\tdll\tuses\tscripts\tstatus\n");
    size_t disagree = 0;
    for (uint32_t op = 0; op < 256; ++op) {
        const OpcodeInfo* any = nullptr;
        for (const auto& o : allOpcodes()) {
            if (o.op == op) any = &o;
        }
        const OpcodeInfo* info = opcodeInfo(volume, static_cast<uint8_t>(op));
        const bool inDll = op <= disp->bound && cases[op] != defaultCase;
        if (!any && !inDll) continue;
        std::string dllKind = !inDll ? "absent" : cases[op] == emptyCase ? "empty" : "handler";
        // Nyanroid's table against the player's DLL: a case it lacks or has in addition.
        const bool tableHas = info != nullptr;
        const bool tableEmpty = info && info->flow == Flow::Stall;
        if (tableHas != inDll || (inDll && tableEmpty != (cases[op] == emptyCase))) {
            ++disagree;
            dllKind += "!";
        }
        char caseAddr[16] = "-", handler[16] = "-";
        if (inDll) std::snprintf(caseAddr, sizeof caseAddr, "%08x", cases[op]);
        if (inDll && cases[op] != emptyCase) {
            if (auto call = firstCall(dll, cases[op], emptyCase)) std::snprintf(handler, sizeof handler, "%08x", *call);
            else std::snprintf(handler, sizeof handler, "inline");
        }
        const OpUse& u = uses[static_cast<uint8_t>(op)];
        const OpcodeInfo* shown = info ? info : any;
        std::printf("%02x\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%zu\t%zu\t%s\n", op, shown ? shown->name : "?",
                    shown ? stringRuleName(shown->string) : "?", shown ? flowName(shown->flow) : "?",
                    shown && shown->targetAt ? ("+" + std::to_string(shown->targetAt)).c_str() : "-", caseAddr, handler,
                    dllKind.c_str(), u.count, u.files.size(), info ? engine.opcodeStatus(static_cast<uint8_t>(op)) : "-");
    }
    std::printf("\ntable_vs_dll_disagreements\t%zu\n", disagree);

    auto himorogi = game.folder().open("plugin/Himorogi.dll");
    std::optional<PeImage> him = himorogi ? PeImage::parse(himorogi->readAll()) : std::nullopt;
    const auto imported = dll.delayImports("Himorogi.dll");
    // FLOWERS.exe's own imports from Himorogi (the host's calls: the window, input, start-up and shut-down).
    std::vector<std::string> exeImported;
    if (auto exe = game.folder().open("FLOWERS.exe")) {
        if (auto pe = PeImage::parse(exe->readAll())) {
            exeImported = pe->imports("Himorogi.dll");  // none in the four games: FLOWERS.exe delay-loads it
            for (const auto& n : pe->delayImports("Himorogi.dll")) exeImported.push_back(n);
        }
    }
    std::printf("\n# himorogi_export\taddress\tordinal\timported_by_script\timported_by_exe\tstatus\twhere\n");
    if (him) {
        for (const auto& e : him->exports()) {
            const bool used = std::find(imported.begin(), imported.end(), e.name) != imported.end();
            const bool byExe = std::find(exeImported.begin(), exeImported.end(), e.name) != exeImported.end();
            const NativeEntry st = himorogiExportStatus(e.name);
            std::printf("%s\t%08x\t%u\t%s\t%s\t%s\t%s\n", e.name.c_str(), e.address, e.ordinal, used ? "yes" : "no", byExe ? "yes" : "no",
                        st.status, st.where);
        }
    }
    for (const auto& name : imported) {
        bool exported = false;
        if (him) {
            for (const auto& e : him->exports()) exported |= e.name == name;
        }
        if (!exported) std::printf("%s\t-\t-\timported but not exported\t-\tMissing\t\n", name.c_str());
    }

    // Layer methods: identifier-like wide strings a layer module (or Himorogi's built-in layer) holds
    // that Script.dll holds too.
    auto identifier = [](const std::string& s) {
        if (s.size() < 3 || !(s[0] >= 'A' && s[0] <= 'Z')) return false;
        for (char c : s) {
            if (!std::isalnum(static_cast<unsigned char>(c))) return false;
        }
        return true;
    };
    std::map<std::string, std::string> modulesOf;
    for (const char* m : {"plugin/D3D9Layer.dll", "plugin/D3D9Font.dll", "plugin/Movie.dll", "plugin/Himorogi.dll"}) {
        auto f = game.folder().open(m);
        auto pe = f ? PeImage::parse(f->readAll()) : std::nullopt;
        if (!pe) continue;
        for (const auto& s : pe->wideStrings(3)) {
            if (!identifier(s)) continue;
            std::string& mods = modulesOf[s];
            const std::string shortName = fs::path(m).stem().string();
            if (mods.find(shortName) == std::string::npos) mods += (mods.empty() ? "" : ",") + shortName;
        }
    }
    std::printf("\n# layer_method\tmodules\tstatus\twhere\n");
    std::vector<std::string> scriptStrings = dll.wideStrings(3);
    std::sort(scriptStrings.begin(), scriptStrings.end());
    scriptStrings.erase(std::unique(scriptStrings.begin(), scriptStrings.end()), scriptStrings.end());
    // Module names (CreateLayer's argument) are not methods: the shipped plugins and the two Script.dll
    // names for buffering modes 1 and 2, which no game ships.
    std::vector<std::string> modules = {"Utaki", "Sakaki"};
    for (const auto& n : game.folder().listDir("plugin")) {
        if (extensionOf(n) == "dll") modules.push_back(stem(n));
    }
    for (const auto& s : scriptStrings) {
        auto it = modulesOf.find(s);
        if (it == modulesOf.end() || std::find(modules.begin(), modules.end(), s) != modules.end()) continue;
        const NativeEntry st = layerMethodStatus(s);
        std::printf("%s\t%s\t%s\t%s\n", s.c_str(), it->second.c_str(), st.status, st.where);
    }

    printPatches(game, volume);
    return disagree ? 1 : 0;
}

// --- playall and boot ---

// How a script's run ended.
enum class Outcome { Done, Stuck, Error };

struct ScriptRun {
    std::string name;
    Outcome outcome = Outcome::Done;
    std::string how;  // what ended it
    uint64_t frames = 0;
    Diagnostics diag;
};

// NYAN_IG_MOTION=1 (playall): of the frames where something visible moves, fades or changes on the way to the real next
// one, how many show it moving with smooth motion, and why the others do not. Each change of a frame is counted once
// under "what-why": what is move, fade (one picture, another place or alpha), come, go, swap (another picture in its
// place), cell (another part of a sheet), text, movie and trans (the transition's snapshot); why is smooth (.whole: by
// whole pixels only), off (mixed, but not towards where the real frame has it), blind (the look ahead did not see it
// come: the script's or the input's; .first from rest, .again of something already moving), jump (too large a step to be
// motion), refused (small enough, and foreseen), none (nothing was foreseen for the frame) or held (what is held on
// purpose); then the game's state. NYAN_IG_MOTION_LOG=<part of a kind> prints each such change.
struct MotionCount {
    FramePreview preview;
    Frame was, ahead;
    BetweenPlan plan;
    bool have = false, foreseen = false;
    std::unordered_set<std::string> movedLast;  // the pictures that moved in the step before
    uint64_t frames = 0, changing = 0, covered = 0, partly = 0;
    double previewUs = 0;
    std::map<std::string, uint64_t> why;
    double errorSum = 0, errorMost = 0;  // of the smooth ones: the mix's end off the real frame, a share of the step
    uint64_t errors = 0;
    // How even the noted motions are, by the notes the mixes are made of: a motion's steps of two frames in a row, their
    // difference over their mean (`uneven`, a sum over `steps`), and `stalls`, a frame of standing still between two of
    // moving. 0: the transitions' alpha, 1: places.
    struct Even {
        uint64_t steps = 0, stalls = 0;
        double uneven = 0;
        void step(std::array<double, 2>& last, double now) {
            if (last[1] >= 0 && now > 0) {
                if (last[1] > 0) ++steps, uneven += std::abs(now - last[1]) / (0.5 * (now + last[1]));
                else if (last[0] > 0) ++stalls;
            }
            last = {last[1], now};
        }
    };
    std::array<Even, 2> even;
    std::array<double, 2> transLast{-1, -1};
    struct Going {
        Pose at;
        std::array<double, 2> last{-1, -1};
    };
    std::unordered_map<uint64_t, Going> going;

    void evenness(const Frame& now) {
        if (now.transition && was.transition && !now.dropSnapshot)
            even[0].step(transLast, was.transitionFine - now.transitionFine);
        else
            transLast = {-1, -1};
        std::unordered_map<uint64_t, Going> next;
        for (const DrawOp& op : now.ops) {
            if (op.track.key == 0 || !seen(op)) continue;
            Going g{poseOf(op)};
            if (const auto it = going.find(op.track.key); it != going.end()) {
                const Pose &a = it->second.at, &b = g.at;
                g.last = it->second.last;
                even[1].step(g.last, std::max({std::fabs(a.dx - b.dx), std::fabs(a.dy - b.dy), std::fabs(a.dw - b.dw),
                                               std::fabs(a.dh - b.dh), std::fabs(a.sx - b.sx), std::fabs(a.sy - b.sy)}));
            }
            next[op.track.key] = g;
        }
        going = std::move(next);
    }

    static bool sameLook(const LayerSource& a, const LayerSource& b) {
        return a.kind == b.kind && a.path == b.path && a.fill == b.fill && a.text == b.text && a.movie == b.movie &&
               a.capture == b.capture && a.pixels == b.pixels && a.width == b.width && a.height == b.height;
    }
    static std::string name(const DrawOp& op) {
        return std::to_string(static_cast<int>(op.source.kind)) + op.source.path + "/" +
               std::to_string(op.source.fill) + "/" + std::to_string(op.sw) + "x" + std::to_string(op.sh);
    }
    static int place(const DrawOp& a, const DrawOp& b) {
        return std::max({std::abs(a.dx - b.dx), std::abs(a.dy - b.dy), std::abs(a.dw - b.dw), std::abs(a.dh - b.dh)});
    }
    static int part(const DrawOp& a, const DrawOp& b) {
        return std::max({std::abs(a.sx - b.sx), std::abs(a.sy - b.sy), std::abs(a.sw - b.sw), std::abs(a.sh - b.sh)});
    }
    static bool seen(const DrawOp& op) { return op.source.kind != LayerSource::Kind::None && op.alpha > 0; }
    // The draw of `list` that is `op` in the other frame: the nearest one of its picture that no other has taken.
    static const DrawOp* same(const DrawOp& op, const std::vector<DrawOp>& list, std::vector<char>& taken) {
        size_t best = list.size();
        int least = INT32_MAX;
        for (size_t i = 0; i < list.size(); ++i) {
            if (taken[i] || !sameLook(op.source, list[i].source)) continue;
            const int d = place(op, list[i]) + 4 * part(op, list[i]);
            if (d < least) least = d, best = i;
        }
        if (best == list.size()) return nullptr;
        taken[best] = 1;
        return &list[best];
    }

    // After a frame of `g` and its clock's tick.
    void frame(Game& g) {
        const Frame& now = g.frame();
        ++frames;
        if (have) compare(now, g.state());
        if (have) evenness(now);
        was = now;
        have = true;
        const auto t = std::chrono::steady_clock::now();
        const Frame* next = g.frameOpen() ? nullptr : preview.next(g);
        foreseen = next != nullptr;
        plan = next ? planBetween(g.frame(), *next) : BetweenPlan{};
        previewUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t).count();
        if (next) ahead = *next;
    }

    void compare(const Frame& now, uint8_t state) {
        std::set<std::string> kinds;
        std::unordered_set<std::string> moved;
        char where[8];
        std::snprintf(where, sizeof where, "@%02x", state);
        if (now.transition && was.captureSnapshot) {
            kinds.insert(std::string("trans-") + (plan.begins ? "smooth" : foreseen ? "blind" : "none"));
        } else if (now.transition) {
            if (now.transitionFine != was.transitionFine)
                kinds.insert(std::string("trans-") + (plan.transition ? "smooth" : foreseen ? "blind" : "none"));
        }
        if (now.transition && was.captureSnapshot) {
            // Another scene under the snapshot: the snapshot is all of the picture that moves.
        } else {
            std::vector<char> taken(now.ops.size(), 0), takenAhead(ahead.ops.size(), 0);
            std::vector<const DrawOp*> gone;
            for (size_t i = 0; i < was.ops.size(); ++i) {
                const DrawOp& a = was.ops[i];
                const DrawOp* b = same(a, now.ops, taken);
                const DrawOp* q = foreseen ? same(a, ahead.ops, takenAhead) : nullptr;
                if (!b) {
                    if (seen(a)) gone.push_back(&a);
                    continue;
                }
                if (!seen(a) && !seen(*b)) continue;
                if (a.source.kind == LayerSource::Kind::Movie) kinds.insert("movie-held");
                const int m = place(a, *b), s = part(a, *b), f = std::abs(int{a.alpha} - int{b->alpha});
                if (m == 0 && s == 0 && f == 0) continue;
                const std::string what = m || (s && s <= 12) ? "move" : s ? "cell" : "fade";
                const std::string id = name(a);
                std::string w;
                const auto item =
                    std::find_if(plan.items.begin(), plan.items.end(), [&](const auto& it) { return it.op == i; });
                if (what == "cell") {
                    w = "held";
                } else if (item != plan.items.end()) {
                    const Pose &p = item->to, r = poseOf(*b), z = item->from;
                    const auto far = [](const Pose& x, const Pose& y) {
                        return std::max({std::fabs(x.dx - y.dx), std::fabs(x.dy - y.dy), std::fabs(x.dw - y.dw),
                                         std::fabs(x.dh - y.dh), std::fabs(x.sx - y.sx), std::fabs(x.sy - y.sy), std::fabs(x.alpha - y.alpha)});
                    };
                    const double step = far(z, r), off = far(p, r);
                    w = off > 1.01 && off > 0.25 * step ? "off" : "smooth";
                    if (w == "smooth" && step > 0) {
                        errorSum += off / step, ++errors;
                        errorMost = std::max(errorMost, off / step);
                    }
                    moved.insert(id);
                } else if (!foreseen) {
                    w = "none";
                } else if (!q || (place(a, *q) == 0 && part(a, *q) == 0 && a.alpha == q->alpha)) {
                    w = m > 32 || s > 12 || f > 48 ? "blindjump" : movedLast.count(id) ? "blind.again" : "blind.first";
                    moved.insert(id);
                } else {
                    w = m > 32 || s > 12 || f > 48 ? "jump" : "refused";
                    moved.insert(id);
                }
                if (what == "move" && w == "smooth" && !a.track.pose) w += ".whole";  // (by whole pixels only)
                kinds.insert(what + "-" + w + where);
                static const char* log = std::getenv("NYAN_IG_MOTION_LOG");
                const std::string kind = what + "-" + w + where;
                if (log && kind.find(log) != std::string::npos)
                    std::printf("=. %s %s step %d part %d alpha %d->%d ahead %d\n", kind.c_str(), name(a).c_str(), m, s,
                                a.alpha, b->alpha, q ? q->alpha : -1);
            }
            for (size_t j = 0; j < now.ops.size(); ++j) {
                const DrawOp& b = now.ops[j];
                if (taken[j] || !seen(b)) continue;
                const auto it = std::find_if(gone.begin(), gone.end(), [&](const DrawOp* a) {
                    return a && a->source.kind == b.source.kind && place(*a, b) == 0;
                });
                if (it != gone.end()) {
                    *it = nullptr;
                    const bool text = b.source.kind == LayerSource::Kind::Text;
                    kinds.insert((text ? "text-held" : "swap-held") + std::string(where));
                    continue;
                }
                const auto look = [&](const DrawOp& op) { return sameLook(op.source, b.source); };
                const bool smooth = std::any_of(plan.entering.begin(), plan.entering.end(),
                                                [&](const auto& e) { return look(e.op); });
                const bool faint = b.alpha <= 48;
                const bool known = foreseen && std::any_of(ahead.ops.begin(), ahead.ops.end(), look);
                kinds.insert("come-" + std::string(smooth ? "smooth" : !faint ? "held" : known ? "refused" : "blind") + where);
            }
            for (const DrawOp* a : gone) {
                if (!a) continue;
                const size_t i = static_cast<size_t>(a - was.ops.data());
                const bool smooth =
                    std::any_of(plan.items.begin(), plan.items.end(), [&](const auto& it) { return it.op == i; });
                kinds.insert("go-" + std::string(smooth ? "smooth" : a->alpha > 48 ? "held" : "blind") + where);
            }
        }
        bool any = false, all = true;
        for (const std::string& k : kinds) {
            ++why[k];
            const bool motion = k.compare(0, 4, "move") == 0 || k.compare(0, 4, "fade") == 0 || k.compare(0, 5, "trans") == 0;
            if (!motion) continue;
            any = true;
            all = all && k.find("-smooth") != std::string::npos;
        }
        if (any) ++changing, ++(all ? covered : partly);
        movedLast = std::move(moved);
    }

    void add(const MotionCount& o) {
        frames += o.frames, changing += o.changing, covered += o.covered, partly += o.partly, previewUs += o.previewUs;
        errorSum += o.errorSum, errors += o.errors, errorMost = std::max(errorMost, o.errorMost);
        for (const auto& [k, n] : o.why) why[k] += n;
        for (size_t i = 0; i < even.size(); ++i)
            even[i].steps += o.even[i].steps, even[i].stalls += o.even[i].stalls, even[i].uneven += o.even[i].uneven;
    }
    void print() const {
        std::printf("== motion: %llu frames, %llu with motion: %llu all of it smooth, %llu not (look ahead %.1f us a frame; the smooth "
                    "steps end %.2f %% off the real frame, %.0f %% at most)\n",
                    static_cast<unsigned long long>(frames), static_cast<unsigned long long>(changing),
                    static_cast<unsigned long long>(covered), static_cast<unsigned long long>(partly),
                    frames ? previewUs / static_cast<double>(frames) : 0, errors ? 100 * errorSum / static_cast<double>(errors) : 0,
                    100 * errorMost);
        for (size_t i = 0; i < even.size(); ++i)
            std::printf("==   %s: %llu steps, %.2f %% from the one before on average, %llu stalls between two\n", i ? "places" : "transitions",
                        static_cast<unsigned long long>(even[i].steps),
                        even[i].steps ? 100 * even[i].uneven / static_cast<double>(even[i].steps) : 0,
                        static_cast<unsigned long long>(even[i].stalls));
        for (const auto& [k, n] : why) std::printf("==   %-28s %llu\n", k.c_str(), static_cast<unsigned long long>(n));
    }
};

// The driver's input for one frame: the left button pressed on even frames and let go on odd ones;
// in a choice, the first option clicked. The driver plays no movies: a movie ends as soon as it starts
// (the front end's decoder reports the end through movieFinished).
// `every` other than 2: a click once in so many frames, as a player reads.
void driveInput(Game& g, uint64_t frame, uint64_t every = 2) {
    if (g.misc.moviePlaying()) g.misc.movieFinished(g);
    int x = 640, y = 360;
    if (g.state() == states::Choice) g.choice.firstOptionCentre(g, x, y);
    g.mouseMove(x, y);
    g.mouseButtons(frame % every == 0 ? 1u : 0u, x, y);
}

// Whether Game::initialize left the game to start a script in: not when it ended the start (a crash), hung, or
// stopped it (the fan patch's B / C at injection: the error and state 6, which startScript's state would undo).
bool startable(Game& g) { return g.diagnostics().errors.empty() && !g.crashed() && !g.hung(); }

// Runs one script from its first instruction until it hands over (loads another script, ends the
// route, halts) or makes no progress, on the virtual clock: the same course on every run.
ScriptRun runScript(const std::shared_ptr<GameFiles>& files, const std::string& name, uint64_t maxFrames,
                    MotionCount* motion = nullptr) {
    ScriptRun r;
    r.name = name;
    Game g(files);
    g.setSaveStore(std::make_shared<MemorySaveStore>());  // no save/ files: the config defaults as they are
    g.initialize();
    g.setConfigByte(3, 1);  // config + 3: skip unread text too (the driver clicks through everything)
    if (startable(g)) g.startScript(name);
    uint32_t lastPc = g.interp().pc;
    uint8_t lastState = g.state();
    uint64_t still = 0;
    const uint64_t stuckAfter = 30000;  // frames with no new pc and no new state: over 9 minutes of play
    // NYAN_IG_CLICK=N (with NYAN_IG_MOTION): a click every N frames.
    const char* click = motion ? std::getenv("NYAN_IG_CLICK") : nullptr;
    const uint64_t every = click ? std::max(2ull, std::strtoull(click, nullptr, 10)) : 2;
    for (uint64_t f = 0;; ++f) {
        driveInput(g, f, every);
        g.updateFrame();
        if (!g.frameOpen()) g.clock().tick();  // a long frame's slice is no new frame
        if (motion && !g.frameOpen()) motion->frame(g);
        r.frames = f + 1;
        const Interpreter& in = g.interp();
        if (!g.diagnostics().errors.empty()) {
            r.outcome = Outcome::Error;
            r.how = g.crashed() ? "the game crashes (as on the PC): " + g.diagnostics().crash
                                : g.diagnostics().errors.front();
            break;
        }
        if (in.scriptName != name) {
            r.how = "loads " + in.scriptName;
            break;
        }
        const uint8_t s = g.state();
        if (s == states::Logos || s == states::Title || s == stateFor(g.volume(), StateKind::EndingView)) {
            r.how = "ends the route";
            break;
        }
        if (s == states::Halt) {
            r.how = "halts";
            break;
        }
        // A hotspot script the search screen loaded hands back to that screen (op 8b); its click map
        // was loaded by the script that opened the search (op 5d), which a run of this script alone
        // never did.
        if (s == stateFor(g.volume(), StateKind::Search) && g.misc.search.mask.empty() && in.pc != 0) {
            r.how = "hands back to the search screen";
            break;
        }
        if (in.pc != lastPc || s != lastState) {
            lastPc = in.pc;
            lastState = s;
            still = 0;
        } else if (++still >= stuckAfter) {
            r.outcome = Outcome::Stuck;
            char b[96];
            std::snprintf(b, sizeof b, "stuck in state %02x at %06x", s, in.pc);
            r.how = b;
            break;
        }
        if (f + 1 >= maxFrames) {
            r.outcome = Outcome::Stuck;
            r.how = "still running after " + std::to_string(maxFrames) + " frames";
            break;
        }
    }
    r.diag = g.diagnostics();
    return r;
}

int cmdPlayAll(const std::string& dir, const std::string& only, unsigned threads) {
    auto files = std::make_shared<GameFiles>(std::make_unique<DirectoryGameFolder>(dir));
    const Volume volume = requireVolume(*files);
    std::vector<std::string> names;
    for (const auto& [name, bytes] : loadScripts(*files)) {
        if (only.empty() || toLowerAscii(name) == toLowerAscii(only) || toLowerAscii(stem(name)) == toLowerAscii(only)) {
            names.push_back(name);
        }
    }
    if (names.empty()) fail("no script " + only);
    std::vector<ScriptRun> runs(names.size());
    std::atomic<size_t> next{0};
    const bool countMotion = std::getenv("NYAN_IG_MOTION") != nullptr;
    MotionCount allMotion;
    std::mutex motionLock;
    auto worker = [&] {
        for (size_t i; (i = next.fetch_add(1)) < names.size();) {
            try {
                std::unique_ptr<MotionCount> motion;
                if (countMotion) motion = std::make_unique<MotionCount>();
                runs[i] = runScript(files, names[i], 3000000, motion.get());
                if (motion) {
                    const std::lock_guard lock(motionLock);
                    allMotion.add(*motion);
                }
            } catch (const std::exception& e) {
                runs[i].name = names[i];
                runs[i].outcome = Outcome::Error;
                runs[i].how = e.what();
                runs[i].diag.errors.push_back(names[i] + ": " + e.what());
            }
        }
    };
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < std::max(1u, threads); ++t) pool.emplace_back(worker);
    for (auto& t : pool) t.join();

    size_t stuck = 0, errors = 0;
    std::vector<std::string> errorLines;
    std::map<uint8_t, std::pair<size_t, size_t>> unhandled;  // op -> scripts, count
    std::map<uint8_t, std::pair<size_t, size_t>> states;
    std::map<std::string, size_t> missing;
    for (const auto& r : runs) {
        stuck += r.outcome == Outcome::Stuck;
        errors += r.outcome == Outcome::Error;
        if (r.outcome == Outcome::Error) errorLines.push_back(r.how);
        for (const auto& [op, n] : r.diag.unhandledOps) {
            ++unhandled[op].first;
            unhandled[op].second += n;
        }
        for (const auto& [s, n] : r.diag.unhandledStates) {
            ++states[s].first;
            states[s].second += n;
        }
        for (const auto& m : r.diag.missingAssets) ++missing[m];
    }
    if (countMotion) allMotion.print();
    std::printf("Ran %zu scripts, %zu stuck, %zu errors\n", runs.size(), stuck, errors);
    for (size_t i = 0; i < errorLines.size() && i < 60; ++i) std::printf("  %s\n", errorLines[i].c_str());
    std::printf("\nUnhandled opcodes (%zu kinds; scripts, times):\n", unhandled.size());
    for (const auto& [op, n] : unhandled) {
        const OpcodeInfo* info = opcodeInfo(volume, op);
        std::printf("  %02x %-22s %4zu %8zu\n", op, info ? info->name : "?", n.first, n.second);
    }
    std::printf("\nUnhandled states (%zu kinds; scripts, frames):\n", states.size());
    for (const auto& [s, n] : states) std::printf("  %02x %4zu %8zu\n", s, n.first, n.second);
    std::printf("\nMissing assets (%zu):\n", missing.size());
    for (const auto& [m, n] : missing) std::printf("  %s (%zu scripts)\n", m.c_str(), n);
    std::map<std::string, size_t> warnings;
    for (const auto& r : runs) {
        for (const auto& w : r.diag.warnings) ++warnings[w];
    }
    std::printf("\nWarnings (%zu):\n", warnings.size());
    for (const auto& [w, n] : warnings) std::printf("  %s (%zu scripts)\n", w.c_str(), n);
    std::printf("\nScripts:\n");
    for (const auto& r : runs) {
        const char* kind = r.outcome == Outcome::Done ? "done" : r.outcome == Outcome::Stuck ? "STUCK" : "ERROR";
        std::printf("  %-24s %-5s %9llu frames  %s\n", r.name.c_str(), kind, static_cast<unsigned long long>(r.frames),
                    r.how.c_str());
    }
    return stuck + errors ? 1 : 0;
}

// One frame's draw list as Himorogi received it: each DrawLayer* call with its source, rectangles and alpha,
// then the transition overlay and the capture requests of the frame end.
void printFrame(uint64_t index, const Game& g) {
    const Frame& f = g.frame();
    std::printf("frame %llu (t=%u ms, state %02x): %zu draws\n", static_cast<unsigned long long>(index), g.now(), g.state(),
                f.ops.size());
    for (size_t i = 0; i < f.ops.size(); ++i) {
        const DrawOp& op = f.ops[i];
        const LayerSource& src = op.source;
        char what[160];
        switch (src.kind) {
        case LayerSource::Kind::None: std::snprintf(what, sizeof what, "none"); break;
        case LayerSource::Kind::Image: std::snprintf(what, sizeof what, "image %s", src.path.c_str()); break;
        case LayerSource::Kind::Fill: std::snprintf(what, sizeof what, "fill %08x", src.fill); break;
        case LayerSource::Kind::Text:
            {
                size_t inked = 0;  // texels with any alpha: whether the layer holds drawn text
                if (src.text) {
                    for (uint32_t px : src.text->argb) inked += (px >> 24) != 0;
                }
                std::snprintf(what, sizeof what, "text v%llu (%zu inked)",
                              static_cast<unsigned long long>(src.text ? src.text->version : 0), inked);
                // NYAN_IG_TEXT_OUT=<dir>: the layer's texels as <dir>/text_v<version>.pam (RGBA), to look at.
                if (const char* out = std::getenv("NYAN_IG_TEXT_OUT"); out && src.text) {
                    const TextBitmap& b = *src.text;
                    std::ofstream o(std::string(out) + "/text_v" + std::to_string(b.version) + ".pam", std::ios::binary);
                    o << "P7\nWIDTH " << b.textureWidth << "\nHEIGHT " << b.textureHeight
                      << "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
                    for (uint32_t px : b.argb) {
                        const char c[4] = {static_cast<char>(px >> 16), static_cast<char>(px >> 8), static_cast<char>(px),
                                           static_cast<char>(px >> 24)};
                        o.write(c, 4);
                    }
                }
            }
            break;
        case LayerSource::Kind::Movie: std::snprintf(what, sizeof what, "movie %d", src.movie); break;
        case LayerSource::Kind::Snapshot: std::snprintf(what, sizeof what, "snapshot"); break;
        case LayerSource::Kind::Capture: std::snprintf(what, sizeof what, "capture %d", src.capture); break;
        case LayerSource::Kind::Pixels:
            std::snprintf(what, sizeof what, "pixels %dx%d", src.pixels ? src.pixels->width : 0,
                          src.pixels ? src.pixels->height : 0);
            break;
        }
        std::printf("  %3zu  %-40s %4dx%-4d  dst (%d, %d, %d, %d)  src (%d, %d, %d, %d)  alpha %u\n", i, what, src.width,
                    src.height, op.dx, op.dy, op.dw, op.dh, op.sx, op.sy, op.sw, op.sh, op.alpha);
    }
    if (f.transition) std::printf("  transition: snapshot over the frame at alpha %u\n", f.transitionAlpha);
    if (f.captureSnapshot) std::printf("  capture: the finished frame becomes the transition snapshot\n");
    if (f.dropSnapshot) std::printf("  transition done: the snapshot is dropped\n");
    if (f.captureFrame) std::printf("  GetFrameImage: the finished frame kept as capture %d\n", f.captureId);
}

// boot <dir> <frames> [--script NAME] [--click F:X,Y] [--rclick F:X,Y] [--key F:VK] [--move F:X,Y] [--wheel F:N]
// [--ctrl F:N] [--trace] [--draw F] [--saves DIR]: runs the game frame by frame on the virtual clock and prints what
// changes (the state, skip / auto / fast-forward, errors). The game's save/ files are kept in memory, or in DIR
// (flat: DIR/config.dat, DIR/savedataNN.dat) with --saves. --ctrl holds Ctrl from frame F for N frames as
// Himorogi's KeyDown / KeyUp give it to the game: the button word with MK_CONTROL (8) through OnMouseDown at the
// press and at each key repeat (the desktop session's fitted 500 ms delay, then every 33 ms), without it at the
// release (Game::keyDown ignores VK_CONTROL).
int cmdBoot(const std::string& dir, uint64_t frames, const std::vector<std::string>& opts) {
    auto files = std::make_shared<GameFiles>(std::make_unique<DirectoryGameFolder>(dir));
    Game g(files);
    std::string script;
    std::string saves;
    bool trace = false;
    std::vector<uint64_t> drawFrames;
    struct Event {
        uint64_t frame;
        char kind;  // c click, r right click, k key, m move, w wheel (N notches, + up: OnMouseWheel(N * 120)), h Ctrl
        int a, b;
    };
    std::vector<Event> events;
    auto parseAt = [](const std::string& s, uint64_t& frame, int& a, int& b) {
        const size_t colon = s.find(':');
        if (colon == std::string::npos) fail("expected F:X,Y or F:VK, got " + s);
        frame = std::stoull(s.substr(0, colon));
        const std::string rest = s.substr(colon + 1);
        const size_t comma = rest.find(',');
        a = std::stoi(rest.substr(0, comma), nullptr, 0);
        b = comma == std::string::npos ? 0 : std::stoi(rest.substr(comma + 1), nullptr, 0);
    };
    for (size_t i = 0; i < opts.size(); ++i) {
        if (opts[i] == "--trace") {
            trace = true;
        } else if (i + 1 < opts.size() && opts[i] == "--draw") {
            drawFrames.push_back(std::stoull(opts[++i]));
        } else if (i + 1 < opts.size() && opts[i] == "--script") {
            script = opts[++i];
        } else if (i + 1 < opts.size() && opts[i] == "--saves") {
            saves = opts[++i];
        } else if (i + 1 < opts.size() && opts[i] == "--font-dir") {
            // Every font file in the folder, added as the session adds the ones the text asks for.
            std::error_code ec;
            for (const auto& entry : fs::directory_iterator(opts[++i], ec)) {
                std::string ext = toLowerAscii(entry.path().extension().string());
                if (ext != ".ttf" && ext != ".ttc" && ext != ".otf") continue;
                if (auto f = FdFile::open(entry.path().string())) g.addFont(f->readAll());
            }
        } else if (i + 1 < opts.size() && (opts[i] == "--click" || opts[i] == "--rclick" || opts[i] == "--key" ||
                                           opts[i] == "--move" || opts[i] == "--wheel")) {
            Event e{};
            parseAt(opts[i + 1], e.frame, e.a, e.b);
            e.kind = opts[i][2];
            events.push_back(e);
            ++i;
        } else if (i + 1 < opts.size() && opts[i] == "--ctrl") {
            Event e{};
            parseAt(opts[i + 1], e.frame, e.a, e.b);
            e.kind = 'h';
            events.push_back(e);
            ++i;
        } else {
            fail("unknown option " + opts[i]);
        }
    }
    if (saves.empty()) g.setSaveStore(std::make_shared<MemorySaveStore>());
    else g.setSaveStore(std::make_shared<DirectorySaveStore>(saves));
    g.initialize();
    uint64_t frame = 0;
    if (trace) g.setTraceSink([&](const std::string& line) { std::printf("%6llu   %s\n", static_cast<unsigned long long>(frame), line.c_str()); });
    if (!script.empty() && startable(g)) {
        if (extensionOf(script) != "s") script += ".s";
        g.startScript(script);
    }
    std::printf("%s, %s; state %02x\n", volumeName(g.volume()), script.empty() ? "from boot" : script.c_str(), g.state());
    uint8_t lastState = g.state();
    size_t lastErrors = 0;
    int lastModes = 0;         // skip | auto << 1 | fast-forward << 2
    bool ctrl = false;         // --ctrl: Ctrl held
    uint32_t nextRepeat = 0;   // its next key repeat
    int mouseX = 0, mouseY = 0;
    for (; frame < frames; ++frame) {
        const uint32_t mk = ctrl ? 8u : 0u;
        for (const auto& e : events) {
            if (e.kind == 'c' || e.kind == 'r' || e.kind == 'm') {
                if (e.frame == frame) mouseX = e.a, mouseY = e.b;
            }
            if (e.frame == frame && e.kind == 'c') {
                g.mouseMove(e.a, e.b);
                g.mouseButtons(1 | mk, e.a, e.b);
            } else if (e.frame + 1 == frame && (e.kind == 'c' || e.kind == 'r')) {
                g.mouseButtons(0 | mk, e.a, e.b);
            } else if (e.frame == frame && e.kind == 'r') {
                g.mouseMove(e.a, e.b);
                g.mouseButtons(2 | mk, e.a, e.b);
            } else if (e.frame == frame && e.kind == 'w') {
                g.mouseWheel(e.a * 120);
            } else if (e.frame == frame && e.kind == 'k') {
                g.keyDown(static_cast<uint32_t>(e.a));
            } else if (e.frame + 1 == frame && e.kind == 'k') {
                g.keyUp(static_cast<uint32_t>(e.a));
            } else if (e.frame == frame && e.kind == 'm') {
                g.mouseMove(e.a, e.b);
            } else if (e.kind == 'h' && (e.frame == frame || e.frame + static_cast<uint64_t>(e.a) == frame)) {
                ctrl = e.frame == frame;
                g.mouseButtons(ctrl ? 8u : 0u, mouseX, mouseY);
                nextRepeat = g.now() + 500;
            }
        }
        if (ctrl && g.now() >= nextRepeat) {
            g.mouseButtons(8u, mouseX, mouseY);
            nextRepeat = g.now() + 33;
        }
        if (!g.updateFrame()) {
            if (g.crashed())
                std::printf("%6llu   the game crashes (as on the PC; the host closes it): %s\n",
                            static_cast<unsigned long long>(frame), g.diagnostics().crash.c_str());
            else
                std::printf("%6llu   the game asked to quit\n", static_cast<unsigned long long>(frame));
            break;
        }
        if (std::find(drawFrames.begin(), drawFrames.end(), frame) != drawFrames.end()) printFrame(frame, g);
        if (!g.frameOpen()) g.clock().tick();  // a long frame's slice is no new frame
        if (g.state() != lastState) {
            std::printf("%6llu   state %02x -> %02x (t=%u ms)\n", static_cast<unsigned long long>(frame), lastState, g.state(), g.now());
            lastState = g.state();
        }
        // Skip mode, auto mode and the fast-forward flag as they change, with the current line's read flag.
        const Interpreter& in = g.interp();
        const int modes = int{in.skip} | int{in.autoMode} << 1 | int{in.fastForward != 0} << 2;
        if (modes != lastModes) {
            const uint32_t id = in.messageId;
            std::printf("%6llu   skip %d auto %d fast-forward %d (message %u, read %d)\n", static_cast<unsigned long long>(frame),
                        modes & 1, (modes >> 1) & 1, (modes >> 2) & 1, id, id < 0x10000 ? int{g.readFlag(id)} : -1);
            lastModes = modes;
        }
        const auto& errs = g.diagnostics().errors;
        for (; lastErrors < errs.size(); ++lastErrors) {
            std::printf("%6llu   error: %s\n", static_cast<unsigned long long>(frame), errs[lastErrors].c_str());
        }
    }
    const Diagnostics& d = g.diagnostics();
    std::printf("after %llu frames: state %02x, %s, t=%u ms\n", static_cast<unsigned long long>(frame), g.state(), g.where().c_str(), g.now());
    for (const auto& [op, n] : d.unhandledOps) std::printf("  unhandled op %02x x%zu\n", op, n);
    for (const auto& [s, n] : d.unhandledStates) std::printf("  unhandled state %02x for %zu frames\n", s, n);
    for (const auto& m : d.missingAssets) std::printf("  missing %s\n", m.c_str());
    return 0;
}

// --- saveround ---

// Whether two text layers show the same: the pixels with alpha (a transparent pixel's colour is not drawn).
bool sameInk(const TextBitmap& a, const TextBitmap& b) {
    if (a.argb.size() != b.argb.size()) return false;
    for (size_t k = 0; k < a.argb.size(); ++k) {
        if (a.argb[k] != b.argb[k] && ((a.argb[k] >> 24) != 0 || (b.argb[k] >> 24) != 0)) return false;
    }
    return true;
}

// Whether two frames show the same: the draws (a text layer by its pixels, a capture and a pixel picture by their
// kind and size) and the transition.
bool sameFrame(const Frame& a, const Frame& b, std::string& why) {
    if (a.ops.size() != b.ops.size()) {
        why = std::to_string(a.ops.size()) + " draws vs " + std::to_string(b.ops.size());
        return false;
    }
    for (size_t i = 0; i < a.ops.size(); ++i) {
        const DrawOp& x = a.ops[i];
        const DrawOp& y = b.ops[i];
        const LayerSource& s = x.source;
        const LayerSource& t = y.source;
        bool same = s.kind == t.kind && s.width == t.width && s.height == t.height && x.dx == y.dx && x.dy == y.dy &&
                    x.dw == y.dw && x.dh == y.dh && x.sx == y.sx && x.sy == y.sy && x.sw == y.sw && x.sh == y.sh &&
                    x.alpha == y.alpha;
        if (same) {
            switch (s.kind) {
            case LayerSource::Kind::Image: same = s.path == t.path; break;
            case LayerSource::Kind::Fill: same = s.fill == t.fill; break;
            case LayerSource::Kind::Text:
                same = (s.text == nullptr) == (t.text == nullptr) &&
                       (!s.text || (s.text->textureWidth == t.text->textureWidth && sameInk(*s.text, *t.text)));
                break;
            case LayerSource::Kind::Movie: same = s.movie == t.movie; break;
            case LayerSource::Kind::Pixels:
                same = (s.pixels == nullptr) == (t.pixels == nullptr) && (!s.pixels || s.pixels->argb == t.pixels->argb);
                break;
            default: break;
            }
        }
        if (!same) {
            char b2[256];
            std::snprintf(b2, sizeof b2, "draw %zu: kind %d %s dst (%d, %d, %d, %d) alpha %u vs kind %d %s dst (%d, %d, %d, %d) alpha %u",
                          i, static_cast<int>(s.kind), s.path.c_str(), x.dx, x.dy, x.dw, x.dh, x.alpha,
                          static_cast<int>(t.kind), t.path.c_str(), y.dx, y.dy, y.dw, y.dh, y.alpha);
            why = b2;
            return false;
        }
    }
    if (a.transition != b.transition || (a.transition && a.transitionAlpha != b.transitionAlpha)) {
        why = "the transition";
        return false;
    }
    return true;
}

// The byte ranges where two blobs differ, past `skip` (B+4, the return state the loads do not restore, and the
// date at the end are left out by the caller).
std::string blobRanges(const Bytes& a, const Bytes& b, size_t limit = 8) {
    std::string out;
    size_t n = 0;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) {
        if (a[i] == b[i] || i == 4 || i + 12 >= a.size()) continue;
        size_t j = i;
        while (j + 1 < a.size() && a[j + 1] != b[j + 1]) ++j;
        char r[64];
        std::snprintf(r, sizeof r, "%s%zx..%zx", out.empty() ? "" : ", ", i, j);
        out += r;
        i = j;
        if (++n >= limit) {
            out += ", ...";
            break;
        }
    }
    return out;
}

struct RoundRun {
    std::string name;
    size_t checkpoints = 0, blobSame = 0, framesSame = 0, endCompared = 0, endSame = 0;
    std::vector<std::string> lines;
    std::vector<std::string> errors;
};

// Runs a script as playall does; at the first frame in a state a save can be made from (3, 7, 0x12, the search) at
// or after every `every` frames, quick-saves, loads the file into a fresh Game (state 0x1c's load, or the load
// screen's with `screen`), checks that the loaded game writes the same blob, and runs both `follow` frames on,
// comparing their states and frames.
RoundRun roundScript(const std::shared_ptr<GameFiles>& files, const std::string& name, uint64_t every, uint64_t follow,
                     bool screen, uint64_t maxFrames, uint64_t show, bool any, bool resume) {
    RoundRun r;
    r.name = name;
    auto store = std::make_shared<MemorySaveStore>();
    Game a(files);
    a.setSaveStore(store);
    a.initialize();
    a.setConfigByte(3, 1);
    if (startable(a)) a.startScript(name);
    const Volume v = a.volume();
    const uint8_t search = stateFor(v, StateKind::Search);
    std::unique_ptr<Game> b;
    uint64_t followEnd = 0, nextAt = every, cpFrame = 0, firstDiff = 0, lastDiff = 0, diffFrames = 0;
    uint8_t cpState = 0;
    std::string firstWhy;
    bool diverged = false;
    for (uint64_t f = 0; f < maxFrames; ++f) {
        driveInput(a, f);
        if (b) driveInput(*b, f);
        a.updateFrame();
        if (!a.frameOpen()) a.clock().tick();  // a long frame's slice is no new frame
        if (b) {
            b->updateFrame();
            if (!b->frameOpen()) b->clock().tick();  // a long frame's slice is no new frame
            if (!b->diagnostics().errors.empty()) {
                r.errors.push_back(name + " (loaded at " + std::to_string(cpFrame) + "): " + b->diagnostics().errors.front());
                b.reset();
            }
        }
        if (b && f - cpFrame <= show) {
            for (Game* g : {&a, b.get()}) {
                std::printf("%s %llu %c: state %02x ret %02x pc %06x text sub %u type %u wait %u mode %u skip %u auto %u, %zu draws\n",
                            name.c_str(), static_cast<unsigned long long>(f), g == &a ? 'A' : 'B', g->state(), g->returnState(),
                            g->interp().pc, g->text.sub, g->text.windowType, g->interp().waitSub, g->text.clickWaitMode,
                            g->interp().skip, g->interp().autoMode, g->frame().ops.size());
            }
            std::string why;
            if (!sameFrame(a.frame(), b->frame(), why)) {
                std::printf("  %s\n", why.c_str());
                if (a.frame().ops.size() != b->frame().ops.size()) {
                    printFrame(f, a);
                    printFrame(f, *b);
                }
                // Where the text layers' pixels differ.
                const Frame& fa = a.frame();
                const Frame& fb = b->frame();
                for (size_t i = 0; i < fa.ops.size() && i < fb.ops.size(); ++i) {
                    const auto& ta = fa.ops[i].source.text;
                    const auto& tb = fb.ops[i].source.text;
                    if (!ta || !tb || sameInk(*ta, *tb) || ta->textureWidth != tb->textureWidth) continue;
                    int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
                    size_t na = 0, nb = 0;
                    for (size_t k = 0; k < ta->argb.size() && k < tb->argb.size(); ++k) {
                        na += (ta->argb[k] >> 24) != 0;
                        nb += (tb->argb[k] >> 24) != 0;
                        if (ta->argb[k] == tb->argb[k] || ((ta->argb[k] | tb->argb[k]) >> 24) == 0) continue;
                        const int x = static_cast<int>(k % static_cast<size_t>(ta->textureWidth));
                        const int y = static_cast<int>(k / static_cast<size_t>(ta->textureWidth));
                        x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
                    }
                    std::printf("    text draw %zu: pixels differ in (%d, %d)..(%d, %d); inked %zu vs %zu\n", i, x0, y0, x1, y1, na, nb);
                }
            }
        }
        if (b) {
            std::string why;
            if (a.state() != b->state() || a.interp().pc != b->interp().pc || a.interp().scriptName != b->interp().scriptName) {
                char w[160];
                std::snprintf(w, sizeof w, "state %02x pc %06x vs state %02x pc %06x", a.state(), a.interp().pc, b->state(),
                              b->interp().pc);
                why = w;
            } else {
                sameFrame(a.frame(), b->frame(), why);
            }
            if (!why.empty()) {
                if (!diverged) firstWhy = why, firstDiff = f - cpFrame;
                diverged = true;
                lastDiff = f - cpFrame;
                ++diffFrames;
            }
        }
        if (b && f >= followEnd) {
            // Both run on: the blobs they would write now.
            const uint8_t ra = a.returnState(), rb = b->returnState();
            a.setReturnState(a.state());
            b->setReturnState(a.state());
            const Bytes x = serializeState(a), y = serializeState(*b);
            a.setReturnState(ra);
            b->setReturnState(rb);
            const std::string d = blobRanges(x, y);
            ++r.endCompared;
            if (d.empty()) ++r.endSame;
            else r.lines.push_back("  at " + std::to_string(cpFrame) + ": blobs differ after " + std::to_string(follow) + " frames at " + d);
            if (!diverged) {
                ++r.framesSame;
            } else {
                char w[160];
                std::snprintf(w, sizeof w, "  at %llu (state %02x): %llu frames differ, +%llu..+%llu: ",
                              static_cast<unsigned long long>(cpFrame), cpState, static_cast<unsigned long long>(diffFrames),
                              static_cast<unsigned long long>(firstDiff), static_cast<unsigned long long>(lastDiff));
                r.lines.push_back(w + firstWhy);
            }
            b.reset();
        }
        if (!a.diagnostics().errors.empty()) {
            r.errors.push_back(name + ": " + a.diagnostics().errors.front());
            break;
        }
        const uint8_t s = a.state();
        if (a.interp().scriptName != name || s == states::Logos || s == states::Title || s == states::Halt ||
            s == stateFor(v, StateKind::EndingView)) {
            break;
        }
        if (b || f < nextAt) continue;
        // Where a player saves: a finished line waiting for the click (state 3's sub-state 3; a save made while a
        // line is still being typed comes back with the line whole, which the redraw makes), the choice menu
        // waiting for a pick, the click wait, the search.
        const bool settled = (s == states::Text && a.text.sub == 3) || (s == states::Choice && a.choice.subState == 2) ||
                             s == states::ClickWait || s == search;
        if (!settled && !(any && (s == states::Text || s == states::Choice))) continue;
        // --resume: the session's resume file (host.hpp keepPlace) loaded into a fresh game, as a new session does
        // (resumePlace: no script started, no frame run before it).
        if (resume) {
            if (!placeSaveable(a)) continue;
            const std::optional<Bytes> file = keepPlace(a);
            if (!file) fail("keepPlace refused a saveable place");
            ++r.checkpoints;
            cpFrame = f;
            nextAt = f + every;
            const Bytes saved = *saveFileBlob(a, *file);
            b = std::make_unique<Game>(files);
            b->setSaveStore(store);
            b->initialize();
            b->setConfigByte(3, 1);
            b->clock() = a.clock();
            if (!resumePlace(*b, *file)) fail("resumePlace refused the file");
            const uint8_t rb = b->returnState();
            b->setReturnState(saved[4]);
            const Bytes again = serializeState(*b);
            b->setReturnState(rb);
            const std::string d = blobRanges(saved, again);
            if (d.empty()) ++r.blobSame;
            else r.lines.push_back("  at " + std::to_string(f) + " (state " + std::to_string(s) + "): the resumed game's blob differs at " + d);
            followEnd = f + follow;
            diverged = false;
            diffFrames = 0;
            cpState = s;
            continue;
        }
        // The checkpoint: window button 8's S+0x419 = the state, and the quick save (no renderer: no thumbnail).
        ++r.checkpoints;
        cpFrame = f;
        nextAt = f + every;
        a.setReturnState(s);
        // Button 8's thumbnail layer in I+0x27a8 (ChoiceState::layers[4]), which the save writes as the file's BMP.
        a.choice.layers[4].destroy();
        a.choice.layers[4].thumbnail = true;
        quickSave(a);
        const Bytes saved = a.saveData.liveBlob;
        b = std::make_unique<Game>(files);
        b->setSaveStore(store);
        b->initialize();  // reads the config.dat the save wrote
        b->setConfigByte(3, 1);
        // A game in play when it loads: the same script's first frames run first (what a game's first frames make
        // once, a loaded one has made long before).
        if (startable(*b)) b->startScript(name);
        for (int k = 0; k < 2; ++k) {
            b->updateFrame();
            b->clock().tick();
        }
        b->clock() = a.clock();
        b->clearInput();
        if (screen) {
            const std::optional<Bytes> blob = readSaveBlob(*b, 0);
            if (!blob) fail("the quick save's file does not read back");
            restoreSave(*b, *blob, LoadPath::Screen);
            enterSavedScript(*b, *blob, LoadPath::Screen);
        } else {
            if (!quickLoad(*b)) fail("the quick save's file does not read back");
            b->setState(b->returnState());  // state 0x1c's sub-state 5 (sh 10030ba5)
        }
        if (show) {
            // The voice name the restore took from the last backlog line (sh/se/sa only when the saved state is not 7).
            const size_t vo = v == Volume::Printemps ? 0x100 : 0x80;
            const std::string va(reinterpret_cast<const char*>(a.sound.names.data() + vo));
            const std::string vb(reinterpret_cast<const char*>(b->sound.names.data() + vo));
            std::printf("%s %llu: loaded; voice name A %s, B %s, %s\n", name.c_str(), static_cast<unsigned long long>(f),
                        va.empty() ? "none" : "set", vb.empty() ? "none" : "set", va == vb ? "the same" : "different");
        }
        const uint8_t rb = b->returnState();
        b->setReturnState(saved[4]);
        const Bytes again = serializeState(*b);
        b->setReturnState(rb);
        const std::string d = blobRanges(saved, again);
        if (d.empty()) ++r.blobSame;
        else r.lines.push_back("  at " + std::to_string(f) + " (state " + std::to_string(s) + "): the loaded game's blob differs at " + d);
        followEnd = f + follow;
        diverged = false;
        diffFrames = 0;
        cpState = s;
    }
    return r;
}

// saveround <dir> [script] [--every N] [--follow N] [--screen] [--threads N]
int cmdSaveRound(const std::string& dir, const std::string& only, uint64_t every, uint64_t follow, bool screen,
                 unsigned threads, uint64_t show, bool any, bool resume) {
    auto files = std::make_shared<GameFiles>(std::make_unique<DirectoryGameFolder>(dir));
    requireVolume(*files);
    std::vector<std::string> names;
    for (const auto& [name, bytes] : loadScripts(*files)) {
        if (only.empty() || toLowerAscii(name) == toLowerAscii(only) || toLowerAscii(stem(name)) == toLowerAscii(only)) {
            names.push_back(name);
        }
    }
    if (names.empty()) fail("no script " + only);
    std::vector<RoundRun> runs(names.size());
    std::atomic<size_t> next{0};
    auto worker = [&] {
        for (size_t i; (i = next.fetch_add(1)) < names.size();) {
            try {
                runs[i] = roundScript(files, names[i], every, follow, screen, 3000000, show, any, resume);
            } catch (const std::exception& e) {
                runs[i].name = names[i];
                runs[i].errors.push_back(names[i] + ": " + e.what());
            }
        }
    };
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < std::max(1u, threads); ++t) pool.emplace_back(worker);
    for (auto& t : pool) t.join();
    size_t cps = 0, blobs = 0, frames = 0, compared = 0, ends = 0, errors = 0;
    for (const auto& r : runs) {
        cps += r.checkpoints;
        blobs += r.blobSame;
        frames += r.framesSame;
        compared += r.endCompared;
        ends += r.endSame;
        errors += r.errors.size();
    }
    std::printf("%zu scripts, %zu saves (%s load): the loaded game writes the same blob for %zu; %zu ran %llu frames on "
                "beside the saving game (the script went on that long): the same frames %zu, the same blob after them %zu; "
                "%zu errors\n",
                runs.size(), cps, resume ? "resume" : screen ? "load screen" : "quick", blobs, compared, static_cast<unsigned long long>(follow),
                frames, ends, errors);
    for (const auto& r : runs) {
        for (const auto& e : r.errors) std::printf("  error: %s\n", e.c_str());
    }
    for (const auto& r : runs) {
        if (r.lines.empty()) continue;
        std::printf("%s: %zu saves\n", r.name.c_str(), r.checkpoints);
        for (const auto& l : r.lines) std::printf("%s\n", l.c_str());
    }
    return errors || blobs != cps ? 1 : 0;
}

int cmdFont(const std::string& dir, const std::vector<std::string>& fontDirs) {
    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<std::string> missing = ig::missingFonts(DirectoryGameFolder(dir), fontDirs);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    Game game(std::make_shared<GameFiles>(std::make_unique<DirectoryGameFolder>(dir)));
    std::printf("asks for (not in the game):");
    const std::vector<WantedFont> wanted = wantedFonts(game);
    for (const auto& w : wanted) std::printf(" [%s, charset %u]", w.face.c_str(), static_cast<unsigned>(w.charset));
    std::printf("%s\nmissing:", wanted.empty() ? " none" : "");
    for (const auto& m : missing) std::printf(" [%s]", m.c_str());
    std::printf("%s (checked in %lld ms)\n", missing.empty() ? " none" : "", static_cast<long long>(ms));
    return 0;
}

std::optional<int> run(const std::vector<std::string>& args) {
    if (args.size() < 2 || !isIgDir(args[1])) return std::nullopt;
    const std::string& cmd = args[0];
    if (cmd == "info" && args.size() == 2) return cmdInfo(args[1]);
    if (cmd == "list" && (args.size() == 2 || args.size() == 3)) return cmdList(args[1], args.size() == 3 ? args[2] : "");
    if (cmd == "extract" && args.size() >= 3) {
        std::string filter;
        bool png = false;
        for (size_t i = 3; i < args.size(); ++i) {
            if (args[i] == "--png") png = true;
            else if (filter.empty()) filter = args[i];
            else return std::nullopt;
        }
        return cmdExtract(args[1], args[2], filter, png);
    }
    if (cmd == "movie" && args.size() >= 3) {
        std::vector<double> times;
        for (size_t i = 4; i < args.size(); ++i) times.push_back(std::stod(args[i]));
        return cmdMovie(args[1], args[2], args.size() >= 4 ? args[3] : "", times);
    }
    if (cmd == "scripts" && args.size() == 2) return cmdScripts(args[1]);
    if (cmd == "playall" && args.size() >= 2) {
        std::string only;
        unsigned threads = std::max(1u, std::thread::hardware_concurrency());
        for (size_t i = 2; i < args.size(); ++i) {
            if (args[i] == "--threads" && i + 1 < args.size()) threads = static_cast<unsigned>(std::stoul(args[++i]));
            else if (only.empty()) only = args[i];
            else return std::nullopt;
        }
        return cmdPlayAll(args[1], only, threads);
    }
    if (cmd == "boot" && args.size() >= 3) {
        return cmdBoot(args[1], std::stoull(args[2]), std::vector<std::string>(args.begin() + 3, args.end()));
    }
    if (cmd == "saveround" && args.size() >= 2) {
        std::string only;
        uint64_t every = 500, follow = 300, show = 0;
        bool screen = false, any = false, resume = false;
        unsigned threads = std::max(1u, std::thread::hardware_concurrency());
        for (size_t i = 2; i < args.size(); ++i) {
            if (args[i] == "--threads" && i + 1 < args.size()) threads = static_cast<unsigned>(std::stoul(args[++i]));
            else if (args[i] == "--every" && i + 1 < args.size()) every = std::max<uint64_t>(1, std::stoull(args[++i]));
            else if (args[i] == "--follow" && i + 1 < args.size()) follow = std::stoull(args[++i]);
            else if (args[i] == "--screen") screen = true;
            else if (args[i] == "--any") any = true;
            else if (args[i] == "--resume") resume = true;
            else if (args[i] == "--show" && i + 1 < args.size()) show = std::stoull(args[++i]);
            else if (only.empty()) only = args[i];
            else return std::nullopt;
        }
        return cmdSaveRound(args[1], only, every, follow, screen, threads, show, any, resume);
    }
    if (cmd == "dis" && args.size() == 3) return cmdDis(args[1], args[2]);
    if (cmd == "natives" && args.size() == 2) return cmdNatives(args[1]);
    if (cmd == "font") return cmdFont(args[1], std::vector<std::string>(args.begin() + 2, args.end()));
    if (cmd == "verify" && (args.size() == 2 || args.size() == 4)) {
        unsigned threads = std::max(1u, std::thread::hardware_concurrency());
        if (args.size() == 4) {
            if (args[2] != "--threads") return std::nullopt;
            threads = std::max(1u, static_cast<unsigned>(std::stoul(args[3])));
        }
        return cmdVerify(args[1], threads);
    }
    return std::nullopt;
}

}  // namespace

const nyan::cli::CommandSet nyan::cli::kInnocentGreyCommands = {nyan::Engine::InnocentGrey, usage, run};
