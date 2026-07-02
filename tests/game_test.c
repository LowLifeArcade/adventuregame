#include "game.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static void step(Game *game, GameInput input, int frames) {
    for (int i = 0; i < frames; ++i) game_update(game, input, 1.0f / 120.0f);
}

int main(void) {
    Game game;
    game_init(&game);
    assert(game.player_x == 640.0f);
    assert(game.player_y == 142.0f);
    assert(game.grounded);

    step(&game, (GameInput){.jump = true}, 1);
    assert(!game.grounded);
    assert(game.player_velocity_y < 0.0f);
    assert(game.jumps_used == 1);
    float airborne_y = game.player_y;
    step(&game, (GameInput){.jump = true}, 10);
    assert(game.player_y < airborne_y);

    step(&game, (GameInput){0}, 1);
    step(&game, (GameInput){.jump = true}, 1);
    assert(game.jumps_used == 2);
    assert(game.player_velocity_y < 0.0f);
    assert(game.player_velocity_y > -185.0f);

    step(&game, (GameInput){0}, 1);
    float velocity_after_second = game.player_velocity_y;
    step(&game, (GameInput){.jump = true}, 1);
    assert(game.jumps_used == 2);
    assert(game.player_velocity_y > velocity_after_second);

    step(&game, (GameInput){0}, 240);
    assert(game.grounded);
    assert(game.jumps_used == 0);
    assert(game.player_y == 142.0f);
    assert(game.player_velocity_y == 0.0f);

    step(&game, (GameInput){.right = true}, 30);
    float running_speed = game.player_velocity;
    assert(running_speed > 90.0f);
    step(&game, (GameInput){0}, 1);
    assert(game.player_velocity > 0.0f);
    assert(game.player_velocity < running_speed);

    step(&game, (GameInput){.jump = true}, 1);
    step(&game, (GameInput){0}, 1);
    float airborne_speed = game.player_velocity;
    step(&game, (GameInput){0}, 6);
    assert(game.player_velocity > airborne_speed * 0.8f);
    step(&game, (GameInput){0}, 240);
    assert(game.grounded);

    step(&game, (GameInput){.attack = true}, 1);
    assert(game.attack_time > 0.0f);
    assert(!game.attack_facing_left);
    float attack_started = game.attack_time;
    step(&game, (GameInput){.attack = true, .left = true}, 1);
    assert(game.attack_time < attack_started);
    step(&game, (GameInput){.left = true}, 8);
    assert(game.facing_left);
    assert(!game.attack_facing_left);
    step(&game, (GameInput){0}, 60);
    assert(game.attack_time == 0.0f);

    step(&game, (GameInput){.right = true}, 2400);
    assert(game.player_x <= 1268.0f && game.player_x >= 1267.0f);
    assert(!game.facing_left);

    step(&game, (GameInput){.left = true}, 2400);
    assert(game.player_x >= 12.0f && game.player_x <= 13.0f);
    assert(game.facing_left);

    step(&game, (GameInput){0}, 120);
    assert(fabsf(game.player_velocity) < 0.1f);

    Scene scene;
    game_build_scene(&game, &scene, 960, 540);
    assert(scene.count > 10 && scene.count <= GAME_MAX_SPRITES);
    assert(game.camera_x == 0.0f);

    puts("game simulation tests passed");
    return 0;
}
