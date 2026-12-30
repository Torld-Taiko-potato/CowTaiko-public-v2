#include "breakout.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "../libs/gfx/text.h"
#include "../libs/input/input.h"

namespace {
    // Logical play field is 1280x720, scaled like the story screens.
    float scale() {
        return tex.screen_height / 720.0f;
    }

    constexpr float FIELD_LEFT = 140.0f;
    constexpr float FIELD_RIGHT = 1140.0f;
    constexpr float FIELD_TOP = 90.0f;
    constexpr float PADDLE_Y = 660.0f;
    constexpr float PADDLE_W = 150.0f;
    constexpr float PADDLE_H = 18.0f;
    constexpr float BALL_R = 11.0f;
    constexpr float BLOCK_TOP = 120.0f;
    constexpr float BLOCK_H = 34.0f;
    constexpr float BLOCK_GAP = 6.0f;

    float block_w() {
        return (FIELD_RIGHT - FIELD_LEFT - BLOCK_GAP * (BreakoutScreen::COLS + 1)) / BreakoutScreen::COLS;
    }

    const Color ROW_COLORS[BreakoutScreen::ROWS] = {
        Color(235, 80, 80, 255),  Color(240, 150, 60, 255), Color(240, 210, 70, 255),
        Color(90, 200, 110, 255), Color(80, 160, 235, 255), Color(170, 110, 230, 255),
    };

    void draw_text_centred(const std::string& text, float y, int size, Color color) {
        const float s = scale();
        const int font_size = static_cast<int>(size * s);
        Font font = font_manager.get_font(text, font_size);
        const Vec2 dim = measure_text_ex(font, text.c_str(), static_cast<float>(font_size), 1.0f);
        draw_text_ex(font, text.c_str(), Vec2{(tex.screen_width - dim.x) / 2.0f, y * s},
                     static_cast<float>(font_size), 1.0f, color);
    }

    void draw_text_at(const std::string& text, float x, float y, int size, Color color) {
        const float s = scale();
        const int font_size = static_cast<int>(size * s);
        Font font = font_manager.get_font(text, font_size);
        draw_text_ex(font, text.c_str(), Vec2{x * s, y * s}, static_cast<float>(font_size), 1.0f, color);
    }
} // namespace

void BreakoutScreen::reset_ball() {
    ball_launched = false;
    ball_vx = 0.0f;
    ball_vy = 0.0f;
    ball_x = paddle_x;
    ball_y = PADDLE_Y - BALL_R - 2.0f;
}

void BreakoutScreen::reset_level() {
    blocks_left = 0;
    for (auto& row : blocks) {
        for (bool& block : row) {
            block = true;
            ++blocks_left;
        }
    }
    cleared = false;
    reset_ball();
}

void BreakoutScreen::new_game() {
    score = 0;
    lives = 3;
    level = 1;
    game_over = false;
    paddle_x = 640.0f;
    reset_level();
}

void BreakoutScreen::on_screen_start() {
    // Loads the skin-root don/kat sounds used below. There is no
    // "breakout" texture/sound folder in the skin, which is fine.
    Screen::on_screen_start();
    last_ms = get_current_ms();
    new_game();
}

