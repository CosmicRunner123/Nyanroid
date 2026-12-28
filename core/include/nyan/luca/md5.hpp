#pragma once

#include <array>
#include <cstdint>

#include "nyan/common/bytes.hpp"

namespace nyan::luca {

// MD5 (RFC 1321): the check value of the saves of the engine's oldest version. LITBUS_WIN32.exe 0x4f1cf0 has Windows
// calculate it (CryptoAPI, CALG_MD5 0x8003).
std::array<uint8_t, 16> md5(ByteSpan data);

}  // namespace nyan::luca
