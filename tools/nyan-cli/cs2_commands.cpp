// nyan-cli's CatSystem2 commands: archives, images, scene and FE scripts, headless play, PSB / E-mote.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "commands.hpp"
#include "nyan/audio/mixer.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/common/sjis.hpp"
#include "nyan/cs2/asset_index.hpp"
#include "nyan/cs2/cst_scene.hpp"
#include "nyan/cs2/emote.hpp"
#include "nyan/cs2/emote_player.hpp"
#include "nyan/cs2/particle.hpp"
#include "nyan/cs2/psb.hpp"
#include "nyan/cs2/hg_image.hpp"
#include "nyan/cs2/save_data.hpp"
#include "nyan/cs2/scene_player.hpp"
#include "nyan/cs2/game.hpp"
#include "nyan/cs2/window_theme.hpp"
#include "nyan/media/ffmpeg_video.hpp"
#include "nyan/media/mpeg_video.hpp"
#include "stb_image_write.h"

namespace fs = std::filesystem;
using namespace nyan;
using namespace nyan::cs2;

namespace {

void usage() {
    std::puts(
        "  nyan-cli info    <game-dir>                   Show V_CODEs and archive summary\n"
        "  nyan-cli list    <game-dir> [filter]          List assets (filter = substring)\n"
        "  nyan-cli extract <game-dir> <out-dir> [filter] [--png|--png-only] [--regex RE]\n"
        "                                                Extract assets; --png also converts HG images,\n"
        "                                                --png-only writes just the PNGs\n"
        "  nyan-cli hg      <game-dir|file> <name> <out-dir>\n"
        "                                                Decode one HG-2/HG-3 image to PNG frames\n"
        "  nyan-cli verify  <game-dir> [--threads N]     Read every asset, decode every HG image\n"
        "  nyan-cli cst     <game-dir> <scene>           Print a scene script's lines\n"
        "  nyan-cli fes     <game-dir> <script>          Print an FE script's source (UTF-8)\n"
        "  nyan-cli font    <game-dir> [font-dir...]     Show which font the game's text uses and its font list\n"
        "  nyan-cli cursor  <game-dir> [name] [out.png]  The mouse cursor the game shows (cursor.xml name)\n"
        "  nyan-cli cststats <game-dir>                  Count command usage across all scene scripts\n"
        "  nyan-cli play    <game-dir> [scene] [--frames N] [--verbose] [--lang L]\n"
        "                                                Run scenes headless, auto-clicking, first choice\n"
        "  nyan-cli playall <game-dir>                   Run every scene once (no jumps) and report problems\n"
        "  nyan-cli wintrace <game-dir> [scene...]       Play scenes through the whole game (its message window\n"
        "                                                too), clicking at each input; print what the window\n"
        "                                                shows at each message (images, texts, the name)\n"
        "  nyan-cli mixwav  <game-dir> <name.ogg> <out.wav> [seconds]\n"
        "  nyan-cli movie   <game-dir> <name.mpg> [seconds]      decode speed and sound check\n"
        "                                                Render a sound through the mixer to a WAV file");
}

std::string extensionOf(const std::string& name) {
    auto dot = name.rfind('.');
    return dot == std::string::npos ? "" : toLowerAscii(name.substr(dot + 1));
}

bool matches(const std::string& utf8Name, const std::string& filter) {
    return filter.empty() || toLowerAscii(utf8Name).find(toLowerAscii(filter)) != std::string::npos;
}

// Every asset that is actually reachable by name (i.e. not shadowed by an update archive).
std::vector<std::pair<std::string, AssetRef>> visibleAssets(const AssetIndex& index) {
    std::vector<std::pair<std::string, AssetRef>> out;
    for (const auto& archive : index.archives()) {
        for (const auto& entry : archive->entries()) {
            auto ref = index.find(entry.name);
            if (ref && ref->entry == &entry) out.emplace_back(sjisToUtf8(entry.name), *ref);
        }
    }
    return out;
}

void writePng(const fs::path& path, const RgbaImage& img) {
    fs::create_directories(path.parent_path());
    if (!stbi_write_png(path.string().c_str(), static_cast<int>(img.width), static_cast<int>(img.height), 4,
                        img.pixels.data(), static_cast<int>(img.width * 4))) {
        fail("Failed to write " + path.string());
    }
}

void writeFile(const fs::path& path, const Bytes& data) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!out) fail("Failed to write " + path.string());
}

// Writes each frame of an HG image as <stem>[_<id>].png. Returns frames written.
size_t dumpHg(const Bytes& data, const fs::path& outDir, const std::string& stem) {
    HgImage img = HgImage::parse(data);
    const auto& frames = img.frames();
    for (size_t i = 0; i < frames.size(); ++i) {
        // Frame IDs are not unique within a file, so name multi-frame output by index.
        char suffix[32];
        std::snprintf(suffix, sizeof(suffix), "_%03zu", i);
        std::string name = frames.size() == 1 ? stem : stem + suffix;
        writePng(outDir / (name + ".png"), img.decodeFull(i));
    }
    return frames.size();
}

int cmdInfo(const std::string& dir) {
    DirectoryGameFolder folder(dir);
    auto t0 = std::chrono::steady_clock::now();
    AssetIndex index = AssetIndex::load(folder);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();

    if (index.vcodes()) {
        std::printf("Executable : %s\nV_CODE     : %s\nV_CODE2    : %s\n", index.vcodes()->sourceFile.c_str(),
                    index.vcodes()->vcode.c_str(), index.vcodes()->vcode2.c_str());
    } else {
        std::puts("V_CODE2    : (not found)");
    }
    if (index.tocSeed()) {
        std::printf("TOC seed   : 0x%08X%s\n", *index.tocSeed(),
                    index.tocSeedSearched() ? " (found from the archive names: the exe's V_CODE2 is unreadable)" : "");
    }
    std::printf("\n%-16s %9s  %s\n", "Archive", "Entries", "Encrypted");
    size_t total = 0;
    for (const auto& a : index.archives()) {
        std::printf("%-16s %9zu  %s\n", a->name().c_str(), a->entries().size(), a->encrypted() ? "yes" : "no");
        total += a->entries().size();
    }
    std::printf("\n%zu archives, %zu entries, %zu unique assets, indexed in %lld ms\n", index.archives().size(),
                total, index.size(), static_cast<long long>(ms));
    return 0;
}

int cmdList(const std::string& dir, const std::string& filter) {
    DirectoryGameFolder folder(dir);
    AssetIndex index = AssetIndex::load(folder);
    for (const auto& [name, ref] : visibleAssets(index)) {
        if (!matches(name, filter)) continue;
        std::printf("%-14s %10u  %s\n", ref.archive->name().c_str(), ref.entry->length, name.c_str());
    }
    return 0;
}

int cmdExtract(const std::string& dir, const std::string& outDir, const std::string& filter, bool png,
               const std::string& regex, bool pngOnly) {
    DirectoryGameFolder folder(dir);
    AssetIndex index = AssetIndex::load(folder);
    setJpegRedFirst(index.vcodes() && index.vcodes()->jpegRedFirst);
    std::optional<std::regex> re;
    if (!regex.empty()) re.emplace(regex, std::regex::ECMAScript | std::regex::icase);
    size_t count = 0, images = 0;
    for (const auto& [name, ref] : visibleAssets(index)) {
        if (!matches(name, filter)) continue;
        if (re && !std::regex_search(name, *re)) continue;
        std::string ext0 = extensionOf(name);
        if (pngOnly && ext0 != "hg3" && ext0 != "hg2") continue;
        Bytes data = ref.archive->read(*ref.entry);
        fs::path archiveDir = fs::path(outDir) / fs::path(ref.archive->name()).stem();
        if (pngOnly) archiveDir = fs::path(outDir);
        else writeFile(archiveDir / name, data);
        std::string ext = extensionOf(name);
        if (png && (ext == "hg3" || ext == "hg2")) {
            try {
                images += dumpHg(data, archiveDir, fs::path(name).stem().string());
            } catch (const Error& e) {
                std::fprintf(stderr, "warning: %s: %s\n", name.c_str(), e.what());
            }
        }
        ++count;
    }
    std::printf("Extracted %zu assets (%zu PNG frames) to %s\n", count, images, outDir.c_str());
    return 0;
}

// Prints part of a PSB tree (E-mote model metadata etc.): `psb <game-dir> <name.psz> [path [depth]]`,
// path members separated by '/', list elements by index.
void printPsb(const cs2::PsbValue& v, int depth, int indent) {
    using T = cs2::PsbValue::Type;
    std::string pad(static_cast<size_t>(indent) * 2, ' ');
    switch (v.type) {
        case T::Null: std::printf("null"); break;
        case T::Bool: case T::Int: std::printf("%lld", static_cast<long long>(v.i)); break;
        case T::Float: std::printf("%g", v.f); break;
        case T::String: std::printf("\"%s\"", v.s.c_str()); break;
        case T::Resource: std::printf("<resource %lld>", static_cast<long long>(v.i)); break;
        case T::IntArray:
            std::printf("[");
            for (size_t i = 0; i < v.ints.size(); ++i) std::printf("%s%lld", i ? "," : "", static_cast<long long>(v.ints[i]));
            std::printf("]");
            break;
        case T::List:
            if (depth <= 0) { std::printf("[%zu items]", v.list.size()); break; }
            std::printf("[\n");
            for (size_t i = 0; i < v.list.size(); ++i) {
                std::printf("%s  %zu: ", pad.c_str(), i);
                printPsb(v.list[i], depth - 1, indent + 1);
                std::printf("\n");
            }
            std::printf("%s]", pad.c_str());
            break;
        case T::Object:
            if (depth <= 0) { std::printf("{%zu members}", v.object.size()); break; }
            std::printf("{\n");
            for (const auto& [k, c] : v.object) {
                std::printf("%s  %s: ", pad.c_str(), k.c_str());
                printPsb(c, depth - 1, indent + 1);
                std::printf("\n");
            }
            std::printf("%s}", pad.c_str());
            break;
    }
}

int cmdPsb(const std::string& dir, const std::string& name, const std::string& path, int depth) {
    DirectoryGameFolder folder(dir);
    AssetIndex index = AssetIndex::load(folder);
    Bytes file = index.read(name);
    std::ifstream lib(fs::path(dir) / "emotedriver.dll", std::ios::binary);
    Bytes dll((std::istreambuf_iterator<char>(lib)), {});
    std::optional<cs2::Psb> psb;
    for (uint32_t k : cs2::Psb::keyCandidates(dll)) {
        if (cs2::Psb::keyFits(file, k) && (psb = cs2::Psb::load(file, k))) break;
    }
    if (!psb) psb = cs2::Psb::load(file, 0);
    if (!psb) fail("not a PSB: " + name);
    const cs2::PsbValue* v = &psb->root();
    size_t start = 0;
    while (start < path.size()) {
        size_t slash = path.find('/', start);
        std::string part = path.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        start = slash == std::string::npos ? path.size() : slash + 1;
        if (part.empty()) continue;
        if (v->type == cs2::PsbValue::Type::List) {
            size_t i = std::stoul(part);
            if (i >= v->list.size()) fail("no element " + part);
            v = &v->list[i];
        } else {
            v = v->get(part);
            if (!v) fail("no member " + part);
        }
    }
    printPsb(*v, depth, 0);
    std::printf("\n");
    return 0;
}

