#include "evaluate.hpp"

#include <algorithm>
#include <cstdlib>

namespace chess {
namespace {

// Интерполируем две оценки. В начале королю нужен пешечный щит,
// а после разменов ему пора идти в центр и поддерживать свои пешки.
struct Score {
    int middle = 0;
    int ending = 0;

    void add(int side, int mg, int eg) {
        middle += side * mg;
        ending += side * eg;
    }
};

struct Pawns {
    // Крайние столбцы всегда пусты, поэтому у a и h тоже есть два соседа.
    int count[10]{};
    int back[10]{};

    void record(int file, int rank, int side) {
        int f = file + 1;
        if (!count[f] || side * rank < side * back[f]) back[f] = rank;
        ++count[f];
    }

    bool ahead(int f, int rank, int side) const {
        return count[f] && (back[f] - rank) * side > 0;
    }
};

// Одинокий шах обычно легко отразить. Если несколько фигур бьют
// по полям вокруг короля, опасность растёт быстрее числа атакующих.
struct Attack {
    int pieces = 0;
    int points = 0;

    int bonus() const {
        return std::min(200, points * std::min(pieces, 4) * 2);
    }
};

int mobility(const Board& board, int sq, int type, int side, Attack& attack) {
    int count = 0;
    int king = board.king(-side);
    int hits = 0;
    for (int i = type == Bishop ? 4 : 0; i < (type == Rook ? 4 : 8); ++i) {
        int step = type == Knight ? knightSteps[i] : directions[i];
        for (int to = sq + step; onBoard(to); to += step) {
            if (board.at(to) * side > 0) break;
            if (std::abs(fileOf(to) - fileOf(king)) <= 1
                && std::abs(rankOf(to) - rankOf(king)) <= 1) ++hits;
            ++count;
            if (board.at(to) || type == Knight) break;
        }
    }
    if (hits) {
        ++attack.pieces;
        attack.points += std::min(3, hits) * (type == Queen ? 4 : type == Rook ? 3 : 2);
    }
    return count;
}

} // namespace

int evaluate(const Board& board) {
    Score score;
    Pawns pawns[2];
    Attack attacks[2];
    int bishops[2]{};
    int phase = 0;
    constexpr int weight[] = {0, 0, 1, 1, 2, 4, 0};

    // До оценки проходных нужно знать расположение пешек ОБОИХ цветов.
    for (int sq = 0; sq < 120; ++sq) {
        int piece = board.at(sq);
        if (!piece) continue;
        int side = piece > 0 ? White : Black;
        int type = std::abs(piece);
        phase += weight[type];
        if (type == Pawn) pawns[indexOf(side)].record(fileOf(sq), rankOf(sq), side);
        if (type == Bishop) ++bishops[indexOf(side)];
    }

    for (int sq = 0; sq < 120; ++sq) {
        int piece = board.at(sq);
        if (!piece) continue;
        int side = piece > 0 ? White : Black;
        int type = std::abs(piece);
        int x = fileOf(sq), y = rankOf(sq);
        int f = x + 1;
        int rank = side == White ? y : 7 - y;
        int center = std::min(x, 7 - x) + std::min(y, 7 - y); // от 0 до 6
        const Pawns& own = pawns[indexOf(side)];
        const Pawns& enemy = pawns[indexOf(-side)];

        score.add(side, value[type], value[type]);
        int moves = 0;
        if (type >= Knight && type <= Queen)
            moves = mobility(board, sq, type, side, attacks[indexOf(side)]);
        switch (type) {
            case Pawn: {
                int central = (x == 3 || x == 4) && rank >= 3 ? 18 : 0;
                score.add(side, 4 * center + central, 7 * rank);
                // Соседняя пешка защищает нашу по диагонали.
                int behind = sq - side * 16;
                if ((x > 0 && board.at(behind - 1) == side * Pawn)
                    || (x < 7 && board.at(behind + 1) == side * Pawn))
                    score.add(side, 9, 12);
                if (own.count[f] > 1) score.add(side, -9, -14);
                if (!own.count[f - 1] && !own.count[f + 1]) score.add(side, -12, -9);

                // У проходной на пути нет чужой пешки ни на своей вертикали,
                // ни на соседних. Чем ближе превращение, тем дороже такая пешка.
                if (!enemy.ahead(f - 1, y, side) && !enemy.ahead(f, y, side)
                    && !enemy.ahead(f + 1, y, side) && own.count[f] == 1) {
                    constexpr int bonus[] = {0, 4, 8, 18, 38, 80, 145, 0};
                    score.add(side, bonus[rank] / 2, bonus[rank]);
                }
                break;
            }
            case Knight: {
                score.add(side, 9 * center + 4 * moves - 50, 7 * center + 3 * moves - 40);
                if (!rank) score.add(side, -12, 0);
                break;
            }
            case Bishop: {
                score.add(side, 4 * moves + 3 * center - 30, 4 * moves - 18);
                if (!rank) score.add(side, -12, 0);
                break;
            }
            case Rook: {
                if (!own.count[f]) score.add(side, enemy.count[f] ? 12 : 23, 10);
                if (rank == 6) score.add(side, 15, 24);
                score.add(side, 2 * moves - 10, 3 * moves - 16);
                break;
            }
            case Queen:
                score.add(side, moves - 4 * rank - 8, 4 * center + moves - 12);
                break;
            case King: {
                int safety = -10 * rank;
                if (x <= 2 || x >= 6) safety += 25;
                for (int across = -1; across <= 1; ++across) {
                    int shield = sq + side * 16 + across;
                    if (!onBoard(shield)) continue;
                    if (board.at(shield) == side * Pawn) safety += 14;
                    if (!own.count[f + across]) safety -= 16; // открытая для ладьи линия
                }
                score.add(side, safety, 12 * center);
                break;
            }
        }
    }

    for (int side : {White, Black}) {
        if (bishops[indexOf(side)] >= 2) score.add(side, 30, 45);
        score.add(side, attacks[indexOf(side)].bonus(), 0);
    }

    // В начале 4 коня + 4 слона + 4 ладьи × 2 + 2 ферзя × 4 = 24.
    phase = std::min(24, phase);
    int whiteScore = (phase * score.middle + (24 - phase) * score.ending) / 24;
    return board.turn() * whiteScore + 8; // небольшой бонус за право хода
}

} // namespace chess
