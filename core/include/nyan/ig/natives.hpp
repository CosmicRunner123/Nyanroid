#pragma once
// Nyanroid's status for the engine's entry points other than the opcodes, as the opcode and native catalogue
// (nyan-cli natives) shows them, with the same values as Game::opcodeStatus: Himorogi.dll's exports, the layer methods
// Script.dll calls by name, and the English releases' patches (the localiser's code caves and data in Printemps, Ete
// and Automne; Hiver's fan patch). An entry not listed is "Missing".

#include <cstdint>
#include <string_view>

#include "nyan/ig/game_files.hpp"

namespace nyan::ig {

struct NativeEntry {
    const char* status = "Missing";  // "Done (EXE)", "Partial", "Fitted", "Guess", "Not called", "Missing"
    const char* where = "";          // the Nyanroid function(s) that do it, or why nothing has to
};

// A Himorogi.dll export by name (natives_himorogi.cpp).
NativeEntry himorogiExportStatus(std::string_view name);
// A layer method Script.dll calls by its UTF-16 name through layer + 0x60 (natives_methods.cpp).
NativeEntry layerMethodStatus(std::string_view method);
// One row of the English releases' patches, as nyan-cli lists them: kind ("section", "cave", "data", "site",
// "memory", "hook", "call"), the module, the site's address (0 for the gdi32 hooks) and the row's "what" text.
// Printemps, Ete and Automne: natives_localiser.cpp; Hiver: natives_fanpatch.cpp.
NativeEntry patchStatus(Volume volume, std::string_view kind, std::string_view module, uint32_t site, std::string_view what);
NativeEntry localiserPatchStatus(Volume volume, std::string_view kind, std::string_view module, uint32_t site,
                                 std::string_view what);
NativeEntry fanPatchStatus(std::string_view kind, std::string_view module, uint32_t site, std::string_view what);

}  // namespace nyan::ig