// Renders an E-mote model's pose to a PNG with a simple software rasteriser (for checking the
// evaluation without the renderer): `emote <game-dir> <name.psz> <out.png> [var=value ...]`.
int cmdEmote(const std::string& dir, const std::string& name, const std::string& outPath,
             const std::vector<std::string>& assigns) {
    DirectoryGameFolder folder(dir);
    AssetIndex index = AssetIndex::load(folder);
    Bytes file = index.read(cs2::EmoteProfiles::modelFile(name));
    std::ifstream lib(fs::path(dir) / "emotedriver.dll", std::ios::binary);
    Bytes dll((std::istreambuf_iterator<char>(lib)), {});
    uint32_t key = 0;
    for (uint32_t k : Psb::keyCandidates(dll)) {
        if (Psb::keyFits(file, k)) {
            key = k;
            break;
        }
    }
    std::printf("key %u\n", key);
    auto model = EmoteModel::load(file, key, cs2::EmoteProfiles::modelStart(name));
    if (!model) {
        std::fprintf(stderr, "not an E-mote model\n");
        return 1;
    }
    std::map<std::string, float> vars;
    float time = 0;
    bool list = false;  // list=1: what the pose draws
    std::string traceTimeline, traceVar;
    int traceFrames = 0;
    uint32_t traceFlags = cs2::EmotePlayer::kTimelineParallel;
    int moveAt = -1;
    float moveX = 0, moveY = 0;
    for (const auto& a : assigns) {
        size_t eq = a.find('=');
        if (eq == std::string::npos) continue;
        std::string k = a.substr(0, eq), v = a.substr(eq + 1);
        if (k == "time") time = std::stof(v);
        else if (k == "list") list = v != "0";
        else if (k == "timeline") traceTimeline = v;  // trace: play this timeline...
        else if (k == "trace") traceVar = v;          // ...and print this variable each frame
        else if (k == "frames") traceFrames = std::stoi(v);
        else if (k == "flags") traceFlags = static_cast<uint32_t>(std::stoul(v));  // PlayTimeline's (2: difference)
        else if (k == "move") std::sscanf(v.c_str(), "%d:%f:%f", &moveAt, &moveX, &moveY);  // from frame n, at (x, y)
        else vars[k] = std::stof(v);
    }
    if (!traceVar.empty()) {
        cs2::EmotePlayer player(std::make_shared<const EmoteModel>(*model));
        for (const auto& [k, v] : vars) player.setVariable(k, v);
        if (!traceTimeline.empty()) player.playTimeline(traceTimeline, traceFlags);
        for (int f = 0; f < traceFrames; ++f) {
            bool moved = moveAt >= 0 && f >= moveAt;
            player.step(1, moved ? moveX : 0, moved ? moveY : 0);
            auto vals = player.values();
            std::printf("%d %.3f\n", f + 1, vals.count(traceVar) ? vals[traceVar] : 0.0f);
        }
        return 0;
    }
    EmoteModel::Pose pose;
    model->evaluate(vars, time, pose);
    if (list) {  // back to front: depth, opacity, place and layer of each image
        for (const auto& d : pose.draws) {
            const float *x = pose.x(d), *y = pose.y(d);
            const auto [x0, x1] = std::minmax_element(x, x + EmoteModel::kPoints);
            const auto [y0, y1] = std::minmax_element(y, y + EmoteModel::kPoints);
            std::printf("z %8.3f opa %.2f bm %d st %u%s %6.1f,%6.1f..%6.1f,%6.1f  %gx%g  %s\n", d.z, d.opacity, d.blend, d.stencilCount,
                        d.maskOnly ? " mask" : "", *x0, *y0, *x1, *y1, d.icon->width, d.icon->height, model->label(d.label).c_str());
        }
    }
    const int W = 900, H = 1100;
    const float OX = 450, OY = 520;
    std::vector<float> img(static_cast<size_t>(W) * H * 4, 0.0f);
    const Bytes& tex = model->rgba();
    const int TW = model->textureWidth(), TH = model->textureHeight();
    auto tri = [&](const float* P, const float* T, float alpha) {
        float x0 = std::min({P[0], P[2], P[4]}), x1 = std::max({P[0], P[2], P[4]});
        float y0 = std::min({P[1], P[3], P[5]}), y1 = std::max({P[1], P[3], P[5]});
        float den = (P[3] - P[5]) * (P[0] - P[4]) + (P[4] - P[2]) * (P[1] - P[5]);
        if (std::fabs(den) < 1e-9f) return;
        for (int y = std::max(0, static_cast<int>(y0)); y <= std::min(H - 1, static_cast<int>(y1) + 1); ++y) {
            for (int x = std::max(0, static_cast<int>(x0)); x <= std::min(W - 1, static_cast<int>(x1) + 1); ++x) {
                float px = x + 0.5f, py = y + 0.5f;
                float l1 = ((P[3] - P[5]) * (px - P[4]) + (P[4] - P[2]) * (py - P[5])) / den;
                float l2 = ((P[5] - P[1]) * (px - P[4]) + (P[0] - P[4]) * (py - P[5])) / den;
                float l3 = 1 - l1 - l2;
                if (l1 < -1e-4f || l2 < -1e-4f || l3 < -1e-4f) continue;
                int tu = std::clamp(static_cast<int>(l1 * T[0] + l2 * T[2] + l3 * T[4]), 0, TW - 1);
                int tv = std::clamp(static_cast<int>(l1 * T[1] + l2 * T[3] + l3 * T[5]), 0, TH - 1);
                const uint8_t* s = &tex[(static_cast<size_t>(tv) * TW + tu) * 4];
                float a = s[3] / 255.0f * alpha;
                float* d = &img[(static_cast<size_t>(y) * W + x) * 4];
                for (int c = 0; c < 3; ++c) d[c] = s[c] / 255.0f * a + d[c] * (1 - a);
                d[3] = a + d[3] * (1 - a);
            }
        }
    };
    for (const auto& d : pose.draws) {
        if (d.maskOnly) continue;
        const int g = EmoteModel::kGrid;
        for (int j = 0; j < g; ++j) {
            for (int i = 0; i < g; ++i) {
                int k[4] = {j * (g + 1) + i, j * (g + 1) + i + 1, (j + 1) * (g + 1) + i + 1, (j + 1) * (g + 1) + i};
                float P[8], T[8];
                for (int q = 0; q < 4; ++q) {
                    P[q * 2] = pose.x(d)[k[q]] + OX, P[q * 2 + 1] = pose.y(d)[k[q]] + OY;
                    int ii = (k[q] % (g + 1)), jj = (k[q] / (g + 1));
                    T[q * 2] = d.icon->left + d.icon->width * ii / g;
                    T[q * 2 + 1] = d.icon->top + d.icon->height * jj / g;
                }
                float P1[6] = {P[0], P[1], P[2], P[3], P[6], P[7]}, T1[6] = {T[0], T[1], T[2], T[3], T[6], T[7]};
                float P2[6] = {P[2], P[3], P[4], P[5], P[6], P[7]}, T2[6] = {T[2], T[3], T[4], T[5], T[6], T[7]};
                tri(P1, T1, d.opacity);
                tri(P2, T2, d.opacity);
            }
        }
    }
    RgbaImage out;
    out.width = W, out.height = H;
    out.pixels.resize(static_cast<size_t>(W) * H * 4);
    for (size_t i = 0; i < out.pixels.size(); i += 4) {
        float a = img[i + 3];
        for (int c = 0; c < 3; ++c) out.pixels[i + c] = static_cast<uint8_t>(std::clamp((img[i + c] + (1 - a) * 0.35f) * 255.0f, 0.0f, 255.0f));
        out.pixels[i + 3] = 255;
    }
    writePng(outPath, out);
    std::printf("%zu images\n", pose.draws.size());
    return 0;
}

int cmdHg(const std::string& source, const std::string& name, const std::string& outDir) {
    Bytes data;
    if (fs::is_directory(source)) {
        DirectoryGameFolder folder(source);
        const AssetIndex index = AssetIndex::load(folder);
        setJpegRedFirst(index.vcodes() && index.vcodes()->jpegRedFirst);
        data = index.read(name);
    } else {
        auto file = FdFile::open(source);
        if (!file) fail("Cannot open " + source);
        data = file->readAll();
    }
    HgImage img = HgImage::parse(data);
    for (size_t i = 0; i < img.frames().size(); ++i) {
        const auto& f = img.frames()[i];
        std::printf("frame %zu id=%u  %ux%u @(%d,%d) in %ux%u  depth=%u base=(%d,%d) attrs=%zu\n", i, f.id,
                    f.width, f.height, f.offsetX, f.offsetY, f.totalWidth, f.totalHeight, f.bitDepth, f.baseX,
                    f.baseY, f.attributes.size());
        for (const auto& a : f.attributes) {
            std::printf("    attr %u: (%d,%d) %ux%u color=%08X\n", a.id, a.x, a.y, a.width, a.height, a.color);
        }
    }
    size_t n = dumpHg(data, outDir, fs::path(name).stem().string());
    std::printf("Wrote %zu frame(s) to %s\n", n, outDir.c_str());
    return 0;
}

// CST text is Shift-JIS in Japanese releases; some translations store UTF-8.
std::string cstText(const std::string& s) {
    bool ascii = true;
    for (char c : s) ascii &= static_cast<unsigned char>(c) < 0x80;
    return ascii ? s : sjisToUtf8(s);
}

int cmdCst(const std::string& dir, std::string name) {
    DirectoryGameFolder folder(dir);
    AssetIndex index = AssetIndex::load(folder);
    // `archive.int:scene` reads a specific archive's copy, ignoring update overrides.
    std::string archive;
    if (auto colon = name.find(':'); colon != std::string::npos) {
        archive = name.substr(0, colon);
        name = name.substr(colon + 1);
    }
    if (extensionOf(name).empty()) name += ".cst";
    Bytes data;
    if (archive.empty()) {
        data = index.read(name);
    } else {
        for (const auto& a : index.archives()) {
            if (toLowerAscii(a->name()) != toLowerAscii(archive)) continue;
            for (const auto& e : a->entries()) {
                if (AssetIndex::normalizeName(e.name) == AssetIndex::normalizeName(name)) data = a->read(e);
            }
        }
        if (data.empty()) fail(name + " not found in " + archive);
    }
    CstScene scene = CstScene::parse(data);
    for (size_t i = 0; i < scene.lines().size(); ++i) {
        const auto& line = scene.lines()[i];
        std::printf("%5zu %-8s %s\n", i, toString(line.type), cstText(line.text).c_str());
    }
    return 0;
}

