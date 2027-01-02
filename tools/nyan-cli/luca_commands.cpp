// nyan-cli's Luca System commands: archives, pictures, sounds, scripts and saves.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "commands.hpp"
#include "luca_headless.hpp"
#include "nyan/common/bytes.hpp"
#include "nyan/common/error.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/luca/bgmovie.hpp"
#include "nyan/luca/cz_image.hpp"
#include "nyan/luca/display_time.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader_sounds.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/ogg_tags.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/save_info.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_output.hpp"
#include "stb_image_write.h"

namespace fs = std::filesystem;
using namespace nyan;
using namespace nyan::luca;
using nyan::cli::HeadlessHost;
using nyan::cli::MemorySaves;

namespace {

void usage() {
    std::puts(
        "  Luca System folders (Kanon, AIR, LUNARiA, LOOPERS, Cartagra, Summer Pockets REFLECTION BLUE,\n"
        "  Little Busters! English Edition):\n"
        "  nyan-cli info    <game-dir>                   The exe, its version, the archives and what is in them\n"
        "  nyan-cli list    <game-dir> [filter]          List files (kind/id, name, size; pictures with theirs)\n"
        "  nyan-cli extract <game-dir> <out-dir> [filter] [--raw]\n"
        "                                                Extract to <out-dir>/<kind>/: pictures as PNG, sounds as\n"
        "                                                OGG, the rest (and everything with --raw) as it is stored\n"
        "  nyan-cli verify  <game-dir> [--threads N]     Read every file; decode the pictures, read the sounds'\n"
        "                                                headers and walk the scripts\n"
        "  nyan-cli scripts <game-dir>                   Walk every script; how often each command is used\n"
        "  nyan-cli dis     <game-dir> <script>          A script's listing, by name or number\n"
        "  nyan-cli luca-saves <save-dir> [game-dir]     What the saves in a folder say about themselves\n"
        "  nyan-cli run     <game-dir> <frames> [--language 0-2] [--saves DIR] [--trace] [--mash N] [--ctrl]\n"
        "                   [--click FRAME:X,Y]... [--passes FROM TO] [--all-seen] [--set VARIABLE=VALUE]...\n"
        "                   [--slow MS] [--start SCRIPT:PLACE] [--sounds]\n"
        "                                                Run the engine without pictures, sound or real time;\n"
        "                                                print its log (saves go to memory without --saves; --trace: what is open, --mash: Enter every N frames;\n"
        "                                                --all-seen, --set: put into the title's saves at the end;\n"
        "                                                --slow: name the frames that take longer;\n"
        "                                                --sounds: every sound that starts and ends;\n"
        "                                                --start: this script from the title on, once it is there)\n"
        "  nyan-cli playall <game-dir> [script,script-script,...] [--click] [--story SEED] [--language 0-2] [--runs N]\n"
        "                   [--quiet N] [--from PLACE] [--fights-won VARIABLE] [--list]\n"
        "                                                Run every script to its end in the headless engine, answering the choices\n"
        "                                                in all ways, then from every command that wasn't reached; report what goes\n"
        "                                                wrong. Skips; --click: Enter instead. --story: the game from this script on\n"
        "                                                through all that follow. --quiet: frames without progress that are reported");
}

const char* kindName(FileKind kind) {
    switch (kind) {
    case FileKind::Scripts: return "script";
    case FileKind::Images: return "image";
    case FileKind::Voices: return "voice";
    case FileKind::Music: return "music";
    case FileKind::Effects: return "se";
    case FileKind::SystemSounds: return "sysse";
    case FileKind::Fonts: return "font";
    }
    return "?";
}

const char* gameName(LucaGame game) {
    switch (game) {
    case LucaGame::Harmonia: return "Harmonia Full HD Edition";
    case LucaGame::SnowGlobe: return "planetarian Snow Globe";
    case LucaGame::KousaiToshi: return "KOUSAI TOSHI";
    case LucaGame::Kanon: return "Kanon";
    case LucaGame::Cartagra: return "Cartagra";
    case LucaGame::SummerPocketsRB: return "Summer Pockets REFLECTION BLUE";
    case LucaGame::Air: return "AIR";
    case LucaGame::Lunaria: return "LUNARiA";
    case LucaGame::Loopers: return "LOOPERS";
    case LucaGame::LittleBusters: return "Little Busters! English Edition";
    case LucaGame::Unknown: break;
    }
    return "unknown";
}

bool isLucaDir(const std::string& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return false;
    try {
        return detectEngine(DirectoryGameFolder(dir)) == nyan::Engine::Luca;
    } catch (const std::exception&) {
        return false;
    }
}

// A folder with its exe and its files.
struct OpenGame {
    std::shared_ptr<DirectoryGameFolder> folder;
    std::shared_ptr<const ExeImage> exe;
    LucaExe which;
    std::unique_ptr<GameFiles> files;
};

OpenGame openGame(const std::string& dir) {
    OpenGame game;
    game.folder = std::make_shared<DirectoryGameFolder>(dir);
    const std::string name = findLucaExe(*game.folder);
    if (name.empty()) fail("No Luca System exe in " + dir);
    game.exe = std::make_shared<ExeImage>(game.folder->open(name), name);
    game.which = identifyExe(*game.exe);
    game.files = std::make_unique<GameFiles>(game.folder, game.exe, fileRulesFor(game.which.game));
    return game;
}

// Every file the ids lead to, archive by archive: what a patch replaced comes from the patch, once.
template <typename Visit>
void eachFile(const GameFiles& files, const std::string& filter, const Visit& visit) {
    const std::string wanted = toLowerAscii(filter);
    for (int k = 0; k < kFileKinds; ++k) {
        const auto kind = static_cast<FileKind>(k);
        std::map<int, bool> seen;
        for (const auto& archive : files.archives()) {
            if (archive.kind != kind) continue;
            for (size_t i = 0; i < archive.pak->count(); ++i) seen.emplace(static_cast<int>(archive.firstId + i), true);
        }
        for (const auto& [id, _] : seen) {
            if (!files.has(kind, id)) continue;
            const std::string name = files.name(kind, id);
            const std::string path = std::string(kindName(kind)) + "/" + std::to_string(id) + (name.empty() ? "" : " " + name);
            if (!wanted.empty() && toLowerAscii(path).find(wanted) == std::string::npos) continue;
            visit(kind, id, name, path);
        }
    }
}

// What a file is, by its first bytes.
std::string extensionOf(ByteSpan data) {
    const auto starts = [&](std::string_view with) {
        return data.size() >= with.size() && std::equal(with.begin(), with.end(), data.begin(), [](char a, uint8_t b) { return static_cast<uint8_t>(a) == b; });
    };
    if (isCz(data)) return "cz";
    if (starts("OggS")) return "ogg";
    if (starts("OGGPAK")) return "oggpak";
    if (isBgMovie(data)) return "bgmovie";
    if (starts("\x89PNG")) return "png";
    return "bin";
}

std::vector<uint8_t> toRgba(const CzImage& image) {
    if (image.format == CzFormat::Color) return image.pixels;
    std::vector<uint8_t> rgba(image.pixels.size() * 4);
    for (size_t i = 0; i < image.pixels.size(); ++i) std::copy_n(&image.palette[size_t{image.pixels[i]} * 4], 4, &rgba[i * 4]);
    return rgba;
}

void writeFile(const fs::path& path, ByteSpan data) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!out) fail("cannot write " + path.string());
}

