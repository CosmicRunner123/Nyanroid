#pragma once

#include "nyan/luca/context.hpp"

namespace nyan::luca {

// SavedState's functions where SlotFormat::earlyForm (context_save_early.cpp).
void writeEarlyState(const StateWorld& world, Context& context, SaveWriter& out, SavedState::Tasks tasks);
void writeEarlyTasks(const StateWorld& world, SaveWriter& out);
void readEarlyState(const StateWorld& world, Context& into, SaveReader& in, SavedState::Read mode);

}  // namespace nyan::luca