std::optional<Screens> BreakoutScreen::update() {
    if (auto result = Screen::update()) {
        return result;
    }

    const double current_ms = get_current_ms();
    const float dt = std::clamp(static_cast<float>((current_ms - last_ms) / 1000.0), 0.0f, 0.05f);
    last_ms = current_ms;

    if (check_key_pressed(global_data.config->keys.back_key) || key_pressed(SDL_SCANCODE_ESCAPE)) {
        return on_screen_end(Screens::TITLE);
    }

    const bool don = is_l_don_pressed() || is_r_don_pressed() || key_pressed(SDL_SCANCODE_SPACE) ||
                     key_pressed(SDL_SCANCODE_RETURN);

    if (game_over || cleared) {
        if (don) {
            if (cleared) {
                ++level;
                reset_level();
            } else {
                new_game();
            }
            audio.play_sound("don", VolumePreset::HITSOUND);
        }
        return std::nullopt;
    }

    // Paddle: kat held moves, arrow keys / A,D also work.
    const float paddle_speed = 900.0f;
    if (is_kat_held(true) || key_down(SDL_SCANCODE_LEFT) || key_down(SDL_SCANCODE_A)) {
        paddle_x -= paddle_speed * dt;
    }
    if (is_kat_held(false) || key_down(SDL_SCANCODE_RIGHT) || key_down(SDL_SCANCODE_D)) {
        paddle_x += paddle_speed * dt;
    }
    paddle_x = std::clamp(paddle_x, FIELD_LEFT + PADDLE_W / 2.0f, FIELD_RIGHT - PADDLE_W / 2.0f);

    if (!ball_launched) {
        ball_x = paddle_x;
        ball_y = PADDLE_Y - BALL_R - 2.0f;
        if (don) {
            const float speed = 430.0f + 40.0f * static_cast<float>(level - 1);
            ball_vx = speed * 0.45f;
            ball_vy = -speed;
            ball_launched = true;
            audio.play_sound("don", VolumePreset::HITSOUND);
        }
        return std::nullopt;
    }

    // Sub-step so a fast ball cannot tunnel through blocks/paddle.
    const int steps = 4;
    const float step_dt = dt / steps;
    for (int i = 0; i < steps && ball_launched && !cleared; ++i) {
        ball_x += ball_vx * step_dt;
        ball_y += ball_vy * step_dt;

        if (ball_x - BALL_R < FIELD_LEFT) {
            ball_x = FIELD_LEFT + BALL_R;
            ball_vx = std::abs(ball_vx);
            audio.play_sound("kat", VolumePreset::HITSOUND);
        } else if (ball_x + BALL_R > FIELD_RIGHT) {
            ball_x = FIELD_RIGHT - BALL_R;
            ball_vx = -std::abs(ball_vx);
            audio.play_sound("kat", VolumePreset::HITSOUND);
        }
        if (ball_y - BALL_R < FIELD_TOP) {
            ball_y = FIELD_TOP + BALL_R;
            ball_vy = std::abs(ball_vy);
            audio.play_sound("kat", VolumePreset::HITSOUND);
        }

        // Paddle bounce: angle depends on where the ball lands.
        if (ball_vy > 0.0f && ball_y + BALL_R >= PADDLE_Y && ball_y - BALL_R <= PADDLE_Y + PADDLE_H &&
            ball_x >= paddle_x - PADDLE_W / 2.0f - BALL_R && ball_x <= paddle_x + PADDLE_W / 2.0f + BALL_R) {
            const float speed = std::sqrt(ball_vx * ball_vx + ball_vy * ball_vy);
            const float offset = std::clamp((ball_x - paddle_x) / (PADDLE_W / 2.0f), -1.0f, 1.0f);
            const float angle = offset * 1.05f; // up to ~60 degrees from vertical
            ball_vx = speed * std::sin(angle);
            ball_vy = -speed * std::cos(angle);
            ball_y = PADDLE_Y - BALL_R - 1.0f;
            audio.play_sound("don", VolumePreset::HITSOUND);
        }

        // Blocks.
        const float bw = block_w();
        for (int row = 0; row < ROWS; ++row) {
            const float by = BLOCK_TOP + row * (BLOCK_H + BLOCK_GAP);
            if (ball_y + BALL_R < by || ball_y - BALL_R > by + BLOCK_H) {
                continue;
            }
            for (int col = 0; col < COLS; ++col) {
                if (!blocks[row][col]) {
                    continue;
                }
                const float bx = FIELD_LEFT + BLOCK_GAP + col * (bw + BLOCK_GAP);
                if (ball_x + BALL_R < bx || ball_x - BALL_R > bx + bw) {
                    continue;
                }
                blocks[row][col] = false;
                --blocks_left;
                score += (ROWS - row) * 10;
                // Bounce on the shallower penetration axis.
                const float overlap_x = std::min(ball_x + BALL_R - bx, bx + bw - (ball_x - BALL_R));
                const float overlap_y = std::min(ball_y + BALL_R - by, by + BLOCK_H - (ball_y - BALL_R));
                if (overlap_x < overlap_y) {
                    ball_vx = (ball_x < bx + bw / 2.0f) ? -std::abs(ball_vx) : std::abs(ball_vx);
                } else {
                    ball_vy = (ball_y < by + BLOCK_H / 2.0f) ? -std::abs(ball_vy) : std::abs(ball_vy);
                }
                audio.play_sound("kat", VolumePreset::HITSOUND);
                if (blocks_left <= 0) {
                    cleared = true;
                    score += 500;
                }
                row = ROWS; // one block per sub-step
                break;
            }
        }

        if (ball_y - BALL_R > 720.0f) {
            --lives;
            audio.play_sound("error", VolumePreset::ATTRACT_MODE);
            if (lives <= 0) {
                game_over = true;
            } else {
                reset_ball();
            }
        }
    }

    return std::nullopt;
}