std::string safeName(std::string name) {
    for (char& c : name) {
        if (static_cast<unsigned char>(c) < 0x20 || std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos) c = '_';
    }
    return name;
}

// ---- info -----------------------------------------------------------------------------------------------------------

ScriptLibrary openScripts(const OpenGame& game) {
    const GameFiles& files = *game.files;
    const PakArchive* pak = nullptr;
    int first = 0;
    for (const auto& archive : files.archives()) {
        if (const std::string path = toLowerAscii(archive.path);
            archive.kind == FileKind::Scripts && (path == "files/script.pak" || path == "files/script2.pak")) {
            pak = archive.pak.get();
            first = static_cast<int>(archive.firstId);
        }
    }
    if (!pak) fail("SCRIPT.PAK is not among the archives");
    std::vector<std::string> names;
    for (const PakEntry& entry : pak->entries()) names.push_back(entry.name);
    ScriptLibrary library(names, first, [&files, first](size_t i) { return files.read(FileKind::Scripts, first + static_cast<int>(i)); });
    if (const int n = library.numberOf("_build_time"); n >= 0) library.setBuildTimes(ScriptBuildTimes::parse(files.read(FileKind::Scripts, n)));
    return library;
}

// The files whose names begin with "_" are tables, not scripts.
bool isTable(const std::string& name) { return name.empty() || name[0] == '_'; }

