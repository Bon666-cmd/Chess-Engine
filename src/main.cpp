#include <iostream>

#include "bitboard.hpp"
#include "uci.hpp"

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);  // output được flush tường minh trong Uci::send

    chess::init_bitboards();
    chess::Uci uci;
    uci.loop(std::cin);
}
