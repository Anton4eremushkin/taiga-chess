#pragma once

#include "board.hpp"

#include <unordered_map>

namespace chess {

class OpeningBook {
public:
    OpeningBook();
    Move lookup(const Board& board) const;

private:
    std::unordered_map<std::uint64_t, Move> moves;
};

} // namespace chess
