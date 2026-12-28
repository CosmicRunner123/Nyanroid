#pragma once

// Inside the batting practice's players only: one class for each of the ten of the team and for the visitors and the cats
// (CPTYAA to CPTYNA of LITBUS_WIN32.exe).

#include "nyan/luca/litbus_practice_field.hpp"

namespace nyan::luca::practice {

std::unique_ptr<Player> makePlayer(Field& field, int number);

// practice_players1.cpp ... 4.cpp
std::unique_ptr<Player> makeFirst(Field& field, int number);    // 0 to 3
std::unique_ptr<Player> makeSecond(Field& field, int number);   // 4 to 6
std::unique_ptr<Player> makeThird(Field& field, int number);    // 7 to 9
std::unique_ptr<Player> makeOthers(Field& field, int number);   // 10 to 21

}  // namespace nyan::luca::practice
