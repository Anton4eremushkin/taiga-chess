#include "search.hpp"
#include "book.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>
#include <utility>

namespace {
using namespace chess;

// На общем турнирном компьютере процесс может ждать своей очереди на CPU.
// Оставляем запас даже на последних ходах длинной блицпартии.
constexpr int DefaultOverhead = 100;

// Интерфейс и поиск могут отвечать одновременно. Блокируем сразу строку,
// иначе readyok может вклиниться в середину сообщения info.
void send(const std::string& text) {
    static std::mutex output;
    std::lock_guard<std::mutex> lock(output);
    std::cout << text << std::endl;
}

void report(const Result& r) {
    std::ostringstream out;
    out << "info depth " << r.depth << " score ";
    if (std::abs(r.score) >= Mate - MaxPly) out << "mate " << mateDistance(r.score);
    else out << "cp " << r.score;
    out << " nodes " << r.nodes << " time " << r.ms
        << " nps " << r.nodes * 1000 / std::max(1, r.ms);
    if (!r.pv.empty()) out << " pv";
    for (Move move : r.pv) out << ' ' << move.uci();
    send(out.str());
}

struct Game {
    Board board = Board::start();
    History previous;
};

std::optional<Game> readPosition(std::istringstream& input) {
    // Разбираем команду целиком во временный объект. Опечатка в последнем
    // ходе не должна оставлять движок с наполовину загруженной партией.
    Game game;
    std::string word;
    input >> word;
    if (word == "fen") {
        std::string fen;
        for (int i = 0; i < 6; ++i) {
            if (!(input >> word)) return std::nullopt;
            fen += word + " ";
        }
        auto parsed = Board::fromFen(fen);
        if (!parsed) return std::nullopt;
        game.board = *parsed;
    } else if (word != "startpos") return std::nullopt;

    if (input >> word && word != "moves") return std::nullopt;
    while (input >> word) {
        auto move = game.board.parseMove(word);
        if (!move) return std::nullopt;
        game.previous.push_back(game.board.key());
        game.board = game.board.after(*move);
    }
    return game;
}

Limits readLimits(std::istringstream& input, const Board& board, int overhead) {
    Limits limits;
    int white = -1, black = -1, winc = 0, binc = 0, moves = 30, fixed = -1;
    bool readingMoves = false;
    bool analysis = false;
    std::string token;
    while (input >> token) {
        if (token == "depth" || token == "nodes" || token == "mate") analysis = true;
        if (token == "wtime") input >> white;
        else if (token == "btime") input >> black;
        else if (token == "winc") input >> winc;
        else if (token == "binc") input >> binc;
        else if (token == "movestogo") input >> moves;
        else if (token == "movetime") input >> fixed;
        else if (token == "infinite") limits.infinite = true;
        else if (token == "nodes") input >> limits.nodes;
        else if (token == "depth") input >> limits.depth;
        else if (token == "mate") {
            int n = 1;
            input >> n;
            limits.depth = 2 * std::clamp(n, 1, MaxDepth / 2) - 1;
        } else if (token == "searchmoves") {
            limits.restricted = readingMoves = true;
            continue;
        } else if (readingMoves) {
            if (auto move = board.parseMove(token)) limits.allowed.push_back(*move);
            continue;
        }
        readingMoves = false;
    }
    limits.depth = std::clamp(limits.depth, 1, MaxDepth);
    if (limits.infinite) return limits;

    // Оставляем запас на обмен с GUI. При игре с часами планируем в среднем
    // ещё 30 ходов, если турнирная программа не назвала точное число.
    int time = board.turn() == White ? white : black;
    int inc = board.turn() == White ? winc : binc;
    if (fixed >= 0) {
        limits.softMs = limits.hardMs = fixed - std::min(overhead, fixed / 5);
    } else if (time >= 0) {
        limits.gameClock = !analysis && !limits.restricted;
        int safe = std::max(0, time - overhead);
        int share = safe / std::max(1, moves);
        int increment = std::clamp(inc, 0, safe) / 4 * 3;
        int cap = moves == 1 ? safe : safe / 3;
        limits.softMs = std::min(cap, std::max(1, share + std::min(increment, safe - share)));
        limits.hardMs = limits.softMs + std::min(limits.softMs, cap - limits.softMs);
    }
    return limits;
}

class Uci {
    Game game;
    Search search;
    OpeningBook book;
    bool ownBook = true;
    int overhead = DefaultOverhead;
    std::atomic<bool> stop{false};
    std::thread worker;
    bool bounded = false;

