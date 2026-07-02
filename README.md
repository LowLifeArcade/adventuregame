# Sideways

A tiny, low-level 2D game foundation in C. Walk through a level four screens wide
using a pixel-art character rendered with SDL2 and Vulkan (MoltenVK on macOS).

## Stack

- C11 for game and engine code
- SDL2 API for windows, input, timing, and future audio/gamepad support
- Vulkan 1.1 for native rendering; MoltenVK translates Vulkan to Metal on macOS
- GLSL compiled to SPIR-V with `glslc`
- CMake + Ninja for reproducible native builds

The simulation only emits sprite draw commands. A future web build can keep the
game code and replace `renderer_vk.c` with a WebGL2 renderer under Emscripten.

## macOS setup

```sh
brew install sdl2 cmake ninja molten-vk shaderc vulkan-loader
make dev
```

Useful commands:

```sh
make dev      # Configure, build, and launch
make build    # Configure and build
make test     # Build and run tests
make clean    # Remove generated build files
```

Use `A`/`D` or the arrow keys to move. Jump twice with `Space`, `W`, or the up arrow;
the second jump is shorter.
Swing the sword with `J` or `X`. Press `Escape` to quit.
