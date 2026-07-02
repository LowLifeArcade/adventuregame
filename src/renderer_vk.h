#ifndef SIDEWAYS_RENDERER_VK_H
#define SIDEWAYS_RENDERER_VK_H

#include <stdbool.h>
#include <SDL.h>
#include "game.h"

typedef struct Renderer Renderer;

Renderer *renderer_create(SDL_Window *window);
void renderer_destroy(Renderer *renderer);
bool renderer_draw(Renderer *renderer, const Scene *scene);

#endif

