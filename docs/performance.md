# Frame time and streaming measurements

[Atlas overview](../README.md) · [Benchmark implementation](../Sandbox/Trail.cpp) · [Rendering code](../Engine/src/render/Renderer3D.cpp)

## Portrait on macOS arm64

The character stays in place while the camera orbits. The framebuffer is 2304 × 1296. These are single local Release runs with ten warm-up frames and 60 measured frames each. Only the last row includes the updated hair guides and separated depth-of-field layers.

| Development build | Median frame interval | p95 | Throughput |
| --- | ---: | ---: | ---: |
| Shared material shader | 53.70 ms | 56.59 ms | 18.69 fps |
| Specialized ribbon shader | 37.30 ms | 40.28 ms | 26.45 fps |
| Ribbon shader, updated guides and layered defocus | 40.18 ms | 43.85 ms | 24.51 fps |

The opaque ribbon path skips texture reads and alpha testing. The general material path still handles cutout cards. Filtering background colour with a separate coverage weight costs time but avoids darkening the forest near the character. The last build reduced median frame interval by about 25% relative to the first. Its 40 ms frame time remains above the 33.3 ms budget for 30 fps.

Measurements were taken during development, before the later CPU streaming and shader error-reporting changes. The first two builds are intermediate observations. The command below exercises the checked-out implementation. Display scaling can change the actual framebuffer size.

```sh
./build/Sandbox/Trail --benchmark-portrait
./build/Sandbox/Trail --benchmark-route
```

The route uses 300 frames of forward movement. Frame intervals come from the host clock and include work submitted between frames. Throughput also includes a final GPU drain. These are end-to-end timings, not GPU timestamps. Compare results only at matching output dimensions and power settings. For visual regression, enable GPU tests and run `ctest --test-dir build -R TrailRender --output-on-failure`. Inspect the generated Face.ppm, Run.ppm and Trail.ppm in the build directory.

## CPU cost of a resident city grid

[WorldStream](../Engine/include/atlas/scene/WorldStream.hpp) previously traversed the resident map and searched a 7 × 7 grid every frame. It now remembers the centre only after all neighbours have arrived and no build is pending. A move across a boundary invalidates the shortcut before evictions or callbacks. Incomplete grids still reprioritize by distance to the cell edge.

The [microbenchmark](../Tools/stream_bench.cpp) moves inside the same 48 m tile for seven batches of 300,000 updates with 49 cells resident. On Apple Clang 21 arm64, median time per call changed from 640.1 ns to 6.4 ns. The absolute saving is less than one microsecond per update. This test excludes loading, uploads, graphics and cross-tile movement.

Run from the repository root with branch history available.

```sh
mkdir -p build/baseline/atlas/scene
git show 46788f3:Engine/include/atlas/scene/WorldStream.hpp > build/baseline/atlas/scene/WorldStream.hpp
clang++ -O3 -std=c++20 -pthread -Ibuild/baseline Tools/stream_bench.cpp -o build/before
clang++ -O3 -std=c++20 -pthread -IEngine/include Tools/stream_bench.cpp -o build/after
./build/before
./build/after
```

[Stream tests](../Tests/StreamTests.cpp) cover negative coordinates, teleportation, owner-thread uploads, failure recovery and bounded residency. [Shader tests](../Tests/ShaderTests.cpp) simulate driver errors through GLAD. They verify complete diagnostics and cleanup without compiling GLSL on a GPU.