int cmdInfo(const std::string& dir) {
    const OpenGame game = openGame(dir);
    const ExeVersion version = game.exe->version();
    std::printf("Game:    %s\n", gameName(game.which.game));
    std::printf("Exe:     %s, version %s, %s\n", game.exe->name().c_str(), version.fileText().c_str(),
                game.which.knownBuild ? "the build Nyanroid was made from" : "another build than the one Nyanroid was made from");
    std::printf("Product: %s\n", version.text("ProductName").c_str());
    std::printf("Width:   %d\n\n", game.files->rules().baseWidth);
    std::printf("%-7s %-44s %8s %7s %14s  %s\n", "Kind", "Archive", "First id", "Files", "Bytes", "");
    for (const auto& archive : game.files->archives()) {
        uint64_t bytes = 0;
        size_t filled = 0;
        for (const PakEntry& e : archive.pak->entries()) {
            bytes += e.length;
            filled += e.length != 0;
        }
        std::printf("%-7s %-44s %8u %7zu %14llu  %s\n", kindName(archive.kind), archive.path.c_str(), archive.firstId, filled,
                    static_cast<unsigned long long>(bytes), archive.whole ? "kept in memory" : "");
    }
    ScriptLibrary scripts = openScripts(game);
    size_t real = 0;
    for (size_t i = 0; i < scripts.count(); ++i) real += !isTable(scripts.nameOf(scripts.firstNumber() + static_cast<int>(i)));
    std::printf("\nScripts: %zu, texts in %d languages\n", real, scripts.buildTimes().languages);
    std::printf("Movies:  %zu\n", game.files->movies().size());
    return 0;
}

// ---- list, extract, verify ------------------------------------------------------------------------------------------

int cmdList(const std::string& dir, const std::string& filter) {
    const OpenGame game = openGame(dir);
    size_t count = 0;
    eachFile(*game.files, filter, [&](FileKind kind, int id, const std::string&, const std::string& path) {
        const uint32_t length = game.files->length(kind, id);
        std::printf("%10u  %s", length, path.c_str());
        if (kind == FileKind::Images && length >= 0x40) {
            Bytes head(0x40);
            game.files->open(kind, id)->readAt(0, head.data(), head.size());
            if (isCz(head)) {
                const CzHeader h = readCzHeader(head);
                std::printf("  CZ%d %dx%d", h.kind, h.width, h.height);
            } else if (isBgMovie(head)) {
                std::printf("  moving picture");
            }
        }
        std::printf("\n");
        ++count;
    });
    std::printf("%zu files\n", count);
    return 0;
}

int cmdExtract(const std::string& dir, const std::string& outDir, const std::string& filter, bool raw) {
    const OpenGame game = openGame(dir);
    size_t count = 0, failed = 0;
    eachFile(*game.files, filter, [&](FileKind kind, int id, const std::string& name, const std::string& path) {
        const Bytes data = game.files->read(kind, id);
        if (data.empty()) return;
        const fs::path folder = fs::path(outDir) / kindName(kind);
        fs::create_directories(folder);
        char number[16];
        std::snprintf(number, sizeof number, "%06d", id);
        const std::string base = std::string(number) + (name.empty() ? "" : "_" + safeName(name));
        const std::string extension = extensionOf(data);
        try {
            if (!raw && extension == "cz") {
                const CzImage image = decodeCz(data, 1, {game.files->rules().earlyPictures});
                const std::vector<uint8_t> rgba = toRgba(image);
                const std::string to = (folder / (base + ".png")).string();
                if (!stbi_write_png(to.c_str(), image.header.width, image.header.height, 4, rgba.data(), image.header.width * 4)) fail("cannot write " + to);
            } else if (!raw && extension == "oggpak") {
                writeFile(folder / (base + ".ogg"), pickOggFile(data, 48000));
            } else {
                writeFile(folder / (base + "." + extension), data);
            }
            ++count;
        } catch (const Error& e) {
            std::fprintf(stderr, "%s: %s\n", path.c_str(), e.what());
            ++failed;
        }
    });
    std::printf("%zu files written, %zu failed\n", count, failed);
    return failed ? 1 : 0;
}

