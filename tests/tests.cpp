#include "board.hpp"
#include "book.hpp"
#include "evaluate.hpp"
#include "search.hpp"

#include <iostream>
#include <stdexcept>

using namespace chess;

namespace {

void check(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}

Board fen(const std::string& text) {
    auto board = Board::fromFen(text);
    check(bool(board), "Invalid FEN: " + text);
    return *board;
}

Board play(const Board& board, const std::string& text) {
    auto move = board.parseMove(text);
    check(bool(move), "Illegal move: " + text);
    return board.after(*move);
}

void testPerft() {
    // Эталонные числа листьев дерева из https://www.chessprogramming.org/Perft_Results
    struct Example {
        Board board;
        int depth;
        std::uint64_t expected;
    };
    const Example cases[] = {
        {Board::start(), 5, 4865609},
        {fen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"), 4, 4085603},
        {fen("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1"), 4, 43238},
        {fen("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1"), 4, 422333},
        {fen("rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8"), 3, 62379},
        {fen("r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10"), 3, 89890}
    };
    for (const auto& item : cases) {
        auto total = perft(item.board, item.depth);
        std::cout << "perft(" << item.depth << ") = " << total << '\n';
        check(total == item.expected, "Expected " + std::to_string(item.expected));
    }
}

void testRules() {
    check(!Board::fromFen("8/8/8/8/8/8/8/8 w - - 0 1"), "Missing kings");
    check(!Board::start().parseMove("e2e5"), "Triple pawn push");
    auto castle = fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    auto both = play(play(castle, "e1g1"), "e8c8");
    check(both.key() == fen("2kr3r/8/8/8/8/8/8/R4RK1 w - - 2 2").key(), "Castling key");
    check(!fen("k4r2/8/8/8/8/8/8/4K2R w K - 0 1").parseMove("e1g1"), "Castling through check");
    auto ep = fen("7k/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    check(play(ep, "e5d6").key() == fen("7k/8/3P4/8/8/8/8/4K3 b - - 0 1").key(), "En passant");
    auto skipped = ep.skipTurn();
    check(skipped.key() == fen("7k/8/8/3pP3/8/8/8/4K3 b - - 0 1").key(), "Null move clears ep");
    check(!ep.hasNonPawnMaterial() && castle.hasNonPawnMaterial(), "Null move material guard");
    check(skipped.halfmoves() == 0 && skipped.turn() == Black, "Virtual move state");
    check(play(Board::start(), "b1c3").skipTurn().halfmoves() == 0, "Virtual history barrier");
    auto pinned = fen("4r2k/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    check(!pinned.parseMove("e5d6"), "Pinned en passant");
    check(pinned.key() == fen("4r2k/8/8/3pP3/8/8/8/4K3 w - - 0 1").key(), "Impossible ep key");
    auto promote = fen("7k/P7/8/8/8/8/8/4K3 w - - 0 1");
    for (auto move : {"a7a8q", "a7a8r", "a7a8b", "a7a8n"})
        check(play(promote, move).at(square(0, 7)) > Pawn, move);
    check(!promote.parseMove("a7a8"), "Missing promotion piece");

    History history;
    Board board = Board::start();
    for (int round = 1; round <= 2; ++round) {
        for (auto text : {"g1f3", "g8f6", "f3g1", "f6g8"}) {
            history.push_back(board.key());
            board = play(board, text);
        }
        check(repeated(board, history) == (round == 2), "Threefold repetition");
    }
    check(fen("7k/8/8/8/8/8/8/2B1K3 w - - 0 1").insufficientMaterial(), "Lone bishop");
    check(evaluate(Board::start()) == 8, "Evaluation symmetry");
}

void testBook() {
    OpeningBook book; // конструктор проверяет каждый ход всех вариантов
    check(book.lookup(Board::start()).uci() == "e2e4", "Book first move");
    check(book.lookup(play(Board::start(), "d2d4")).uci() == "d7d5", "Book reply");
    check(!book.lookup(play(Board::start(), "a2a3")), "Out of book");
    Board transposed = Board::start();
    for (auto text : {"g1f3", "e7e5", "e2e4"}) transposed = play(transposed, text);
    check(book.lookup(transposed).uci() == "b8c6", "Book transposition");
}

void testExchange() {
    auto see = [](const Board& board, const std::string& text) {
        auto move = board.parseMove(text);
        check(bool(move), "Invalid capture " + text);
        return exchange(board, *move);
    };
    auto trap = fen("3r3k/8/8/3p4/8/8/3Q4/4K3 w - - 0 1");
    check(see(trap, "d2d5") == value[Pawn] - value[Queen], "Poisoned pawn");
    auto pinned = fen("4k3/8/4p3/3p4/8/8/3Q4/4R1K1 w - - 0 1");
    check(see(pinned, "d2d5") == value[Pawn], "Pinned defender");
    auto battery = fen("3r3k/8/8/3p4/8/8/3R4/3R2K1 w - - 0 1");
    check(see(battery, "d2d5") == value[Pawn], "X-ray recapture");
    auto ep = fen("3r3k/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    check(see(ep, "e5d6") == 0, "Equal en passant exchange");
    auto promote = fen("1r5k/P7/8/8/8/8/8/4K3 w - - 0 1");
    check(see(promote, "a7b8q") == value[Rook] + value[Queen] - value[Pawn], "Promotion gain");

    for (const Board& board : {Board::start(), trap, pinned, battery, ep, promote,
                              fen("7k/5K2/6Q1/8/8/8/8/8 b - - 0 1")}) {
        std::vector<Move> expected;
        for (auto m : board.candidates())
            if (m.promotion || board.victim(m)) expected.push_back(m);
        check(board.candidates(true) == expected, "Tactical move generation");
        check(board.hasLegalMove() == !board.legalMoves().empty(), "Fast stalemate check");
    }
}

void testEvaluation() {
    auto white = fen("7k/8/3P4/2K5/8/8/8/8 w - - 0 1");
    auto black = fen("8/8/8/8/2k5/3p4/8/7K b - - 0 1");
    check(evaluate(white) == evaluate(black), "Mirrored passed pawns");
    auto far = fen("7k/8/3P4/8/8/2K5/8/8 w - - 0 1");
    check(evaluate(white) > evaluate(far), "King supporting passed pawn");
    auto close = fen("7k/8/5K2/8/8/8/8/R7 w - - 0 1");
    auto distant = fen("7k/8/8/8/8/2K5/8/R7 w - - 0 1");
    check(evaluate(close) > evaluate(distant), "King helps rook");
}

void testSearch() {
    Search search(1);
    Limits limits;
    limits.depth = 4;
    std::atomic<bool> stop{false};
    auto solve = [&](const Board& b) { return search.run(b, {}, limits, stop); };

    Board foolsMate = Board::start();
    for (auto text : {"f2f3", "e7e5", "g2g4"}) foolsMate = play(foolsMate, text);
    auto win = solve(foolsMate);
    check(win.best.uci() == "d8h4" && win.score == Mate - 1, "Find mate in one");
    auto loss = solve(foolsMate.after(win.best));
    check(!loss.best && loss.score == -Mate, "Checkmate");
    auto pat = solve(fen("7k/5K2/6Q1/8/8/8/8/8 b - - 0 1"));
    check(!pat.best && pat.score == 0, "Stalemate");
    auto draw = solve(fen("7k/8/8/8/8/8/8/R3K3 w - - 100 80"));
    check(draw.best && draw.score == 0, "Fifty-move rule");
    auto hanging = solve(fen("4k3/8/8/3q4/8/8/3R4/4K3 w - - 0 1"));
    check(hanging.best.uci() == "d2d5", "Take free queen");
    // Взятие на d4 из партии против Stockfish. После отступления ферзя
    // у чёрных есть вилка на b3. Проверяем и сохранение тактики после правок.
    auto fork = solve(fen("r1bqr1k1/ppp2ppp/2n2n2/3p4/1b1P3B/P1N1P3/1PQ2PPP/R3KBNR b KQ - 0 6"));
    check(fork.best.uci() == "c6d4", "Find Nxd4 in the Queen's Gambit");
    limits.nodes = 150;
    auto limited = solve(Board::start());
    check(limited.nodes <= 150 && limited.depth > 0 && limited.best, "Node budget");
    stop = true;
    auto stopped = solve(Board::start());
    check(stopped.best && !stopped.depth, "Emergency fallback");
}

} // namespace

int main() {
    try {
        testPerft();
        testRules();
        testBook();
        testExchange();
        testEvaluation();
        testSearch();
        std::cout << "All tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
