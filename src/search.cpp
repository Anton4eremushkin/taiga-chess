#include "search.hpp"
#include "evaluate.hpp"

#include <algorithm>
#include <cstdlib>

namespace chess {
namespace {

constexpr int Infinity = 32000;

// Для повторения счётчик полуходов не важен, но для кэша важен.
// При 99 полуходах до ничьей может остаться всего один тихий ход.
std::uint64_t cacheKey(const Board& board) {
    return board.key() ^ (0x9e3779b97f4a7c15ULL * board.halfmoves());
}

// В дереве расстояние до мата отсчитываем от корня. В таблице — от
// сохранённой позиции: к ней можно прийти и на другом полуходе.
int adjustMate(int score, int offset) {
    if (score >= Mate - MaxPly) return score + offset;
    if (score <= -Mate + MaxPly) return score - offset;
    return score;
}

bool allowed(const Limits& limits, Move move) {
    const auto& list = limits.allowed;
    return !limits.restricted || std::find(list.begin(), list.end(), move) != list.end();
}

struct RankedMove {
    Move move;
    int priority;
};

} // namespace

int mateDistance(int score) {
    int moves = (Mate - std::abs(score) + 1) / 2;
    return score > 0 ? moves : -moves;
}

bool repeated(const Board& board, const History& previous) {
    // В previous нет самой текущей позиции. Ищем два предыдущих появления
    // с тем же цветом хода. До взятия или движения пешки смотреть бессмысленно.
    int matches = 0;
    int count = static_cast<int>(previous.size());
    for (int back = 2; back <= std::min(board.halfmoves(), count); back += 2)
        if (previous[count - back] == board.key() && ++matches == 2) return true;
    return false;
}

Search::Search(int megabytes) { resize(megabytes); }

void Search::resize(int megabytes) {
    table.assign(std::size_t(megabytes) * 1024 * 1024 / sizeof(Entry), Entry{});
}

void Search::clear() {
    std::fill(table.begin(), table.end(), Entry{});
    for (auto& pair : killers) pair[0] = pair[1] = {};
    for (auto& color : historyScore)
        for (auto& row : color)
            for (int& score : row) score = 0;
}

int Search::elapsed() const {
    return int(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
}

bool Search::interrupted() {
    // Чтение часов заметно дороже проверки флага. Проверяем время блоками.
    if (stop->load() || (limits.nodes && nodes >= limits.nodes)
        || (limits.hardMs >= 0 && nodes % 256 == 0 && elapsed() >= limits.hardMs))
        aborted = true;
    return aborted;
}

int Search::priority(const Board& board, Move move, Move hint, int ply) const {
    if (move == hint) return 1000000;
    int victim = board.victim(move);
    if (victim || move.promotion) {
        // MVV-LVA: в первую очередь берём дорогую фигуру дешёвой.
        int attacker = std::abs(board.at(move.from));
        int order = 16 * (value[victim] + value[move.promotion]) - value[attacker];
        // При равноценном обмене или взятии более дорогой фигуры
        // ответное взятие обычно не опасно. SEE нужен в остальных случаях.
        if (!move.promotion && attacker != King && value[attacker] > value[victim]
            && exchange(board, move) < 0) return order - 100000;
        return 100000 + order;
    }
    if (move == killers[ply][0]) return 90000;
    if (move == killers[ply][1]) return 80000;
    return historyScore[indexOf(board.turn())][move.from][move.to];
}

int Search::negamax(const Board& board, int depth, int ply, int alpha, int beta, bool canSkip) {
    if (interrupted()) return 0;
    ++nodes;
    bool check = board.inCheck();
    if (ply && (board.halfmoves() >= 100 || repeated(board, path) || board.insufficientMaterial())) {
        // Если сотый полуход поставил мат, партия уже закончилась матом.
        if (check && board.legalMoves().empty()) return -Mate + ply;
        return 0;
    }
    if (ply >= MaxPly - 1) {
        if (board.legalMoves().empty()) return check ? -Mate + ply : 0;
        return evaluate(board);
    }

    // На основной линии продлеваем расчёт при шахе. Ограничим новое
    // положение горизонта двумя полуходами сверх глубины итерации.
    bool narrow = beta == alpha + 1;
    if (!narrow && check && depth >= 0 && ply + depth < iterationDepth + 2) ++depth;
    bool horizon = depth <= 0;
    int originalAlpha = alpha;
    auto key = cacheKey(board);
    Entry& entry = table[key % table.size()];
    Move hint = ply == 0 ? rootBest : Move{};
    if (ply && entry.key == key && entry.depth >= 0) {
        hint = entry.best;
        if (entry.depth >= depth) {
            int score = adjustMate(entry.score, -ply);
            if (entry.bound == Bound::Exact
                || (entry.bound == Bound::Lower && score >= beta)
                || (entry.bound == Bound::Upper && score <= alpha)) return score;
        }
    }

    // Поиск спокойствия. Вместо остановки в середине размена продолжаем
    // взятия и превращения. Под шахом стоять на месте нельзя: рассматриваем
    // все ответы. При пате оценка материала не имеет значения.
    bool tacticalOnly = horizon && !check;
    int best = tacticalOnly ? evaluate(board) : -Infinity;
    if (tacticalOnly) {
        if (!board.hasLegalMove()) return 0;
        if (best >= beta) return best;
        alpha = std::max(alpha, best);
    }

    // В узком окне нужен ответ на один вопрос: достигает ли оценка beta?
    // С большим запасом на последних уровнях полагаемся на статику.
    // Выше проверим, устоит ли перевес, если отдать ход сопернику.
    // Пропуск опасен в цугцванге, поэтому исключаем пешечные окончания.
    if (narrow && !check && !horizon && std::abs(beta) < Mate - MaxPly
        && board.hasNonPawnMaterial()) {
        int estimate = evaluate(board);
        if (depth <= 2 && estimate - 120 * depth >= beta)
            return board.hasLegalMove() ? estimate - 120 * depth : 0;
        if (canSkip && depth >= 3 && estimate >= beta && board.hasLegalMove()) {
            int score = -negamax(board.skipTurn(), depth - 3, ply + 1, -beta, 1 - beta, false);
            if (aborted) return 0;
            if (score >= beta) return beta;
        }
    }

    auto candidates = board.candidates(tacticalOnly);
    std::vector<RankedMove> moves;
    moves.reserve(candidates.size());
    for (Move move : candidates) {
        if (ply == 0 && !allowed(limits, move)) continue;
        moves.push_back({move, priority(board, move, hint, ply)});
    }
    std::sort(moves.begin(), moves.end(), [](const RankedMove& a, const RankedMove& b) {
        return a.priority > b.priority;
    });

    Move bestMove;
    int searched = 0;
    path.push_back(board.key());
    for (const auto& candidate : moves) {
        Move move = candidate.move;
        Board next = board.after(move);
        if (!next.legalAfterMove()) continue;
        // Мелкий выигрыш не перекроет отставание даже с запасом в две пешки.
        // Шахи и превращения опасны независимо от цены взятой фигуры.
        if (tacticalOnly && !move.promotion && !next.inCheck()) {
            if (candidate.priority < 0) continue; // убыточный размен по SEE
            if (best + value[board.victim(move)] + 200 < alpha) continue;
        }
        bool quiet = !move.promotion && !board.victim(move);
        int score;
        if (searched == 0 || horizon) {
            // Соперник максимизирует СВОЮ оценку. Поэтому меняются и знак
            // результата, и порядок границ окна [alpha, beta].
            score = -negamax(next, depth - 1, ply + 1, -beta, -alpha);
        } else {
            // PVS. Сначала достаточно спросить, лучше ли ход текущего лидера
            // хотя бы на единицу. Для поздних тихих ходов экономим ещё
            // один уровень (LMR). Любое улучшение перепроверяем полностью.
            int reduction = 0;
            if (depth >= 3 && searched >= 3 && quiet && !check
                && !next.inCheck() && candidate.priority < 80000)
                reduction = depth >= 5 && searched >= 8 ? 2 : 1;
            score = -negamax(next, depth - 1 - reduction, ply + 1, -alpha - 1, -alpha);
            if (!aborted && score > alpha && (reduction || score < beta))
                score = -negamax(next, depth - 1, ply + 1, -beta, -alpha);
        }
        if (aborted) break;
        ++searched;
        if (score > best) {
            best = score;
            bestMove = move;
        }
        alpha = std::max(alpha, score);
        if (alpha >= beta) {
            // Предыдущий игрок уже может избежать этой ветки. Запоминаем
            // тихий ход, вызвавший отсечение, для похожих позиций.
            if (quiet && !horizon) {
                if (!(move == killers[ply][0])) {
                    killers[ply][1] = killers[ply][0];
                    killers[ply][0] = move;
                }
                int& h = historyScore[indexOf(board.turn())][move.from][move.to];
                h = std::min(60000, h + depth * depth);
            }
            break;
        }
    }
    path.pop_back();
    if (aborted) return 0;
    if (!searched && !tacticalOnly) return check ? -Mate + ply : 0;
    if (!horizon) {
        if (ply == 0) rootBest = bestMove;
        // Выход за окно даёт лишь границу. Запись такой оценки как точной
        // могла бы испортить поиск с другим окном.
        Bound bound = Bound::Exact;
        if (best <= originalAlpha) bound = Bound::Upper;
        if (best >= beta) bound = Bound::Lower;
        if (ply || !limits.restricted)
            entry = {key, bestMove, adjustMate(best, ply), depth, bound};
    }
    return best;
}

std::vector<Move> Search::variation(Board board, int depth) const {
    std::vector<Move> line;
    Move move = rootBest;
    while (move && int(line.size()) < depth) {
        auto legal = board.legalMoves();
        if (std::find(legal.begin(), legal.end(), move) == legal.end()) break;
        line.push_back(move);
        board = board.after(move);
        auto key = cacheKey(board);
        const auto& entry = table[key % table.size()];
        if (entry.key != key) break;
        move = entry.best;
    }
    return line;
}

Result Search::run(const Board& root, const History& previous, const Limits& options,
                   const std::atomic<bool>& signal, const Reporter& report) {
    start = Clock::now();
    limits = options;
    stop = &signal;
    aborted = false;
    nodes = 0;
    path = previous;
    for (auto& color : historyScore)
        for (auto& row : color)
            for (int& score : row) score /= 2;

    Result result;
    auto legal = root.legalMoves();
    for (Move move : legal) {
        if (allowed(limits, move)) {
            result.best = move;
            break;
        }
    }
    if (!result.best) {
        if (legal.empty() && root.inCheck()) result.score = -Mate;
        return result;
    }
    if (root.halfmoves() >= 100 || repeated(root, previous) || root.insufficientMaterial())
        return result;

    // На случай мгновенного stop уже есть легальный запасной ход.
    // Незавершённая итерация никогда не затирает решение предыдущей.
    rootBest = result.best;
    for (int depth = 1; depth <= limits.depth; ++depth) {
        iterationDepth = depth;
        // Aspiration window. На соседних глубинах оценка обычно близка.
        // Узкое окно ускоряет отсечения. При выходе за любую границу
        // знаем только неравенство, поэтому пересчитываем с полным окном.
        int alpha = -Infinity, beta = Infinity;
        if (depth >= 4) {
            alpha = result.score - 40;
            beta = result.score + 40;
        }
        int score = negamax(root, depth, 0, alpha, beta);
        if (!aborted && (score <= alpha || score >= beta))
            score = negamax(root, depth, 0, -Infinity, Infinity);
        if (aborted) break;
        result = {rootBest, score, depth, nodes, elapsed(), variation(root, depth)};
        if (report) report(result);
        if (std::abs(score) >= Mate - MaxPly) break;
        if (limits.softMs >= 0 && (elapsed() >= limits.softMs || legal.size() == 1)) break;
    }
    result.nodes = nodes;
    result.ms = elapsed();
    return result;
}

} // namespace chess
