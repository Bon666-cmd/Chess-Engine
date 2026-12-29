#include "search.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <thread>
#include <utility>

#include "eval.hpp"
#include "movegen.hpp"

namespace chess {

namespace {

constexpr int HISTORY_MAX = 16384;
constexpr int SCORE_TT = 1 << 30;
constexpr int SCORE_CAPTURE = 1'000'000;
constexpr int SCORE_PROMO = 900'000;
constexpr int SCORE_KILLER1 = 800'000;
constexpr int SCORE_KILLER2 = 790'000;

// Mate score trong TT được lưu tính từ node hiện tại, không phải từ gốc.
Value to_tt(Value v, int ply) {
    if (v >= VALUE_MATE_IN_MAX_PLY) return v + ply;
    if (v <= -VALUE_MATE_IN_MAX_PLY) return v - ply;
    return v;
}
Value from_tt(Value v, int ply) {
    if (v >= VALUE_MATE_IN_MAX_PLY) return v - ply;
    if (v <= -VALUE_MATE_IN_MAX_PLY) return v + ply;
    return v;
}

bool tt_cutoff(const TTEntry& e, Value score, Value alpha, Value beta) {
    return e.bound == BOUND_EXACT || (e.bound == BOUND_LOWER && score >= beta) ||
           (e.bound == BOUND_UPPER && score <= alpha);
}

// Đưa nước có điểm cao nhất còn lại lên vị trí i (selection sort từng bước).
Move pick_move(MoveList& list, int* scores, int i) {
    int best = i;
    for (int j = i + 1; j < list.size(); ++j)
        if (scores[j] > scores[best]) best = j;
    std::swap(scores[i], scores[best]);
    list.swap(i, best);
    return list[i];
}

}  // namespace

// ---------------- Transposition Table ----------------

void TranspositionTable::resize(std::size_t mb) {
    const std::size_t count = std::bit_floor(mb * 1024 * 1024 / sizeof(Cluster));
    std::vector<Cluster>().swap(table_);  // giải phóng trước để không tốn gấp đôi RAM
    mask_ = 0;
    table_.resize(count);
    mask_ = count - 1;
}

void TranspositionTable::clear() {
    std::fill(table_.begin(), table_.end(), Cluster{});
    generation_ = 0;
}

const TTEntry* TranspositionTable::probe(Key key) const {
    for (const TTEntry& e : table_[key & mask_].entries)
        if (e.bound != BOUND_NONE && e.key == key) return &e;
    return nullptr;
}

void TranspositionTable::store(Key key, Move move, Value score, int depth, Bound bound) {
    Cluster& cluster = table_[key & mask_];
    TTEntry* slot = &cluster.entries[0];
    // Ưu tiên: cùng key, nếu không thì entry nông và cũ nhất.
    const auto worth = [this](const TTEntry& e) {
        if (e.bound == BOUND_NONE) return -10000;
        return static_cast<int>(e.depth) -
               8 * static_cast<std::uint8_t>(generation_ - e.generation);
    };
    for (TTEntry& e : cluster.entries) {
        if (e.bound != BOUND_NONE && e.key == key) {
            slot = &e;
            break;
        }
        if (worth(e) < worth(*slot)) slot = &e;
    }
    // Giữ lại best move cũ nếu lần này không tìm được.
    if (move == Move::none() && slot->bound != BOUND_NONE && slot->key == key)
        move = slot->move;
    *slot = {key, move, static_cast<std::int16_t>(score),
             static_cast<std::uint8_t>(depth), bound, generation_};
}

int TranspositionTable::hashfull() const {
    const std::size_t sample = std::min<std::size_t>(250, table_.size());
    int used = 0;
    for (std::size_t i = 0; i < sample; ++i)
        for (const TTEntry& e : table_[i].entries)
            used += e.bound != BOUND_NONE && e.generation == generation_;
    return static_cast<int>(used * 1000 / (sample * CLUSTER_SIZE));
}

// ---------------- Searcher ----------------

Searcher::Searcher(Output out) : out_(std::move(out)) {
    tt_.resize(16);
    for (int d = 0; d < 64; ++d)
        for (int n = 0; n < 64; ++n)
            lmr_[d][n] = d && n ? static_cast<int>(0.75 + std::log(d) * std::log(n) / 2.25) : 0;
    clear();
}

void Searcher::clear() {
    tt_.clear();
    for (auto& side : history_)
        for (auto& from : side) std::fill(std::begin(from), std::end(from), 0);
    std::fill(&killers_[0][0], &killers_[0][0] + MAX_PLY * 2, Move::none());
}

std::int64_t Searcher::elapsed_ms() const {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_).count();
}

