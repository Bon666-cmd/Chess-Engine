#include "movegen.hpp"

namespace chess {

namespace {

void add_promotions(MoveList& list, Square from, Square to, MoveFlag base) {
    for (int i = 3; i >= 0; --i)  // Hậu trước
        list.push(Move(from, to, static_cast<MoveFlag>(base + i)));
}

// Sinh theo cả bitboard cho mọi Tốt cùng lúc.
template <Color Us>
void generate_pawns(const Position& pos, MoveList& list) {
    constexpr Direction Up = Us == WHITE ? NORTH : SOUTH;
    constexpr Direction UpEast = Us == WHITE ? NORTH_EAST : SOUTH_EAST;
    constexpr Direction UpWest = Us == WHITE ? NORTH_WEST : SOUTH_WEST;
    constexpr Bitboard PromoRank = rank_bb(Us == WHITE ? 7 : 0);
    constexpr Bitboard ThirdRank = rank_bb(Us == WHITE ? 2 : 5);

    const Bitboard pawns = pos.pieces(Us, PAWN);
    const Bitboard enemies = pos.pieces(~Us) & ~pos.pieces(~Us, KING);
    const Bitboard empty = ~pos.occupied();

    const auto origin = [](Square to, Direction d) { return static_cast<Square>(to - static_cast<int>(d)); };

    const Bitboard single = shift<Up>(pawns) & empty;
    Bitboard twice = shift<Up>(single & ThirdRank) & empty;

    for (Bitboard b = single & ~PromoRank; b;) {
        const Square to = pop_lsb(b);
        list.push(Move(origin(to, Up), to));
    }
    while (twice) {
        const Square to = pop_lsb(twice);
        list.push(Move(static_cast<Square>(to - 2 * Up), to, DOUBLE_PUSH));
    }
    for (Bitboard b = single & PromoRank; b;) {
        const Square to = pop_lsb(b);
        add_promotions(list, origin(to, Up), to, PROMO_N);
    }

    const auto captures = [&](Bitboard targets, Direction d) {
        for (Bitboard b = targets & ~PromoRank; b;) {
            const Square to = pop_lsb(b);
            list.push(Move(origin(to, d), to, CAPTURE));
        }
        for (Bitboard b = targets & PromoRank; b;) {
            const Square to = pop_lsb(b);
            add_promotions(list, origin(to, d), to, PROMO_CAP_N);
        }
    };
    captures(shift<UpEast>(pawns) & enemies, UpEast);
    captures(shift<UpWest>(pawns) & enemies, UpWest);

    if (const Square ep = pos.ep_square(); ep != SQ_NONE) {
        for (Bitboard b = pawn_attacks(~Us, ep) & pawns; b;)
            list.push(Move(pop_lsb(b), ep, EN_PASSANT));
    }
}

template <PieceType Pt>
void generate_pieces(const Position& pos, MoveList& list) {
    const Color us = pos.side_to_move();
    const Bitboard occupied = pos.occupied();
    const Bitboard enemies = pos.pieces(~us);
    const Bitboard allowed = ~(pos.pieces(us) | pos.pieces(~us, KING));

    for (Bitboard from_bb = pos.pieces(us, Pt); from_bb;) {
        const Square from = pop_lsb(from_bb);
        Bitboard attacks;
        if constexpr (Pt == KNIGHT) attacks = knight_attacks(from);
        else if constexpr (Pt == BISHOP) attacks = bishop_attacks(from, occupied);
        else if constexpr (Pt == ROOK) attacks = rook_attacks(from, occupied);
        else if constexpr (Pt == QUEEN) attacks = queen_attacks(from, occupied);
        else attacks = king_attacks(from);

        for (attacks &= allowed; attacks;) {
            const Square to = pop_lsb(attacks);
            list.push(Move(from, to, (enemies & square_bb(to)) ? CAPTURE : QUIET));
        }
    }
}

void generate_castling(const Position& pos, MoveList& list) {
    const Color us = pos.side_to_move();
    const int rights = pos.castling_rights() >> (us == WHITE ? 0 : 2);
    if (!(rights & 3)) return;

    const int rank = us == WHITE ? 0 : 7;
    const Square king = make_square(4, rank);
    if (pos.is_square_attacked(king, ~us)) return;

    const auto try_castle = [&](int rook_file, int transit_file, int to_file, MoveFlag flag) {
        if (between_bb(king, make_square(rook_file, rank)) & pos.occupied()) return;
        if (pos.is_square_attacked(make_square(transit_file, rank), ~us)) return;
        const Square to = make_square(to_file, rank);
        if (pos.is_square_attacked(to, ~us)) return;
        list.push(Move(king, to, flag));
    };
    if (rights & 1) try_castle(7, 5, 6, KING_CASTLE);
    if (rights & 2) try_castle(0, 3, 2, QUEEN_CASTLE);
}

}  // namespace

void generate_pseudo_legal(const Position& pos, MoveList& list) {
    if (pos.side_to_move() == WHITE) generate_pawns<WHITE>(pos, list);
    else generate_pawns<BLACK>(pos, list);

    generate_pieces<KNIGHT>(pos, list);
    generate_pieces<BISHOP>(pos, list);
    generate_pieces<ROOK>(pos, list);
    generate_pieces<QUEEN>(pos, list);
    generate_pieces<KING>(pos, list);
    generate_castling(pos, list);
}

void generate_legal(Position& pos, MoveList& list) {
    MoveList pseudo;
    generate_pseudo_legal(pos, pseudo);
    for (const Move m : pseudo) {
        if (pos.make_move(m)) {
            pos.unmake_move();
            list.push(m);
        }
    }
}

Move parse_uci_move(Position& pos, std::string_view text) {
    MoveList list;
    generate_legal(pos, list);
    for (const Move m : list)
        if (to_uci(m) == text) return m;
    return Move::none();
}

}  // namespace chess
