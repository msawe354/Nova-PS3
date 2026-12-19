#pragma once
#include "hle/HLEModule.hpp"

namespace nova {
void game_data_check(Ppu& p);
void create_game_data(Ppu& p);
bool permit_game_data(Ppu& p);
void reset_game_data_request(Ppu& p);
}