int cmdFes(const std::string& dir, std::string name) {
    DirectoryGameFolder folder(dir);
    AssetIndex index = AssetIndex::load(folder);
    if (extensionOf(name).empty()) name += ".fes";
    std::string text = decodeFes(index.read(name));
    std::fputs(sjisToUtf8(text).c_str(), stdout);
    return 0;
}

int cmdFont(const std::string& dir, std::vector<std::string> fontDirs) {
    // What a front end asks before starting the game (the library's missing-font warning).
    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<std::string> missing = Game::missingFonts(DirectoryGameFolder(dir), fontDirs);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::printf("missing:");
    for (const auto& m : missing) std::printf(" [%s]", m.c_str());
    std::printf("%s (checked in %lld ms)\n", missing.empty() ? " none" : "", static_cast<long long>(ms));
    Game game(std::make_unique<DirectoryGameFolder>(dir), nullptr);
    game.player().log = [](const std::string& m) { std::printf("%s\n", m.c_str()); };
    game.setFontDirectories(std::move(fontDirs));
    int face = 0;
    Bytes font = game.loadFont(&face);
    std::printf("%zu bytes, face %d\n", font.size(), face);
    // Bold (the config's `fontweight`): the family's bold face, or the face emboldened.
    bool fake = false;
    Bytes bold = game.loadFont(&face, "", 700, &fake);
    std::printf("bold: %zu bytes, face %d%s\n", bold.size(), face, fake ? ", emboldened" : "");
    // The config font list (fontcom): Shift-JIS faces, then every face.
    for (int32_t charset : {128, -1}) {
        std::printf("fonts (charset %d):", charset);
        for (const auto& n : game.fontList(charset)) std::printf(" [%s]", n.c_str());
        std::printf("\n");
    }
    uint64_t v = game.engineVersion();
    std::printf("engine %u.%u.%u.%u\n", unsigned(v >> 48), unsigned(v >> 32 & 0xFFFF), unsigned(v >> 16 & 0xFFFF), unsigned(v & 0xFFFF));
    return 0;
}

// The mouse cursor the engine shows (startup.xml <CURSOR>, cursor.xml), by name for type 1;
// written as a PNG when an output path is given.
int cmdCursor(const std::string& dir, const std::string& name, const std::string& out) {
    Game game(std::make_unique<DirectoryGameFolder>(dir), nullptr);
    game.player().log = [](const std::string& m) { std::printf("%s\n", m.c_str()); };
    if (!name.empty()) game.changeCursor(name);
    const CursorImage* c = game.cursor();
    if (!c) {
        std::printf("Windows' arrow\n");
        return 0;
    }
    std::printf("%dx%d, hotspot %d,%d\n", c->width, c->height, c->hotX, c->hotY);
    if (!out.empty()) {
        RgbaImage img;
        img.width = static_cast<uint32_t>(c->width), img.height = static_cast<uint32_t>(c->height);
        img.pixels.resize(c->argb.size() * 4);
        for (size_t i = 0; i < c->argb.size(); ++i) {
            const uint32_t v = c->argb[i];
            img.pixels[i * 4] = static_cast<uint8_t>(v >> 16), img.pixels[i * 4 + 1] = static_cast<uint8_t>(v >> 8);
            img.pixels[i * 4 + 2] = static_cast<uint8_t>(v), img.pixels[i * 4 + 3] = static_cast<uint8_t>(v >> 24);
        }
        writePng(out, img);
    }
    return 0;
}

int cmdCstStats(const std::string& dir) {
    DirectoryGameFolder folder(dir);
    AssetIndex index = AssetIndex::load(folder);
    std::map<std::string, size_t> commands;
    std::map<std::string, std::string> examples;
    std::map<std::string, size_t> types;
    size_t scenes = 0;
    for (const auto& [name, ref] : visibleAssets(index)) {
        if (extensionOf(name) != "cst") continue;
        CstScene scene = CstScene::parse(ref.archive->read(*ref.entry));
        ++scenes;
        for (const auto& line : scene.lines()) {
            ++types[toString(line.type)];
            if (line.type != CstLineType::Command) continue;
            std::string word = line.text.substr(0, line.text.find_first_of(" \t"));
            if (!word.empty() && (word[0] == '#' || word[0] == '@')) word = word.substr(0, 1) + "...";
            if (commands[word]++ == 0) examples[word] = cstText(line.text);
        }
    }
    std::printf("%zu scenes\n", scenes);
    for (const auto& [t, n] : types) std::printf("  %-10s %8zu\n", t.c_str(), n);
    std::vector<std::pair<size_t, std::string>> sorted;
    for (const auto& [w, n] : commands) sorted.emplace_back(n, w);
    std::sort(sorted.rbegin(), sorted.rend());
    for (const auto& [n, w] : sorted) std::printf("%8zu  %-12s e.g. %s\n", n, w.c_str(), examples[w].c_str());
    return 0;
}

void printDiagnostics(const ScenePlayer& player) {
    std::vector<std::pair<size_t, std::string>> u;
    for (const auto& [k, n] : player.unhandledCommands()) u.emplace_back(n, k);
    std::sort(u.rbegin(), u.rend());
    std::printf("\nUnhandled commands (%zu kinds):\n", u.size());
    for (const auto& [n, k] : u) std::printf("  %7zu  %s\n", n, k.c_str());
    std::printf("Missing assets: %zu\n", player.missingAssets().size());
    // NYAN_MISSING_ALL=1 lists every one (the default prints the first 40, as the reports expect).
    const char* all = std::getenv("NYAN_MISSING_ALL");
    const size_t limit = (all && *all && *all != '0') ? SIZE_MAX : 40;
    size_t shown = 0;
    for (const auto& [k, n] : player.missingAssets()) {
        if (shown++ < limit) std::printf("  %5zu  %s\n", n, sjisToUtf8(k).c_str());
    }
}

int cmdPlay(const std::string& dir, const std::string& scene, uint64_t maxFrames, bool verbose, const std::string& lang) {
    DirectoryGameFolder folder(dir);
    AssetIndex index = AssetIndex::load(folder);
    VarStore vars;
    ScenePlayer player(index, vars);
    player.setTextTiming(0, 5, true);  // text at once
    player.log = [&](const std::string& m) {
        if (verbose || m.starts_with("scene:") || m.starts_with("end of")) {
            std::printf("[%7llu] %s\n", static_cast<unsigned long long>(player.frame()), m.c_str());
        }
    };
    // `--lang <prefix>`: the scenes' translation tables (`.cstl`) in that language (en, cn, jp, ...).
    if (!lang.empty()) player.setTextLanguage(lang);
    // NYAN_PLAY_REPLAY=1: as the extras' replay (sscript boot mode -2), which `end_of_kaisou` ends.
    if (const char* r = std::getenv("NYAN_PLAY_REPLAY"); r && *r == '1') player.setReplaying(true);
    // NYAN_PLAY_VARS="<n>=<value>,...": game variables set before the scene starts (route points).
    if (const char* v = std::getenv("NYAN_PLAY_VARS")) {
        std::string all = v;
        for (size_t at = 0; at < all.size();) {
            size_t end = all.find(',', at);
            if (end == std::string::npos) end = all.size();
            const std::string kv = all.substr(at, end - at);
            if (const size_t eq = kv.find('='); eq != std::string::npos) vars.set(std::atoi(kv.c_str()), std::atoi(kv.c_str() + eq + 1));
            at = end + 1;
        }
    }
    player.start(scene);
    size_t messages = 0, choices = 0;
    // NYAN_MEDIA_TRACE=1: each sound command as the player hands it to the mixer.
    const bool mediaTrace = std::getenv("NYAN_MEDIA_TRACE") != nullptr;
    static const char* const kMediaKinds[] = {"PlayBgm", "StopBgm", "BgmVolume", "PlaySe",  "StopSe",  "SeVolume", "PlayVoice",
                                              "StopVoice", "PlayMovie", "VoiceVolume", "BgmPan", "SePan", "VoicePan",
                                              "BgmPause",  "SePause", "VoicePause"};
    // NYAN_PLAY_HOLD=<frames>: each message stays that long before the click (voices and lips).
    const uint64_t hold = std::getenv("NYAN_PLAY_HOLD") ? std::strtoull(std::getenv("NYAN_PLAY_HOLD"), nullptr, 10) : 0;
    // NYAN_PLAY_SAVELOAD="<save at>,<load at>" (message counts from 1): a save at the first message
    // (through the save file's encoding), loaded at the second; the play goes on from the save.
    size_t saveAtMessage = 0, loadAtMessage = 0;
    std::optional<Bytes> savedPoint;
    if (const char* sl = std::getenv("NYAN_PLAY_SAVELOAD")) {
        saveAtMessage = std::strtoull(sl, nullptr, 10);
        if (const char* comma = std::strchr(sl, ',')) loadAtMessage = std::strtoull(comma + 1, nullptr, 10);
    }
    uint64_t heldSince = 0;
    size_t heldLine = SIZE_MAX;
    while (player.frame() < maxFrames && player.state() != ScenePlayer::State::Ended) {
        player.tick();
        if (hold && player.state() == ScenePlayer::State::Input) {
            if (heldLine != player.lineIndex()) heldLine = player.lineIndex(), heldSince = player.frame();
            if (player.frame() < heldSince + hold) continue;
        }
        for (const auto& m : player.takeMedia()) {
            if (!mediaTrace) continue;
            std::printf("[%7llu] MEDIA %s ch %d %s%s vol %d from %d fade %u%s%s\n", static_cast<unsigned long long>(player.frame()),
                        kMediaKinds[static_cast<size_t>(m.kind)], m.channel, m.name.c_str(), m.loop ? " loop" : "", m.volume,
                        m.fromVolume, m.fadeFrames,
                        m.spareVoices ? (" spares " + std::to_string(m.spareVoices)).c_str() : "",
                        m.delayFrames ? (" delay " + std::to_string(m.delayFrames)).c_str() : "");
        }
        switch (player.state()) {
        case ScenePlayer::State::Input:
            ++messages;
            if (messages == saveAtMessage) {
                if (auto r = player.capture()) {
                    SaveFile f;
                    f.resume = *r;
                    savedPoint = encodeSave(f, player.frame());
                    std::printf("[%7llu] saved at %s:%zu\n", static_cast<unsigned long long>(player.frame()), player.sceneName().c_str(),
                                player.lineIndex());
                }
            } else if (messages == loadAtMessage && savedPoint) {
                player.load(decodeSave(*savedPoint, player.frame()).resume, 0, 0);
                savedPoint.reset();
                std::printf("[%7llu] loaded: %s:%zu\n", static_cast<unsigned long long>(player.frame()), player.sceneName().c_str(),
                            player.lineIndex());
                for (const auto& m : player.takeMedia()) {
                    if (!mediaTrace) continue;
                    std::printf("[%7llu] MEDIA %s ch %d %s%s vol %d fade %u%s\n", static_cast<unsigned long long>(player.frame()),
                                kMediaKinds[static_cast<size_t>(m.kind)], m.channel, m.name.c_str(), m.loop ? " loop" : "", m.volume,
                                m.fadeFrames, m.delayFrames ? (" delay " + std::to_string(m.delayFrames)).c_str() : "");
                }
                break;
            }
            if (verbose) {
                const auto& w = player.stage().window;
                std::printf("    %s:%zu  %s%s%s\n", player.sceneName().c_str(), player.lineIndex(), w.name.empty() ? "" : w.name.c_str(),
                            w.name.empty() ? "" : ": ", w.text.plain().c_str());
            }
            player.advance();
            break;
        case ScenePlayer::State::WaitKey:
            player.advance();  // `wait key`: clicked through like a message
            break;
        case ScenePlayer::State::Choice:
            ++choices;
            std::printf("[%7llu] choice:", static_cast<unsigned long long>(player.frame()));
            for (const auto& c : player.stage().choices) std::printf(" [%s -> %s]", c.prompt.c_str(), c.target.c_str());
            std::printf("\n");
            player.choose(0);
            break;
        case ScenePlayer::State::Movie:
            player.movieFinished();
            break;
        default:
            break;
        }
    }
    double minutes = player.frame() / 3600.0;
    std::printf("\nStopped in state '%s' at %s:%zu after %llu frames (%.1f min of game time), %zu messages, %zu choices\n",
                toString(player.state()), player.sceneName().c_str(), player.lineIndex(),
                static_cast<unsigned long long>(player.frame()), minutes, messages, choices);
    // The parts seen (`end_of_kaisou <n>` sets #(900 + n); Cyanotype's base is 700).
    std::string seen;
    for (int32_t v = 700; v < 1000; ++v) {
        if ((v < 750 || v >= 900) && v < 950 && vars.get(v) != 0) seen += " #" + std::to_string(v) + "=" + std::to_string(vars.get(v));
    }
    if (!seen.empty()) std::printf("Variables 700-749 / 900-949 set:%s\n", seen.c_str());
    printDiagnostics(player);
    return 0;
}

