#include "uci.hpp"

#include <algorithm>
#include <iostream>
#include <new>
#include <sstream>

#include "movegen.hpp"
#include "perft.hpp"

namespace chess {

namespace {

// Đọc một số; trả về false nếu thiếu hoặc sai định dạng.
template <typename T>
bool read(std::istringstream& is, T& out) {
    T value{};
    if (is >> value) {
        out = value;
        return true;
    }
    is.clear();
    return false;
}

}  // namespace

Uci::Uci() : searcher_([this](const std::string& s) { send(s); }) {}

void Uci::loop(std::istream& in) {
    std::string line;
    while (std::getline(in, line))
        if (!execute(line)) break;
    stop_search();  // quit hoặc EOF
}

bool Uci::execute(const std::string& line) {
    std::istringstream is(line);
    std::string cmd;
    is >> cmd;

    if (cmd == "uci") {
        send("id name MyEngine 0.1\nid author you\n"
             "option name Hash type spin default 16 min 1 max 4096\n"
             "option name Clear Hash type button\n"
             "option name Move Overhead type spin default 30 min 0 max 5000\n"
             "option name UseAspiration type check default false\n"
             "option name UsePVS type check default false\n"
             "option name UseNMP type check default false\n"
             "option name UseLMR type check default false\n"
             "option name UseRFP type check default false\n"
             "option name UseFutility type check default false\n"
             // @options
             "uciok");
    } else if (cmd == "isready") {
        send("readyok");  // phải trả lời cả khi đang search
    } else if (cmd == "ucinewgame") {
        stop_search();
        pos_.set_startpos();
        searcher_.clear();
    } else if (cmd == "setoption") {
        stop_search();
        cmd_setoption(is);
    } else if (cmd == "position") {
        stop_search();
        cmd_position(is);
    } else if (cmd == "go") {
        cmd_go(is);
    } else if (cmd == "stop") {
        stop_search();
    } else if (cmd == "d") {  // lệnh debug, ngoài chuẩn UCI
        std::ostringstream os;
        pos_.print_ascii(os);
        send(os.str());
    } else if (cmd == "bench") {  // ngoài chuẩn UCI
        int depth = 0;
        cmd_bench(read(is, depth) && depth > 0 && depth < MAX_PLY ? depth : 7);
    } else if (cmd == "quit") {
        return false;
    } else if (!cmd.empty()) {
        send("info string unknown command: " + cmd);
    }
    return true;
}

void Uci::cmd_position(std::istringstream& is) {
    std::string token, fen;
    is >> token;

    if (token == "startpos") {
        fen = START_FEN;
        is >> token;  // "moves" nếu có
    } else if (token == "fen") {
        while (is >> token && token != "moves") {
            if (!fen.empty()) fen += ' ';
            fen += token;
        }
    }
    if (fen.empty()) {
        send("info string invalid position command");
        return;
    }

    // Dựng trên bản sao: lệnh lỗi thì giữ nguyên thế cờ cũ.
    Position pos;
    if (!pos.parse_fen(fen)) {
        send("info string invalid fen: " + fen);
        return;
    }
    if (token == "moves") {
        while (is >> token) {
            const Move m = parse_uci_move(pos, token);
            if (m == Move::none() || !pos.make_move(m)) {
                send("info string illegal move: " + token);
                return;
            }
            // Sau nước không đảo ngược, lịch sử cũ không còn ảnh hưởng tới lặp thế cờ.
            // Nạp lại FEN để giải phóng undo stack.
            if (pos.halfmove_clock() == 0) {
                [[maybe_unused]] const bool ok = pos.parse_fen(pos.fen());
                assert(ok);
            } else if (pos.halfmove_clock() >= MAX_HISTORY - MAX_PLY) {
                send("info string move list too long");
                return;
            }
        }
    }
    pos_ = pos;
}

void Uci::cmd_setoption(std::istringstream& is) {
    std::string token, name, value;
    is >> token;  // "name"
    while (is >> token && token != "value") name += (name.empty() ? "" : " ") + token;
    is >> value;

    if (name == "Clear Hash") {
        searcher_.clear();
        return;
    }
    if (name == "UseAspiration") {
        searcher_.options.aspiration = value == "true";
        return;
    }
    if (name == "UsePVS") {
        searcher_.options.pvs = value == "true";
        return;
    }
    if (name == "UseNMP") {
        searcher_.options.nmp = value == "true";
        return;
    }
    if (name == "UseLMR") {
        searcher_.options.lmr = value == "true";
        return;
    }
    if (name == "UseRFP") {
        searcher_.options.rfp = value == "true";
        return;
    }
    if (name == "UseFutility") {
        searcher_.options.futility = value == "true";
        return;
    }
    // @setflags
    std::istringstream number(value);
    long long n = 0;
    if (!(number >> n)) return;

    if (name == "Hash") {
        const auto mb = static_cast<std::size_t>(std::clamp(n, 1LL, 4096LL));
        try {
            searcher_.set_hash(mb);
        } catch (const std::bad_alloc&) {
            searcher_.set_hash(16);
            send("info string not enough memory, Hash reset to 16");
        }
    } else if (name == "Move Overhead") {
        searcher_.set_move_overhead(static_cast<int>(std::clamp(n, 0LL, 5000LL)));
    }
}

void Uci::cmd_go(std::istringstream& is) {
    const auto start = Searcher::Clock::now();
    SearchLimits limits;
    std::string token;

    const auto read_opt = [&is](auto& field) {
        typename std::remove_reference_t<decltype(field)>::value_type v{};
        if (read(is, v)) field = v;
    };

    while (is >> token) {
        if (token == "wtime") read_opt(limits.wtime);
        else if (token == "btime") read_opt(limits.btime);
        else if (token == "winc") read(is, limits.winc);
        else if (token == "binc") read(is, limits.binc);
        else if (token == "movestogo") read_opt(limits.movestogo);
        else if (token == "movetime") read_opt(limits.movetime);
        else if (token == "depth") read_opt(limits.depth);
        else if (token == "nodes") read_opt(limits.nodes);
        else if (token == "infinite") limits.infinite = true;
        else if (token == "perft") {
            int depth = 0;
            if (read(is, depth) && depth > 0 && depth < MAX_PLY) cmd_perft(depth);
            else send("info string invalid perft depth");
            return;
        }
    }
    start_search(limits, start);
}

// Chạy đồng bộ trên luồng UCI (giống Stockfish): không ngắt được bằng "stop",
// nhưng `echo "go perft 6" | engine` luôn chạy đến hết.
void Uci::cmd_perft(int depth) {
    stop_search();
    std::ostringstream os;
    const std::uint64_t nodes = divide(pos_, depth, os);
    os << "\nNodes searched: " << nodes;
    send(os.str());
}

// Tổng node ở depth cố định: "chữ ký" để biết một thay đổi có đổi cây search không.
void Uci::cmd_bench(int depth) {
    static constexpr std::string_view FENS[] = {
        START_FEN,
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
    };
    stop_search();
    stop_.store(false);
    SearchLimits limits;
    limits.depth = depth;
    std::uint64_t total = 0;
    for (const std::string_view fen : FENS) {
        if (!search_pos_.parse_fen(fen)) continue;
        searcher_.clear();
        searcher_.think(search_pos_, limits, stop_);
        total += searcher_.nodes();
    }
    searcher_.clear();
    send("bench nodes " + std::to_string(total));
}

void Uci::start_search(const SearchLimits& limits, Searcher::Clock::time_point start) {
    stop_search();
    // Reset cờ TRƯỚC khi tạo luồng để không ghi đè một lệnh stop đến sớm.
    stop_.store(false);
    search_pos_ = pos_;
    search_thread_ = std::thread([this, limits, start] {
        const Move best = searcher_.think(search_pos_, limits, stop_, start);
        send("bestmove " + to_uci(best));
    });
}

void Uci::stop_search() {
    stop_.store(true);
    if (search_thread_.joinable()) search_thread_.join();
}

void Uci::send(std::string_view msg) {
    const std::lock_guard lock(output_mutex_);
    std::cout << msg << std::endl;
}

}  // namespace chess
