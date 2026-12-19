#include "nyan/ig/natives.hpp"

namespace nyan::ig {

NativeEntry patchStatus(Volume volume, std::string_view kind, std::string_view module, uint32_t site, std::string_view what) {
    if (volume == Volume::Hiver) return fanPatchStatus(kind, module, site, what);
    return localiserPatchStatus(volume, kind, module, site, what);
}

}  // namespace nyan::ig
