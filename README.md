# MCAP Replayer for eCAL

Inspect local MCAP recordings and replay messages at their recorded pace. The
CLI runs on macOS and Linux with C++20 and supports uncompressed, LZ4 and
Zstandard MCAP data. Console replay produces a JSON line with the topic,
recorded log timestamp in nanoseconds and payload size for each message.
The optional eCAL publisher sends the original payload bytes to subscribers.

## Build

Use CMake 3.22.1 or later, Git, a C++20 compiler and the LZ4 and Zstandard
development libraries. Tests also require Python 3. CMake fetches pinned
versions of the public MCAP library and its build wrapper on the first build.

On Ubuntu:

```sh
sudo apt-get install build-essential cmake git liblz4-dev libzstd-dev python3
```

On macOS with Homebrew and the Xcode command-line tools:

```sh
brew install cmake lz4 zstd python
```

Configure, build and test from the repository root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

For a build without the test targets, pass `-DBUILD_TESTING=OFF`. The
`cmake --install build --prefix PATH --component recordplayer` command installs the CLI under
`PATH/bin`.

## Inspect and replay

```sh
build/mcap-player inspect recording.mcap
build/mcap-player replay recording.mcap
build/mcap-player replay recording.mcap --speed 2 --topic /example/alpha
build/mcap-player recording.mcap --topics /example/alpha,/example/beta
build/mcap-player replay recording.mcap --start 12.5
```

`inspect` lists the MCAP profile, producing library, message counts, channel
encodings and schema names. `--topic` matches an exact topic name and can be
repeated. `--topics` accepts comma-separated exact names. `--loop` repeats
playback until interrupted. `--start` selects a time offset in seconds from
the beginning of the recording. Replay reads in file order and schedules
each event relative to the first selected log timestamp. With the default
console output, the recording stays local.

Build and replay the synthetic fixture without external data:

```sh
build/recordplayer-fixture /tmp/recordplayer-example.mcap
build/mcap-player inspect /tmp/recordplayer-example.mcap
build/mcap-player replay /tmp/recordplayer-example.mcap
```

## Interactive playback

```sh
build/mcap-player -i recording.mcap
```

Use `play` or `start` at the prompt, `pause` to hold the current position,
`stop` to reset, and `seek SECONDS` to jump to an offset from the beginning
of the recording. `rate N` sets the playback multiplier. `loop` toggles
repeat playback. `info` prints recording metadata and `status` reports the
current position, rate and published message count. `help` lists commands
and `quit` exits. Status and prompts go to standard error.

## Publish with eCAL

Install the Eclipse eCAL development package for API version 5.13 or 6.1
before building this option. eCAL 5.13 is the default for compatibility with
existing deployments. Select `-DRECORDPLAYER_ECAL_VERSION=6.1` for a matching
eCAL 6.1 environment. [Eclipse eCAL release status](https://eclipse-ecal.github.io/ecal/releases/)

```sh
cmake -S . -B build-ecal -DCMAKE_BUILD_TYPE=Release -DRECORDPLAYER_ENABLE_ECAL=ON
cmake --build build-ecal --parallel
ctest --test-dir build-ecal --output-on-failure
build-ecal/mcap-player replay /tmp/recordplayer-example.mcap --ecal \
  --topic /example/alpha --topic-prefix /replay
```

In this example, the subscriber listens on `/replay/example/alpha`. Start
subscribers first. The player waits up to two seconds for discovery, then uses
the existing eCAL transport configuration. Messages are paced using MCAP log
timestamps. eCAL assigns the transport send timestamps. Compatible schema
information is advertised when present. Distinct schemas on channels sharing
the same topic are rejected for eCAL replay. Use `--ecal-unit-name NAME` to set
the process name shown in eCAL Monitor.

## eCAL queues and large messages

Select `--ecal-queue-depth 1024` to give each selected topic an independent
publisher worker with a bounded FIFO. The queue blocks replay when the topic
falls behind. The configured count and a 64 MiB per-topic pending-byte budget
bound queued data. A single frame larger than the budget can occupy an empty
queue. Each topic preserves its own message order.

Use `--ecal-fragments fallback` to try fragmentation when eCAL rejects a
whole-message send larger than 1 MiB. Use `--ecal-fragments force` to send
those messages as fragments immediately. Small messages use their normal
topics. Start a compatible receiver first:

```sh
build-ecal/recordplayer-fixture /tmp/fragment-example.mcap large
build-ecal/mcap-fragment-receiver /replay/example/alpha /tmp/alpha.bin
# In another terminal
build-ecal/mcap-player replay /tmp/fragment-example.mcap --ecal \
  --topic /example/alpha --topic-prefix /replay --ecal-queue-depth 1024 \
  --ecal-fragments force
```

The legacy wire format appends `/chunked` to the topic and puts an 8-byte
header on each fragment. Two little-endian unsigned 32-bit fields carry the
fragment count and zero-based fragment index. Payloads use 1 MiB fragments
and are limited to 512 MiB. The sample receiver waits for an in-order message
and writes its original bytes. The format has no message ID or retransmission
protocol. Use one producer per fragment topic and a transport that delivers
in order.

## C++ module layout

The standalone repository holds the original MCAP player component. Under
`src/`, `config/` parses options, `core/` schedules playback,
`interfaces/` handles interactive input, `io/` opens MCAP files and reads
metadata, and `publishers/` implements console and eCAL outputs. Playback
uses a monotonic clock. Console and default eCAL playback stream one message
at a time. The synthetic MCAP and eCAL subscribers under `tests/` exercise
standalone replay, queue backpressure and the large-message round trip.

The MIT license and dependency notices are in [LICENSE](LICENSE) and
[NOTICE.md](NOTICE.md).
