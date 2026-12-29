#pragma once

#include "position.hpp"
#include "types.hpp"

namespace chess {

// Giá trị quân dùng cho move ordering (MVV-LVA).
inline constexpr Value PIECE_VALUE[PIECE_TYPE_NB] = {100, 320, 330, 500, 900, 0};

// Centipawn theo góc nhìn bên sắp đi.
Value evaluate(const Position& pos);

}  // namespace chess
