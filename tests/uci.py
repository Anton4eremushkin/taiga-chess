"""Диалог с настоящим процессом. Нужен только стандартный Python 3."""
import subprocess
import sys

engine = subprocess.Popen([sys.argv[1]], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True, bufsize=1)


def send(command):
    print(command, file=engine.stdin, flush=True)


def until(prefix):
    lines = []
    for line in engine.stdout:
        lines.append(line.strip())
        if line.startswith(prefix):
            return lines
        if line.startswith("bestmove"):
            raise AssertionError(lines)
    raise AssertionError("Unexpected EOF: " + str(lines))


try:
    send("uci")
    handshake = until("uciok")
    assert [s for s in handshake if s.startswith("id ")] == ["id name Taiga 1.2"], handshake
    assert "option name OwnBook type check default true" in handshake, handshake
    assert "option name Move Overhead type spin default 100 min 0 max 1000" in handshake
    send("setoption name Hash value 4")
    send("setoption name Move Overhead value 10")
    send("ucinewgame")
    send("isready")
    until("readyok")
    clock = "go wtime 3000 btime 3000"
    send("position startpos")
    send(clock)
    assert until("bestmove") == ["info string book e2e4", "bestmove e2e4"]
    send("position startpos moves e2e4 c7c5")
    send(clock)
    assert until("bestmove") == ["info string book g1f3", "bestmove g1f3"]
    for limit in ("depth 2", "nodes 250", "mate 1", "movetime 30", "searchmoves d2d4"):
        send(clock + " " + limit)
        answer = until("bestmove")
        assert answer[0].startswith("info depth"), answer
        if limit.startswith("searchmoves"):
            assert answer[-1] == "bestmove d2d4", answer
    send("position startpos moves g1f3 g8f6 f3g1 f6g8")
    send(clock)
    assert until("bestmove")[0].startswith("info depth")
    send("position startpos")
    send("setoption name OwnBook value false")
    send(clock)
    assert until("bestmove")[0].startswith("info depth")
    send("setoption name OwnBook value true")
    send("ucinewgame")
    send("position startpos moves f2f3 e7e5 g2g4")
    send("go depth 4")
    answer = until("bestmove")
    assert answer[-1] == "bestmove d8h4" and "score mate 1" in answer[0], answer
    send("position fen 6br/5Ppk/6pp/8/8/8/8/4K3 w - - 0 1")
    send("go depth 2")
    answer = until("bestmove")
    assert answer[-1] == "bestmove f7f8n" and "score mate 1" in answer[0], answer
    # Из третьей партии Taiga 1.1 против Stockfish 17.1 с UCI_Elo 2100.
    # Ладья отвлекает пешку g7, которая защищает h6.
    send("ucinewgame")
    send("position fen r4r2/p4Ppk/5R1p/4P3/4P3/1pP1Q3/6PP/q1B3K1 w - - 0 23")
    send("go depth 5")
    answer = until("bestmove")
    assert answer[-1] == "bestmove f6h6" and "score mate 2" in answer[-2], answer
    send("position startpos moves f2f3 e7e5 g2g3")
    send("go depth 1 searchmoves d8h4")
    answer = until("bestmove")
    assert "score cp -" in answer[0], answer  # Видит g3xh4 за горизонтом.
    send("position fen 7k/5K2/6Q1/8/8/8/8/8 b - - 0 1")
    send("go movetime 100")
    assert until("bestmove")[-1] == "bestmove 0000"
    send("position startpos")
    send("go infinite")
    until("info depth")
    send("isready")
    until("readyok")
    send("stop")
    assert until("bestmove")[-1] != "bestmove 0000"
    send("position startpos moves e2e4")
    send("go wtime 60000 btime 1000 winc 500 binc 0 movestogo 20 searchmoves c7c5")
    assert until("bestmove")[-1] == "bestmove c7c5"
    send("go nodes 250")
    assert until("bestmove")[-1] != "bestmove 0000"
    send("go movetime 75")
    assert until("bestmove")[-1] != "bestmove 0000"
    send("quit")
    assert engine.wait(timeout=3) == 0
finally:
    if engine.poll() is None:
        engine.kill()
        engine.wait()

# Подача конечного задания через конвейер без команды quit.
output = subprocess.check_output(
    [sys.argv[1]], text=True, timeout=5,
    input="position startpos moves f2f3 e7e5 g2g4\ngo depth 3\n")
assert output.strip().endswith("bestmove d8h4"), output