// The commands of a script from its start to its end; false where one runs out of it.
bool walk(const ScriptFile& script, const ScriptDialect& dialect, std::map<int, size_t>& uses, std::string& problem) {
    int32_t at = 0;
    try {
        while (true) {
            const ScriptInstruction one = script.at(at);
            if (one.command == ScriptInstruction::kEnd) return true;
            ++uses[one.command];
            decodeOperands(one, dialect);
            if (one.next <= at) fail("an instruction that doesn't end");
            at = one.next;
        }
    } catch (const Error& e) {
        problem = script.name() + " at " + std::to_string(at) + ": " + e.what();
        return false;
    }
}

int cmdVerify(const std::string& dir, unsigned threads) {
    const OpenGame game = openGame(dir);
    std::map<std::string, size_t> kinds;
    size_t failed = 0, short_ = 0;
    eachFile(*game.files, "", [&](FileKind kind, int id, const std::string&, const std::string& path) {
        try {
            const Bytes data = game.files->read(kind, id);
            if (data.empty()) {
                ++kinds["empty"];
                return;
            }
            const std::string extension = extensionOf(data);
            ++kinds[extension];
            if (extension == "cz") {
                const CzImage image = decodeCz(data, threads, {game.files->rules().earlyPictures});
                if (image.consumed != data.size()) ++short_;
            } else if (extension == "ogg" || extension == "oggpak") {
                readOggTags(pickOggFile(data, 48000));
            } else if (extension == "bgmovie") {
                readBgMovie(ByteSpan(data));
            }
        } catch (const std::exception& e) {
            std::printf("BAD  %s: %s\n", path.c_str(), e.what());
            ++failed;
        }
    });
    for (const auto& [name, count] : kinds) std::printf("%-8s %zu\n", name.c_str(), count);
    if (short_) std::printf("%zu pictures don't take up their whole file\n", short_);

    ScriptLibrary scripts = openScripts(game);
    const ScriptDialect dialect = ScriptDialect::forGame(game.which.game);
    std::map<int, size_t> uses;
    size_t walked = 0;
    for (size_t i = 0; i < scripts.count(); ++i) {
        const int number = scripts.firstNumber() + static_cast<int>(i);
        if (isTable(scripts.nameOf(number))) continue;
        std::string problem;
        if (walk(*scripts.script(number), dialect, uses, problem)) ++walked;
        else {
            std::printf("BAD  %s\n", problem.c_str());
            ++failed;
        }
    }
    std::printf("scripts  %zu walked to their ends\n%zu failed\n", walked, failed);
    return failed ? 1 : 0;
}

// ---- scripts --------------------------------------------------------------------------------------------------------

int cmdScripts(const std::string& dir) {
    const OpenGame game = openGame(dir);
    ScriptLibrary scripts = openScripts(game);
    const ScriptDialect dialect = ScriptDialect::forGame(game.which.game);
    const CommandNames names = CommandNames::read(*game.exe);
    std::map<int, size_t> all;
    int bad = 0;
    for (size_t i = 0; i < scripts.count(); ++i) {
        const int number = scripts.firstNumber() + static_cast<int>(i);
        const std::string name = scripts.nameOf(number);
        if (isTable(name)) continue;
        std::map<int, size_t> uses;
        std::string problem;
        const std::shared_ptr<const ScriptFile> script = scripts.script(number);
        const bool ok = walk(*script, dialect, uses, problem);
        size_t count = 0;
        for (const auto& [command, n] : uses) {
            all[command] += n;
            count += n;
        }
        std::printf("%4d %-28s %9d bytes %7zu instructions%s%s\n", number, name.c_str(), script->size(), count, ok ? "" : "  BAD ", problem.c_str());
        bad += !ok;
    }
    std::printf("\n");
    for (const auto& [command, n] : all) std::printf("%4d %-28s %8zu\n", command, names.of(command).c_str(), n);
    return bad ? 1 : 0;
}