bool Searcher::should_stop() {
    if (stopped_) return true;
    if (node_limit_ && nodes_ >= node_limit_) stopped_ = true;
    // Đồng hồ và cờ stop chỉ kiểm tra mỗi 1024 node.
    else if ((nodes_ & 1023) == 0 &&
             (stop_flag_->load(std::memory_order_relaxed) ||
              (hard_ms_ >= 0 && elapsed_ms() >= hard_ms_)))
        stopped_ = true;
    return stopped_;
}

void Searcher::set_time_limits(const SearchLimits& limits, Color us) {
    soft_ms_ = hard_ms_ = -1;
    if (limits.infinite) return;

    if (limits.movetime) {
        hard_ms_ = std::max<std::int64_t>(1, *limits.movetime - overhead_);
        return;
    }
    const auto time = us == WHITE ? limits.wtime : limits.btime;
    if (!time) return;

    const std::int64_t inc = us == WHITE ? limits.winc : limits.binc;
    const std::int64_t left = std::max<std::int64_t>(1, *time - overhead_);
    const int mtg = std::clamp(limits.movestogo.value_or(30), 1, 50);
    const std::int64_t base = left / mtg + inc * 3 / 4;

    const std::int64_t cap = mtg == 1 ? left * 9 / 10 : left / 2;
    hard_ms_ = std::max<std::int64_t>(1, std::min(base * 4, cap));
    soft_ms_ = std::max<std::int64_t>(1, std::min(base, hard_ms_));
}

Move Searcher::think(Position& pos, const SearchLimits& limits,
                     const std::atomic<bool>& stop, Clock::time_point start) {
    start_ = start;
    stop_flag_ = &stop;
    stopped_ = false;
    nodes_ = 0;
    node_limit_ = limits.nodes.value_or(0);
    last_score_ = VALUE_DRAW;
    set_time_limits(limits, pos.side_to_move());
    tt_.new_search();
    std::fill(&killers_[0][0], &killers_[0][0] + MAX_PLY * 2, Move::none());
    for (auto& side : history_)
        for (auto& from : side)
            for (int& h : from) h /= 2;

    MoveList legal;
    generate_legal(pos, legal);
    root_best_ = legal.size() ? legal[0] : Move::none();

    const int max_depth = std::clamp(limits.depth.value_or(MAX_PLY - 1), 1, MAX_PLY - 1);
    for (int depth = 1; legal.size() && depth <= max_depth; ++depth) {
        seldepth_ = 0;
        const Value score = search_root(pos, depth);
        if (stopped_) break;  // root_best_ vẫn giữ nước tốt nhất đã tìm xong
        last_score_ = score;
        report(depth, score);
        // Chỉ có một nước thì không cần tốn thời gian.
        if (soft_ms_ >= 0 && (legal.size() == 1 || elapsed_ms() >= soft_ms_)) break;
    }

    // "go infinite": không được trả bestmove trước khi nhận "stop".
    while (limits.infinite && !stop.load())
        std::this_thread::sleep_for(std::chrono::milliseconds(1));

    return root_best_;
}

// Aspiration Windows: thử cửa sổ hẹp quanh điểm của iteration trước.
Value Searcher::search_root(Position& pos, int depth) {
    const Value prev = last_score_;
    if (!options.aspiration || depth < 5 || std::abs(prev) >= VALUE_MATE_IN_MAX_PLY)
        return negamax(pos, -VALUE_INF, VALUE_INF, depth, 0);

    int delta = 25;
    Value alpha = std::max(prev - delta, -VALUE_INF);
    Value beta = std::min(prev + delta, VALUE_INF);
    for (;;) {
        const Value score = negamax(pos, alpha, beta, depth, 0);
        if (stopped_) return score;
        if (score <= alpha) {  // fail-low: kéo beta xuống, mở alpha
            beta = (alpha + beta) / 2;
            alpha = std::max(score - delta, -VALUE_INF);
        } else if (score >= beta) {  // fail-high
            beta = std::min(score + delta, VALUE_INF);
        } else {
            return score;
        }
        delta += delta / 2;
        if (delta > 500 || std::abs(score) >= VALUE_MATE_IN_MAX_PLY) {
            alpha = -VALUE_INF;
            beta = VALUE_INF;
        }
    }
}

