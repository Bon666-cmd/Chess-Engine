// Chạy: perft_suite          (nhanh)
//       perft_suite --full   (sâu thêm 1 ply, lâu hơn nhiều)
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string_view>

#include "bitboard.hpp"
#include "perft.hpp"

namespace {

struct Case {
    const char* name;
    const char* fen;
    int depth;
    std::uint64_t nodes;       // ở depth
    std::uint64_t full_nodes;  // ở depth + 1
};

constexpr Case CASES[] = {
    {"startpos", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     5, 4865609, 119060324},
    {"kiwipete", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
     4, 4085603, 193690690},
    {"cpw-pos3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
     5, 674624, 11030083},
    {"cpw-pos4", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
     4, 422333, 15833292},
    {"cpw-pos5", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
     4, 2103487, 89941194},
    {"cpw-pos6", "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
     4, 3894594, 164075551},
};

}  // namespace

int main(int argc, char** argv) {
    using Clock = std::chrono::steady_clock;
    const bool full = argc > 1 && std::string_view(argv[1]) == "--full";
    chess::init_bitboards();

    int failed = 0;
    std::uint64_t total = 0;
    const auto start = Clock::now();

    for (const Case& c : CASES) {
        chess::Position pos;
        if (!pos.parse_fen(c.fen)) {
            std::cout << "FAIL " << c.name << ": bad FEN\n";
            ++failed;
            continue;
        }
        const int depth = c.depth + (full ? 1 : 0);
        const std::uint64_t expected = full ? c.full_nodes : c.nodes;
        const std::string before = pos.fen();
        const chess::Key key = pos.key();

        const std::uint64_t nodes = chess::perft(pos, depth);
        const bool ok = nodes == expected && pos.fen() == before && pos.key() == key;

        total += nodes;
        failed += !ok;
        std::cout << (ok ? "OK   " : "FAIL ") << c.name << " d" << depth << ": " << nodes
                  << " (expected " << expected << ")" << std::endl;
    }

    const double sec = std::chrono::duration<double>(Clock::now() - start).count();
    std::cout << "nodes " << total << ", " << sec << " s, "
              << static_cast<std::uint64_t>(total / sec / 1e6) << " Mnps\n"
              << (failed ? "FAILED" : "ALL PASSED") << std::endl;
    return failed != 0;
}
