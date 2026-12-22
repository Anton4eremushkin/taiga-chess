#include "board.hpp"

#include <algorithm>
#include <cstdlib>
#include <random>
#include <sstream>
#include <string_view>

namespace chess {
namespace {

constexpr std::string_view pieces = "kqrbnp.PNBRQK";
constexpr int WK = 1, WQ = 2, BK = 4, BQ = 8;

// Каждой паре «фигура, клетка» сопоставляем 64 случайных бита.
// XOR одного числа дважды отменяет его вклад. Поэтому при ходе достаточно
// обновить изменившиеся клетки. Фиксированный seed даёт повторяемые тесты.
struct Zobrist {
    std::uint64_t piece[13][128]{};
    std::uint64_t castle[16], epFile[8], black;

    Zobrist() {
        std::mt19937_64 random(2026);
        for (int p = 0; p < 13; ++p)
            if (p != King)
                for (auto& value : piece[p]) value = random();
        for (auto& value : castle) value = random();
        for (auto& value : epFile) value = random();
        black = random();
    }
};
const Zobrist keys;

int lostRights(int sq) {
    switch (sq) {
        case 0: return WQ;
        case 4: return WK | WQ;
        case 7: return WK;
        case 112: return BQ;
        case 116: return BK | BQ;
        case 119: return BK;
        default: return 0;
    }
}

std::string nameOf(int sq) {
    return {char('a' + fileOf(sq)), char('1' + rankOf(sq))};
}

} // namespace

std::string Move::uci() const {
    if (!*this) return "0000";
    std::string text = nameOf(from) + nameOf(to);
    if (promotion) text += pieces[King - promotion];
    return text;
}

Board Board::start() {
    return *fromFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

std::optional<Board> Board::fromFen(const std::string& fen) {
    Board board;
    std::istringstream input(fen);
    std::string layout, color, castling, target, extra;
    int number;
    if (!(input >> layout >> color >> castling >> target >> board.clock >> number)
        || input >> extra || board.clock < 0 || number < 1)
        return std::nullopt;

    // FEN перечисляет ряды от восьмого к первому. Цифра задаёт пропуск.
    int rank = 7, file = 0;
    int kingCount[2]{};
    for (char c : layout) {
        if (c == '/') {
            if (file != 8 || rank == 0) return std::nullopt;
            --rank;
            file = 0;
        } else if (c >= '1' && c <= '8') {
            file += c - '0';
            if (file > 8) return std::nullopt;
        } else {
            auto pos = pieces.find(c);
            if (pos == pieces.npos || c == '.' || file >= 8) return std::nullopt;
            int piece = int(pos) - King;
            if (std::abs(piece) == Pawn && (rank == 0 || rank == 7)) return std::nullopt;
            if (std::abs(piece) == King) ++kingCount[piece > 0 ? 0 : 1];
            board.put(square(file++, rank), piece);
        }
    }
    if (file != 8 || rank != 0 || kingCount[0] != 1 || kingCount[1] != 1)
        return std::nullopt;

    if (color == "b") {
        board.side = Black;
        board.hash ^= keys.black;
    } else if (color != "w") return std::nullopt;

    if (castling != "-") {
        for (char c : castling) {
            auto bit = std::string_view("KQkq").find(c);
            if (bit == std::string_view::npos) return std::nullopt;
            board.rights |= 1 << bit;
        }
    }
    board.hash ^= keys.castle[board.rights];
    if (target != "-") {
        if (target.size() != 2 || target[0] < 'a' || target[0] > 'h'
            || target[1] != (board.side == White ? '6' : '3')) return std::nullopt;
        board.setEp(square(target[0] - 'a', target[1] - '1'));
    }
    if (!board.legalAfterMove()) return std::nullopt;
    return board;
}

void Board::put(int sq, int piece) {
    hash ^= keys.piece[King + at(sq)][sq] ^ keys.piece[King + piece][sq];
    cells[sq] = static_cast<std::int8_t>(piece);
    if (piece == King) kings[0] = sq;
    if (piece == -King) kings[1] = sq;
}

void Board::setEp(int target) {
    // Для троекратного повторения важна только РЕАЛЬНАЯ возможность взятия.
    // Например, связанная пешка может не иметь права уйти с вертикали.
    int captured = target - side * 16;
    if (at(target) || at(captured) != -side * Pawn) return;
    for (int from : {captured - 1, captured + 1}) {
        if (!onBoard(from) || at(from) != side * Pawn) continue;
        Board test = *this;
        test.put(from, Empty);
        test.put(captured, Empty);
        test.put(target, side * Pawn);
        if (!test.inCheck()) {
            ep = target;
            hash ^= keys.epFile[fileOf(ep)];
            return;
        }
    }
}

// accept решает, подходит ли найденная фигура. Для проверки шаха достаточно
// первой атаки, для размена нужно ещё исключить связки и сравнить цены.
template<class Accept>
static bool findAttacker(const Board& board, int sq, int by, Accept accept) {
    // Идём от цели к возможным нападающим. Для пешки направление обратное.
    for (int from : {sq - 16 * by - 1, sq - 16 * by + 1})
        if (onBoard(from) && board.at(from) == by * Pawn && accept(from)) return true;
    for (int step : knightSteps)
        if (onBoard(sq + step) && board.at(sq + step) == by * Knight && accept(sq + step)) return true;

    for (int i = 0; i < 8; ++i) {
        int step = directions[i];
        for (int pos = sq + step; onBoard(pos); pos += step) {
            int piece = by * board.at(pos);
            if (!piece) continue;
            bool slider = piece == Queen || piece == (i < 4 ? Rook : Bishop);
            if ((slider || (piece == King && pos == sq + step)) && accept(pos)) return true;
            break;  // первая фигура закрывает луч
        }
    }
    return false;
}

bool Board::attacked(int sq, int by) const {
    return findAttacker(*this, sq, by, [](int) { return true; });
}

Move Board::cheapestCapture(int target) const {
    Move best;
    int cheapest = King + 1; // типы в enum Piece идут в порядке возрастания цены
    findAttacker(*this, target, side, [&](int from) {
        int type = side * at(from);
        if (type >= cheapest) return false;
        bool promotes = type == Pawn && (rankOf(target) == 0 || rankOf(target) == 7);
        Move move{from, target, promotes ? Queen : Empty};
        if (!after(move).legalAfterMove()) return false;
        best = move;
        cheapest = type;
        return type <= Knight; // пешки и кони проверяются первыми
    });
    return best;
}

void Board::castles(std::vector<Move>& moves) const {
    int home = side == White ? 4 : 116;
    if (king(side) != home) return;
    int flags = side == White ? rights : rights >> 2;
    if (!(flags & 3) || inCheck()) return;
    // Начало и промежуточную клетку проверяем здесь. Конечную, как у
    // любого другого хода, проверит legalAfterMove() после перестановки.
    if ((flags & 1) && at(home + 3) == side * Rook && !at(home + 1)
        && !at(home + 2) && !attacked(home + 1, -side))
        moves.push_back({home, home + 2});
    if ((flags & 2) && at(home - 4) == side * Rook && !at(home - 1)
        && !at(home - 2) && !at(home - 3) && !attacked(home - 1, -side))
        moves.push_back({home, home - 2});
}

std::vector<Move> Board::candidates(bool tacticalOnly) const {
    std::vector<Move> moves;
    moves.reserve(tacticalOnly ? 8 : 48);
    for (int from = 0; from < 120; ++from) {
        int piece = side * at(from);
        if (piece <= 0) continue;

        if (piece == Pawn) {
            int step = 16 * side;
            auto addPawn = [&](int to) {
                if (rankOf(to) == 0 || rankOf(to) == 7) {
                    for (int type : {Queen, Knight, Bishop, Rook})
                        moves.push_back({from, to, type});
                } else moves.push_back({from, to});
            };

            bool promotes = rankOf(from) == (side == White ? 6 : 1);
            if ((!tacticalOnly || promotes) && !at(from + step)) {
                addPawn(from + step);
                if (rankOf(from) == (side == White ? 1 : 6) && !at(from + 2 * step))
                    moves.push_back({from, from + 2 * step});
            }
            for (int to : {from + step - 1, from + step + 1})
                if (onBoard(to) && (at(to) * side < 0 || to == ep)) addPawn(to);
            continue;
        }

        // Первые четыре направления прямые, остальные диагональные.
        // Король и конь проходят ровно один шаг соответствующего типа.
        for (int i = piece == Bishop ? 4 : 0; i < (piece == Rook ? 4 : 8); ++i) {
            int step = piece == Knight ? knightSteps[i] : directions[i];
            for (int to = from + step; onBoard(to); to += step) {
                if (side * at(to) > 0) break;
                if (!tacticalOnly || at(to)) moves.push_back({from, to});
                if (at(to) || piece == Knight || piece == King) break;
            }
        }
        if (!tacticalOnly && piece == King) castles(moves);
    }
    return moves;
}

int Board::victim(Move move) const {
    if (move.to == ep && at(move.from) == side * Pawn) return Pawn;
    return std::abs(at(move.to));
}

Board Board::after(Move move) const {
    // Позиция небольшая, без динамической памяти. Копия избавляет от
    // обратного хода и от ошибок восстановления рокировки и взятия на проходе.
    Board next = *this;
    int piece = at(move.from);
    next.clock = piece == side * Pawn || at(move.to) ? 0 : std::min(clock, 100) + 1;
    next.put(move.from, Empty);
    next.put(move.to, move.promotion ? side * move.promotion : piece);

    if (piece == side * Pawn && move.to == ep) next.put(ep - 16 * side, Empty);
    if (piece == side * King && std::abs(move.to - move.from) == 2) {
        bool shortSide = move.to > move.from;
        next.put(move.from + (shortSide ? 3 : -4), Empty);
        next.put(move.from + (shortSide ? 1 : -1), side * Rook);
    }

    // Взятие ладьи на исходной клетке тоже лишает соперника права рокировки.
    next.rights &= ~(lostRights(move.from) | lostRights(move.to));
    next.hash ^= keys.castle[rights] ^ keys.castle[next.rights] ^ keys.black;
    next.side = -side;
    if (ep != -1) next.hash ^= keys.epFile[fileOf(ep)];
    next.ep = -1;
    if (piece == side * Pawn && std::abs(move.to - move.from) == 32)
        next.setEp(move.from + side * 16);
    return next;
}

Board Board::skipTurn() const {
    Board next = *this;
    if (ep != -1) next.hash ^= keys.epFile[fileOf(ep)];
    next.ep = -1;
    next.side = -side;
    next.hash ^= keys.black;
    // Виртуальный ход разрывает цепочку настоящих повторений.
    next.clock = 0;
    return next;
}

bool Board::hasNonPawnMaterial() const {
    for (int sq = 0; sq < 120; ++sq) {
        int piece = side * at(sq);
        if (piece >= Knight && piece <= Queen) return true;
    }
    return false;
}

bool Board::hasLegalMove() const {
    // На границе поиска часто нужен только ответ «есть ли хоть один ход?».
    // Один законный шаг пешкой исключает пат без построения полного списка.
    for (int from = 16; from < 104; ++from) {
        if (at(from) != side * Pawn) continue;
        int to = from + 16 * side;
        if (at(to)) continue;
        bool promotes = rankOf(to) == 0 || rankOf(to) == 7;
        if (after({from, to, promotes ? Queen : Empty}).legalAfterMove()) return true;
    }
    for (Move move : candidates())
        if (after(move).legalAfterMove()) return true;
    return false;
}

std::vector<Move> Board::legalMoves() const {
    auto moves = candidates();
    moves.erase(std::remove_if(moves.begin(), moves.end(), [&](Move move) {
        return !after(move).legalAfterMove();
    }), moves.end());
    return moves;
}

std::optional<Move> Board::parseMove(const std::string& text) const {
    for (Move move : legalMoves())
        if (move.uci() == text) return move;
    return std::nullopt;
}

bool Board::insufficientMaterial() const {
    int knights = 0, colors = 0;
    for (int sq = 0; sq < 120; ++sq) {
        switch (std::abs(at(sq))) {
            case Pawn: case Rook: case Queen: return false;
            case Knight: ++knights; break;
            case Bishop: colors |= 1 << ((rankOf(sq) + fileOf(sq)) % 2); break;
        }
    }
    // Один конь против короля либо на доске только короли и одноцветные слоны.
    return (knights == 1 && !colors) || (!knights && colors != 3);
}

std::uint64_t perft(const Board& board, int depth) {
    if (depth == 0) return 1;
    std::uint64_t total = 0;
    for (Move move : board.candidates()) {
        Board next = board.after(move);
        if (next.legalAfterMove()) total += perft(next, depth - 1);
    }
    return total;
}

} // namespace chess
