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
```

`inspect` lists the MCAP profile, producing library, message counts, channel
encodings and schema names. `--topic` matches an exact topic name and can be
repeated. `--loop` repeats playback until interrupted. Replay reads in file
order and schedules each event relative to the first selected log timestamp.
With the default console output, the recording stays local.

Build and replay the synthetic fixture without external data:

```sh
build/recordplayer-fixture /tmp/recordplayer-example.mcap
build/mcap-player inspect /tmp/recordplayer-example.mcap
build/mcap-player replay /tmp/recordplayer-example.mcap
```

## Publish with eCAL

Install the Eclipse eCAL 5.13 development package before building this option.
It supports the eCAL 5.13 API for compatibility with existing subscribers.
eCAL 5.13 is a legacy release. [Eclipse eCAL release status](https://eclipse-ecal.github.io/ecal/releases/)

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
the same topic are rejected for eCAL replay.

The MIT license and dependency notices are in [LICENSE](LICENSE) and
[NOTICE.md](NOTICE.md).