void Searcher::update_pv(Move m, int ply) {
    pv_[ply][ply] = m;
    for (int i = ply + 1; i < pv_length_[ply + 1]; ++i) pv_[ply][i] = pv_[ply + 1][i];
    pv_length_[ply] = std::max(pv_length_[ply + 1], ply + 1);
}

void Searcher::score_moves(const Position& pos, const MoveList& list, int* scores,
                           Move tt_move, int ply) const {
    const Color us = pos.side_to_move();
    for (int i = 0; i < list.size(); ++i) {
        const Move m = list[i];
        if (m == tt_move) {
            scores[i] = SCORE_TT;
        } else if (m.is_promotion() && m.promotion_type() != QUEEN) {
            scores[i] = -SCORE_CAPTURE;
        } else if (m.is_capture()) {
            const PieceType victim =
                m.flag() == EN_PASSANT ? PAWN : type_of(pos.piece_on(m.to()));
            const PieceType attacker = type_of(pos.piece_on(m.from()));
            scores[i] = SCORE_CAPTURE + PIECE_VALUE[victim] * 16 - attacker +
                        (m.is_promotion() ? PIECE_VALUE[QUEEN] * 16 : 0);
        } else if (m.is_promotion()) {
            scores[i] = SCORE_PROMO;
        } else if (m == killers_[ply][0]) {
            scores[i] = SCORE_KILLER1;
        } else if (m == killers_[ply][1]) {
            scores[i] = SCORE_KILLER2;
        } else {
            scores[i] = history_[us][m.from()][m.to()];
        }
    }
}

void Searcher::update_quiet_stats(Color us, Move best, const Move* tried, int tried_count,
                                  int depth, int ply) {
    if (killers_[ply][0] != best) {
        killers_[ply][1] = killers_[ply][0];
        killers_[ply][0] = best;
    }
    // "Gravity": giữ history trong khoảng [-HISTORY_MAX, HISTORY_MAX].
    const int bonus = std::min(depth * depth, 1200);
    const auto apply = [&](Move m, int delta) {
        int& h = history_[us][m.from()][m.to()];
        h += delta - h * std::abs(delta) / HISTORY_MAX;
    };
    apply(best, bonus);
    for (int i = 0; i < tried_count; ++i) apply(tried[i], -bonus);
}

