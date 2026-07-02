#include <SDL.h>
#include <SDL_vulkan.h>
#include <stdbool.h>
#include <stdio.h>

#include "game.h"
#include "renderer_vk.h"

int main(void) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window *window = SDL_CreateWindow(
        "Sideways", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 540,
        SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window) {
        fprintf(stderr, "Window creation failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    Renderer *renderer = renderer_create(window);
    if (!renderer) {
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    Game game;
    game_init(&game);
    bool running = true;
    Uint64 previous = SDL_GetPerformanceCounter();
    double accumulator = 0.0;
    const double fixed_step = 1.0 / 120.0;

    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT ||
                (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)) {
                running = false;
            }
        }

        Uint64 now = SDL_GetPerformanceCounter();
        double elapsed = (double)(now - previous) / (double)SDL_GetPerformanceFrequency();
        previous = now;
        if (elapsed > 0.1) elapsed = 0.1;
        accumulator += elapsed;

        const Uint8 *keys = SDL_GetKeyboardState(NULL);
        GameInput input = {
            .left = keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT],
            .right = keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT],
            .jump = keys[SDL_SCANCODE_SPACE] || keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP],
            .attack = keys[SDL_SCANCODE_J] || keys[SDL_SCANCODE_X],
        };
        while (accumulator >= fixed_step) {
            game_update(&game, input, (float)fixed_step);
            accumulator -= fixed_step;
        }

        int width, height;
        SDL_Vulkan_GetDrawableSize(window, &width, &height);
        if (width > 0 && height > 0) {
            Scene scene;
            game_build_scene(&game, &scene, width, height);
            if (!renderer_draw(renderer, &scene)) running = false;
        } else {
            SDL_Delay(16);
        }
    }

    renderer_destroy(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
