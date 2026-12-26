#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "nyan/common/file_source.hpp"
#include "nyan/cs2/kif_archive.hpp"
#include "nyan/cs2/vcodes.hpp"

namespace nyan::cs2 {

struct AssetRef {
    const KifArchive* archive;
    const KifEntry* entry;
};

// All KIF archives of one CatSystem2 game, merged into a single case-insensitive
// name lookup. Archives named updateNN.int are patches: they are applied last,
// in ascending order, and override same-named entries in the base archives. Files in the
// folders startup.xml names per file type (image/, scene/, ...) override both.
class AssetIndex {
public:
    static AssetIndex load(const GameFolder& folder);

    const std::optional<VCodes>& vcodes() const { return vcodes_; }
    // The seed the encrypted archives' names were unobfuscated with, and whether it was found from
    // the names (the exe's V_CODE2 did not fit them: see kif_seed_search.hpp).
    std::optional<uint32_t> tocSeed() const { return tocSeed_; }
    bool tocSeedSearched() const { return tocSeedSearched_; }
    // Whether loading the archives will search for their names' seed first (seconds): the exe's
    // V_CODE2 does not fit them and no seed found before is cached.
    static bool needsSeedSearch(const GameFolder& folder);
    const std::vector<std::unique_ptr<KifArchive>>& archives() const { return archives_; }
    size_t size() const { return lookup_.size(); }

    // Names may hold `%NAME%` placeholders (see setPlaceholder); they are expanded first.
    std::optional<AssetRef> find(std::string_view name) const;
    // Reads an asset by name; throws nyan::Error if missing.
    Bytes read(std::string_view name) const;

    // Engine placeholders in asset names, e.g. %LANG% -> "en" (startup.xml <language>).
    void setPlaceholder(const std::string& name, const std::string& value) { placeholders_[name] = value; }
    // `name` with its known `%NAME%` placeholders replaced (case-insensitive).
    std::string expand(std::string_view name) const;

    // The E-mote model key, if the game has E-mote (its driver keeps the key as a decimal string:
    // the candidates are tried on the first model). 0 if none fits.
    uint32_t emoteKey(ByteSpan model) const;
    // The keys still in question: the one found, or every candidate before a model was tried.
    std::vector<uint32_t> emoteKeys() const { return emoteKey_ ? std::vector<uint32_t>{*emoteKey_} : emoteKeys_; }

    // Lower-cases ASCII letters in a Shift-JIS string without touching trail bytes.
    static std::string normalizeName(std::string_view sjis);
    // Whether a name ends in `ext` (lower case, with its dot) in either case. A Shift-JIS trail byte
    // is never a dot, so the end can be looked at alone.
    static bool hasExtension(std::string_view name, std::string_view ext);

private:
    void addLooseFolders(const GameFolder& folder);
    std::optional<VCodes> vcodes_;
    std::optional<uint32_t> tocSeed_;
    bool tocSeedSearched_ = false;
    std::vector<std::unique_ptr<KifArchive>> archives_;
    std::unordered_map<std::string, AssetRef> lookup_;
    std::unordered_map<std::string, std::string> placeholders_;  // upper-case name -> value
    std::vector<uint32_t> emoteKeys_;
    mutable std::optional<uint32_t> emoteKey_;
};

}  // namespace nyan::cs2
