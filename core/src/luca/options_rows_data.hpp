#pragma once

// The rows of the two exes whose code can't be read: options_rows_data.cpp.

#include <vector>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/options_rows.hpp"

namespace nyan::luca {

std::vector<OptionsTabRows> summerPocketsTabs();
std::vector<OptionsTabRows> loopersTabs();

}  // namespace nyan::luca
