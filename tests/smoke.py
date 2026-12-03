"""Exercise the installed-style CLI against generated MCAP records."""

import json
import os
import pathlib
import subprocess
import sys
import tempfile
import time


def run(args, expected_status=0):
    process = subprocess.run(args, text=True, capture_output=True, timeout=10)
    assert process.returncode == expected_status, (args, process)
    return process


def main():
    player, make_fixture = sys.argv[1:3]
    with tempfile.TemporaryDirectory() as directory:
        recording = pathlib.Path(directory, "example.mcap")
        run([make_fixture, str(recording)])
        result = run([player, "inspect", str(recording)])
        assert "/example/alpha" in result.stdout and "/example/beta" in result.stdout
        assert "Messages: 3" in result.stdout

        result = run([player, "replay", str(recording), "--speed", "1000",
                      "--topic", "/example/alpha"])
        records = [json.loads(line) for line in result.stdout.splitlines()]
        assert records == [
            {"topic": "/example/alpha", "log_time_ns": 1_000_000, "bytes": 3},
            {"topic": "/example/alpha", "log_time_ns": 3_000_000, "bytes": 0},
        ], records

        result = run([player, "replay", str(recording), "--topic", "/missing"], 1)
        assert "No messages" in result.stderr
        assert not result.stdout
        result = run([player, "replay", str(recording), "--speed", "nan"], 2)
        assert "speed" in result.stderr
        run([player, "inspect", str(recording), "--speed", "2"], 2)

        check_replay_timing(player, recording)

        for mode in ("lz4", "no-summary"):
            alternate = pathlib.Path(directory, mode + ".mcap")
            run([make_fixture, str(alternate), mode])
            result = run([player, "inspect", str(alternate)])
            assert "Messages: 3" in result.stdout
            result = run([player, "replay", str(alternate), "--speed", "1000"])
            assert len(result.stdout.splitlines()) == 3

        corrupt = pathlib.Path(directory, "corrupt.mcap")
        corrupt.write_bytes(b"damaged input")
        run([player, "inspect", str(corrupt)], 1)
        run([player, "replay", str(corrupt)], 1)

        if len(sys.argv) == 4:
            check_ecal(player, sys.argv[3], recording)
        else:
            result = run([player, "replay", str(recording), "--ecal"], 2)
            assert "eCAL support is disabled" in result.stderr


def check_replay_timing(player, recording):
    # A 2 ms recorded interval becomes 200 ms at 0.01x.
    with subprocess.Popen(
        [player, "replay", str(recording), "--speed", "0.01", "--topic", "/example/alpha"],
        text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
    ) as process:
        try:
            first = json.loads(process.stdout.readline())
            received_first = time.monotonic()
            tail, error = process.communicate(timeout=3)
            assert process.returncode == 0, error
            assert time.monotonic() - received_first >= 0.12
            assert first["log_time_ns"] == 1_000_000
            assert json.loads(tail)["log_time_ns"] == 3_000_000
        finally:
            if process.poll() is None:
                process.kill()


def check_ecal(player, subscriber, recording):
    prefix = f"/recordplayer-test-{os.getpid()}"
    with subprocess.Popen([subscriber, prefix + "/example/alpha"],
                          text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as process:
        try:
            replay = run([player, "replay", str(recording), "--ecal", "--topic-prefix", prefix,
                          "--topic", "/example/alpha", "--speed", "0.01"])
            assert not replay.stdout
            output, error = process.communicate(timeout=8)
            assert process.returncode == 0, (output, error)
            assert output.strip() == "abc", (output, error)
        finally:
            if process.poll() is None:
                process.kill()


if __name__ == "__main__":
    main()