Value Searcher::negamax(Position& pos, Value alpha, Value beta, int depth, int ply) {
    pv_length_[ply] = ply;
    if (depth <= 0) return qsearch(pos, alpha, beta, ply);

    ++nodes_;
    if (should_stop()) return VALUE_DRAW;
    seldepth_ = std::max(seldepth_, ply);

    const bool in_check = pos.in_check();
    if (ply > 0) {
        if (pos.is_repetition()) return VALUE_DRAW;
        if (pos.halfmove_clock() >= 100) {
            MoveList evasions;
            if (in_check) generate_legal(pos, evasions);
            return in_check && evasions.size() == 0 ? -VALUE_MATE + ply : VALUE_DRAW;
        }
    }
    if (ply >= MAX_PLY - 1) return evaluate(pos);

    const Key key = pos.key();
    Move tt_move = Move::none();
    if (const TTEntry* e = tt_.probe(key)) {
        tt_move = e->move;
        const Value score = from_tt(e->score, ply);
        // Gần luật 50 nước thì điểm trong TT không còn đáng tin.
        if (ply > 0 && e->depth >= depth && pos.halfmove_clock() < 90 &&
            tt_cutoff(*e, score, alpha, beta))
            return score;
    }
    if (ply == 0) tt_move = root_best_;

    const Color us = pos.side_to_move();
    const bool pv_node = beta - alpha > 1;

    // Cắt tỉa cấp node: chỉ ngoài PV, không bị chiếu, beta không phải điểm mate.
    if (ply > 0 && !pv_node && !in_check && std::abs(beta) < VALUE_MATE_IN_MAX_PLY &&
        (options.nmp || options.rfp)) {
        const Value eval = evaluate(pos);

        // Reverse Futility: gần lá, eval vượt beta một khoảng lớn.
        if (options.rfp && depth <= 6 && eval - 80 * depth >= beta) return eval;

        // Null Move Pruning: bỏ lượt mà vẫn >= beta thì gần như chắc chắn cắt được.
        // plies_from_null > 0 chặn hai null liên tiếp; còn mỗi Tốt + Vua thì dễ zugzwang.
        if (options.nmp && depth >= 3 && eval >= beta && pos.plies_from_null() > 0 &&
            pos.has_non_pawn_material(us)) {
            const int r = 3 + depth / 4;
            pos.make_null_move();
            const Value score = -negamax(pos, -beta, -beta + 1, depth - 1 - r, ply + 1);
            pos.unmake_null_move();
            if (stopped_) return VALUE_DRAW;
            // Không trả về mate chưa được chứng minh; không ghi TT.
            if (score >= beta) return score >= VALUE_MATE_IN_MAX_PLY ? beta : score;
        }
    }

    MoveList list;
    generate_pseudo_legal(pos, list);
    int scores[MAX_MOVES];
    score_moves(pos, list, scores, tt_move, ply);

    const Value alpha_orig = alpha;
    Value best = -VALUE_INF;
    Move best_move = Move::none();
    Move quiets[64];
    int quiet_count = 0;
    int legal = 0;

    // Futility: ở gần lá, nước yên tĩnh khó nâng được eval quá thấp lên tới alpha.
    Value futility_value = VALUE_INF;
    if (options.futility && !pv_node && !in_check && depth <= 3 &&
        std::abs(alpha) < VALUE_MATE_IN_MAX_PLY) {
        const Value v = evaluate(pos) + 100 + 100 * depth;
        if (v <= alpha) futility_value = v;
    }

    for (int i = 0; i < list.size(); ++i) {
        const Move m = pick_move(list, scores, i);
        if (!pos.make_move(m)) continue;
        ++legal;
        const bool quiet = !m.is_capture() && !m.is_promotion();

        // Chỉ bỏ khi đã có một nước không dẫn tới bị mate; không bỏ nước chiếu.
        if (futility_value != VALUE_INF && quiet && best > -VALUE_MATE_IN_MAX_PLY &&
            !pos.in_check()) {
            pos.unmake_move();
            best = std::max(best, futility_value);  // giữ upper bound trung thực cho TT
            continue;
        }

        // LMR: nước yên tĩnh, xếp muộn được search nông hơn trước.
        int r = 0;
        if (options.lmr && depth >= 3 && legal > 3 && quiet && !in_check && m != tt_move &&
            m != killers_[ply][0] && m != killers_[ply][1] && !pos.in_check()) {  // không chiếu
            r = lmr_[std::min(depth, 63)][std::min(legal, 63)] - (pv_node ? 1 : 0);
            r = std::clamp(r, 0, depth - 2);
        }

        // PVS: nước đầu dùng cửa sổ đầy đủ, các nước sau chỉ cần chứng minh <= alpha.
        Value score = VALUE_DRAW;
        bool full_window = legal == 1 || (!options.pvs && r == 0);
        if (!full_window) {
            score = -negamax(pos, -alpha - 1, -alpha, depth - 1 - r, ply + 1);
            // Re-search 1: nước bị giảm depth lại vượt alpha.
            if (r > 0 && options.pvs && score > alpha)
                score = -negamax(pos, -alpha - 1, -alpha, depth - 1, ply + 1);
            // Re-search 2: cửa sổ đầy đủ, depth đầy đủ.
            full_window = score > alpha && (!options.pvs || score < beta);
        }
        if (full_window) score = -negamax(pos, -beta, -alpha, depth - 1, ply + 1);
        pos.unmake_move();
        if (stopped_) return VALUE_DRAW;

        if (score > best) {
            best = score;
            if (score > alpha) {
                alpha = score;
                best_move = m;
                update_pv(m, ply);
                if (ply == 0) root_best_ = m;
                if (alpha >= beta) {
                    if (quiet) update_quiet_stats(us, m, quiets, quiet_count, depth, ply);
                    break;
                }
            }
        }
        if (quiet && quiet_count < 64) quiets[quiet_count++] = m;
    }

    if (legal == 0) return in_check ? -VALUE_MATE + ply : VALUE_DRAW;

    const Bound bound = best >= beta        ? BOUND_LOWER
                        : best > alpha_orig ? BOUND_EXACT
                                            : BOUND_UPPER;
    tt_.store(key, best_move, to_tt(best, ply), depth, bound);
    return best;
}