int cmdDis(const std::string& dir, const std::string& which) {
    const OpenGame game = openGame(dir);
    ScriptLibrary scripts = openScripts(game);
    std::shared_ptr<const ScriptFile> script = scripts.script(which);
    if (!script && !which.empty() && which.find_first_not_of("0123456789") == std::string::npos) script = scripts.script(std::atoi(which.c_str()));
    if (!script) fail("no script " + which);
    const ScriptDialect dialect = ScriptDialect::forGame(game.which.game);
    const CommandNames names = CommandNames::read(*game.exe);
    for (int32_t at = 0;;) {
        const ScriptInstruction one = script->at(at);
        if (one.command == ScriptInstruction::kEnd) break;
        std::printf("%7d  %s\n", at, describe(one, dialect, &names).c_str());
        if (one.next <= at) fail("an instruction that doesn't end");
        at = one.next;
    }
    return 0;
}

// ---- saves ----------------------------------------------------------------------------------------------------------

std::string firstLine(const std::string& text) {
    const size_t end = text.find_first_of("\r\n");
    return text.substr(0, end);
}

int cmdSaves(const std::string& saveDir, const std::string& gameDir) {
    const FolderSaveStorage storage{fs::path(saveDir)};
    SaveRules rules;
    std::string title;
    if (!gameDir.empty()) {
        const OpenGame game = openGame(gameDir);
        rules = saveRulesFor(game.which.game, {});
        title = game.exe->version().text("ProductName");
    }
    std::vector<int> numbers;
    for (const auto& entry : fs::directory_iterator(saveDir)) {
        const std::string name = entry.path().filename().string();
        for (int n = 0; n < 1000; ++n) {
            if (name == saveInfoName(n)) numbers.push_back(n);
        }
    }
    std::sort(numbers.begin(), numbers.end());
    std::printf("%-8s %-17s %9s %9s  %s\n", "Save", "Made", "Content", "Picture", "");
    int broken = 0;
    for (const int n : numbers) {
        const std::optional<SaveInfo> info = readSaveInfo(storage.read(saveInfoName(n)), rules.info);
        if (!info) {
            std::printf("%-8d broken: its check value is wrong%s\n", n, rules.info.comment || gameDir.empty() ? "" : " (or another game's)");
            ++broken;
            continue;
        }
        const Bytes content = storage.read(saveContentName(n));
        const std::optional<Bytes> unpacked = unpackSaveFile(content, rules.check);
        std::printf("%-8d %04d-%02d-%02d %02d:%02d %9zu %9zu  %s | %s | %s\n", n, info->date.year, info->date.month, info->date.day,
                    info->date.hour, info->date.minute, unpacked ? unpacked->size() : size_t{0}, storage.read(savePictureName(n, rules.check)).size(),
                    info->title.c_str(), firstLine(info->pages[0].chapter).c_str(), firstLine(info->pages[0].text).c_str());
        if (!unpacked) {
            std::printf("         its content is damaged or missing\n");
            ++broken;
        }
    }
    const std::optional<Bytes> system = unpackSaveFile(storage.read(saveContentName(save_number::kSystem)), rules.check);
    std::printf("system data: %s\n", system ? (std::to_string(system->size()) + " bytes").c_str() : "none or damaged");
    std::printf("%zu saves, %d broken\n", numbers.size(), broken);
    return broken ? 1 : 0;
}

// ---- the engine without a window -------------------------------------------------------------------------------------

struct RunOptions {
    int language = -1;
    std::string saveDir;
    bool trace = false;  // a line whenever another task opens or closes, or the script goes on
    bool sounds = false;  // a line for every sound that starts and ends
    int mash = 0;        // presses Enter for a moment every so many frames
    bool ctrl = false;   // holds Ctrl once the story runs
    uint64_t passesFrom = 0, passesTo = 0;  // these frames' drawing is written out
    struct Click {
        uint64_t frame;
        float x, y;
    };
    std::vector<Click> clicks;  // each held for six frames
    // What a player who is further has: put in once the frames have run, which have to end at the title, and saved there.
    std::vector<std::pair<int32_t, int32_t>> variables;
    bool allSeen = false;
    std::string start;  // script:place, played as soon as the title is there
    double slow = 0.0;  // frames that take the engine's thread longer than this (ms) are named, and all are summed up
};

