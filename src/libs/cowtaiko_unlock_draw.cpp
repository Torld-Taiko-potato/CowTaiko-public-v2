#include "cowtaiko_unlock_draw.h"

#include "cowtaiko_unlock.h"
#include "gfx.h"
#include "gfx/text.h"
#include "gfx/texture.h"

#include <chrono>
#include <optional>

namespace cowtaiko {

    namespace {

        void draw_pill(const std::string& text, float x, float y, bool center_x) {
            const float s = tex.screen_height / 720.0f;
            const int font_size = static_cast<int>(24 * s);
            Font font = font_manager.get_font(text, font_size);
            const Vec2 dim = measure_text_ex(font, text.c_str(), static_cast<float>(font_size), 1.0f);
            const float pad_x = 14 * s;
            const float pad_y = 6 * s;
            const float width = dim.x + pad_x * 2;
            const Rect pill{center_x ? (tex.screen_width - width) / 2.0f : x, y, width, dim.y + pad_y * 2};
            draw_rectangle_rounded(pill, 0.5f, 8, Color(0, 0, 0, 160));
            draw_rectangle_rounded_lines_ex(pill, 0.5f, 8, 2.0f * s, Color(255, 255, 255, 200));
            draw_text_ex(font, text.c_str(), Vec2{pill.x + pad_x, pill.y + pad_y}, static_cast<float>(font_size),
                         1.0f, Color::WHITE);
        }

        // Title plate art (unlock.json "plate"), loaded once per path.
        // The art is textless and shown as background only; the title
        // name is not drawn over it. Titles without plate art keep
        // the text pill below.
        bool draw_title_plate(float x, float y, float width) {
            static std::string loaded_path;
            static std::optional<Texture> plate;
            const std::string path = current_title_plate_path();
            if (path.empty()) {
                return false;
            }
            if (path != loaded_path) {
                if (plate.has_value()) {
                    unload_texture(plate.value());
                    plate.reset();
                }
                loaded_path = path;
                Texture t = load_texture_mipmapped(path.c_str());
                if (is_texture_valid(t) && t.width > 0 && t.height > 0) {
                    plate = t;
                }
            }
            if (!plate.has_value()) {
                return false;
            }
            // Plate art may be a vertical animation sheet (the skin's
            // frame_top_rainbow is 6 bands of 272x32); cycle its frames.
            const int frames = current_title_plate_frames();
            const float frame_h = static_cast<float>(plate->height) / static_cast<float>(frames);
            const float height = width * frame_h / static_cast<float>(plate->width);
            int frame = 0;
            if (frames > 1) {
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now().time_since_epoch())
                                    .count();
                frame = static_cast<int>((ms / 120) % frames);
            }
            Rect src{0, frame_h * static_cast<float>(frame), static_cast<float>(plate->width), frame_h};
            Rect dest{x, y, width, height};
            draw_texture_pro(plate.value(), src, dest, Vec2{0, 0}, 0, Color::WHITE);
            // The plate sits on the song-select nameplate, replacing its
            // frame_top band (the "Donder Debut!" strip). Redraw the
            // plate outline and 1P badge over it, as nameplate.lua does.
            if (TextureObject* outline = tex.get_texture("global/nameplate/outline")) {
                tex.draw_texture(outline, {.x = x, .y = y});
            }
            TextureObject* badge = tex.get_texture("global/nameplate/1p");
            if (badge) {
                tex.draw_texture(badge, {.x = x, .y = y});
            }
            // Background art only: the title name is intentionally
            // not drawn over the plate (user decision 2026-12-27).
            return true;
        }

    } // namespace

    void draw_coin_title_overlay() {
        const float s = tex.screen_height / 720.0f;
        std::string text = "Cowコイン " + std::to_string(cow_coins());
        // below the mode pill (which sits at 12s with the same font size)
        draw_pill(text, 12 * s, 58 * s, false);
        // Current title on the 1P nameplate's title band
        // (bottom-left, where "Donder Debut!" sits): plate art as
        // background when the title has one, name text over the band.
        const auto [nx, ny] = tex.nameplate_xy("song_select_1p");
        const bool has_plate = draw_title_plate(nx, ny, 272 * s);
        // The title name belongs on the bottom-left nameplate band
        // (the "Donder Debut!" strip), not in a top-left pill.
        if (const std::string title = current_title_name(); !title.empty()) {
            if (!has_plate) {
                // Cover the default "Donder Debut!" lettering so the
                // title name sits cleanly on the band.
                draw_rectangle_rounded(Rect{nx, ny, 272 * s, 32 * s}, 0.5f, 8, Color(238, 90, 40, 255));
                if (TextureObject* outline = tex.get_texture("global/nameplate/outline")) {
                    tex.draw_texture(outline, {.x = nx, .y = ny});
                }
                if (TextureObject* badge = tex.get_texture("global/nameplate/1p")) {
                    tex.draw_texture(badge, {.x = nx, .y = ny});
                }
            }
            int font_size = static_cast<int>(20 * s);
            Font font = font_manager.get_font(title, font_size);
            Vec2 dim = measure_text_ex(font, title.c_str(), static_cast<float>(font_size), 1.0f);
            while (dim.x > 240 * s && font_size > 10) {
                font_size -= 1;
                font = font_manager.get_font(title, font_size);
                dim = measure_text_ex(font, title.c_str(), static_cast<float>(font_size), 1.0f);
            }
            draw_text_ex(font, title.c_str(),
                         Vec2{nx + (272 * s - dim.x) / 2.0f, ny + (32 * s - dim.y) / 2.0f},
                         static_cast<float>(font_size), 1.0f, Color(0, 0, 0, 255));
        }
    }

    void draw_lock_overlay(const std::string& condition_text) {
        const float s = tex.screen_height / 720.0f;
        draw_pill("ロック中: " + condition_text, 0, tex.screen_height - 120 * s, true);
    }

    void draw_grant_overlay(int amount, int balance, const std::string& new_titles_text) {
        const float s = tex.screen_height / 720.0f;
        std::string text;
        if (amount > 0) {
            text = "Cowコイン +" + std::to_string(amount) + "（所持 " + std::to_string(balance) + "）";
        }
        if (!new_titles_text.empty()) {
            if (!text.empty()) {
                text += "　";
            }
            text += "称号ゲット: " + new_titles_text;
        }
        if (!text.empty()) {
            draw_pill(text, 0, tex.screen_height - 64 * s, true);
        }
    }

} // namespace cowtaiko