Value Searcher::qsearch(Position& pos, Value alpha, Value beta, int ply) {
    pv_length_[ply] = ply;
    ++nodes_;
    if (should_stop()) return VALUE_DRAW;
    seldepth_ = std::max(seldepth_, ply);

    if (pos.is_repetition()) return VALUE_DRAW;
    if (ply >= MAX_PLY - 1) return evaluate(pos);

    const Key key = pos.key();
    Move tt_move = Move::none();
    if (const TTEntry* e = tt_.probe(key)) {
        tt_move = e->move;
        const Value score = from_tt(e->score, ply);
        if (tt_cutoff(*e, score, alpha, beta)) return score;
    }

    const bool in_check = pos.in_check();
    const Value alpha_orig = alpha;
    Value best = -VALUE_INF;
    if (!in_check) {
        best = evaluate(pos);  // stand pat
        if (best >= beta) return best;
        alpha = std::max(alpha, best);
    }

    // Đang bị chiếu: xét mọi nước thoát chiếu. Ngược lại: ăn quân và phong Hậu.
    MoveList list;
    generate_pseudo_legal(pos, list);
    int scores[MAX_MOVES];
    score_moves(pos, list, scores, tt_move, ply);

    Move best_move = Move::none();
    int legal = 0;
    for (int i = 0; i < list.size(); ++i) {
        const Move m = pick_move(list, scores, i);
        if (!in_check) {
            const bool noisy = m.is_promotion() ? m.promotion_type() == QUEEN : m.is_capture();
            if (!noisy) continue;
        }
        if (!pos.make_move(m)) continue;
        ++legal;
        const Value score = -qsearch(pos, -beta, -alpha, ply + 1);
        pos.unmake_move();
        if (stopped_) return VALUE_DRAW;

        if (score > best) {
            best = score;
            if (score > alpha) {
                alpha = score;
                best_move = m;
                update_pv(m, ply);
                if (alpha >= beta) break;
            }
        }
    }

    if (in_check && legal == 0) return -VALUE_MATE + ply;

    const Bound bound = best >= beta        ? BOUND_LOWER
                        : best > alpha_orig ? BOUND_EXACT
                                            : BOUND_UPPER;
    tt_.store(key, best_move, to_tt(best, ply), 0, bound);
    return best;
}

void Searcher::report(int depth, Value score) const {
    if (!out_) return;
    const std::int64_t ms = elapsed_ms();
    std::string s = "info depth " + std::to_string(depth) +
                    " seldepth " + std::to_string(seldepth_) + " score ";
    if (std::abs(score) >= VALUE_MATE_IN_MAX_PLY) {
        const int moves = score > 0 ? (VALUE_MATE - score + 1) / 2 : -(VALUE_MATE + score) / 2;
        s += "mate " + std::to_string(moves);
    } else {
        s += "cp " + std::to_string(score);
    }
    s += " nodes " + std::to_string(nodes_) +
         " nps " + std::to_string(nodes_ * 1000 / static_cast<std::uint64_t>(std::max<std::int64_t>(1, ms))) +
         " hashfull " + std::to_string(tt_.hashfull()) +
         " time " + std::to_string(ms) + " pv";
    for (int i = 0; i < pv_length_[0]; ++i) s += ' ' + to_uci(pv_[0][i]);
    out_(s);
}

}  // namespace chess