    void finish() {
        stop = true;
        if (worker.joinable()) worker.join();
    }

    void setOption(std::istringstream& input) {
        std::string token, name;
        if (!(input >> token) || token != "name") return;
        while (input >> token && token != "value") {
            if (!name.empty()) name += ' ';
            name += token;
        }
        int value;
        if (name == "Clear Hash") search.clear();
        else if (name == "OwnBook") {
            if (input >> token) ownBook = token == "true";
        }
        else if (input >> value) {
            if (name == "Hash") search.resize(std::clamp(value, 1, 256));
            if (name == "Move Overhead") overhead = std::clamp(value, 0, 1000);
        }
    }

    void go(Limits limits) {
        // При повторном появлении позиции решаем самостоятельно, стоит
        // ли повторять ходы. Лимиты анализа всегда идут в обычный поиск.
        const auto& past = game.previous;
        if (ownBook && limits.gameClock && game.board.halfmoves() < 16
            && std::find(past.begin(), past.end(), game.board.key()) == past.end()) {
            if (Move move = book.lookup(game.board)) {
                send("info string book " + move.uci());
                send("bestmove " + move.uci());
                return;
            }
        }
        stop = false;
        bounded = !limits.infinite && (limits.depth < MaxDepth || limits.nodes || limits.hardMs >= 0);
        worker = std::thread([this, limits] {
            Result result = search.run(game.board, game.previous, limits, stop, report);
            // После мата или ничьей поиск может закончиться раньше stop.
            // В режиме анализа GUI всё равно ждёт bestmove только после stop.
            if (!result.depth) report(result);
            while (limits.infinite && !stop.load())
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            send("bestmove " + result.best.uci());
        });
    }

public:
    void loop() {
        std::string line;
        while (std::getline(std::cin, line)) {
            std::istringstream input(line);
            std::string command;
            input >> command;
            if (command == "uci") {
                send("id name Taiga 1.2\n"
                     "option name OwnBook type check default true\n"
                     "option name Hash type spin default 16 min 1 max 256\n"
                     "option name Clear Hash type button\n"
                     "option name Move Overhead type spin default "
                     + std::to_string(DefaultOverhead) + " min 0 max 1000\nuciok");
            } else if (command == "isready") {
                send("readyok");
            } else if (command == "stop") {
                finish();
            } else if (command == "quit") {
                break;
            } else if (command == "position") {
                finish();
                if (auto parsed = readPosition(input)) game = std::move(*parsed);
                else send("info string invalid position");
            } else if (command == "ucinewgame") {
                finish();
                game = Game{};
                search.clear();
            } else if (command == "setoption") {
                finish();
                setOption(input);
            } else if (command == "go") {
                finish();
                go(readLimits(input, game.board, overhead));
            } else if (command == "perft") {
                finish();
                int depth;
                if (input >> depth && depth >= 0 && depth <= 6)
                    send("info string perft " + std::to_string(perft(game.board, depth)));
            }
        }
        // В конвейере "printf ... | ./taiga" ввод может закрыться сразу
        // после go depth N. Даём ограниченному поиску закончиться.
        // Явные quit и stop по-прежнему прерывают его немедленно.
        if (std::cin.eof() && bounded && worker.joinable()) worker.join();
        else finish();
    }
};

} // namespace

int main() {
    std::cin.tie(nullptr);
    Uci engine;
    engine.loop();
}
