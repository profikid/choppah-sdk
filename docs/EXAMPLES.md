# Runnable SDK example

The minimal paired playback/FX integration lives in [`examples/context_smoke.c`](../examples/context_smoke.c).

It demonstrates caller-owned aligned storage, the public size/alignment queries, context initialization,
the render path and FX processing. It intentionally renders an empty engine: a real device must load and
register caller-owned break PCM before audible playback.

Build and run it with the normal SDK test build:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure -R choppah_sdk_context_example
```

CI compiles and executes this example on every pull request. Treat a passing example as compile/integration
smoke coverage, not as a substitute for target-device audio, timing or memory validation.
