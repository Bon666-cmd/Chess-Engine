#pragma once

#include <array>
#include <cassert>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace chess {

using Bitboard = std::uint64_t;
using Key = std::uint64_t;
using Value = int;

inline constexpr std::string_view START_FEN =
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

inline constexpr int MAX_PLY = 128;
inline constexpr int MAX_MOVES = 256;

inline constexpr Value VALUE_DRAW = 0;
inline constexpr Value VALUE_MATE = 32000;
inline constexpr Value VALUE_INF = 32001;
inline constexpr Value VALUE_MATE_IN_MAX_PLY = VALUE_MATE - MAX_PLY;

enum Color : std::uint8_t { WHITE, BLACK, COLOR_NB };

constexpr Color operator~(Color c) { return static_cast<Color>(c ^ 1); }

enum PieceType : std::uint8_t {
    PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING, PIECE_TYPE_NB, NO_PIECE_TYPE = PIECE_TYPE_NB
};

// Piece = color * 6 + type (0..11)
enum Piece : std::uint8_t {
    W_PAWN, W_KNIGHT, W_BISHOP, W_ROOK, W_QUEEN, W_KING,
    B_PAWN, B_KNIGHT, B_BISHOP, B_ROOK, B_QUEEN, B_KING,
    NO_PIECE, PIECE_NB = NO_PIECE
};

constexpr Piece make_piece(Color c, PieceType pt) { return static_cast<Piece>(c * 6 + pt); }
constexpr PieceType type_of(Piece p) { assert(p != NO_PIECE); return static_cast<PieceType>(p % 6); }
constexpr Color color_of(Piece p) { assert(p != NO_PIECE); return static_cast<Color>(p / 6); }

// Little-Endian Rank-File: A1 = 0, B1 = 1, ..., H8 = 63
enum Square : std::uint8_t {
    SQ_A1, SQ_B1, SQ_C1, SQ_D1, SQ_E1, SQ_F1, SQ_G1, SQ_H1,
    SQ_A2, SQ_B2, SQ_C2, SQ_D2, SQ_E2, SQ_F2, SQ_G2, SQ_H2,
    SQ_A3, SQ_B3, SQ_C3, SQ_D3, SQ_E3, SQ_F3, SQ_G3, SQ_H3,
    SQ_A4, SQ_B4, SQ_C4, SQ_D4, SQ_E4, SQ_F4, SQ_G4, SQ_H4,
    SQ_A5, SQ_B5, SQ_C5, SQ_D5, SQ_E5, SQ_F5, SQ_G5, SQ_H5,
    SQ_A6, SQ_B6, SQ_C6, SQ_D6, SQ_E6, SQ_F6, SQ_G6, SQ_H6,
    SQ_A7, SQ_B7, SQ_C7, SQ_D7, SQ_E7, SQ_F7, SQ_G7, SQ_H7,
    SQ_A8, SQ_B8, SQ_C8, SQ_D8, SQ_E8, SQ_F8, SQ_G8, SQ_H8,
    SQ_NONE, SQUARE_NB = SQ_NONE
};

constexpr Square make_square(int file, int rank) { return static_cast<Square>(rank * 8 + file); }
constexpr int file_of(Square s) { return s & 7; }
constexpr int rank_of(Square s) { return s >> 3; }
constexpr Bitboard square_bb(Square s) { assert(s < SQUARE_NB); return Bitboard{1} << s; }

enum CastlingRights : std::uint8_t {
    NO_CASTLING = 0,
    WHITE_OO = 1, WHITE_OOO = 2,
    BLACK_OO = 4, BLACK_OOO = 8,
    ANY_CASTLING = 15
};

// Bit 2 (value 4) = capture, bit 3 (value 8) = promotion.
enum MoveFlag : std::uint8_t {
    QUIET = 0, DOUBLE_PUSH = 1, KING_CASTLE = 2, QUEEN_CASTLE = 3,
    CAPTURE = 4, EN_PASSANT = 5,
    PROMO_N = 8, PROMO_B = 9, PROMO_R = 10, PROMO_Q = 11,
    PROMO_CAP_N = 12, PROMO_CAP_B = 13, PROMO_CAP_R = 14, PROMO_CAP_Q = 15
};

// 16 bit: from (0-5) | to (6-11) | flags (12-15)
class Move {
public:
    Move() = default;  // không khởi tạo, để mảng MoveList không tốn chi phí zero-fill
    constexpr Move(Square from, Square to, MoveFlag flag = QUIET)
        : data_(static_cast<std::uint16_t>(from | (to << 6) | (flag << 12))) {}

    static constexpr Move none() { return Move(SQ_A1, SQ_A1); }

    constexpr Square from() const { return static_cast<Square>(data_ & 0x3F); }
    constexpr Square to() const { return static_cast<Square>((data_ >> 6) & 0x3F); }
    constexpr MoveFlag flag() const { return static_cast<MoveFlag>(data_ >> 12); }

    constexpr bool is_capture() const { return (flag() & 4) != 0; }
    constexpr bool is_promotion() const { return (flag() & 8) != 0; }
    constexpr bool is_castling() const { return flag() == KING_CASTLE || flag() == QUEEN_CASTLE; }
    constexpr PieceType promotion_type() const {
        assert(is_promotion());
        return static_cast<PieceType>(KNIGHT + (flag() & 3));
    }

    constexpr std::uint16_t raw() const { return data_; }
    constexpr bool operator==(const Move&) const = default;

private:
    std::uint16_t data_;
};

static_assert(sizeof(Move) == 2);

// Danh sách nước đi nằm trên stack, không cấp phát heap.
class MoveList {
public:
    void push(Move m) { assert(size_ < MAX_MOVES); moves_[size_++] = m; }
    const Move* begin() const { return moves_.data(); }
    const Move* end() const { return moves_.data() + size_; }
    Move operator[](int i) const { assert(i >= 0 && i < size_); return moves_[i]; }
    int size() const { return size_; }
    void swap(int i, int j) { const Move t = moves_[i]; moves_[i] = moves_[j]; moves_[j] = t; }

private:
    std::array<Move, MAX_MOVES> moves_;
    int size_ = 0;
};

inline std::string to_string(Square s) {
    return {static_cast<char>('a' + file_of(s)), static_cast<char>('1' + rank_of(s))};
}

// Ký hiệu UCI: e2e4, e7e8q, e1g1; "0000" là null move.
inline std::string to_uci(Move m) {
    if (m == Move::none()) return "0000";
    std::string s = to_string(m.from()) + to_string(m.to());
    if (m.is_promotion()) s += "nbrq"[m.flag() & 3];
    return s;
}

// Tham số của lệnh "go". Thời gian tính bằng mili giây.
struct SearchLimits {
    std::optional<std::int64_t> wtime, btime, movetime;
    std::int64_t winc = 0, binc = 0;
    std::optional<int> movestogo, depth;
    std::optional<std::uint64_t> nodes;
    bool infinite = false;
};

}  // namespace chess
