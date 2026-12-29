// Kiểm tra eval, search, giới hạn thời gian và việc không cấp phát heap khi search.
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <new>
#include <sstream>
#include <string>

#include "eval.hpp"
#include "search.hpp"

static std::atomic<long> g_allocations{0};
void* operator new(std::size_t n) {
    ++g_allocations;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace chess;

static int failed = 0;
static void check(bool ok, const std::string& name) {
    std::cout << (ok ? "OK   " : "FAIL ") << name << std::endl;
    failed += !ok;
}

// Lật bàn cờ và đổi màu: eval theo bên sắp đi phải giữ nguyên.
static std::string mirror(const std::string& fen) {
    std::istringstream is(fen);
    std::string board, side, castling, ep;
    is >> board >> side >> castling >> ep;
    const auto swap_case = [](std::string s) {
        for (char& c : s)
            if (std::isalpha(static_cast<unsigned char>(c))) c = static_cast<char>(c ^ 32);
        return s;
    };
    std::string flipped, row;
    std::istringstream rows(board);
    while (std::getline(rows, row, '/'))
        flipped = swap_case(row) + (flipped.empty() ? "" : "/") + flipped;
    return flipped + (side == "w" ? " b " : " w ") +
           (castling == "-" ? castling : swap_case(castling)) + " -";
}

int main() {
    init_bitboards();
    static Searcher searcher;  // không có output: không tạo chuỗi nào
    static Position pos;
    std::atomic<bool> stop{false};

    for (const char* fen : {
             "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
             "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
             "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10"}) {
        Position a, b;
        const bool ok = a.parse_fen(fen) && b.parse_fen(mirror(fen));
        check(ok && evaluate(a) == evaluate(b), std::string("eval symmetry ") + fen);
    }

    const auto run = [&](const char* fen, int depth) {
        if (!pos.parse_fen(fen)) return Move::none();
        searcher.clear();
        SearchLimits limits;
        limits.depth = depth;
        return searcher.think(pos, limits, stop);
    };

    Move m = run("6k1/5ppp/8/8/8/8/8/R3K3 w - - 0 1", 3);
    check(to_uci(m) == "a1a8" && searcher.last_score() == VALUE_MATE - 1, "mate in 1");

    m = run("r2qkb1r/pp2nppp/3p4/2pNN1B1/2BnP3/3P4/PPP2PPP/R2bK2R w KQkq - 1 1", 5);
    check(to_uci(m) == "d5f6" && searcher.last_score() == VALUE_MATE - 3, "mate in 2");

    m = run("4k3/8/8/3q4/8/8/8/3RK3 w - - 0 1", 4);
    check(to_uci(m) == "d1d5", "hanging queen");

    m = run("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1", 4);
    check(m == Move::none(), "stalemate has no move");

    // Giới hạn node và thời gian.
    pos.set_startpos();
    SearchLimits nodes;
    nodes.nodes = 5000;
    m = searcher.think(pos, nodes, stop);
    check(m != Move::none() && searcher.nodes() <= 5000, "node limit");

    const auto timed = [&](const SearchLimits& limits, int max_ms, const char* name) {
        const long before_alloc = g_allocations.load();
        const auto start = Searcher::Clock::now();
        const Move best = searcher.think(pos, limits, stop, start);
        const long allocated = g_allocations.load() - before_alloc;  // trước mọi std::string
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            Searcher::Clock::now() - start).count();
        check(best != Move::none() && ms <= max_ms,
              std::string(name) + " (" + std::to_string(ms) + " ms)");
        return allocated;
    };
    SearchLimits movetime;
    movetime.movetime = 500;
    const long allocations = timed(movetime, 500, "movetime 500");
    SearchLimits low;
    low.wtime = 100;
    low.btime = 100;
    timed(low, 100, "wtime 100");

    check(allocations == 0, "no allocation in search (" + std::to_string(allocations) + ")");

    stop = true;
    SearchLimits inf;
    inf.infinite = true;
    timed(inf, 50, "stop already set");

    std::cout << (failed ? "FAILED" : "ALL PASSED") << std::endl;
    return failed != 0;
}