double threadMilliseconds() {
    timespec now{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return static_cast<double>(now.tv_sec) * 1000.0 + static_cast<double>(now.tv_nsec) / 1e6;
}

int cmdRun(const std::string& dir, uint64_t frames, const RunOptions& options) {
    SystemTime real;
    DisplayTime time(real);
    time.setMadeUp(true);
    time.frameBegins();
    HeadlessHost host(time);
    EngineSetup setup;
    setup.folder = std::make_shared<DirectoryGameFolder>(dir);
    if (options.saveDir.empty()) setup.saves = std::make_shared<MemorySaves>();
    else setup.saves = std::make_shared<FolderSaveStorage>(fs::path(options.saveDir));
    uint64_t done = 0;
    host.silentFilms = options.sounds;
    if (options.sounds) host.behind.onSound = [&done](const std::string& line) { std::printf("%llu: %s\n", static_cast<unsigned long long>(done), line.c_str()); };
    setup.host = &host;
    setup.time = &host.engineTime;
    luca::Engine engine(std::move(setup));
    host.sound.setData(LoaderSounds::data(*engine.loader));
    if (options.language >= 0) engine.setLanguage(static_cast<Language>(options.language));
    std::string shown, start = options.start;
    std::vector<double> spent;
    const bool saves = options.allSeen || !options.variables.empty();
    for (; done < frames + (saves ? 300 : 0) && !host.over; ++done) {
        if (saves && done == frames) {
            for (const auto& [number, value] : options.variables) engine.script().setVariable(number, value);
            for (int i = 1; options.allSeen && i <= 2000; ++i) {
                engine.systemData().seePicture(i);
                engine.systemData().hearMusic(i);
                engine.systemData().playScript(i);
            }
            if (options.allSeen) engine.scriptMachine().readFlags.setAll(true);
            engine.titleMenu().savesSystemData = true;
        }
        if (options.mash > 0) engine.input->keys.setKey(0x0d, bit(Key::Decide), done % static_cast<uint64_t>(options.mash) < 3);
        for (const RunOptions::Click& c : options.clicks) {
            if (done + 10 == c.frame) engine.input->mouse.moveTo(c.x, c.y);
            if (done == c.frame || done == c.frame + 6) engine.input->mouse.setButton(Mouse::Left, done == c.frame);
        }
        if (options.ctrl) engine.input->keys.setKey(0x11, bit(Key::Ctrl), engine.inStory());
        const Task* title = engine.findTask("task::TitleMenu");  // LITBUS_WIN32.exe has a class of its own
        if (!start.empty() && engine.hasScript() && title && title->startedWithParents() && engine.tasks->active() == title) {
            const size_t colon = start.rfind(':');
            const int number = engine.scriptMachine().scripts().numberOf(start.substr(0, colon));
            if (number < 0 || !engine.playScript(number, colon == std::string::npos ? 0 : std::stoi(start.substr(colon + 1)))) fail("the script can't be started");
            start.clear();
        }
        for (int i = 0; i < 5000 && !engine.loader->settled(); ++i) std::this_thread::sleep_for(std::chrono::microseconds(200));  // real time stands still
        host.showPasses = done >= options.passesFrom && done < options.passesTo;
        if (host.showPasses) std::printf("%llu:\n", static_cast<unsigned long long>(done));
        const double before = threadMilliseconds();
        engine.frame();
        if (options.slow > 0.0) {
            spent.push_back(threadMilliseconds() - before);
            if (spent.back() > options.slow) std::printf("%llu: %.1f ms, %s\n", static_cast<unsigned long long>(done), spent.back(), engine.whatRuns().c_str());
        }
        if (!options.trace) continue;
        if (std::string now = engine.whatRuns(); now != shown) {
            std::printf("%llu: %s\n", static_cast<unsigned long long>(done), now.c_str());
            shown = std::move(now);
        }
    }
    if (!spent.empty()) {
        std::sort(spent.begin(), spent.end());
        const auto place = [&](double part) { return spent[static_cast<size_t>(part * static_cast<double>(spent.size() - 1))]; };
        std::printf("a frame's time on its thread: half below %.2f ms, 99 %% below %.2f ms, at most %.1f ms\n", place(0.5), place(0.99), spent.back());
    }
    engine.suspend();  // what was seen is kept, as when the app goes away
    std::printf("%llu frames, %zu passes%s\n", static_cast<unsigned long long>(done), host.passes(), host.over ? ", the game ended itself" : "");
    return 0;
}

std::optional<int> run(const std::vector<std::string>& args) {
    const std::string& cmd = args[0];
    if (cmd == "luca-saves" && (args.size() == 2 || args.size() == 3)) return cmdSaves(args[1], args.size() == 3 ? args[2] : "");
    if (args.size() < 2 || !isLucaDir(args[1])) return std::nullopt;
    if (cmd == "info" && args.size() == 2) return cmdInfo(args[1]);
    if (cmd == "list" && args.size() <= 3) return cmdList(args[1], args.size() == 3 ? args[2] : "");
    if (cmd == "extract" && args.size() >= 3) {
        std::string filter;
        bool raw = false;
        for (size_t i = 3; i < args.size(); ++i) {
            if (args[i] == "--raw") raw = true;
            else if (filter.empty()) filter = args[i];
            else return std::nullopt;
        }
        return cmdExtract(args[1], args[2], filter, raw);
    }
    if (cmd == "verify" && (args.size() == 2 || (args.size() == 4 && args[2] == "--threads"))) {
        return cmdVerify(args[1], args.size() == 4 ? std::max(1u, static_cast<unsigned>(std::stoul(args[3])))
                                                  : std::max(1u, std::thread::hardware_concurrency()));
    }
    if (cmd == "scripts" && args.size() == 2) return cmdScripts(args[1]);
    if (cmd == "dis" && args.size() == 3) return cmdDis(args[1], args[2]);
    if (cmd == "playall") return nyan::cli::playAll(args);
    if (cmd == "run" && args.size() >= 3) {
        RunOptions options;
        for (size_t i = 3; i < args.size(); ++i) {
            if (args[i] == "--language" && i + 1 < args.size()) options.language = std::clamp(std::stoi(args[++i]), 0, 2);
            else if (args[i] == "--saves" && i + 1 < args.size()) options.saveDir = args[++i];
            else if (args[i] == "--trace") options.trace = true;
            else if (args[i] == "--sounds") options.sounds = true;
            else if (args[i] == "--ctrl") options.ctrl = true;
            else if (args[i] == "--all-seen") options.allSeen = true;
            else if (args[i] == "--set" && i + 1 < args.size()) {
                int number = 0, value = 1;
                if (std::sscanf(args[++i].c_str(), "%d=%d", &number, &value) < 1) return std::nullopt;
                options.variables.emplace_back(number, value);
            }
            else if (args[i] == "--click" && i + 1 < args.size()) {
                RunOptions::Click c{};
                unsigned long long frame = 0;
                if (std::sscanf(args[++i].c_str(), "%llu:%f,%f", &frame, &c.x, &c.y) != 3) return std::nullopt;
                c.frame = frame;
                options.clicks.push_back(c);
            } else if (args[i] == "--start" && i + 1 < args.size()) {
                options.start = args[++i];
            } else if (args[i] == "--slow" && i + 1 < args.size()) {
                options.slow = std::stod(args[++i]);
            } else if (args[i] == "--passes" && i + 2 < args.size()) {
                options.passesFrom = std::stoull(args[++i]);
                options.passesTo = std::stoull(args[++i]);
            } else if (args[i] == "--mash" && i + 1 < args.size()) options.mash = std::stoi(args[++i]);
            else return std::nullopt;
        }
        return cmdRun(args[1], std::stoull(args[2]), options);
    }
    return std::nullopt;
}

}  // namespace

const nyan::cli::CommandSet nyan::cli::kLucaCommands = {nyan::Engine::Luca, usage, run};
