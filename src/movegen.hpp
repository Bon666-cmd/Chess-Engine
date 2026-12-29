#pragma once

#include <string_view>

#include "position.hpp"
#include "types.hpp"

namespace chess {

// Thêm mọi nước giả hợp lệ vào list. Riêng nhập thành đã được kiểm tra không
// đang bị chiếu / đi qua ô bị chiếu; ô đến do make_move kiểm tra.
void generate_pseudo_legal(const Position& pos, MoveList& list);

// Chỉ các nước hợp lệ (lọc bằng make/unmake). pos không đổi khi hàm trả về.
void generate_legal(Position& pos, MoveList& list);

// Chuyển "e2e4", "e7e8q"... thành Move; Move::none() nếu không hợp lệ.
Move parse_uci_move(Position& pos, std::string_view text);

}  // namespace chess
