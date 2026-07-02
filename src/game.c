#include "game.h"

#include <math.h>
#include <string.h>

enum { VIRTUAL_HEIGHT = 180 };
static const float LEVEL_WIDTH = 1280.0f;
static const float GROUND_Y = 142.0f;

static float clampf(float value, float low, float high) {
    return fminf(high, fmaxf(low, value));
}

static void sprite(Scene *scene, float x, float y, float w, float h,
                   float u0, float v0, float u1, float v1,
                   float r, float g, float b, float a, bool flip) {
    if (scene->count >= GAME_MAX_SPRITES) return;
    scene->sprites[scene->count++] = (Sprite){
        .x = x, .y = y, .w = w, .h = h,
        .u0 = u0, .v0 = v0, .u1 = u1, .v1 = v1,
        .r = r, .g = g, .b = b, .a = a, .flip_x = flip,
    };
}

static void rotated_sprite(Scene *scene, float x, float y, float w, float h,
                           float r, float g, float b, float rotation) {
    sprite(scene, x, y, w, h, 0, 0, 1.0f/32, 1.0f/16, r, g, b, 1, false);
    if (scene->count > 0) scene->sprites[scene->count - 1].rotation = rotation;
}

void game_init(Game *game) {
    *game = (Game){
        .player_x = LEVEL_WIDTH * 0.5f,
        .player_y = GROUND_Y,
        .grounded = true,
    };
}

void game_update(Game *game, GameInput input, float dt) {
    const float target = (float)(input.right - input.left) * 105.0f;
    /* Ground friction slows a released run; air drag preserves jump momentum. */
    float response;
    if (target == 0.0f) {
        response = game->grounded ? 9.0f : 2.5f;
    } else {
        response = game->grounded ? 70.0f : 20.0f;
    }
    game->player_velocity += (target - game->player_velocity) * fminf(1.0f, response * dt);
    game->player_x = clampf(game->player_x + game->player_velocity * dt, 12.0f, LEVEL_WIDTH - 12.0f);

    if (input.jump && !game->jump_was_down && game->jumps_used < 2) {
        game->player_velocity_y = game->jumps_used == 0 ? -185.0f : -135.0f;
        game->grounded = false;
        game->jumps_used++;
    }
    game->jump_was_down = input.jump;

    if (input.attack && !game->attack_was_down && game->attack_time <= 0.0f) {
        game->attack_time = 0.30f;
        game->attack_facing_left = game->facing_left;
    }
    game->attack_was_down = input.attack;
    if (game->attack_time > 0.0f) game->attack_time = fmaxf(0.0f, game->attack_time - dt);

    if (!game->grounded) {
        game->player_velocity_y += 520.0f * dt;
        game->player_y += game->player_velocity_y * dt;
        if (game->player_y >= GROUND_Y) {
            game->player_y = GROUND_Y;
            game->player_velocity_y = 0.0f;
            game->grounded = true;
            game->jumps_used = 0;
        }
    }

    if (fabsf(game->player_velocity) > 4.0f) {
        game->animation_time += dt;
        game->facing_left = game->player_velocity < 0.0f;
    }
}

void game_build_scene(Game *game, Scene *scene, int width, int height) {
    (void)height;
    memset(scene, 0, sizeof(*scene));
    scene->clear_r = 0.055f;
    scene->clear_g = 0.086f;
    scene->clear_b = 0.11f;

    float view_width = VIRTUAL_HEIGHT * ((float)width / (float)(height > 0 ? height : 1));
    float camera = clampf(game->player_x - view_width * 0.42f, 0.0f, fmaxf(0.0f, LEVEL_WIDTH - view_width));
    game->camera_x = camera;

    /* White atlas texel tinted into broad background shapes. */
    sprite(scene, 0, 0, view_width, VIRTUAL_HEIGHT, 0, 0, 1.0f/32, 1.0f/16,
           0.10f, 0.16f, 0.19f, 1, false);
    for (int i = -1; i < 9; ++i) {
        float x = i * 96.0f - fmodf(camera * 0.18f, 96.0f);
        float peak = 52.0f + (float)((i & 1) * 18);
        sprite(scene, x, peak, 120, GROUND_Y - peak, 0, 0, 1.0f/32, 1.0f/16,
               0.13f, 0.25f, 0.25f, 1, false);
    }

    /* Ground and repeating marker stones make camera movement easy to read. */
    sprite(scene, -camera, GROUND_Y, LEVEL_WIDTH, VIRTUAL_HEIGHT - GROUND_Y,
           0, 0, 1.0f/32, 1.0f/16, 0.22f, 0.30f, 0.23f, 1, false);
    for (int i = 0; i < 40; ++i) {
        float x = i * 32.0f - camera;
        sprite(scene, x, GROUND_Y, 30, 3, 0, 0, 1.0f/32, 1.0f/16,
               (i % 5 == 0) ? 0.72f : 0.44f, 0.56f, 0.35f, 1, false);
    }
    for (int i = 1; i < 5; ++i) {
        float x = i * 250.0f - camera;
        sprite(scene, x, GROUND_Y - 22, 8, 22, 0, 0, 1.0f/32, 1.0f/16,
               0.38f, 0.25f, 0.16f, 1, false);
        sprite(scene, x - 7, GROUND_Y - 29, 22, 10, 0, 0, 1.0f/32, 1.0f/16,
               0.50f, 0.66f, 0.36f, 1, false);
    }

    int frame = !game->grounded ? 2 :
        (fabsf(game->player_velocity) > 4.0f ? ((int)(game->animation_time * 10.0f) % 4) : 0);
    float u0 = (float)(frame * 8) / 32.0f;
    float u1 = (float)(frame * 8 + 8) / 32.0f;
    sprite(scene, floorf(game->player_x - camera - 8), floorf(game->player_y - 24), 16, 24,
           u0, 4.0f/16.0f, u1, 16.0f/16.0f, 1, 1, 1, 1, game->facing_left);

    if (game->attack_time > 0.0f) {
        float progress = 1.0f - game->attack_time / 0.30f;
        float direction = game->attack_facing_left ? -1.0f : 1.0f;
        float angle = progress < 0.25f ? -1.25f :
            (progress < 0.72f ? -1.25f + (progress - 0.25f) / 0.47f * 2.45f : 1.20f);
        angle *= direction;
        float hand_x = game->player_x - camera + direction * 7.0f;
        float hand_y = game->player_y - 14.0f;
        rotated_sprite(scene, hand_x - 1.5f, hand_y - 11.0f, 3.0f, 22.0f,
                       0.86f, 0.91f, 0.88f, angle);
        rotated_sprite(scene, hand_x - 3.0f, hand_y - 2.0f, 6.0f, 3.0f,
                       0.45f, 0.29f, 0.13f, angle);
    }
}
