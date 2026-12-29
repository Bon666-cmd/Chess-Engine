#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "position.hpp"
#include "types.hpp"

namespace chess {

enum Bound : std::uint8_t { BOUND_NONE, BOUND_UPPER, BOUND_LOWER, BOUND_EXACT };

struct TTEntry {
    Key key;
    Move move;
    std::int16_t score;
    std::uint8_t depth;
    std::uint8_t bound;
    std::uint8_t generation;
};

class TranspositionTable {
public:
    static constexpr int CLUSTER_SIZE = 4;

    void resize(std::size_t mb);  // cấp phát; không gọi khi đang search
    void clear();
    void new_search() { ++generation_; }
    const TTEntry* probe(Key key) const;
    void store(Key key, Move move, Value score, int depth, Bound bound);
    int hashfull() const;  // phần nghìn, ước lượng

private:
    struct Cluster {
        TTEntry entries[CLUSTER_SIZE];
    };
    std::vector<Cluster> table_;
    std::size_t mask_ = 0;
    std::uint8_t generation_ = 0;
};

// Mỗi kỹ thuật một cờ (mặc định tắt) để đo SPRT độc lập trên cùng một binary.
struct SearchOptions {
    bool aspiration = false;
    bool pvs = false;
    bool nmp = false;
    bool lmr = false;
    bool rfp = false;
    bool futility = false;
    // @flags
};

class Searcher {
public:
    using Clock = std::chrono::steady_clock;
    using Output = std::function<void(const std::string&)>;

    explicit Searcher(Output out = {});

    SearchOptions options;

    void set_hash(std::size_t mb) { tt_.resize(mb); }
    void set_move_overhead(int ms) { overhead_ = ms; }
    void clear();  // ucinewgame

    // Trả về nước tốt nhất, hoặc Move::none() nếu không còn nước hợp lệ.
    // pos được khôi phục nguyên trạng khi hàm trả về.
    Move think(Position& pos, const SearchLimits& limits, const std::atomic<bool>& stop,
               Clock::time_point start = Clock::now());

    Value last_score() const { return last_score_; }
    std::uint64_t nodes() const { return nodes_; }

private:
    Value search_root(Position& pos, int depth);
    Value negamax(Position& pos, Value alpha, Value beta, int depth, int ply);
    Value qsearch(Position& pos, Value alpha, Value beta, int ply);

    void score_moves(const Position& pos, const MoveList& list, int* scores,
                     Move tt_move, int ply) const;
    void update_quiet_stats(Color us, Move best, const Move* tried, int tried_count,
                            int depth, int ply);
    void update_pv(Move m, int ply);
    void set_time_limits(const SearchLimits& limits, Color us);
    std::int64_t elapsed_ms() const;
    bool should_stop();
    void report(int depth, Value score) const;

    Output out_;
    TranspositionTable tt_;
    int overhead_ = 30;

    // Trạng thái của một lượt search.
    const std::atomic<bool>* stop_flag_ = nullptr;
    Clock::time_point start_;
    std::int64_t soft_ms_ = -1, hard_ms_ = -1;  // -1: không giới hạn
    std::uint64_t node_limit_ = 0;              // 0: không giới hạn
    std::uint64_t nodes_ = 0;
    int seldepth_ = 0;
    bool stopped_ = false;
    Move root_best_ = Move::none();
    Value last_score_ = 0;

    int lmr_[64][64];  // [depth][số thứ tự nước]
    Move killers_[MAX_PLY][2];
    int history_[COLOR_NB][SQUARE_NB][SQUARE_NB];
    Move pv_[MAX_PLY + 1][MAX_PLY + 1];  // triangular PV table
    int pv_length_[MAX_PLY + 1];
};

}  // namespace chess
