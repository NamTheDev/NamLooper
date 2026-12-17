# Build and usage

## Build

Requires a C++20 compiler, CMake 3.22+, Git, JUCE build dependencies for your OS, and a VST3-capable host. The project fetches JUCE 8.0.12 when a local copy is not provided.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The VST3 bundle is under `build/NamLooper_artefacts/Release/VST3/`. Install it in your host's VST3 plugin directory and rescan plugins.

For engine-only testing without JUCE:

```sh
cmake -S . -B build-engine -DNAMLOOPER_PLUGIN=OFF
cmake --build build-engine
ctest --test-dir build-engine --output-on-failure
```

## REAPER quick start

1. Insert NamLooper on a MIDI track, assign the controller input, record-arm and enable monitoring.
2. Create instrument tracks and route MIDI sends from the looper (lane 1/channel 1, lane 2/channel 2, etc.) to the corresponding instruments. Disable audio on these sends.
3. Set the project tempo and meter, start transport, choose a lane and bar count, and arm the lane. The next bar begins capture.
4. Configure pad notes on MIDI channel 16 for each lane; verify the controller channel settings.

## Status

Offline engine and REAPER integration checks passed during development. Live controller performance, instrument routing, latency compensation and sustained load still require practical testing. This is an experimental personal-use prototype, not a production-certified plugin.
