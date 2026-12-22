#pragma once

#include "board.hpp"

#include <atomic>
#include <chrono>
#include <functional>

namespace chess {

constexpr int Mate = 30000;
constexpr int MaxPly = 100;
constexpr int MaxDepth = 64;
using History = std::vector<std::uint64_t>;

struct Limits {
    int depth = MaxDepth;
    std::uint64_t nodes = 0;
    int softMs = -1; // пора перестать начинать новые итерации
    int hardMs = -1; // пора прервать даже текущую итерацию
    bool infinite = false;
    bool gameClock = false; // турнирная партия без дополнительных лимитов поиска
    bool restricted = false;
    std::vector<Move> allowed;
};

struct Result {
    Move best;
    int score = 0;
    int depth = 0;
    std::uint64_t nodes = 0;
    int ms = 0;
    std::vector<Move> pv; // principal variation — ожидаемое продолжение
};

bool repeated(const Board& board, const History& previous);
int mateDistance(int score);

class Search {
public:
    using Reporter = std::function<void(const Result&)>;
    explicit Search(int megabytes = 16);
    void clear();
    void resize(int megabytes);
    Result run(const Board& root, const History& previous, const Limits& limits,
               const std::atomic<bool>& stop, const Reporter& report = {});

private:
    enum class Bound { Exact, Lower, Upper };
    struct Entry {
        std::uint64_t key = 0;
        Move best;
        int score = 0;
        int depth = -1;
        Bound bound = Bound::Exact;
    };
    std::vector<Entry> table;
    Move killers[MaxPly][2]{};
    int historyScore[2][128][128]{};

    using Clock = std::chrono::steady_clock;
    Clock::time_point start;
    Limits limits;
    const std::atomic<bool>* stop = nullptr;
    bool aborted = false;
    std::uint64_t nodes = 0;
    History path;
    Move rootBest;
    int iterationDepth = 0;

    int elapsed() const;
    bool interrupted();
    int negamax(const Board& board, int depth, int ply, int alpha, int beta,
                bool canSkip = true);
    int priority(const Board& board, Move move, Move hint, int ply) const;
    std::vector<Move> variation(Board board, int depth) const;
};

} // namespace chess
