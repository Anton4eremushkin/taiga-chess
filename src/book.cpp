#include "book.hpp"

#include <sstream>
#include <stdexcept>

namespace chess {
namespace {

// Каждая строка — отдельный вариант от начальной позиции в записи UCI.
// Первое продолжение позиции основное. Остальные строки учат отвечать
// на отклонения соперника. Так при одинаковом вводе ход воспроизводим.
constexpr const char* lines[] = {
    // Итальянская партия, защита двух коней, испанская партия.
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 g8f6 d2d3 d7d6 e1g1 e8g8 f1e1 a7a6",
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 d7d6 d2d4 e5d4 c3d4 c5b6 b1c3",
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 d2d3 g8f6 e1g1 d7d6 c2c3 e8g8",
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 b2b4 c5b4 c2c3 b4a5 d2d4 d7d6",
    "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 d2d3 f8c5 e1g1 d7d6 c2c3 e8g8",
    "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 d2d3 f8e7 e1g1 e8g8 f1e1",
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8e7 d2d4 e5d4 f3d4 g8f6 b1c3",
    "e2e4 e7e5 g1f3 b8c6 f1b5 a7a6 b5a4 g8f6 e1g1 f8e7 f1e1 b7b5 a4b3 d7d6 c2c3 e8g8",
    "e2e4 e7e5 g1f3 b8c6 f1b5 a7a6 b5c6 d7c6 e1g1 f7f6",

    // Шотландская, четыре коня, русская, Филидор, венская и гамбиты.
    "e2e4 e7e5 g1f3 b8c6 d2d4 e5d4 f3d4 g8f6 b1c3 f8b4 d4c6 b7c6",
    "e2e4 e7e5 g1f3 b8c6 d2d4 e5d4 f1c4 g8f6 e1g1 f6e4 f1e1 d7d5",
    "e2e4 e7e5 g1f3 b8c6 b1c3 g8f6 f1b5 f8b4 e1g1 e8g8 d2d3 d7d6",
    "e2e4 e7e5 g1f3 b8c6 b1c3 g8f6 d2d4 e5d4 f3d4 f8b4 d4c6 b7c6",
    "e2e4 e7e5 g1f3 g8f6 f3e5 d7d6 e5f3 f6e4 d2d4 d6d5 f1d3 f8e7 e1g1",
    "e2e4 e7e5 g1f3 d7d6 d2d4 e5d4 f3d4 g8f6 b1c3 f8e7 f1e2",
    "e2e4 e7e5 b1c3 g8f6 f2f4 d7d5 f4e5 f6e4 g1f3 f8e7",
    "e2e4 e7e5 f1c4 g8f6 d2d3 b8c6 g1f3 f8c5",
    "e2e4 e7e5 f2f4 e5f4 g1f3 d7d5 e4d5 g8f6",
    "e2e4 e7e5 d2d4 e5d4 d1d4 b8c6 d4e3 g8f6",
    "e2e4 e7e5 d1h5 b8c6 f1c4 g7g6 h5f3 g8f6",

    // Сицилианская защита. Открытый вариант против трёх основных ответов.
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 a7a6 c1e3 e7e5 d4b3",
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 g7g6 c1e3 f8g7 f2f3",
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 e7e6 f1e2 f8e7 e1g1",
    "e2e4 c7c5 g1f3 b8c6 d2d4 c5d4 f3d4 g8f6 b1c3 e7e5 d4b5 d7d6 c1g5",
    "e2e4 c7c5 g1f3 b8c6 d2d4 c5d4 f3d4 g7g6 c2c4 f8g7 c1e3",
    "e2e4 c7c5 g1f3 e7e6 d2d4 c5d4 f3d4 a7a6 f1d3 f8c5 d4b3",
    "e2e4 c7c5 g1f3 e7e6 d2d4 c5d4 f3d4 b8c6 b1c3 d8c7 c1e3",
    "e2e4 c7c5 g1f3 g7g6 d2d4 c5d4 f3d4 f8g7 b1c3",

    // Французская, Каро-Канн, скандинавская и другие ответы на e4.
    "e2e4 e7e6 d2d4 d7d5 b1c3 g8f6 e4e5 f6d7 f2f4 c7c5 g1f3",
    "e2e4 e7e6 d2d4 d7d5 b1c3 f8b4 e4e5 c7c5 a2a3 b4c3 b2c3",
    "e2e4 e7e6 d2d4 d7d5 b1c3 d5e4 c3e4 b8d7 g1f3",
    "e2e4 c7c6 d2d4 d7d5 e4e5 c8f5 g1f3 e7e6 f1e2 c6c5 e1g1",
    "e2e4 c7c6 d2d4 d7d5 e4e5 c6c5 d4c5 b8c6 g1f3",
    "e2e4 d7d5 e4d5 d8d5 b1c3 d5a5 d2d4 g8f6 g1f3 c7c6 f1c4",
    "e2e4 d7d5 e4d5 d8d5 b1c3 d5d8 d2d4 g8f6 g1f3",
    "e2e4 d7d5 e4d5 g8f6 d2d4 f6d5 g1f3",
    "e2e4 d7d6 d2d4 g8f6 b1c3 g7g6 g1f3 f8g7 f1e2 e8g8 e1g1",
    "e2e4 g7g6 d2d4 f8g7 b1c3 d7d6 g1f3",
    "e2e4 g8f6 e4e5 f6d5 d2d4 d7d6 g1f3",
    "e2e4 b7b6 d2d4 c8b7 f1d3 e7e6 g1f3",

    // Ферзевый гамбит, лондонская система, английское начало и фланговые ходы.
    "d2d4 d7d5 c2c4 e7e6 b1c3 g8f6 c1g5 f8e7 e2e3 e8g8 g1f3 h7h6",
    "d2d4 d7d5 c2c4 e7e6 b1c3 g8f6 c4d5 e6d5 c1g5 f8e7 e2e3 e8g8",
    "d2d4 d7d5 c2c4 e7e6 g1f3 g8f6 b1c3 f8e7 c1f4 e8g8 e2e3 c7c5",
    "d2d4 d7d5 c2c4 e7e6 g1f3 g8f6 g2g3 f8e7 f1g2 e8g8 e1g1 d5c4",
    "d2d4 d7d5 g1f3 g8f6 c2c4 e7e6 b1c3 f8e7",
    "d2d4 d7d5 g1f3 g8f6 c1f4 c7c5 e2e3 b8c6 c2c3 d8b6",
    "d2d4 d7d5 c1f4 g8f6 e2e3 c7c5 c2c3 b8c6 g1f3 d8b6",
    "d2d4 d7d5 e2e3 g8f6 f1d3 c7c5 c2c3 b8c6",
    "d2d4 d7d5 b1c3 g8f6 c1g5 b8d7 e2e3 e7e6",
    "d2d4 d7d5 e2e4 d5e4 b1c3 g8f6 f2f3 e4f3 g1f3 c8f5",
    "c2c4 e7e5 b1c3 g8f6 g2g3 d7d5 c4d5 f6d5 f1g2 d5b6",
    "c2c4 e7e5 g2g3 g8f6 f1g2 d7d5 c4d5 f6d5",
    "c2c4 e7e5 g1f3 e5e4 f3d4 b8c6 d4c6 d7c6",
    "g1f3 d7d5 d2d4 g8f6 c2c4 e7e6",
    "g1f3 d7d5 g2g3 g8f6 f1g2 e7e6 e1g1 f8e7",
    "g1f3 d7d5 c2c4 e7e6 g2g3 g8f6",
    "g2g3 d7d5 f1g2 e7e5 d2d3 g8f6",
    "b2b3 d7d5 c1b2 g8f6 e2e3 c8f5",
    "f2f4 d7d5 g1f3 g8f6 e2e3 g7g6",
    "b1c3 d7d5 e2e4 d5d4 c3e2 e7e5"
};

} // namespace

OpeningBook::OpeningBook() {
    for (const char* line : lines) {
        Board board = Board::start();
        std::istringstream input(line);
        std::string text;
        while (input >> text) {
            auto move = board.parseMove(text);
            if (!move) throw std::logic_error("Invalid book move " + text + " in " + line);
            moves.emplace(board.key(), *move); // emplace сохраняет первый ответ
            board = board.after(*move);
        }
    }
}

Move OpeningBook::lookup(const Board& board) const {
    auto it = moves.find(board.key());
    if (it == moves.end()) return {};
    return board.parseMove(it->second.uci()).value_or(Move{});
}

} // namespace chess