// NYAN_CS2_MOTION=1 (playall): how smooth motion's pictures between frames (Moment, moves()) sit between the story's
// real frames. Each object's place, opacity, size and turn half way to the next frame, and just before it, against
// where the next frame has it. Every change of a frame is counted once under "<object>.<what>-<why>": smooth (on its
// way there), off (between, but not towards the real next frame), or why the frame is held: cut (new lines of the
// scene ran: another stage), wrap (a loop starts again), quake, disp, flicker (turned by over 30 degrees a frame),
// step (a change of a single frame), rounding (one unit: the frames' whole numbers) or held; "ahead" is a picture
// between that moves where the next frame does not. Transitions are counted as "transition.<kind>". The evenness is
// the two halves of a smooth step, their difference over their sum. NYAN_CS2_MOTION_LOG=<part of a kind> prints each.
// E-mote poses (ScenePlayer::foreseeEmotes) are counted apart, by PoseCount, and the particles
// (ScenePlayer::foreseeParticles) by ParticleCount.
struct MotionCount {
    using Values = std::array<float, 8>;  // x, y, opacity, scale x, y, turn, tilt x, y
    struct Seen {
        Values now{}, half{}, end{};
        const char* why = "held";
    };
    std::map<std::string, Seen> was;  // by "plane 3", "cg 1", ...
    uint64_t wasFrame = 0, wasId = 0;
    std::string wasScene;
    bool wasMoves = false;
    uint64_t frames = 0, changing = 0, covered = 0, drawn = 0, idle = 0, steps = 0;
    double uneven = 0, unevenMost = 0;
    std::map<std::string, uint64_t> why, sceneMoves;

    template <class Object>
    static Values values(const Object& o, const Tween& sx, const Tween& sy, bool turns, Moment at) {
        const MotionState m = evaluate(o.motions, at);
        Values v{(m.hasPos ? m.x : o.x.at(at)) + m.dx, (m.hasPos ? m.y : o.y.at(at)) + m.dy, m.alpha(o.alpha, at), 1, 1, 0, 0, 0};
        if (turns) {
            v[3] = (m.setScaleX >= 0 ? m.setScaleX : sx.at(at) / 100.0f + m.addScaleX) * m.scaleX;
            v[4] = (m.setScaleY >= 0 ? m.setScaleY : sy.at(at) / 100.0f + m.addScaleY) * m.scaleY;
            v[5] = m.rotation, v[6] = m.rotX, v[7] = m.rotY;
        }
        return v;
    }
    template <class Object>
    static const char* reason(const Object& o, uint64_t frame) {
        const char* out = "held";
        auto step = [&](const Tween& t) { return t.from != t.to && t.frames <= 1 && (t.start == frame || t.start == frame + 1); };
        if (step(o.x) || step(o.y) || step(o.alpha)) out = "step";
        for (const Motion& m : o.motions) {
            if (!m.active(frame) && !m.active(frame + 1)) continue;
            if (m.kind == Motion::Kind::Disp) out = "disp";
            else if (m.kind == Motion::Kind::Path && m.a[0] == 0) out = "quake";
            else if (m.kind == Motion::Kind::Rotate) out = "flicker";
            else if (m.period <= 1 && m.kind != Motion::Kind::ScaleSaw) out = "step";
        }
        return out;
    }
    template <class Object>
    static bool wraps(const Object& o, uint64_t frame) {
        return std::any_of(o.motions.begin(), o.motions.end(), [&](const Motion& m) {
            if (!m.loop || frame + 1 <= m.start) return false;
            const uint64_t t = frame + 1 - m.start;
            if (m.kind == Motion::Kind::ScaleSaw) {
                return t % static_cast<uint64_t>(std::max(1.0f, m.a[4])) == 0 || t % static_cast<uint64_t>(std::max(1.0f, m.a[5])) == 0;
            }
            if (m.kind == Motion::Kind::Rotate) {
                return std::any_of(m.a, m.a + 3, [&](float p) { return p != 0 && std::fmod(static_cast<float>(t), std::fabs(p)) < 1; });
            }
            if (m.kind == Motion::Kind::Path) return !m.keys.empty() && t % static_cast<uint64_t>(std::max(1.0f, m.keys.back()[0])) == 0;
            return t % m.period == 0;
        });
    }

    static std::map<std::string, Seen> look(const Stage& stage, uint64_t frame) {
        std::map<std::string, Seen> out;
        static const char* kLayers[] = {"bg", "cg", "eg", "fg", "fw", "bank"};
        auto add = [&](const std::string& name, const auto& o, const Tween& sx, const Tween& sy, bool turns) {
            Seen s;
            s.now = values(o, sx, sy, turns, {frame});
            s.half = values(o, sx, sy, turns, {frame, 0.5f});
            s.end = values(o, sx, sy, turns, {frame, 0.999f});
            s.why = reason(o, frame);
            if (std::string_view(s.why) != "quake" && std::string_view(s.why) != "disp" && wraps(o, frame)) s.why = "wrap";
            out[name] = s;
        };
        const Tween whole = Tween::constant(100);
        for (const auto& [n, p] : stage.planes) {
            if (n == kCameraPlane) add("camera", p, whole, whole, true);
            else if (p.visible) add("plane " + std::to_string(n), p, whole, whole, true);
        }
        for (size_t l = 0; l < stage.layers.size(); ++l) {
            for (const auto& [i, img] : stage.layers[l]) {
                if (img.visible) add(kLayers[l] + (" " + std::to_string(i)), img, img.scaleX, img.scaleY, l == static_cast<size_t>(Layer::Mpl));
            }
        }
        for (const auto& [i, p] : stage.particles) {
            if (!p.effect) continue;
            Seen s;
            s.now[2] = p.alpha.at({frame}), s.half[2] = p.alpha.at({frame, 0.5f}), s.end[2] = p.alpha.at({frame, 0.999f});
            out["particles " + std::to_string(i)] = s;
        }
        return out;
    }

    // After each tick (and each click's lines).
    void frame(const ScenePlayer& player) {
        const Stage& stage = player.stage();
        const uint64_t now = player.frame();
        auto seen = look(stage, now);
        if (wasScene == player.sceneName() && now == wasFrame + 1) compare(seen, stage, player);
        wasScene = player.sceneName();
        was = std::move(seen);
        wasFrame = now, wasId = stage.transition.id;
        wasMoves = moves(stage, now);
        transition.clear();
        auto name = [&](const Transition& tr, const char* plane) {
            static const char* kKinds[] = {"cut", "fade", "wipe", "mosaic", "pageflip", "break", "fademosaic", "cellflip"};
            const bool steps = tr.kind == Transition::Kind::FadeMosaic || tr.kind == Transition::Kind::Mosaic;
            transition = std::string(kKinds[static_cast<size_t>(tr.kind)]) + plane + (tr.frames > 1 && !steps ? "-smooth" : "-held");
        };
        for (const auto& f : stage.planeFades) {
            if (f.active(now)) name(f, ".plane");
        }
        if (stage.transition.active(now)) name(stage.transition, "");
    }
    std::string transition;

    void compare(const std::map<std::string, Seen>& next, const Stage& stage, const ScenePlayer& player) {
        ++frames;
        std::set<std::string> kinds;
        const bool cut = stage.transition.id != wasId;
        if (!transition.empty()) kinds.insert("transition." + transition);
        static const char* const kWhat[] = {"move", "move", "fade", "scale", "scale", "turn", "turn", "turn"};
        static constexpr float kUnit[] = {1.01f, 1.01f, 1.01f, 0.0101f, 0.0101f, 0.01f, 0.01f, 0.01f};
        bool anyBetween = !transition.empty() && transition.ends_with("smooth");
        for (const auto& [name, a] : was) {
            const auto it = next.find(name);
            const std::string kind = name.substr(0, name.find(' '));
            for (size_t i = 0; i < a.now.size(); ++i) {
                anyBetween = anyBetween || a.half[i] != a.now[i];
                if (it == next.end()) continue;  // gone or hidden: a cut
                const float real = it->second.now[i] - a.now[i], half = a.half[i] - a.now[i], end = a.end[i] - a.now[i];
                if (real == 0 && half == 0) continue;
                const float off = std::fabs(end - real);
                std::string w;
                if (half != 0 && off <= std::max(kUnit[i], 0.1f * std::fabs(real))) {
                    // (A step the whole numbers of the frames show unevenly is no measure of one.)
                    w = "smooth";
                    if (std::fabs(real) > 4 * kUnit[i]) {
                        const double u = std::fabs(real - 2 * half) / std::fabs(real);
                        ++steps, uneven += u, unevenMost = std::max(unevenMost, u);
                    }
                } else if (cut) w = "cut";
                else if (std::string_view(a.why) == "wrap") w = "wrap";
                else if (half != 0) w = real == 0 ? "ahead" : "off";
                else if (std::fabs(real) <= kUnit[i]) w = "rounding";
                else w = a.why;
                const std::string key = kind + "." + kWhat[i] + "-" + w;
                kinds.insert(key);
                static const char* log = std::getenv("NYAN_CS2_MOTION_LOG");
                if (log && key.find(log) != std::string::npos)
                    std::printf("motion %s %s at %llu: %g by %g, half %g, end %g\n", player.sceneName().c_str(), (name + " " + key).c_str(),
                                static_cast<unsigned long long>(wasFrame), static_cast<double>(a.now[i]), static_cast<double>(real),
                                static_cast<double>(half), static_cast<double>(end));
            }
        }
        bool any = false, all = true;
        for (const std::string& k : kinds) {
            ++why[k];
            if (k.ends_with("-cut") || k.ends_with("-rounding") || k.ends_with("-ahead")) continue;
            any = true, all = all && k.ends_with("-smooth");
        }
        if (any) ++changing, covered += all;
        if (wasMoves) ++drawn, ++sceneMoves[player.sceneName()];
        // Something the count sees between the frames that moves() does not: such frames would be shown whole.
        if (anyBetween && !wasMoves) ++idle;
    }

