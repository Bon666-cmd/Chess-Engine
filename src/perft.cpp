#include "perft.hpp"

#include "movegen.hpp"

namespace chess {

std::uint64_t perft(Position& pos, int depth) {
    if (depth <= 0) return 1;

    MoveList list;
    generate_pseudo_legal(pos, list);

    std::uint64_t nodes = 0;
    for (const Move m : list) {
        if (!pos.make_move(m)) continue;
        nodes += depth == 1 ? 1 : perft(pos, depth - 1);
        pos.unmake_move();
    }
    return nodes;
}

std::uint64_t divide(Position& pos, int depth, std::ostream& os) {
    if (depth <= 0) return 1;

    MoveList list;
    generate_legal(pos, list);

    std::uint64_t total = 0;
    for (const Move m : list) {
        [[maybe_unused]] const bool ok = pos.make_move(m);
        assert(ok);
        const std::uint64_t nodes = perft(pos, depth - 1);
        pos.unmake_move();
        os << to_uci(m) << ": " << nodes << '\n';
        total += nodes;
    }
    return total;
}

}  // namespace chess
