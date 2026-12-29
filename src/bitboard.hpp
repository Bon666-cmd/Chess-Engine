#pragma once

#include <bit>
#include <cassert>

#include "types.hpp"

namespace chess {

inline constexpr Bitboard FILE_A_BB = 0x0101010101010101ULL;
inline constexpr Bitboard FILE_H_BB = FILE_A_BB << 7;
inline constexpr Bitboard RANK_1_BB = 0xFFULL;

constexpr Bitboard file_bb(int file) { return FILE_A_BB << file; }
constexpr Bitboard rank_bb(int rank) { return RANK_1_BB << (8 * rank); }

constexpr int popcount(Bitboard b) { return std::popcount(b); }
constexpr bool more_than_one(Bitboard b) { return (b & (b - 1)) != 0; }

constexpr Square lsb(Bitboard b) {
    assert(b);
    return static_cast<Square>(std::countr_zero(b));
}
constexpr Square msb(Bitboard b) {
    assert(b);
    return static_cast<Square>(63 - std::countl_zero(b));
}
constexpr Square pop_lsb(Bitboard& b) {
    const Square s = lsb(b);
    b &= b - 1;
    return s;
}

enum Direction : int {
    NORTH = 8, SOUTH = -8, EAST = 1, WEST = -1,
    NORTH_EAST = 9, NORTH_WEST = 7, SOUTH_EAST = -7, SOUTH_WEST = -9
};

// Dịch cả bitboard một ô, loại các bit tràn sang cột bên kia.
template <Direction D>
constexpr Bitboard shift(Bitboard b) {
    if constexpr (D == NORTH) return b << 8;
    else if constexpr (D == SOUTH) return b >> 8;
    else if constexpr (D == EAST) return (b & ~FILE_H_BB) << 1;
    else if constexpr (D == WEST) return (b & ~FILE_A_BB) >> 1;
    else if constexpr (D == NORTH_EAST) return (b & ~FILE_H_BB) << 9;
    else if constexpr (D == NORTH_WEST) return (b & ~FILE_A_BB) << 7;
    else if constexpr (D == SOUTH_EAST) return (b & ~FILE_H_BB) >> 7;
    else return (b & ~FILE_A_BB) >> 9;
}

// Phải gọi một lần trước khi dùng các bảng bên dưới (gọi lặp lại vẫn an toàn).
void init_bitboards();

struct Magic {
    Bitboard mask;
    Bitboard magic;
    Bitboard* attacks;
    unsigned shift;

    unsigned index(Bitboard occupied) const {
        return static_cast<unsigned>(((occupied & mask) * magic) >> shift);
    }
};

namespace tables {
extern Bitboard pawn[COLOR_NB][SQUARE_NB];
extern Bitboard knight[SQUARE_NB];
extern Bitboard king[SQUARE_NB];
extern Bitboard between[SQUARE_NB][SQUARE_NB];
extern Bitboard line[SQUARE_NB][SQUARE_NB];
extern Magic bishop[SQUARE_NB];
extern Magic rook[SQUARE_NB];
}  // namespace tables

inline Bitboard pawn_attacks(Color c, Square s) { return tables::pawn[c][s]; }
inline Bitboard knight_attacks(Square s) { return tables::knight[s]; }
inline Bitboard king_attacks(Square s) { return tables::king[s]; }

inline Bitboard bishop_attacks(Square s, Bitboard occupied) {
    const Magic& m = tables::bishop[s];
    return m.attacks[m.index(occupied)];
}
inline Bitboard rook_attacks(Square s, Bitboard occupied) {
    const Magic& m = tables::rook[s];
    return m.attacks[m.index(occupied)];
}
inline Bitboard queen_attacks(Square s, Bitboard occupied) {
    return bishop_attacks(s, occupied) | rook_attacks(s, occupied);
}

// Các ô nằm giữa a và b (không gồm hai đầu); 0 nếu không thẳng hàng.
inline Bitboard between_bb(Square a, Square b) { return tables::between[a][b]; }
// Cả đường thẳng đi qua a và b; 0 nếu không thẳng hàng.
inline Bitboard line_bb(Square a, Square b) { return tables::line[a][b]; }

}  // namespace chess