    void print() const {
        const auto n = [](uint64_t v) { return static_cast<unsigned long long>(v); };
        std::printf("== motion: %llu frames, %llu with motion: %llu all of it smooth, %llu not; pictures between drawn for %llu, missed for %llu\n",
                    n(frames), n(changing), n(covered), n(changing - covered), n(drawn), n(idle));
        std::printf("==   %llu steps: their halves %.2f %% apart on average, %.0f %% at most\n", n(steps),
                    steps ? 100 * uneven / static_cast<double>(steps) : 0, 100 * unevenMost);
        for (const auto& [k, v] : why) std::printf("==   %-32s %llu\n", k.c_str(), n(v));
        std::vector<std::pair<uint64_t, std::string>> most;
        for (const auto& [k, v] : sceneMoves) most.push_back({v, k});
        std::sort(most.rbegin(), most.rend());
        for (size_t i = 0; i < most.size() && i < 8; ++i) std::printf("==   most motion: %s %llu\n", most[i].second.c_str(), n(most[i].first));
    }
};

// The poses' half of it: each shown character's variables as foreseen for the next frame against what that frame
// has: exact, or not (cut: lines of the scene ran, or a click). Then of the frames whose pose changes, which
// variables are held and why, and for every fourth the poses at 1/4, 1/2 and 3/4 of the way, in the game's pixels:
// how far their points are from the straight line at that part of it and how far they step back, and whether an
// image shows that neither frame has.
struct PoseCount {
    struct Was {
        std::weak_ptr<EmotePlayer> player;
        EmoteAhead way;
        float scale = 1;
    };
    std::map<const EmotePlayer*, Was> was;
    std::string wasScene;
    uint64_t wasFrame = 0, wasId = 0;
    size_t wasLine = 0;
    uint64_t frames = 0, exact = 0, cut = 0, missed = 0, fresh = 0, fading = 0, changing = 0, moving = 0;
    uint64_t looked = 0, unlike = 0, third = 0, points = 0, bent = 0, back = 0;
    double off = 0, offMost = 0, backMost = 0;
    std::map<std::string, uint64_t> held, wrong;
    EmoteModel::Pose from, to, between[3];

    static const char* reason(EmoteAhead::Hold h) {
        static const char* kNames[] = {"none", "set", "swaps", "place"};
        return kNames[static_cast<size_t>(h)];
    }

    // After each tick, before any click.
    void frame(ScenePlayer& player) {
        const uint64_t now = player.frame();
        const bool on = wasScene == player.sceneName() && now == wasFrame + 1;
        const bool lines = player.stage().transition.id != wasId || player.lineIndex() != wasLine;
        player.foreseeEmotes();
        std::map<const EmotePlayer*, Was> seen;
        for (const auto& [i, img] : player.stage().layer(Layer::Mpl)) {
            const EmotePlayer* p = img.emotePlayer.get();
            if (!p || !img.visible || seen.count(p)) continue;
            ++frames;
            fading += img.emoteFading(now);
            if (const auto w = was.find(p); on && w != was.end() && w->second.player.lock() == img.emotePlayer) {
                compare(w->second, *p, lines, player.sceneName(), now);
            } else {
                ++fresh;
            }
            const EmoteAhead* way = p->ahead(now);
            if (!way) continue;  // a crossfade, or never stepped
            const MotionState ms = evaluate(img.motions, now);
            seen[p] = {img.emotePlayer, *way,
                       img.emoteScale * (ms.setScaleX >= 0 ? ms.setScaleX : img.scaleX.at({now}) / 100.0f + ms.addScaleX) * ms.scaleX};
        }
        was = std::move(seen);
        wasScene = player.sceneName(), wasFrame = now, wasId = player.stage().transition.id, wasLine = player.lineIndex();
    }

    void compare(const Was& w, const EmotePlayer& p, bool lines, const std::string& scene, uint64_t now) {
        const EmoteModel& m = p.model();
        std::vector<float> real;
        m.inputs(p.values(), real);
        static const char* log = std::getenv("NYAN_CS2_MOTION_LOG");
        const bool print = log && std::string_view("pose").find(log) != std::string_view::npos;
        if (real == w.way.next) {
            ++exact;
        } else {
            ++(lines ? cut : missed);
            for (size_t k = 0; k < real.size() && !lines; ++k) {
                if (real[k] == w.way.next[k]) continue;
                ++wrong[m.inputNames()[k]];
                if (print) std::printf("pose %s at %llu: %s %g -> %g, foreseen %g\n", scene.c_str(), static_cast<unsigned long long>(now),
                                       m.inputNames()[k].c_str(), static_cast<double>(w.way.from[k]), static_cast<double>(real[k]), static_cast<double>(w.way.next[k]));
            }
        }
        if (w.way.from == w.way.next) return;
        ++changing, moving += w.way.moves;
        std::set<std::string> why;
        for (size_t k = 0; k < w.way.from.size(); ++k) {
            if (w.way.from[k] != w.way.next[k] && w.way.hold[k] != EmoteAhead::Hold::None) why.insert(reason(w.way.hold[k]));
        }
        for (const auto& r : why) ++held[r];
        if (!w.way.moves || now % 4 != 0) return;
        ++looked;
        // (Held ones stay: the straight way is to where the rest goes.)
        std::vector<float> at;
        m.evaluate(w.way.from, 0, from);
        w.way.at(1, at);
        m.evaluate(at, 0, to);
        EmoteModel::Pose& next = between[0];  // (the next frame's own pose, for its images)
        std::set<std::pair<int, const void*>> shown;
        for (const auto& d : from.draws) shown.insert({d.label, d.icon});
        for (const auto& d : to.draws) shown.insert({d.label, d.icon});
        m.evaluate(w.way.next, 0, next);
        for (const auto& d : next.draws) shown.insert({d.label, d.icon});
        bool same = alike(from, to), strange = false;
        for (int e = 0; e < 3; ++e) {
            w.way.at(static_cast<float>(e + 1) / 4, at);
            m.evaluate(at, 0, between[e]);
            for (const auto& d : between[e].draws) strange = strange || !shown.count({d.label, d.icon});
            same = same && alike(from, between[e]);
        }
        third += strange;
        if (strange && print) std::printf("pose %s at %llu: an image of neither frame\n", scene.c_str(), static_cast<unsigned long long>(now));
        if (!same) {
            ++unlike;
            return;
        }
        double most = 0, step = 0;
        for (size_t v = 0; v < from.draws.size() * EmoteModel::kStride; ++v) {
            if (v % EmoteModel::kStride >= static_cast<size_t>(EmoteModel::kPoints)) continue;
            const double dx = to.xs[v] - from.xs[v], dy = to.ys[v] - from.ys[v], len = std::hypot(dx, dy);
            double last = 0;
            for (int e = 0; e < 4; ++e) {
                const auto& b = e < 3 ? between[e] : to;
                const double mx = b.xs[v] - from.xs[v], my = b.ys[v] - from.ys[v], g = (e + 1) / 4.0;
                most = std::max(most, std::hypot(mx - g * dx, my - g * dy) * std::fabs(static_cast<double>(w.scale)));
                if (len < 1e-3) continue;
                const double t = (mx * dx + my * dy) / len * std::fabs(static_cast<double>(w.scale));
                step = std::max(step, last - t);
                last = t;
            }
        }
        ++points, off += most, offMost = std::max(offMost, most), backMost = std::max(backMost, step);
        bent += most > 0.5, back += step > 0.25;
        if (print && most > 4) std::printf("pose %s at %llu: %.1f pixels off the straight line\n", scene.c_str(), static_cast<unsigned long long>(now), most);
    }

    // The same images in the same order, so that the points can be laid side by side.
    static bool alike(const EmoteModel::Pose& a, const EmoteModel::Pose& b) {
        return std::equal(a.draws.begin(), a.draws.end(), b.draws.begin(), b.draws.end(),
                          [](const auto& x, const auto& y) { return x.icon == y.icon && x.label == y.label && x.blend == y.blend && x.slot == y.slot; });
    }

    void print() const {
        const auto n = [](uint64_t v) { return static_cast<unsigned long long>(v); };
        if (frames == 0) return;
        std::printf("== poses: %llu character frames: %llu as foreseen, %llu cut by lines or clicks, %llu missed, %llu new or after a crossfade (%llu fade)\n",
                    n(frames), n(exact), n(cut), n(missed), n(fresh), n(fading));
        for (const auto& [k, v] : wrong) std::printf("==   missed %-25s %llu\n", k.c_str(), n(v));
        std::printf("==   %llu change on the way to the next, %llu of them drawn between\n", n(changing), n(moving));
        for (const auto& [k, v] : held) std::printf("==   with variables held, %-10s %llu\n", k.c_str(), n(v));
        std::printf("==   %llu looked at: %llu with an image of neither frame, %llu with other images on the way\n", n(looked), n(third), n(unlike));
        std::printf("==   off the straight line: %.3f pixels on average, %.1f at most, over 0.5 in %llu; back: %.2f at most, over 0.25 in %llu\n",
                    points ? off / static_cast<double>(points) : 0, offMost, n(bent), backMost, n(back));
    }
};

// The particles' part of it, by effect (a script's name with a star): each shown layer's records as foreseen for
// the next frame against what that frame has: exact, or not (cut: lines of the scene ran, or a click). Of the
// layers' frames, those with a picture between; of the quads that are seen on the screen, those that go somewhere or
// change, those held at a jump, and those that go further than a fifth of the screen in a frame.
struct ParticleCount {
    struct Was {
        std::weak_ptr<ParticleEffect> effect;
        std::vector<ParticleRecord> next;
    };
    struct Of {
        uint64_t frames = 0, exact = 0, cut = 0, missed = 0, moving = 0, quads = 0, moved = 0, jumped = 0, far = 0;
        std::map<std::string, uint64_t> scenes;
    };
    std::map<const ParticleEffect*, Was> was;
    std::map<std::string, Of> of;
    std::string wasScene;
    uint64_t wasFrame = 0, wasId = 0;
    size_t wasLine = 0;

