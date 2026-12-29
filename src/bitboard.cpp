#include "bitboard.hpp"

#include <mutex>

namespace chess {

namespace tables {
Bitboard pawn[COLOR_NB][SQUARE_NB];
Bitboard knight[SQUARE_NB];
Bitboard king[SQUARE_NB];
Bitboard between[SQUARE_NB][SQUARE_NB];
Bitboard line[SQUARE_NB][SQUARE_NB];
Magic bishop[SQUARE_NB];
Magic rook[SQUARE_NB];
}  // namespace tables

namespace {

// Tổng số entry của fancy magic bitboards.
Bitboard rook_table[102400];
Bitboard bishop_table[5248];

constexpr int ROOK_DIRS[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
constexpr int BISHOP_DIRS[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

bool on_board(int f, int r) { return f >= 0 && f < 8 && r >= 0 && r < 8; }

// Đi từng tia: chậm, chỉ dùng lúc khởi tạo.
Bitboard sliding_attack(const int (&dirs)[4][2], Square s, Bitboard occupied) {
    Bitboard attacks = 0;
    for (const auto& d : dirs) {
        int f = file_of(s) + d[0], r = rank_of(s) + d[1];
        for (; on_board(f, r); f += d[0], r += d[1]) {
            const Bitboard b = square_bb(make_square(f, r));
            attacks |= b;
            if (occupied & b) break;
        }
    }
    return attacks;
}

// xorshift64* với seed cố định: magic tìm được giống nhau ở mọi lần chạy.
struct Prng {
    std::uint64_t s;
    std::uint64_t next() {
        s ^= s >> 12;
        s ^= s << 25;
        s ^= s >> 27;
        return s * 2685821657736338717ULL;
    }
    std::uint64_t sparse() { return next() & next() & next(); }
};

void init_magics(const int (&dirs)[4][2], Magic (&magics)[SQUARE_NB], Bitboard* table) {
    Prng rng{0x9E3779B97F4A7C15ULL};
    Bitboard occupancy[4096], reference[4096];
    int epoch[4096] = {};
    int attempt = 0;

    for (int i = 0; i < SQUARE_NB; ++i) {
        const auto s = static_cast<Square>(i);
        // Quân chắn ở mép bàn không làm thay đổi tập ô bị tấn công.
        const Bitboard edges =
            ((rank_bb(0) | rank_bb(7)) & ~rank_bb(rank_of(s))) |
            ((file_bb(0) | file_bb(7)) & ~file_bb(file_of(s)));

        Magic& m = magics[s];
        m.mask = sliding_attack(dirs, s, 0) & ~edges;
        m.shift = static_cast<unsigned>(64 - popcount(m.mask));
        m.attacks = table;

        // Liệt kê mọi tập con của mask (Carry-Rippler).
        int size = 0;
        Bitboard b = 0;
        do {
            occupancy[size] = b;
            reference[size] = sliding_attack(dirs, s, b);
            ++size;
            b = (b - m.mask) & m.mask;
        } while (b);

        // Thử ngẫu nhiên cho đến khi không còn va chạm xung đột.
        for (int verified = 0; verified < size;) {
            do {
                m.magic = rng.sparse();
            } while (popcount((m.magic * m.mask) >> 56) < 6);

            ++attempt;
            for (verified = 0; verified < size; ++verified) {
                const unsigned idx = m.index(occupancy[verified]);
                if (epoch[idx] < attempt) {
                    epoch[idx] = attempt;
                    m.attacks[idx] = reference[verified];
                } else if (m.attacks[idx] != reference[verified]) {
                    break;
                }
            }
        }
        table += size;
    }
}

void init_leapers() {
    constexpr int KNIGHT_STEPS[8][2] = {{1, 2}, {2, 1}, {2, -1}, {1, -2},
                                        {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
    for (int i = 0; i < SQUARE_NB; ++i) {
        const auto s = static_cast<Square>(i);
        const Bitboard b = square_bb(s);

        tables::pawn[WHITE][s] = shift<NORTH_EAST>(b) | shift<NORTH_WEST>(b);
        tables::pawn[BLACK][s] = shift<SOUTH_EAST>(b) | shift<SOUTH_WEST>(b);

        const Bitboard row = b | shift<EAST>(b) | shift<WEST>(b);
        tables::king[s] = (row | shift<NORTH>(row) | shift<SOUTH>(row)) & ~b;

        Bitboard n = 0;
        for (const auto& d : KNIGHT_STEPS) {
            const int f = file_of(s) + d[0], r = rank_of(s) + d[1];
            if (on_board(f, r)) n |= square_bb(make_square(f, r));
        }
        tables::knight[s] = n;
    }
}

void init_lines() {
    for (int i = 0; i < SQUARE_NB; ++i) {
        for (int j = 0; j < SQUARE_NB; ++j) {
            const auto a = static_cast<Square>(i);
            const auto b = static_cast<Square>(j);
            for (const auto attacks : {bishop_attacks, rook_attacks}) {
                if (a == b || !(attacks(a, 0) & square_bb(b))) continue;
                tables::line[a][b] =
                    (attacks(a, 0) & attacks(b, 0)) | square_bb(a) | square_bb(b);
                tables::between[a][b] =
                    attacks(a, square_bb(b)) & attacks(b, square_bb(a));
            }
        }
    }
}

}  // namespace

void init_bitboards() {
    static std::once_flag once;
    std::call_once(once, [] {
        init_leapers();
        init_magics(ROOK_DIRS, tables::rook, rook_table);
        init_magics(BISHOP_DIRS, tables::bishop, bishop_table);
        init_lines();  // cần magic đã sẵn sàng
    });
}

}  // namespace chess
