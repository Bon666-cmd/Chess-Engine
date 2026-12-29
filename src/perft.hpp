#pragma once

#include <cstdint>
#include <iostream>

#include "position.hpp"

namespace chess {

// Số node lá ở độ sâu depth. pos không đổi khi hàm trả về.
std::uint64_t perft(Position& pos, int depth);

// Như perft, đồng thời in số node của từng nước gốc. Trả về tổng.
std::uint64_t divide(Position& pos, int depth, std::ostream& os = std::cout);

}  // namespace chess
