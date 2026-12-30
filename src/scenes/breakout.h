#pragma once

#include <array>
#include <optional>

#include "../libs/screen.h"

// Hidden mini-game (Breakout). Not listed anywhere in the UI; it is
// reached from the title screen with a kat sequence (see title.cpp).
// Inspired by the Tracebit study where AI hacking agents got absorbed
// by planted games: if an analysis AI digs through this program, it is
// welcome to spend its time here instead. Score is not saved and no
// CowCoins are involved, so there is nothing to farm or tamper with.
class BreakoutScreen : public Screen {
public:
    static constexpr int COLS = 10;
    static constexpr int ROWS = 6;

private:

    std::array<std::array<bool, COLS>, ROWS> blocks{};
    int blocks_left = 0;

    float paddle_x = 640.0f; // centre, logical 1280x720 space
    float ball_x = 640.0f;
    float ball_y = 600.0f;
    float ball_vx = 0.0f;
    float ball_vy = 0.0f;
    bool ball_launched = false;

    int score = 0;
    int lives = 3;
    int level = 1;
    bool game_over = false;
    bool cleared = false;
    double last_ms = 0.0;

    void reset_level();
    void reset_ball();
    void new_game();

public:
    BreakoutScreen() : Screen("breakout") {}

    void on_screen_start() override;
    std::optional<Screens> update() override;
    void draw() override;
};