    static bool like(const ParticleRecord& a, const ParticleRecord& b) {
        const auto look = [](const ParticleRecord& r) {
            std::array<float, 32> v{};
            std::array<uint32_t, 5> c{static_cast<uint32_t>(r.draw)};
            for (size_t k = 0; k < 4; ++k) {
                const auto& p = r.v[k];
                const float at[5] = {p.x, p.y, p.z, p.u, p.v};
                std::copy(at, at + 5, v.begin() + static_cast<std::ptrdiff_t>(5 * k));
                c[1 + k] = static_cast<uint32_t>(p.alpha) << 24 | static_cast<uint32_t>(p.r) << 16 | static_cast<uint32_t>(p.g) << 8 | p.b;
            }
            for (size_t k = 0; k < 3; ++k) v[20 + k] = r.pivot[k], v[23 + k] = r.pos[k], v[26 + k] = r.rot[k], v[29 + k] = r.scale[k];
            return std::pair(v, c);
        };
        const auto x = look(a), y = look(b);
        return std::memcmp(x.first.data(), y.first.data(), sizeof x.first) == 0 && x.second == y.second;
    }

    // After each tick, before any click.
    void frame(ScenePlayer& player, float w, float h) {
        const uint64_t now = player.frame();
        const bool on = wasScene == player.sceneName() && now == wasFrame + 1;
        const bool lines = player.stage().transition.id != wasId || player.lineIndex() != wasLine;
        player.foreseeParticles();
        std::map<const ParticleEffect*, Was> seen;
        for (const auto& [i, p] : player.stage().particles) {
            const ParticleEffect* e = p.effect.get();
            if (!e || p.alpha.value(now) <= 0) continue;
            Of& o = of[p.plugin + (p.script ? "*" : "")];
            ++o.frames;
            if (const auto s = was.find(e); on && s != was.end() && s->second.effect.lock() == p.effect) {
                const auto& next = s->second.next;
                if (std::equal(next.begin(), next.end(), e->records().begin(), e->records().end(), like)) ++o.exact;
                else ++(lines ? o.cut : o.missed);
            }
            const ParticleAhead* way = e->ahead(now);
            if (!way) continue;
            seen[e] = {p.effect, way->next->records()};
            o.moving += way->moves;
            const auto from = projectParticles(*e, w, h, 256), to = projectParticles(*e, w, h, 256, way, 1.0f);
            uint64_t moved = 0;
            for (size_t q = 0; q < from.size(); ++q) {
                const auto &a = from[q], &b = to[q];
                float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, step = 0;
                for (size_t k = 0; k < 4; ++k) {
                    x0 = std::min(x0, a.c[k][0]), x1 = std::max(x1, a.c[k][0]), y0 = std::min(y0, a.c[k][1]), y1 = std::max(y1, a.c[k][1]);
                    step = std::max(step, std::hypot(b.c[k][0] - a.c[k][0], b.c[k][1] - a.c[k][1]));
                }
                if (x1 <= 0 || y1 <= 0 || x0 >= w || y0 >= h || (a.alpha[0] | a.alpha[1] | a.alpha[2] | a.alpha[3]) == 0) continue;
                ++o.quads;
                moved += step > 0.01f || !std::equal(a.alpha, a.alpha + 4, b.alpha) || !std::equal(a.rgb, a.rgb + 4, b.rgb);
                o.far += step > w / 5;
            }
            for (size_t r = 0; r < e->records().size(); ++r) {
                const auto &a = e->records()[r], &b = way->next->records()[r];
                o.jumped += a.cut != b.cut && a.draw != 0 && b.draw != 0 && a.v[0].alpha != 0 && b.v[0].alpha != 0;
            }
            o.moved += moved;
            if (moved) o.scenes[player.sceneName()] += moved;
        }
        was = std::move(seen);
        wasScene = player.sceneName(), wasFrame = now, wasId = player.stage().transition.id, wasLine = player.lineIndex();
    }

    void print() const {
        const auto n = [](uint64_t v) { return static_cast<unsigned long long>(v); };
        for (const auto& [name, o] : of) {
            std::printf("== particles %-15s %llu layer frames: %llu as foreseen, %llu cut, %llu missed, %llu drawn between; of %llu quads %llu move, %llu far; %llu jumps\n",
                        name.c_str(), n(o.frames), n(o.exact), n(o.cut), n(o.missed), n(o.moving), n(o.quads), n(o.moved), n(o.far), n(o.jumped));
            std::vector<std::pair<uint64_t, std::string>> most;
            for (const auto& [k, v] : o.scenes) most.push_back({v, k});
            std::sort(most.rbegin(), most.rend());
            for (size_t i = 0; i < most.size() && i < 3; ++i) std::printf("==   most of them: %s %llu\n", most[i].second.c_str(), n(most[i].first));
        }
    }
};

int cmdPlayAll(const std::string& dir) {
    // Through the game, so scenes see its configuration (vram.xml layout, language).
    Game game(std::make_unique<DirectoryGameFolder>(dir), nullptr);
    const AssetIndex& index = game.assets();
    ScenePlayer& player = game.player();
    player.setTextTiming(0, 5, true);  // text at once
    size_t scenes = 0, stuck = 0;
    std::vector<std::string> errors;
    const bool atTrace = std::getenv("NYAN_AT_TRACE") != nullptr;  // the `@` trace (ScenePlayer::traceAt)
    const bool playTrace = std::getenv("NYAN_PLAYALL_TRACE") != nullptr;
    const bool unhandledTrace = std::getenv("NYAN_PLAYALL_UNHANDLED") != nullptr;
    const bool countMotion = std::getenv("NYAN_CS2_MOTION") != nullptr;
    MotionCount motion;
    PoseCount poses;
    ParticleCount particles;
    player.log = [&](const std::string& m) {
        if (playTrace) std::printf("[%7llu] %s\n", static_cast<unsigned long long>(player.frame()), m.c_str());
        if (atTrace && m.starts_with("at ")) std::printf("%s\n", m.c_str());
        // NYAN_PLAYALL_UNHANDLED=1: where each kind of unhandled line was first met.
        if (unhandledTrace && m.starts_with("unhandled: ")) std::printf("%s: %s\n", player.sceneName().c_str(), m.c_str());
        if (m.starts_with("bad ") || m.starts_with("too many") || m.starts_with("missing asset: 1.ogg") || m.starts_with("missing asset: 0.ogg") ||
            (std::getenv("NYAN_PLAYALL_MISSING") && m.starts_with("missing asset"))) errors.push_back(player.sceneName() + ": " + m);
    };
    for (const auto& [name, ref] : visibleAssets(index)) {
        if (extensionOf(name) != "cst") continue;
        std::string scene = name.substr(0, name.size() - 4);
        // NYAN_PLAYALL_ONLY=<scene>: that scene alone (with NYAN_PLAYALL_TRACE=1, its log and clicks).
        if (const char* only = std::getenv("NYAN_PLAYALL_ONLY"); only && scene != only) continue;
        ++scenes;
        try {
            player.start(scene);
            uint64_t limit = player.frame() + 3600 * 60;  // an hour of game time
            uint64_t overlaySince = UINT64_MAX;
            int sweep = 0;
            size_t stayAt = SIZE_MAX;
            uint64_t stayFrom = 0;
            while (player.state() != ScenePlayer::State::Ended && player.sceneName() == scene &&
                   player.frame() < limit) {
                player.tick();
                if (countMotion) {
                    const auto [w, h] = game.screenSize();
                    poses.frame(player), particles.frame(player, static_cast<float>(w), static_cast<float>(h)), motion.frame(player);
                }
                player.takeMedia();
                if (player.state() == ScenePlayer::State::Input || player.state() == ScenePlayer::State::WaitKey) {
                    // NYAN_CS2_MOTION_STAY=<frames>: that long at each input, as someone who reads (the poses go on).
                    static const uint64_t stay = std::getenv("NYAN_CS2_MOTION_STAY") ? std::strtoull(std::getenv("NYAN_CS2_MOTION_STAY"), nullptr, 10) : 0;
                    if (countMotion && stay > 0) {
                        if (stayAt != player.lineIndex()) stayAt = player.lineIndex(), stayFrom = player.frame();
                        if (player.frame() < stayFrom + stay) continue;
                        stayAt = SIZE_MAX;
                    }
                    player.advance();
                }
                if (player.state() == ScenePlayer::State::Movie) player.movieFinished();
                if (player.state() == ScenePlayer::State::Choice) break;
                // Dialogs (name entry) are accepted as they stand. Other screens the scene runs (`fes`,
                // `fesjs`) that are still up after 300 frames wait for the player (Happiness 2's
                // notices, REBELLIONS' yes / no prompts): every 30 frames a click goes to the next
                // point of a 10 x 6 grid over the screen (60 clicks, whether or not one is taken). A screen still up after
                // that pass gets the other inputs a mouse gives (round after round): a right click
                // (most screens' way back); then the pointer over each point of a 64-pixel grid
                // over the whole screen 15 frames before a click there (a mouse is always over what
                // it clicks, so the FOCUS handlers have run: an Amakano+ outing pick remembers the
                // hovered button; thin buttons and the bottom strip lie between the first grid's
                // points); then a press at each point of the first grid dragged 90 pixels down for
                // 45 frames before its release (Amakano+'s fortune drum is shaken by dragging).
                auto* o = player.overlay();
                if (o && o->dialog()) {
                    o->answerDialog(true, o->dialog()->value);
                } else if (o && player.state() == ScenePlayer::State::Fes) {
                    if (overlaySince == UINT64_MAX) overlaySince = player.frame(), sweep = 0;
                    const uint64_t f = player.frame();
                    auto trace = [&](const char* what, float x, float y, bool took) {
                        if (playTrace) std::printf("[%7llu] %s %g,%g%s\n", static_cast<unsigned long long>(f), what, x, y, took ? " taken" : "");
                    };
                    auto gridPoint = [](int i, float& x, float& y) {
                        x = 64.0f + static_cast<float>(i % 10) * 128.0f, y = 60.0f + static_cast<float>((i / 10) % 6) * 120.0f;
                    };
                    if (f >= overlaySince + 300 && sweep < 60) {
                        if (f % 30 == 0) {
                            float cx, cy;
                            gridPoint(sweep, cx, cy);
                            trace("click", cx, cy, o->click(cx, cy));
                            ++sweep;
                        }
                    } else if (f >= overlaySince + 300) {
                        const auto [sw, sh] = game.screenSize();
                        const int cols = std::max(1, sw / 64), rows = std::max(1, sh / 64);
                        const int fine = cols * rows;
                        const int round = 1 + fine + 2 * 60;  // 30-frame slots
                        const int slot = (sweep - 60) % round;
                        const uint64_t phase = f % 30;
                        if (slot == 0) {
                            if (phase == 15) trace("right click", 64.0f, 60.0f, o->click(64.0f, 60.0f, true));
                        } else if (slot <= fine) {
                            const float cx = 32.0f + static_cast<float>((slot - 1) % cols) * 64.0f;
                            const float cy = 32.0f + static_cast<float>((slot - 1) / cols) * 64.0f;
                            if (phase == 0) o->pointerMove(cx, cy);
                            if (phase == 15) trace("hover click", cx, cy, o->click(cx, cy));
                        } else {
                            const int k = slot - fine - 1;  // two slots a drag
                            float cx, cy;
                            gridPoint(k / 2, cx, cy);
                            if (k % 2 == 0 && phase == 0) {
                                o->pointerMove(cx, cy);
                                trace("drag", cx, cy, o->mouseDown(cx, cy));
                            } else if ((k % 2 == 0 && phase > 0) || (k % 2 == 1 && phase < 15)) {
                                o->pointerMove(cx, cy + 90.0f);
                            } else if (k % 2 == 1 && phase == 15) {
                                o->mouseUp(cx, cy + 90.0f);
                            }
                        }
                        if (phase == 29) ++sweep;
                    }
                } else {
                    overlaySince = UINT64_MAX;
                }
            }
            if (player.frame() >= limit) {
                ++stuck;
                errors.push_back(scene + ": did not finish");
            }
        } catch (const std::exception& e) {
            errors.push_back(scene + ": " + e.what());
        }
    }
    std::printf("Ran %zu scenes, %zu stuck, %zu errors\n", scenes, stuck, errors.size());
    for (size_t i = 0; i < errors.size() && (i < 60 || std::getenv("NYAN_PLAYALL_MISSING")); ++i) std::printf("  %s\n", errors[i].c_str());
    printDiagnostics(player);
    if (countMotion) motion.print(), poses.print(), particles.print();
    return 0;
}

