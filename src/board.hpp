#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace chess {

constexpr int White = 1, Black = -1;
enum Piece { Empty, Pawn, Knight, Bishop, Rook, Queen, King };

// В каждой строке 8 игровых клеток и 8 пустых мест до следующей строки.
// У a1 индекс 0, у h1 — 7, у a2 — 16. Для выхода за край достаточно
// проверить два бита (0x88), даже если конь прыгнул сразу через две клетки.
constexpr int square(int file, int rank) { return 16 * rank + file; }
constexpr int fileOf(int sq) { return sq % 16; }
constexpr int rankOf(int sq) { return sq / 16; }
constexpr bool onBoard(int sq) { return (sq & 0x88) == 0; }
constexpr int indexOf(int side) { return side == White ? 0 : 1; }

inline constexpr int knightSteps[] = {33, 31, 18, 14, -33, -31, -18, -14};
inline constexpr int directions[] = {1, -1, 16, -16, 15, -15, 17, -17};

struct Move {
    int from = 0;
    int to = 0;
    int promotion = Empty;

    bool operator==(Move other) const {
        return from == other.from && to == other.to && promotion == other.promotion;
    }
    explicit operator bool() const { return from != to; }
    std::string uci() const;
};

class Board {
public:
    static Board start();
    static std::optional<Board> fromFen(const std::string& fen);

    int turn() const { return side; }
    int at(int sq) const { return cells[sq]; }
    int king(int color) const { return kings[indexOf(color)]; }
    int halfmoves() const { return clock; }
    std::uint64_t key() const { return hash; }

    bool attacked(int sq, int by) const;
    bool inCheck() const { return attacked(king(side), -side); }
    bool insufficientMaterial() const;
    int victim(Move move) const;

    // Кандидаты учитывают геометрию фигур. Для проверки связок и шахов
    // достаточно посмотреть, уцелел ли наш король после хода.
    std::vector<Move> candidates(bool tacticalOnly = false) const;
    bool hasLegalMove() const;
    Move cheapestCapture(int target) const; // повторное взятие на занятом поле
    Board after(Move move) const;  // только для ходов из candidates()
    Board skipTurn() const;  // мысленный пропуск хода только внутри поиска
    bool hasNonPawnMaterial() const;
    bool legalAfterMove() const { return !attacked(king(-side), side); }
    std::vector<Move> legalMoves() const;
    std::optional<Move> parseMove(const std::string& text) const;

private:
    Board() = default;
    std::array<std::int8_t, 128> cells{};
    int kings[2]{};
    int side = White;
    int rights = 0;
    int ep = -1;  // поле назначения при взятии на проходе
    int clock = 0;
    std::uint64_t hash = 0;

    void put(int sq, int piece);
    void setEp(int target);
    void castles(std::vector<Move>& moves) const;
};

std::uint64_t perft(const Board& board, int depth);

} // namespace chess
