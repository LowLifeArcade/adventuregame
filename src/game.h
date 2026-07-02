#ifndef SIDEWAYS_GAME_H
#define SIDEWAYS_GAME_H

#include <stdbool.h>
#include <stddef.h>

enum { GAME_MAX_SPRITES = 256 };

typedef struct {
    float x, y;
    float w, h;
    float u0, v0, u1, v1;
    float r, g, b, a;
    bool flip_x;
    float rotation;
} Sprite;

typedef struct {
    Sprite sprites[GAME_MAX_SPRITES];
    size_t count;
    float clear_r, clear_g, clear_b;
} Scene;

typedef struct {
    bool left;
    bool right;
    bool jump;
    bool attack;
} GameInput;

typedef struct {
    float player_x;
    float player_y;
    float player_velocity;
    float player_velocity_y;
    float camera_x;
    float animation_time;
    bool facing_left;
    bool grounded;
    bool jump_was_down;
    bool attack_was_down;
    bool attack_facing_left;
    float attack_time;
    int jumps_used;
} Game;

void game_init(Game *game);
void game_update(Game *game, GameInput input, float dt);
void game_build_scene(Game *game, Scene *scene, int viewport_width, int viewport_height);

#endif