int cmdWinTrace(const std::string& dir, const std::vector<std::string>& only) {
    // Through Game::tick, as the front end runs the story (the window script hears everything the
    // scene sends it), with a click 30 frames into each wait for input and the first option at each
    // choice; each scene in a game of its own, so nothing one leaves (a `frameoff`) reaches the next.
    // One line a message: "<scene>:<input> spk=<the name line, - for none> name=<the name drawn> |
    // <image#frame> | T:<text>...".
    // NYAN_CONF="key=value,...": settings a direct start lacks (Himawari's flow sets wndcolor 50<<24
    // on first start; without it the panel and the name plate have no opacity).
    std::vector<std::pair<std::string, int32_t>> conf;
    if (const char* c = std::getenv("NYAN_CONF")) {
        std::string all = c;
        for (size_t at = 0; at < all.size();) {
            size_t end = all.find(',', at);
            if (end == std::string::npos) end = all.size();
            const std::string kv = all.substr(at, end - at);
            if (const size_t eq = kv.find('='); eq != std::string::npos) conf.emplace_back(kv.substr(0, eq), std::atoi(kv.c_str() + eq + 1));
            at = end + 1;
        }
    }
    // NYAN_WINTRACE_LOAD="<save at>,<load at>" (scene:input keys): a quick save at the first message,
    // a quick load at the second; the line after it is the window as the load leaves it.
    std::string saveAt, loadAt;
    if (const char* l = std::getenv("NYAN_WINTRACE_LOAD")) {
        const std::string v = l;
        if (const size_t comma = v.find(','); comma != std::string::npos) saveAt = v.substr(0, comma), loadAt = v.substr(comma + 1);
    }
    const bool traceStyle = std::getenv("NYAN_WINTRACE_STYLE") != nullptr;
    std::vector<std::string> scenes = only;
    if (scenes.empty()) {
        Game game(std::make_unique<DirectoryGameFolder>(dir), nullptr);
        for (const auto& [name, ref] : visibleAssets(game.assets())) {
            if (extensionOf(name) == "cst") scenes.push_back(name.substr(0, name.size() - 4));
        }
    }
    for (const auto& scene : scenes) {
        try {
            Game game(std::make_unique<DirectoryGameFolder>(dir), nullptr);
            for (const auto& [k, v] : conf) game.config_store()[k] = v;
            ScenePlayer& player = game.player();
            player.setTextTiming(0, 5, true);  // text at once
            game.playScene(scene);
            const uint64_t limit = player.frame() + 60 * 60 * 60;
            std::string lastKey;
            uint64_t waitFrom = 0, overlaySince = UINT64_MAX;
            int sweep = 0;
            bool saved = false, loaded = false;
            while (player.state() != ScenePlayer::State::Ended && player.sceneName() == scene && player.frame() < limit) {
                game.tick();
                player.takeMedia();
                const auto st = player.state();
                if (st == ScenePlayer::State::Input && player.inputReady()) {
                    const std::string key = player.messageKey();
                    if (key != lastKey) lastKey = key, waitFrom = player.frame();
                    if (player.frame() >= waitFrom + 30) {
                        // The scene's own speaker for the message (its name line), then what the window shows.
                        std::string speaker = player.stage().window.speaker;
                        for (char& ch : speaker) if (ch == ' ' || ch == '|') ch = '_';
                        std::printf("%s spk=%s %s\n", key.c_str(), speaker.empty() ? "-" : speaker.c_str(),
                                    game.windowScript().traceSignature(player.frame()).c_str());
                        // NYAN_WINTRACE_STYLE=1: the window style and novel flag of each message and the
                        // window script that draws it, on stderr ("none": no window), whether the window is
                        // up, and the style's layout ("full"; "notext": its text box is of no size, the text
                        // unseen; "none": the theme has no such style).
                        if (traceStyle) {
                            const auto& w = player.stage().window;
                            const std::string& script = game.windowScript().scriptStyle();
                            const WindowLayout* L = game.windowTheme().find(w.style);
                            const char* layout = !L ? "none" : L->text.w > 0 && L->text.h > 0 ? "full" : "notext";
                            std::fprintf(stderr, "%s style=%s novel=%d script=%s shown=%d layout=%s\n", key.c_str(),
                                         w.style.empty() ? "-" : w.style.c_str(), w.novel ? 1 : 0, script.empty() ? "none" : script.c_str(),
                                         w.visible ? 1 : 0, layout);
                        }
                        if (!saved && key == saveAt) saved = game.quickSave();
                        if (saved && !loaded && key == loadAt) {
                            loaded = game.quickLoad();
                            std::printf("(quick load)\n");
                            lastKey.clear();
                            continue;
                        }
                        if (loaded && key == loadAt) continue;  // the fade is still out: the load lands
                        player.advance();
                    }
                } else if (st == ScenePlayer::State::WaitKey) {
                    player.advance();
                } else if (st == ScenePlayer::State::Movie) {
                    player.movieFinished();
                } else if (st == ScenePlayer::State::Choice) {
                    player.choose(0);
                }
                auto* o = player.overlay();
                if (o && o->dialog()) {
                    o->answerDialog(true, o->dialog()->value);
                } else if (o && player.state() == ScenePlayer::State::Fes) {
                    if (overlaySince == UINT64_MAX) overlaySince = player.frame(), sweep = 0;
                    if (player.frame() >= overlaySince + 300 && player.frame() % 30 == 0) {
                        o->click(64.0f + static_cast<float>(sweep % 10) * 128.0f, 60.0f + static_cast<float>((sweep / 10) % 6) * 120.0f);
                        ++sweep;
                    }
                } else {
                    overlaySince = UINT64_MAX;
                }
            }
        } catch (const std::exception& e) {
            std::printf("%s: error %s\n", scene.c_str(), e.what());
        }
    }
    return 0;
}

