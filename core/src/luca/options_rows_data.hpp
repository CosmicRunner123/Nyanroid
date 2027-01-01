#pragma once

// The rows of the two exes whose code can't be read: options_rows_data.cpp. Those of the newer exes: options_rows_data_newer.cpp.

#include <vector>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/options_rows.hpp"

namespace nyan::luca {

std::vector<OptionsTabRows> summerPocketsTabs();
std::vector<OptionsTabRows> loopersTabs();

std::vector<OptionsTabRows> harmoniaTabs();
std::vector<OptionsTabRows> snowGlobeTabs();
std::vector<OptionsTabRows> kousaiTabs();

}  // namespace nyan::luca
