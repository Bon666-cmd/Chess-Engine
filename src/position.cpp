#include "position.hpp"

#include <algorithm>
#include <sstream>

namespace chess {

namespace {

constexpr std::string_view PIECE_CHARS = "PNBRQKpnbrqk";

struct Zobrist {
    Key piece[PIECE_NB][SQUARE_NB]{};
    Key castling[16]{};
    Key ep_file[8]{};
    Key side{};
};

// Sinh lúc biên dịch bằng splitmix64, không cần khởi tạo lúc chạy.
constexpr Zobrist make_zobrist() {
    std::uint64_t seed = 0x1234567890ABCDEFULL;
    auto next = [&seed] {
        std::uint64_t z = (seed += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    };
    Zobrist z;
    for (auto& piece : z.piece)
        for (auto& k : piece) k = next();
    for (int i = 1; i < 16; ++i) z.castling[i] = next();
    for (auto& k : z.ep_file) k = next();
    z.side = next();
    return z;
}

constexpr Zobrist ZOBRIST = make_zobrist();

// castling_ &= mask[from] & mask[to]: xử lý cả việc Xe bị bắt ở góc.
constexpr auto CASTLING_MASK = [] {
    std::array<std::uint8_t, SQUARE_NB> mask{};
    for (auto& m : mask) m = ANY_CASTLING;
    mask[SQ_A1] &= ~WHITE_OOO;
    mask[SQ_E1] &= ~(WHITE_OO | WHITE_OOO);
    mask[SQ_H1] &= ~WHITE_OO;
    mask[SQ_A8] &= ~BLACK_OOO;
    mask[SQ_E8] &= ~(BLACK_OO | BLACK_OOO);
    mask[SQ_H8] &= ~BLACK_OO;
    return mask;
}();

// Ô đi và đến của Xe khi nhập thành, suy ra từ ô đến của Vua.
void rook_squares(Square king_to, Square& from, Square& to) {
    const bool king_side = file_of(king_to) == 6;
    from = make_square(king_side ? 7 : 0, rank_of(king_to));
    to = make_square(king_side ? 5 : 3, rank_of(king_to));
}

}  // namespace

void Position::clear() {
    bb_.fill(0);
    occupancy_.fill(0);
    board_.fill(NO_PIECE);
    side_ = WHITE;
    castling_ = NO_CASTLING;
    ep_square_ = SQ_NONE;
    halfmove_clock_ = 0;
    fullmove_number_ = 1;
    plies_from_null_ = 0;
    key_ = 0;
    ply_ = 0;
}

void Position::put_piece(Piece p, Square s) {
    bb_[p] |= square_bb(s);
    occupancy_[color_of(p)] |= square_bb(s);
    board_[s] = p;
    key_ ^= ZOBRIST.piece[p][s];
}

void Position::remove_piece(Square s) {
    const Piece p = board_[s];
    assert(p != NO_PIECE);
    bb_[p] ^= square_bb(s);
    occupancy_[color_of(p)] ^= square_bb(s);
    board_[s] = NO_PIECE;
    key_ ^= ZOBRIST.piece[p][s];
}

void Position::move_piece(Square from, Square to) {
    const Piece p = board_[from];
    remove_piece(from);
    put_piece(p, to);
}

// Chỉ ghi nhận ô en passant khi có Tốt đối phương đứng ở vị trí bắt được,
// để hai thế cờ giống nhau có cùng hash.
void Position::set_ep_if_capturable(Square ep, Color capturer) {
    if (pawn_attacks(~capturer, ep) & pieces(capturer, PAWN)) {
        ep_square_ = ep;
        key_ ^= ZOBRIST.ep_file[file_of(ep)];
    }
}

void Position::set_startpos() {
    [[maybe_unused]] const bool ok = parse_fen(START_FEN);
    assert(ok);
}

bool Position::parse_fen(std::string_view fen) {
    init_bitboards();

    std::istringstream is{std::string(fen)};
    std::string placement, side, castling, ep;
    if (!(is >> placement >> side >> castling >> ep)) return false;

    Position pos(*this);  // làm trên bản sao, chỉ gán khi mọi thứ hợp lệ
    pos.clear();

    int file = 0, rank = 7;
    for (const char c : placement) {
        if (c == '/') {
            if (file != 8 || rank == 0) return false;
            file = 0;
            --rank;
        } else if (c >= '1' && c <= '8') {
            file += c - '0';
            if (file > 8) return false;
        } else {
            const auto idx = PIECE_CHARS.find(c);
            if (idx == std::string_view::npos || file > 7) return false;
            pos.put_piece(static_cast<Piece>(idx), make_square(file++, rank));
        }
    }
    if (rank != 0 || file != 8) return false;

    if (popcount(pos.pieces(WHITE, KING)) != 1 || popcount(pos.pieces(BLACK, KING)) != 1)
        return false;
    if ((pos.pieces(WHITE, PAWN) | pos.pieces(BLACK, PAWN)) & (rank_bb(0) | rank_bb(7)))
        return false;

    if (side != "w" && side != "b") return false;
    pos.side_ = side == "w" ? WHITE : BLACK;
    if (pos.side_ == BLACK) pos.key_ ^= ZOBRIST.side;

    if (castling != "-") {
        for (const char c : castling) {
            const auto idx = std::string_view("KQkq").find(c);
            if (idx == std::string_view::npos) return false;
            const Color color = idx < 2 ? WHITE : BLACK;
            const int back = color == WHITE ? 0 : 7;
            const int rook_file = idx % 2 == 0 ? 7 : 0;
            // Bỏ qua quyền nhập thành nếu Vua/Xe không còn ở ô gốc.
            if (pos.board_[make_square(4, back)] == make_piece(color, KING) &&
                pos.board_[make_square(rook_file, back)] == make_piece(color, ROOK))
                pos.castling_ |= static_cast<std::uint8_t>(1 << idx);
        }
    }
    pos.key_ ^= ZOBRIST.castling[pos.castling_];

    if (ep != "-") {
        const int ep_rank = pos.side_ == WHITE ? 5 : 2;
        if (ep.size() != 2 || ep[0] < 'a' || ep[0] > 'h' || ep[1] != '1' + ep_rank)
            return false;
        const int f = ep[0] - 'a';
        const Square target = make_square(f, ep_rank);
        const int forward = pos.side_ == WHITE ? 1 : -1;  // hướng của bên sắp đi
        if (pos.board_[target] != NO_PIECE ||
            pos.board_[make_square(f, ep_rank + forward)] != NO_PIECE ||
            pos.board_[make_square(f, ep_rank - forward)] != make_piece(~pos.side_, PAWN))
            return false;
        pos.set_ep_if_capturable(target, pos.side_);
    }

    // Hai trường cuối là tùy chọn (EPD không có).
    if (!(is >> pos.halfmove_clock_)) pos.halfmove_clock_ = 0;
    else if (!(is >> pos.fullmove_number_)) pos.fullmove_number_ = 1;
    if (pos.halfmove_clock_ < 0 || pos.fullmove_number_ < 1) return false;

    // Bên vừa đi không được để Vua bị chiếu.
    if (pos.is_square_attacked(pos.king_square(~pos.side_), pos.side_)) return false;

    *this = pos;
    return true;
}

Bitboard Position::attackers_to(Square s, Bitboard occ) const {
    const Bitboard queens = bb_[W_QUEEN] | bb_[B_QUEEN];
    return (pawn_attacks(BLACK, s) & bb_[W_PAWN])
         | (pawn_attacks(WHITE, s) & bb_[B_PAWN])
         | (knight_attacks(s) & (bb_[W_KNIGHT] | bb_[B_KNIGHT]))
         | (king_attacks(s) & (bb_[W_KING] | bb_[B_KING]))
         | (bishop_attacks(s, occ) & (bb_[W_BISHOP] | bb_[B_BISHOP] | queens))
         | (rook_attacks(s, occ) & (bb_[W_ROOK] | bb_[B_ROOK] | queens));
}

bool Position::is_square_attacked(Square s, Color by) const {
    return (attackers_to(s, occupied()) & pieces(by)) != 0;
}

bool Position::make_move(Move m) {
    assert(can_push());
    const Color us = side_, them = ~us;
    const Square from = m.from(), to = m.to();
    const Piece piece = board_[from];
    assert(piece != NO_PIECE && color_of(piece) == us);

    StateInfo& st = history_[ply_++];
    st = {key_, m, NO_PIECE, ep_square_, castling_, halfmove_clock_, plies_from_null_};

    if (ep_square_ != SQ_NONE) {
        key_ ^= ZOBRIST.ep_file[file_of(ep_square_)];
        ep_square_ = SQ_NONE;
    }
    ++halfmove_clock_;
    ++plies_from_null_;

    if (m.is_capture()) {
        const Square cap = m.flag() == EN_PASSANT
                               ? make_square(file_of(to), rank_of(from))
                               : to;
        st.captured = board_[cap];
        assert(st.captured != NO_PIECE && type_of(st.captured) != KING);
        remove_piece(cap);
        halfmove_clock_ = 0;
    }

    move_piece(from, to);

    if (m.is_castling()) {
        Square rook_from, rook_to;
        rook_squares(to, rook_from, rook_to);
        move_piece(rook_from, rook_to);
    }

    key_ ^= ZOBRIST.castling[castling_];
    castling_ &= CASTLING_MASK[from] & CASTLING_MASK[to];
    key_ ^= ZOBRIST.castling[castling_];

    if (type_of(piece) == PAWN) {
        halfmove_clock_ = 0;
        if (m.flag() == DOUBLE_PUSH) {
            set_ep_if_capturable(static_cast<Square>((from + to) / 2), them);
        } else if (m.is_promotion()) {
            remove_piece(to);
            put_piece(make_piece(us, m.promotion_type()), to);
        }
    }

    if (us == BLACK) ++fullmove_number_;
    side_ = them;
    key_ ^= ZOBRIST.side;

    if (is_square_attacked(king_square(us), them)) {
        unmake_move();
        return false;
    }
    return true;
}

void Position::unmake_move() {
    assert(ply_ > 0);
    const StateInfo& st = history_[--ply_];
    const Move m = st.move;
    const Square from = m.from(), to = m.to();
    side_ = ~side_;
    const Color us = side_;

    if (m.is_promotion()) {
        remove_piece(to);
        put_piece(make_piece(us, PAWN), to);
    }
    if (m.is_castling()) {
        Square rook_from, rook_to;
        rook_squares(to, rook_from, rook_to);
        move_piece(rook_to, rook_from);
    }
    move_piece(to, from);

    if (st.captured != NO_PIECE) {
        const Square cap = m.flag() == EN_PASSANT
                               ? make_square(file_of(to), rank_of(from))
                               : to;
        put_piece(st.captured, cap);
    }

    if (us == BLACK) --fullmove_number_;
    key_ = st.key;  // ghi đè các XOR phát sinh khi khôi phục quân
    ep_square_ = st.ep_square;
    castling_ = st.castling;
    halfmove_clock_ = st.halfmove_clock;
    plies_from_null_ = st.plies_from_null;
}

void Position::make_null_move() {
    assert(can_push() && !in_check());
    history_[ply_++] = {key_, Move::none(), NO_PIECE, ep_square_, castling_,
                        halfmove_clock_, plies_from_null_};
    if (ep_square_ != SQ_NONE) {
        key_ ^= ZOBRIST.ep_file[file_of(ep_square_)];
        ep_square_ = SQ_NONE;
    }
    ++halfmove_clock_;
    plies_from_null_ = 0;
    side_ = ~side_;
    key_ ^= ZOBRIST.side;
}

void Position::unmake_null_move() {
    assert(ply_ > 0 && history_[ply_ - 1].move == Move::none());
    const StateInfo& st = history_[--ply_];
    side_ = ~side_;
    key_ = st.key;
    ep_square_ = st.ep_square;
    halfmove_clock_ = st.halfmove_clock;
    plies_from_null_ = st.plies_from_null;
}

bool Position::is_repetition() const {
    const int end = std::min({halfmove_clock_, plies_from_null_, ply_});
    for (int i = 4; i <= end; i += 2)
        if (history_[ply_ - i].key == key_) return true;
    return false;
}

Key Position::compute_key() const {
    Key k = 0;
    for (int s = 0; s < SQUARE_NB; ++s)
        if (board_[s] != NO_PIECE) k ^= ZOBRIST.piece[board_[s]][s];
    k ^= ZOBRIST.castling[castling_];
    if (ep_square_ != SQ_NONE) k ^= ZOBRIST.ep_file[file_of(ep_square_)];
    if (side_ == BLACK) k ^= ZOBRIST.side;
    return k;
}

std::string Position::fen() const {
    std::string out;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            const Piece p = board_[make_square(file, rank)];
            if (p == NO_PIECE) {
                ++empty;
                continue;
            }
            if (empty) out += std::to_string(empty);
            empty = 0;
            out += PIECE_CHARS[p];
        }
        if (empty) out += std::to_string(empty);
        if (rank) out += '/';
    }
    out += side_ == WHITE ? " w " : " b ";
    for (int i = 0; i < 4; ++i)
        if (castling_ & (1 << i)) out += "KQkq"[i];
    if (!castling_) out += '-';
    out += ' ';
    out += ep_square_ == SQ_NONE ? "-" : to_string(ep_square_);
    out += ' ' + std::to_string(halfmove_clock_) + ' ' + std::to_string(fullmove_number_);
    return out;
}

void Position::print_ascii(std::ostream& os) const {
    const char* sep = "  +---+---+---+---+---+---+---+---+\n";
    os << sep;
    for (int rank = 7; rank >= 0; --rank) {
        os << rank + 1 << ' ';
        for (int file = 0; file < 8; ++file) {
            const Piece p = board_[make_square(file, rank)];
            os << "| " << (p == NO_PIECE ? ' ' : PIECE_CHARS[p]) << ' ';
        }
        os << "|\n" << sep;
    }
    os << "    a   b   c   d   e   f   g   h\n"
       << "FEN: " << fen() << "\nKey: " << std::hex << key_ << std::dec << std::endl;
}

}  // namespace chess