int cmdMixWav(const std::string& dir, const std::string& name, const std::string& out, double seconds) {
    DirectoryGameFolder folder(dir);
    AssetIndex index = AssetIndex::load(folder);
    audio::Mixer mixer(48000);
    mixer.play(audio::Mixer::Bus::Bgm, 0, index.read(name), true, 500);
    size_t frames = static_cast<size_t>(seconds * 48000);
    std::vector<float> buf(frames * 2);
    for (size_t pos = 0; pos < frames; pos += 480) mixer.render(buf.data() + pos * 2, std::min<size_t>(480, frames - pos));
    double sum = 0;
    float peak = 0;
    std::vector<int16_t> pcm(buf.size());
    for (size_t i = 0; i < buf.size(); ++i) {
        sum += buf[i] * buf[i];
        peak = std::max(peak, std::abs(buf[i]));
        pcm[i] = static_cast<int16_t>(buf[i] * 32767);
    }
    std::ofstream f(out, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    uint32_t dataBytes = static_cast<uint32_t>(pcm.size() * 2);
    f.write("RIFF", 4); u32(36 + dataBytes); f.write("WAVEfmt ", 8); u32(16); u16(1); u16(2); u32(48000);
    u32(48000 * 4); u16(4); u16(16); f.write("data", 4); u32(dataBytes);
    f.write(reinterpret_cast<const char*>(pcm.data()), dataBytes);
    std::printf("%.1fs rendered, RMS %.3f, peak %.3f -> %s\n", seconds, std::sqrt(sum / buf.size()), peak, out.c_str());
    return 0;
}

// Decodes a movie the way the game does (picture by time, sound through the mixer) and reports
// how fast: frames, decode time per frame, and the sound's level.
template <class Video>
int measureMovie(Video& video, double seconds) {
    std::printf("%dx%d %.2f fps, audio %d Hz\n", video.width(), video.height(), video.frameRate(), video.sampleRate());
    audio::Mixer mixer(48000);
    if (video.hasAudio()) mixer.playStream(audio::Mixer::Bus::Movie, 0, video.sampleRate(), video.audioSource(false));
    int pictures = 0;
    double worst = 0, total = 0;
    std::vector<float> buf(800 * 2);
    double sum = 0;
    size_t samples = 0;
    int frame = 0;
    uint64_t hash = 14695981039346656037ull;  // FNV-1a of every picture shown, in order
    for (; frame < static_cast<int>(seconds * 60) && !video.ended(); ++frame) {
        auto t0 = std::chrono::steady_clock::now();
        if (video.seek(frame / 60.0)) {
            ++pictures;
            for (size_t i = 0; i < video.rgba().size(); i += 61) hash = (hash ^ video.rgba()[i]) * 1099511628211ull;
        }
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        worst = std::max(worst, ms), total += ms;
        mixer.render(buf.data(), 800);
        for (float v : buf) sum += v * v;
        samples += buf.size();
    }
    std::printf("%d game frames, %d pictures, decode avg %.2f ms worst %.2f ms, sound RMS %.3f%s, pictures hash %016llx\n", frame,
                pictures, total / std::max(1, frame), worst, std::sqrt(sum / std::max<size_t>(1, samples)),
                video.ended() ? ", ended" : "", static_cast<unsigned long long>(hash));
    return 0;
}

// MPEG-1 through pl_mpeg, anything else (Nekopara's WMV) through FFmpeg, read from the archive.
int cmdMovie(const std::string& dir, const std::string& name, double seconds) {
    DirectoryGameFolder folder(dir);
    AssetIndex index = AssetIndex::load(folder);
    auto ref = index.find(name);
    if (!ref) {
        std::fprintf(stderr, "%s: not found\n", name.c_str());
        return 1;
    }
    if (name.ends_with(".mpg")) {
        auto video = media::MpegVideo::open(ref->archive->openEntry(*ref->entry));
        if (!video) {
            std::fprintf(stderr, "%s: not an MPEG-1 stream\n", name.c_str());
            return 1;
        }
        return measureMovie(*video, seconds);
    }
    auto video = media::FfmpegVideo::open(ref->archive->openEntry(*ref->entry));
    if (!video) {
        std::fprintf(stderr, "%s: FFmpeg cannot decode it%s\n", name.c_str(),
                     media::FfmpegVideo::available() ? "" : " (built without FFmpeg)");
        return 1;
    }
    return measureMovie(*video, seconds);
}

int cmdTheme(const std::string& dir) {
    Game game(std::make_unique<DirectoryGameFolder>(dir), nullptr);
    std::printf("screen %dx%d\n", game.config().width, game.config().height);
    for (const auto& [name, L] : game.windowTheme().styles) {
        std::printf("%-14s img=%s bg#%d origin=(%d,%d) text=(%d,%d %dx%d) name=(%d,%d %dx%d) face=(%d,%d) clip=(%d,%d %dx%d) "
                    "sizes=%d/%d/%d/%d/%d name=%d%s%s%s\n",
                    name.c_str(), L.image.c_str(), L.backgroundFrames.empty() ? -1 : L.backgroundFrames.back(), L.originX, L.originY, L.text.x, L.text.y, L.text.w,
                    L.text.h, L.name.x, L.name.y, L.name.w, L.name.h, L.faceX, L.faceY, L.faceClip.x, L.faceClip.y,
                    L.faceClip.w, L.faceClip.h, L.fontSizes[0], L.fontSizes[1], L.fontSizes[2], L.fontSizes[3],
                    L.fontSizes[4], L.nameSize, L.novel ? " novel(NVSTRING)" : "", L.nameHidden ? " name-unseen" : "",
                    L.script.empty() ? " no-script(no window)" : "");
        // The window script started with the theme images in $str900.. and no MES_POS (the engine sends
        // one, Game::placeWindowLayouts): where it puts its planes by itself.
        if (L.script.empty()) continue;
        for (int i = 0; i < 3; ++i) game.vars().setStr(900 + i, L.imageNames[i]);
        auto fes = FesInstance::load(game.assets(), game.vars(), L.script, 0, &game.config_store(), nullptr);
        if (!fes) continue;
        uint64_t f = 0;
        while (!fes->startedUp() && f < 600) fes->tick(++f);
        std::printf("    script %s (started %s): window plane %s", L.script.c_str(), fes->startedUp() ? "yes" : "no", L.windowPlane.c_str());
        for (const auto& n : fes->objectNames()) {
            int32_t x = 0, y = 0;
            std::string parent, type;
            if (!fes->objectPosition(n, f, x, y, &parent, &type) || type != "PLANE" || !parent.empty()) continue;
            std::printf("  %s=(%d,%d)", n.c_str(), x, y);
        }
        std::printf("\n");
    }
    return 0;
}

// Magic numbers for formats we can sanity-check after decryption.
const char* expectedMagic(const std::string& ext) {
    if (ext == "ogg") return "OggS";
    if (ext == "cst") return "CatScene";
    if (ext == "hg3") return "HG-3";
    if (ext == "hg2") return "HG-2";
    if (ext == "fes") return "FES";
    if (ext == "anm") return "ANM";
    return nullptr;
}

int cmdVerify(const std::string& dir, unsigned threads) {
    DirectoryGameFolder folder(dir);
    auto t0 = std::chrono::steady_clock::now();
    AssetIndex index = AssetIndex::load(folder);
    auto assets = visibleAssets(index);
    std::printf("Verifying %zu assets in %zu archives with %u threads...\n", assets.size(), index.archives().size(),
                threads);

    struct ExtStats {
        size_t count = 0, bytes = 0, badMagic = 0;
    };
    std::map<std::string, ExtStats> stats;
    std::map<std::string, size_t> hgEncodings;
    std::vector<std::string> failures;
    std::atomic<size_t> next{0}, hgFrames{0}, hgFailures{0}, done{0};
    std::mutex mu;

    auto worker = [&] {
        std::map<std::string, ExtStats> local;
        std::map<std::string, size_t> localEnc;
        for (size_t i; (i = next.fetch_add(1)) < assets.size();) {
            const auto& [name, ref] = assets[i];
            std::string ext = extensionOf(name);
            auto& s = local[ext];
            ++s.count;
            s.bytes += ref.entry->length;
            try {
                Bytes data = ref.archive->read(*ref.entry);
                if (const char* magic = expectedMagic(ext)) {
                    size_t len = std::strlen(magic);
                    if (data.size() < len || std::memcmp(data.data(), magic, len) != 0) {
                        ++s.badMagic;
                        std::lock_guard lock(mu);
                        failures.push_back(name + ": bad signature for ." + ext);
                    }
                }
                if (ext == "hg3" || ext == "hg2") {
                    HgImage img = HgImage::parse(std::move(data));
                    for (size_t f = 0; f < img.frames().size(); ++f) {
                        const auto& frame = img.frames()[f];
                        static const char* names[] = {"standard", "jpeg", "jpeg+alpha", "webp", "unsupported"};
                        ++localEnc[names[static_cast<int>(frame.encoding)]];
                        RgbaImage px = img.decode(f);
                        if (px.pixels.size() != static_cast<size_t>(frame.width) * frame.height * 4) {
                            fail("decoded size mismatch");
                        }
                        ++hgFrames;
                    }
                }
            } catch (const Error& e) {
                ++hgFailures;
                std::lock_guard lock(mu);
                failures.push_back(name + " (" + ref.archive->name() + "): " + e.what());
            }
            size_t d = ++done;
            if (d % 5000 == 0) {
                std::lock_guard lock(mu);
                std::printf("  %zu / %zu\n", d, assets.size());
                std::fflush(stdout);
            }
        }
        std::lock_guard lock(mu);
        for (auto& [k, v] : local) {
            stats[k].count += v.count;
            stats[k].bytes += v.bytes;
            stats[k].badMagic += v.badMagic;
        }
        for (auto& [k, v] : localEnc) hgEncodings[k] += v;
    };

    std::vector<std::thread> pool;
    for (unsigned t = 0; t < threads; ++t) pool.emplace_back(worker);
    for (auto& t : pool) t.join();
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    std::printf("\n%-8s %8s %12s %9s\n", "Ext", "Count", "MiB", "BadMagic");
    for (const auto& [ext, s] : stats) {
        std::printf("%-8s %8zu %12.1f %9zu\n", ext.c_str(), s.count, s.bytes / 1048576.0, s.badMagic);
    }
    std::printf("\nHG frames decoded: %zu", hgFrames.load());
    for (const auto& [enc, n] : hgEncodings) std::printf("  [%s: %zu]", enc.c_str(), n);
    std::printf("\nFailures: %zu   Time: %.1fs\n", failures.size(), secs);
    std::sort(failures.begin(), failures.end());
    for (size_t i = 0; i < failures.size() && i < 50; ++i) std::printf("  FAIL %s\n", failures[i].c_str());
    if (failures.size() > 50) std::printf("  ... and %zu more\n", failures.size() - 50);
    return failures.empty() ? 0 : 1;
}

std::optional<int> run(const std::vector<std::string>& args) {
    const std::string& cmd = args[0];
    // Headless runs repeat: the scripts' random picks start from the generator's own default seed,
    // not the clock's.
    fixRandomSeed(4357);
    if (cmd == "info" && args.size() == 2) return cmdInfo(args[1]);
    if (cmd == "list" && (args.size() == 2 || args.size() == 3)) {
        return cmdList(args[1], args.size() == 3 ? args[2] : "");
    }
    if (cmd == "extract" && args.size() >= 3) {
        bool png = false, pngOnly = false;
        std::string filter, regex;
        for (size_t i = 3; i < args.size(); ++i) {
            if (args[i] == "--png") png = true;
            else if (args[i] == "--png-only") png = pngOnly = true;
            else if (args[i] == "--regex" && i + 1 < args.size()) regex = args[++i];
            else filter = args[i];
        }
        return cmdExtract(args[1], args[2], filter, png, regex, pngOnly);
    }
    if (cmd == "cst" && args.size() == 3) return cmdCst(args[1], args[2]);
    if (cmd == "cststats" && args.size() == 2) return cmdCstStats(args[1]);
    if (cmd == "fes" && args.size() == 3) return cmdFes(args[1], args[2]);
    if (cmd == "font" && args.size() >= 2) return cmdFont(args[1], {args.begin() + 2, args.end()});
    if (cmd == "cursor" && args.size() >= 2 && args.size() <= 4)
        return cmdCursor(args[1], args.size() >= 3 ? args[2] : "", args.size() >= 4 ? args[3] : "");
    if (cmd == "play" && args.size() >= 2) {
        std::string scene = "start";
        uint64_t frames = 60ull * 60 * 60 * 100;
        bool verbose = false;
        std::string lang;
        for (size_t i = 2; i < args.size(); ++i) {
            if (args[i] == "--frames" && i + 1 < args.size()) frames = std::stoull(args[++i]);
            else if (args[i] == "--verbose") verbose = true;
            else if (args[i] == "--lang" && i + 1 < args.size()) lang = args[++i];
            else scene = args[i];
        }
        return cmdPlay(args[1], scene, frames, verbose, lang);
    }
    if (cmd == "movie" && args.size() >= 3) return cmdMovie(args[1], args[2], args.size() > 3 ? std::stod(args[3]) : 10);
    if (cmd == "mixwav" && args.size() >= 4) return cmdMixWav(args[1], args[2], args[3], args.size() > 4 ? std::stod(args[4]) : 10);
    if (cmd == "theme" && args.size() == 2) return cmdTheme(args[1]);
    if (cmd == "playall" && args.size() == 2) return cmdPlayAll(args[1]);
    if (cmd == "wintrace" && args.size() >= 2) return cmdWinTrace(args[1], {args.begin() + 2, args.end()});
    if (cmd == "hg" && args.size() == 4) return cmdHg(args[1], args[2], args[3]);
    if (cmd == "psb" && args.size() >= 3) {
        return cmdPsb(args[1], args[2], args.size() > 3 ? args[3] : "", args.size() > 4 ? std::stoi(args[4]) : 2);
    }
    if (cmd == "emote" && args.size() >= 4) return cmdEmote(args[1], args[2], args[3], {args.begin() + 4, args.end()});
    if (cmd == "verify" && args.size() >= 2) {
        unsigned threads = std::max(1u, std::thread::hardware_concurrency());
        if (args.size() == 4 && args[2] == "--threads") threads = static_cast<unsigned>(std::stoul(args[3]));
        return cmdVerify(args[1], threads);
    }
    return std::nullopt;
}

}  // namespace

const nyan::cli::CommandSet nyan::cli::kCatSystem2Commands = {nyan::Engine::CatSystem2, usage, run};
