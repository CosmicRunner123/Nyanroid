#include "nyan/ig/fonts_wanted.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

#include "nyan/ig/game.hpp"
#include "nyan/ig/state_text.hpp"

namespace nyan::ig {

namespace {

// A GameFolder that reads through another one it does not own (GameFiles takes ownership of its folder).
class BorrowedFolder final : public GameFolder {
public:
    explicit BorrowedFolder(const GameFolder& folder) : folder_(folder) {}
    std::vector<std::string> list() const override { return folder_.list(); }
    std::vector<std::string> listDir(const std::string& sub) const override { return folder_.listDir(sub); }
    std::unique_ptr<RandomAccessFile> open(const std::string& name) const override { return folder_.open(name); }
    std::string displayName() const override { return folder_.displayName(); }

private:
    const GameFolder& folder_;
};

std::optional<Bytes> readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    Bytes data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) return std::nullopt;
    return data;
}

}  // namespace

std::vector<WantedFont> wantedFonts(Game& game, bool seenOnly) {
    std::vector<WantedFont> wanted;
    auto want = [&](std::string face, uint8_t charset) {
        if (!face.empty() && face[0] == '@') face.erase(0, 1);  // a vertical face is its horizontal one
        if (face.empty()) return;
        for (const auto& w : wanted) {
            if (w.face == face) return;
        }
        if (game.fonts().find(face, charset)) return;
        wanted.push_back({face, charset});
    };
    const FontPatches& patches = game.fontPatches();
    if (patches.spoof) {
        want(patches.spoofFace, patches.spoofCharset);
    } else {
        for (int k = 0; k <= static_cast<int>(LogFont::SaveSlot); ++k) {
            if (seenOnly && game.volume() == Volume::Printemps && static_cast<LogFont>(k) == LogFont::RubyV) continue;
            const FontRequest r = logFont(game, static_cast<LogFont>(k));
            want(r.face, r.charset);
        }
    }
    return wanted;
}

std::vector<WantedFont> unmatchedFonts(std::vector<WantedFont> wanted, const std::vector<std::string>& directories) {
    for (const auto& dir : directories) {
        if (wanted.empty()) break;
        std::error_code ec;
        std::vector<std::filesystem::path> files;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            std::string ext = entry.path().extension().string();
            for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (ext == ".ttf" || ext == ".ttc" || ext == ".otf") files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        for (const auto& path : files) {
            if (wanted.empty()) break;
            std::optional<Bytes> data = readFile(path);
            if (!data) continue;
            FontLibrary probe;
            try {
                probe.add(std::move(*data));
            } catch (const std::exception&) {
                continue;
            }
            std::erase_if(wanted, [&](const WantedFont& w) { return probe.find(w.face, w.charset) != nullptr; });
        }
    }
    return wanted;
}

std::vector<std::string> missingFonts(const GameFolder& folder, const std::vector<std::string>& directories) {
    Game game(std::make_shared<GameFiles>(std::make_unique<BorrowedFolder>(folder)));
    std::vector<std::string> out;
    for (const auto& w : unmatchedFonts(wantedFonts(game, true), directories)) out.push_back(w.face);
    return out;
}

}  // namespace nyan::ig
