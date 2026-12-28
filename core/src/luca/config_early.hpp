#pragma once

#include "nyan/luca/config_file.hpp"

namespace nyan::luca {

// What config_file.cpp does where OptionsRules::earlyForm is set: LITBUS_WIN32.exe's settings.
Bytes writeEarlyOptions(const Options& options);
void readEarlyOptions(ByteSpan bytes, const OptionsRules& rules, Options& options);
Bytes writeEarlyConfigFile(const Options& options, const std::vector<ConfigRecord>& tasks);
bool readEarlyConfigFile(ByteSpan file, const OptionsRules& rules, Options& options, std::vector<ConfigRecord>* tasks);

// config2.dat: 0x42d790 and 0x42d940, which only a PC's build of the engine goes to.
Bytes writeEarlyConfig2File(const Options& options);
void readEarlyConfig2File(ByteSpan file, Options& options);

}  // namespace nyan::luca
