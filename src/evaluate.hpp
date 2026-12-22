#pragma once

#include "board.hpp"

namespace chess {

// Единица измерения — сотая доля пешки. Стоимость короля для сортировки
// взятий велика, а в самой оценке два короля взаимно компенсируются.
inline constexpr int value[] = {0, 100, 320, 335, 505, 950, 20000};
int evaluate(const Board& board);
int exchange(const Board& board, Move move);

} // namespace chess
