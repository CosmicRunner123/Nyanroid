#pragma once

#include <optional>
#include <string>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"

namespace nyan::cs2 {

// Minimal reader for named resources inside a Windows PE (32- or 64-bit) image.
// Looks up resource TYPE/NAME (both string-named, case-sensitive ASCII) and returns
// the data of the first language entry. Returns nullopt if absent; throws if malformed. Of the
// file only the headers, the resource tables on the way and the data are read.
std::optional<Bytes> findPeResource(const PagedBytes& image, const std::string& type, const std::string& name);

// FileVersion of a Windows executable (from VS_FIXEDFILEINFO in its .rsrc section), packed as
// major.minor.build.revision in 16-bit fields; 0 if it has none.
uint64_t peFileVersion(const RandomAccessFile& file);

}  // namespace nyan::cs2
