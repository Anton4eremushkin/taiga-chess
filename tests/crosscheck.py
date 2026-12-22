"""Необязательная независимая проверка. Требуется пакет chess для Python."""
import random
import subprocess
import sys
import time

import chess
import chess.engine


def compare_positions(exe):
    rng = random.Random(2026)
    with subprocess.Popen([exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True, bufsize=1) as process:
        try:
            board = chess.Board()
            for i in range(250):
                if board.is_game_over() or i % 50 == 0:
                    board.reset()
                board.push(rng.choice(list(board.legal_moves)))
                total = 0
                for move in list(board.legal_moves):
                    board.push(move)
                    total += board.legal_moves.count()
                    board.pop()
                print("position fen", board.fen(en_passant="fen"), file=process.stdin)
                print("perft 2", file=process.stdin, flush=True)
                line = process.stdout.readline().strip()
                assert line == f"info string perft {total}", (board.fen(), total, line)
            print("250 positions checked", flush=True)
        finally:
            print("quit", file=process.stdin, flush=True)


def play_game(exe):
    board = chess.Board()
    engine = chess.engine.SimpleEngine.popen_uci(exe, timeout=5)
    try:
        # Два комплекта часов. Время обмена командами тоже входит в расход.
        clocks = {chess.WHITE: 5.0, chess.BLACK: 5.0}
        increment = 0.04
        while not board.is_game_over(claim_draw=True) and board.ply() < 240:
            limit = chess.engine.Limit(white_clock=clocks[chess.WHITE],
                                       black_clock=clocks[chess.BLACK],
                                       white_inc=increment, black_inc=increment)
            start = time.monotonic()
            result = engine.play(board, limit)
            clocks[board.turn] -= time.monotonic() - start
            assert clocks[board.turn] > 0, ("Timeout", board.ply())
            assert result.move in board.legal_moves, (board.fen(), result.move)
            clocks[board.turn] += increment
            board.push(result.move)
        print("Self-play:", board.ply(), "plies,", board.outcome(claim_draw=True), clocks)
    finally:
        engine.quit()


if __name__ == "__main__":
    compare_positions(sys.argv[1])
    play_game(sys.argv[1])
