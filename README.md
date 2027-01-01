# Atlas GameEngine

A C++20 engine for real-time character and environment rendering. The OpenGL 3.3 renderer, animation system and world streaming live in [Engine](Engine). Two playable scenes share one renderer and one character rig.

[![Trail portrait and forest run captured in Atlas](docs/media/atlas.jpg)](docs/media/atlas.mp4)

**[Watch the 16-second reel](docs/media/atlas.mp4?raw=true)** · [Portrait](docs/media/portrait.jpg) · [Forest](docs/media/trail.jpg) · [City](docs/media/avenue.jpg) · [Performance notes](docs/performance.md) · [Руководство на русском](GUIDE.ru.md)

## A rendering problem worth looking at

A hair strand can cover only one of four MSAA samples. Averaging the samples before applying depth of field left the forest sharp in gaps between strands. Treating the whole pixel as background erased the strand.

[Resolve](Engine/assets/shaders/resolve.frag) keeps foreground radiance and fractional coverage. A [reduced-resolution pass](Engine/assets/shaders/backdrop.frag) separates the layers, a [disc filter](Engine/assets/shaders/disc.frag) blurs distant light, and [post-processing](Engine/assets/shaders/post.frag) composites the edge in linear light. Untextured hair ribbons use a specialized [GLSL variant](Engine/assets/shaders/lit.frag) without an alpha discard.

In a local 2304 × 1296 portrait run the full set of changes reduced median frame time from **53.7 to 40.2 ms**. [Method, intermediate results and limitations](docs/performance.md).

## Build and play

Tested on macOS arm64 with Apple Clang, CMake 3.20+, GLFW 3.3+ and Assimp. GLAD and stb_image are vendored. The example assets are included.

```sh
git clone --branch main https://github.com/s3yato/GameEngine.git
cd GameEngine
brew install cmake glfw assimp
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/Sandbox/Trail
```

Walk with **WASD**, hold **Shift** to run, drag with the **right mouse button** to orbit, and press **C** for the portrait camera. **R** toggles rain and **I** toggles indirect lighting. Run `./build/Sandbox/Trail --city` for the district.

The city starts with indirect lighting. Use `--city --smooth` for rasterization or `--city --gi` for indirect lighting. On Windows with the SDK's DXC compiler and DXR 1.1 hardware, **Y** toggles path tracing and `--city --dxr` starts it directly. **I** switches between GI and rasterization. Without DXR the city uses OpenGL. Configure with `-DATLAS_DXR=OFF` to skip the Windows backend. Run from the build tree with the source assets available.

Run `./build/Sandbox/PhysicsPlayground` to throw balls at a stack of blocks with **Space** and rebuild it with **R**. In Trail and the city, **B** throws a box, **T** throws a ball and **X** clears thrown objects. The [physics project template](Engine/Physics.md) uses bundled [Jolt Physics 5.3.0](Engine/vendor/Jolt-LICENSE.txt).

In the city, press **V** near a parked or slow-moving car to drive. **K**, **L** and **O** break glass or detach a door or wheel. Hold **Left Shift** for rear parts. Use **WASD** and **Space** for the handbrake. Stop and press **V** to exit. **H** triggers a fall or starts getting up once the pelvis is near the ground and the stun has passed, **J** rebuilds the crates and **U** resets the car and character.

Press **4** while standing still to test a light shove. The physical controller tries a balancing step, then reaches out to brace if the character tips too far. A successful catch returns control automatically. After a fall, press **H** once the character settles.

On a clear stretch of road press **5** and walk forward with **W** to try a low obstacle and hand support. **X** clears loose props and the obstacle. Running into it changes the response. Press **6** near a car or while driving to puncture a front tire, or **Left Shift + 6** for a rear tire. **7** places you on the stair landing. Walk forward with **W** and tap **H** to fall. Sprinting down with **Left Shift + W** can also cause a stumble. Tap **H** again once settled and able to stand. **U** resets the scene. See [physics setup](Engine/Physics.md) for per-tread collision, hand supports and radiator damage.

For injury testing on foot, press **1** for the left leg, **2** for the left arm or **3** for a heavy chest impact. Hold **Left Shift** with **1** or **2** for the right side. Leg injuries limit speed and jumping. Arm injuries affect steering. See [physics integration](Engine/Physics.md) for impact thresholds and recovery.

Without Assimp, CMake omits Trail and Portrait. Use `./build/Sandbox/Sandbox3D` for the procedural scene. Keep the source tree available at runtime for shaders and assets.

## Code map

| Area | Start here | What to look for |
| --- | --- | --- |
| Frame rendering | [Renderer3D.cpp](Engine/src/render/Renderer3D.cpp) | Shadow passes, probes, planar reflections, temporal history and portrait MSAA |
| Character | [Rig.cpp](Engine/src/render/Rig.cpp) and [HairWisps.hpp](Engine/src/render/HairWisps.hpp) | CPU skinning, facial deformation and strands attached to animated surfaces |
| Lighting | [SurfaceBVH.cpp](Engine/src/render/SurfaceBVH.cpp) and [transport.glsl](Engine/assets/shaders/transport.glsl) | Rest-pose visibility and screen-space indirect light |
| World | [WorldStream.hpp](Engine/include/atlas/scene/WorldStream.hpp) and [CityDistrict.cpp](Engine/src/scene/CityDistrict.cpp) | Worker-side cell generation, owner-thread uploads and eviction |
| Diagnostics | [Shader.cpp](Engine/src/graphics/Shader.cpp) and [tests](Tests/ShaderTests.cpp) | Full compiler logs, variant names and resource lifetime on failure |

![Sunset district street captured in Atlas](docs/media/avenue.jpg)

## Use the library

Link `Atlas::Engine` from CMake or use the [project generator](Engine/README.md). To compile the library without the sample applications, configure with `-DATLAS_BUILD_EXAMPLES=OFF`. The seven default tests run without a graphics context. Use `-DATLAS_GPU_TESTS=ON` for additional tests in a desktop OpenGL session.

## Scope and credits

Atlas is an experimental engine. The renderer uses rasterization, local probes and screen-space approximations. Hair combines textured cards with geometry ribbons. The reel is an offline sequence of engine frames from development builds, encoded at 30 fps. Playback rate is independent of benchmark throughput. AI coding tools assisted development and testing.

The examples use third-party source assets. Credits include Elvaerwyn for Ashley May Hair, Lee Perry-Smith / Infinite-Realities for the adapted head scan, CMU Graphics Lab for motion data and Poly Haven artists for environment materials. See the [character](Assets/Player/LICENSE.md), [scan](Assets/Portrait/LeePerrySmith_License.txt), [motion](Assets/Motion/README.md), [forest](Assets/Forest/README.md), [city](Engine/assets/urban/README.md) and [pedestrian](Engine/assets/people/README.md) notes for sources, changes and terms.
