#pragma once

#include <atomic>
#include <iosfwd>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

#include "position.hpp"
#include "search.hpp"
#include "types.hpp"

namespace chess {

class Uci {
public:
    Uci();
    ~Uci() { stop_search(); }
    Uci(const Uci&) = delete;
    Uci& operator=(const Uci&) = delete;

    void loop(std::istream& in);

private:
    bool execute(const std::string& line);  // false khi gặp "quit"
    void cmd_position(std::istringstream& is);
    void cmd_setoption(std::istringstream& is);
    void cmd_go(std::istringstream& is);
    void cmd_perft(int depth);
    void cmd_bench(int depth);
    void start_search(const SearchLimits& limits, Searcher::Clock::time_point start);
    void stop_search();
    void send(std::string_view msg);  // thread-safe, luôn flush

    Position pos_;
    Position search_pos_;  // bản sao riêng cho luồng search
    std::mutex output_mutex_;
    Searcher searcher_;
    std::atomic<bool> stop_{false};
    std::thread search_thread_;
};

}  // namespace chess