void BreakoutScreen::draw() {
    const float s = scale();
    draw_rectangle(Rect{0, 0, static_cast<float>(tex.screen_width), static_cast<float>(tex.screen_height)},
                   Color(24, 28, 48, 255));
    // Field frame.
    draw_rectangle_lines_ex(Rect{FIELD_LEFT * s, FIELD_TOP * s, (FIELD_RIGHT - FIELD_LEFT) * s,
                                 (720.0f - FIELD_TOP) * s},
                            3.0f * s, Color(200, 210, 240, 255));

    const float bw = block_w();
    for (int row = 0; row < ROWS; ++row) {
        const float by = BLOCK_TOP + row * (BLOCK_H + BLOCK_GAP);
        for (int col = 0; col < COLS; ++col) {
            if (!blocks[row][col]) {
                continue;
            }
            const float bx = FIELD_LEFT + BLOCK_GAP + col * (bw + BLOCK_GAP);
            draw_rectangle_rounded(Rect{bx * s, by * s, bw * s, BLOCK_H * s}, 0.25f, 6, ROW_COLORS[row]);
        }
    }

    // Paddle and ball (don-coloured).
    draw_rectangle_rounded(Rect{(paddle_x - PADDLE_W / 2.0f) * s, PADDLE_Y * s, PADDLE_W * s, PADDLE_H * s},
                           0.6f, 8, Color(245, 245, 250, 255));
    draw_rectangle_rounded(Rect{(ball_x - BALL_R) * s, (ball_y - BALL_R) * s, BALL_R * 2.0f * s, BALL_R * 2.0f * s},
                           1.0f, 12, Color(240, 90, 70, 255));

    draw_text_at("SCORE " + std::to_string(score), FIELD_LEFT, 28.0f, 34, Color(255, 255, 255, 255));
    draw_text_at("LEVEL " + std::to_string(level), 560.0f, 28.0f, 34, Color(255, 255, 255, 255));
    std::string lives_text = "LIVES ";
    for (int i = 0; i < lives; ++i) {
        lives_text += "●";
    }
    draw_text_at(lives_text, 900.0f, 28.0f, 34, Color(255, 200, 120, 255));

    if (game_over) {
        draw_text_centred("GAME OVER", 330.0f, 72, Color(255, 120, 110, 255));
        draw_text_centred("ドンでもう一回 / 戻るキーでタイトルへ", 430.0f, 32, Color(255, 255, 255, 255));
    } else if (cleared) {
        draw_text_centred("CLEAR!", 330.0f, 72, Color(140, 240, 160, 255));
        draw_text_centred("ドンで次のレベル / 戻るキーでタイトルへ", 430.0f, 32, Color(255, 255, 255, 255));
    } else if (!ball_launched) {
        draw_text_centred("カッで移動　ドンで発射", 470.0f, 36, Color(255, 255, 255, 255));
    }
}
