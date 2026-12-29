#pragma once

#include <array>
#include <iostream>
#include <string>
#include <string_view>

#include "bitboard.hpp"
#include "types.hpp"

namespace chess {

// Số half-move tối đa giữ được trong undo stack (ván đấu + cây tìm kiếm).
inline constexpr int MAX_HISTORY = 2048;

// Phần trạng thái không thể suy ngược từ nước đi.
struct StateInfo {
    Key key;
    Move move;
    Piece captured;
    Square ep_square;
    std::uint8_t castling;
    int halfmove_clock;
    int plies_from_null;
};

class Position {
public:
    Position() { set_startpos(); }

    // Trả về false và giữ nguyên thế cờ nếu FEN không hợp lệ.
    bool parse_fen(std::string_view fen);
    void set_startpos();
    std::string fen() const;
    void print_ascii(std::ostream& os = std::cout) const;

    // m phải là nước giả hợp lệ (pseudo-legal) do movegen sinh ra.
    // Trả về false, thế cờ không đổi, nếu nước đó để vua bị chiếu.
    // Khi false thì KHÔNG gọi unmake.
    [[nodiscard]] bool make_move(Move m);
    void unmake_move();

    // Cho Null Move Pruning; không được gọi khi đang bị chiếu.
    void make_null_move();
    void unmake_null_move();

    Bitboard attackers_to(Square s, Bitboard occupied) const;  // cả hai màu
    bool is_square_attacked(Square s, Color by) const;
    bool in_check() const { return is_square_attacked(king_square(side_), ~side_); }
    bool is_repetition() const;  // lặp lại (ít nhất 1 lần) kể từ nước không đảo ngược
    bool can_push() const { return ply_ < MAX_HISTORY; }

    Bitboard pieces(Color c, PieceType pt) const { return bb_[make_piece(c, pt)]; }
    Bitboard pieces(Color c) const { return occupancy_[c]; }
    Bitboard occupied() const { return occupancy_[WHITE] | occupancy_[BLACK]; }
    Piece piece_on(Square s) const { return board_[s]; }
    Square king_square(Color c) const { return lsb(pieces(c, KING)); }
    Color side_to_move() const { return side_; }
    std::uint8_t castling_rights() const { return castling_; }
    Square ep_square() const { return ep_square_; }
    int halfmove_clock() const { return halfmove_clock_; }
    int plies_from_null() const { return plies_from_null_; }
    bool has_non_pawn_material(Color c) const {
        return (pieces(c) & ~(pieces(c, PAWN) | pieces(c, KING))) != 0;
    }
    Key key() const { return key_; }
    Key compute_key() const;  // tính lại từ đầu, dùng để kiểm tra

private:
    void clear();
    void put_piece(Piece p, Square s);
    void remove_piece(Square s);
    void move_piece(Square from, Square to);
    void set_ep_if_capturable(Square ep, Color capturer);

    std::array<Bitboard, PIECE_NB> bb_;
    std::array<Bitboard, COLOR_NB> occupancy_;
    std::array<Piece, SQUARE_NB> board_;  // mailbox để tra quân theo ô trong O(1)
    Color side_;
    std::uint8_t castling_;
    Square ep_square_;
    int halfmove_clock_;
    int fullmove_number_;
    int plies_from_null_;
    Key key_;
    int ply_;
    std::array<StateInfo, MAX_HISTORY> history_;
};

}  // namespace chess
