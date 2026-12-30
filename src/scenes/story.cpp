#include "story.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>

#include "../libs/cowpack.h"
#include "../libs/cowtaiko_mode.h"
#include "../libs/encoding.h"
#include "../libs/cowtaiko_unlock.h"
#include "../libs/file/scores.h"
#include "../libs/file/filesystem.h"
#include "../libs/input/input.h"
#include "../objects/game/battle_match.h"
#ifdef _WIN32
#include "../platform/platform_windows.h"
#endif

namespace story_data = cowtaiko::story;

namespace {

    float scale() {
        return tex.screen_height / 720.0f;
    }

    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // conditions in story battles.
    // Debug builds only (NDEBUG undefined, same rule as the save
    // tamper guard): free map movement to locked stages and a
    // temporary auto-play toggle. Release builds compile both out,
    // so normal play cannot open modifiers / auto in story.
    constexpr bool STORY_DEBUG =
#ifndef NDEBUG
        true;
#else
        false;
#endif

    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // player's name, or the YouTube name, doubles enemy HP / exam
    // limits and fields the special final-boss chart. It is also
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    bool is_special_name(const std::string& player_name) {
        // The special name itself is not part of the public source.
        return player_name == "（非公開）";
    }

    int story_difficulty_multiplier(const std::string& player_name) {
        return is_special_name(player_name) ? 2 : 1;
    }

    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // lane on the bottom side, no characters, credits scrolling over
    // backgrounds that change above the lane (user request).
    // Story titles (unlock.json "titles", story condition per chapter).
    const char* story_title_for_chapter(int chapter) {
        switch (chapter) {
        case 1: return ""; // chapter titles live in the (private) unlock data
        case 2: return "";
        case 3: return "";
        case 4: return "";
        case 5: return "";
        case 6: return "";
        default: return "";
        }
    }

    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // lane art is 176px tall, so its top is at 544 (user: no empty
    // band under the lane). Credits get everything above it.
    constexpr float END_ROLL_LANE_Y = 544.0f;

    bool is_end_roll_node(const story_data::Node& node) {
        return node.id == 57 || node.title == "エンドロール";
    }

    // Story difficulty (user request): easy / normal / hard, chosen on
    // first entry and changeable from the map with F9. Easy drops the
    // chart one course and exam limits to half; hard raises the chart
    // one course (capped at oni) and exam limits to 1.5x. Enemy HP was
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // clearable with no items): easy 80% / normal 140% / hard 220% of
    // the node base, with the damage ratio in BattleGameScreen::on_note
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // on top.
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // player name is the easter-egg name. It fields the hard chart
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // the name x2 on top, plus the special final-boss chart.
    bool hidden_level_unlocked(const std::string& player_name) {
        return story_data::save().hard_final_cleared && is_special_name(player_name);
    }
    int story_level() {
        const int level = story_data::save().difficulty_level;
        return level >= 1 && level <= 4 ? level : 2;
    }
    double story_level_scale() {
        return story_level() == 1 ? 0.5 : story_level() >= 3 ? 1.5 : 1.0;
    }
    double story_hp_scale() {
        return story_level() == 1 ? 0.8 : story_level() >= 3 ? 2.2 : 1.4;
    }
    int story_chart_offset() {
        return story_level() == 1 ? -1 : story_level() >= 3 ? 1 : 0;
    }
    const char* story_level_name(int level) {
        return level == 1   ? "イージー"
               : level == 3 ? "ハード"
               : level == 4 ? "？？？"
                            : "ノーマル";
    }
    // How many entries the difficulty select shows for this player.
    int story_level_count(const std::string& player_name) {
        return hidden_level_unlocked(player_name) ? 4 : 3;
    }
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // sequence is skipped there too; winning goes straight to the
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    bool hidden_level_single_boss() {
        return story_level() == 4;
    }
    bool hidden_level_skipped_node(int node_id) {
        return hidden_level_single_boss() &&
               (node_id == 54 || node_id == 55 || node_id == 56);
    }
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // stage and Debug free-map movement must not set it. Callers
    // pass whether this clear came from actual progression.
    void record_final_clear(bool progression) {
        if (progression && story_level() >= 3 &&
            !story_data::save().hard_final_cleared) {
            story_data::save().hard_final_cleared = true;
        }
    }

    bool special_boss(const story_data::Node& node, const std::string& player_name) {
        return story_difficulty_multiplier(player_name) > 1 && node.boss &&
               node.chapter == 8 && !node.scripted_lose;
    }

    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    std::string special_boss_song_override(const story_data::Node& node,
                                                 const std::string& player_name) {
        if (!special_boss(node, player_name)) {
            return {};
        }
        return "cowtaiko/story-songs/sample/sample.tja";
    }

    // Does this .tja actually carry the given course (0 easy ..
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // when the chart has one (a missing course would play empty).
    bool song_has_course(const fs::path& song, int difficulty) {
        static const char* COURSES[] = {"Easy", "Normal", "Hard", "Oni", "Edit"};
        if (difficulty < 0 || difficulty > 4) {
            return false;
        }
        std::string text;
        if (const auto bytes = cowpack::read_entry(song)) {
            text.assign(bytes->begin(), bytes->end());
        } else {
            std::ifstream in(song, std::ios::binary);
            if (!in) {
                return false;
            }
            text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        std::istringstream in(utf8_from_utf8_or_sjis(text));
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.rfind("COURSE:", 0) == 0 &&
                line.substr(7) == COURSES[difficulty]) {
                return true;
            }
        }
        return false;
    }

    // The chart/difficulty actually fielded for a battle node,
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // Exception (user request): a battle whose base difficulty
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // carry only the Edit course, so the oni cap left no chart
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // fields its own oni chart instead.
    fs::path effective_battle_song(const story_data::Node& node,
                                   const std::string& player_name, int& difficulty) {
        const int cap = story_level() == 4 ? 4 : 3;
        const bool force_base_ura = node.difficulty >= 4;
        const auto chart_difficulty = [&] {
            return force_base_ura
                       ? 4
                       : std::clamp(node.difficulty + story_chart_offset(), 0, cap);
        };
        difficulty = chart_difficulty();
        const std::string override_song = special_boss_song_override(node, player_name);
        if (!override_song.empty()) {
            difficulty = 3; // oni (omote)
            story_data::Node swapped = node;
            swapped.song = override_song;
            const fs::path song =
                story_data::resolve_song(swapped, cowtaiko::library_paths(*global_data.config));
            if (!song.empty()) {
                return song;
            }
            difficulty = chart_difficulty();
        }
        const fs::path song =
            story_data::resolve_song(node, cowtaiko::library_paths(*global_data.config));
        if (!song.empty() && !song_has_course(song, difficulty)) {
            // Some story charts carry a single course (the final
            // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
            // fielding the clamped difficulty would load an empty
            // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
            // back to the available course nearest the node's base
            // difficulty instead.
            int best = -1;
            for (int c = 0; c <= 4; ++c) {
                if (!song_has_course(song, c)) {
                    continue;
                }
                const int dist = c > node.difficulty ? c - node.difficulty
                                                     : node.difficulty - c;
                const int best_dist = best > node.difficulty
                                          ? best - node.difficulty
                                          : node.difficulty - best;
                if (best < 0 || dist < best_dist) {
                    best = c;
                }
            }
            if (best >= 0) {
                difficulty = best;
            }
        }
        return song;
    }

    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // for the player (user request).
    std::vector<story_data::DialogueLine> effective_dialogue_lines(
        const story_data::Node& node, bool win_dialogue,
        const std::string& player_name, bool prologue_intro = false) {
        std::vector<story_data::DialogueLine> lines =
            win_dialogue ? node.win_lines : node.lines;
        if (!win_dialogue && prologue_intro && node.id == 56) {
            // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
            // first three lines verbatim, then the real stage-3
            // dialogue follows (user request).
            if (const story_data::Node* prologue =
                    story_data::chapter().find(-1)) {
                const size_t count = std::min<size_t>(3, prologue->lines.size());
                lines.insert(lines.begin(), prologue->lines.begin(),
                             prologue->lines.begin() + count);
            }
        }
        if (!win_dialogue && node.id == 53 &&
            story_difficulty_multiplier(player_name) > 1) {
            const std::vector<story_data::DialogueLine> special = {
                {"？？？", "ふつーのバトルじゃものたりないよな"},
                {"？？？", "だからトクベツな曲を選んだぜ"},
                {"？？？", "不可0、可2以下で来い"},
            };
            lines.insert(lines.begin(), special.begin(), special.end());
        }
        return lines;
    }

    std::string effective_win_label(const story_data::Node& node,
                                    const std::string& player_name) {
        if (special_boss(node, player_name)) {
            return "不可0・可2以下＋高スコア＋ノルマクリア！";
        }
        if (node.boss && node.chapter == 8 && !node.scripted_lose) {
            // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
            return node.id == 54 ? "高スコア＋連打20打以上＋ノルマクリア！"
                                 : "ボスより高スコア＋ノルマクリア！";
        }
        if (is_end_roll_node(node)) {
            return "最後まで演奏しよう！";
        }
        // Every story battle also requires a norma (gauge) clear.
        return story_data::win_condition_label(
                   node, story_difficulty_multiplier(player_name) * story_level_scale()) +
               "＋ノルマクリア";
    }

    void draw_story_text(const std::string& text, float x, float y, int size, Color color, bool center = false) {
        const float s = scale();
        const int font_size = static_cast<int>(size * s);
        Font font = font_manager.get_font(text, font_size);
        float draw_x = x * s;
        if (center) {
            const Vec2 dim = measure_text_ex(font, text.c_str(), static_cast<float>(font_size), 1.0f);
            draw_x = (tex.screen_width - dim.x) / 2.0f;
        }
        // White outline (user request): copies of the text in a ring around
        // the glyphs. Light text also gets a dark inner ring so it stays
        // readable on bright backgrounds; dark text gets the white ring
        // alone, which keeps the chunky font from blobbing together.
        const float luminance = 0.299f * color.r + 0.587f * color.g + 0.114f * color.b;
        const float radius = std::clamp(size / 13.0f, 2.0f, 4.0f);
        auto ring = [&](Color ring_color, float ring_radius) {
            for (int i = 0; i < 16; ++i) {
                const float angle = static_cast<float>(i) * 3.14159265f / 8.0f;
                draw_text_ex(font, text.c_str(),
                             Vec2{draw_x + std::cos(angle) * ring_radius * s,
                                  y * s + std::sin(angle) * ring_radius * s},
                             static_cast<float>(font_size), 1.0f, ring_color);
            }
        };
        ring(Color(255, 255, 255, color.a), radius + (luminance > 160.0f ? 1.6f : 0.0f));
        if (luminance > 160.0f) {
            ring(Color(40, 30, 25, color.a), radius * 0.55f);
        }
        draw_text_ex(font, text.c_str(), Vec2{draw_x, y * s}, static_cast<float>(font_size), 1.0f, color);
    }

    // Width of story text in unscaled (1280x720) coordinates.
    float story_text_width(const std::string& text, int size) {
        const float s = scale();
        const int font_size = static_cast<int>(size * s);
        Font font = font_manager.get_font(text, font_size);
        return measure_text_ex(font, text.c_str(), static_cast<float>(font_size), 1.0f).x / s;
    }

    // Right-aligned story text ending at right_x, so long enemy names /
    // condition labels grow leftwards instead of running under the
    // song-count ("1\u66f2\u76ee") display at the top right.
    void draw_story_text_right(const std::string& text, float right_x, float y, int size, Color color) {
        draw_story_text(text, right_x - story_text_width(text, size), y, size, color);
    }

    void draw_image(const std::string& name, float x, float y, float w, float h) {
        const float s = scale();
        if (tex.has_texture(name)) {
            TextureObject* obj = tex.get_texture(name);
            if (obj && obj->width > 0 && obj->height > 0) {
                const float img_scale = (w * s) / static_cast<float>(obj->width);
                tex.draw_texture(obj, {.scale = img_scale,
                                       .x = x * s,
                                       .y = y * s,
                                       .x2 = 0,
                                       .y2 = h * s - static_cast<float>(obj->height) * img_scale});
                return;
            }
        }
        draw_rectangle_rounded(Rect{x * s, y * s, w * s, h * s}, 0.12f, 8, Color(90, 140, 90, 255));
    }


    // Backgrounds differ per chapter and scene. Chapter 1 keeps the
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // nursery and the viscount's garden. Missing textures (old skin)
    // fall back to the chapter 1 art.
    void draw_background(const std::string& name, const std::string& fallback) {
        draw_image(tex.has_texture(name) ? name : fallback, 0, 0, 1280, 720);
    }

    std::string map_background(int chapter) {
        switch (chapter) {
        case 2: return "story/map_bg_2";
        case 3: return "story/map_bg_3";
        case 4: return "story/map_bg_4";
        case 5: return "story/map_bg_5";
        case 6: return "story/map_bg_6";
        case 7: return "story/map_bg_7";
        case 8: return "story/map_bg_z";
        default: return "story/map_bg";
        }
    }

    std::string scene_background(const story_data::Node* node) {
        if (!node) {
            return "story/dialogue_bg";
        }
        switch (node->chapter) {
        case 3: return "story/dialogue_bg_ch3";
        case 4: return "story/dialogue_bg_ch4";
        case 5: return "story/dialogue_bg_ch5";
        case 6:
            if (node->title.find("地点A") != std::string::npos) {
                return "story/dialogue_bg_f";
            }
            return "story/dialogue_bg_e";
        case 7:
            if (node->title.find("地点B") != std::string::npos ||
                node->title.find("地点C") != std::string::npos) {
                return "story/dialogue_bg_j";
            }
            if (node->title.find("地点D") != std::string::npos ||
                node->title.find("地点E") != std::string::npos) {
                return "story/dialogue_bg_i";
            }
            if (node->title.find("地点F") != std::string::npos ||
                node->title.find("地点G") != std::string::npos) {
                return "story/dialogue_bg_g";
            }
            return "story/dialogue_bg_h";
        case 8: return "story/dialogue_bg_z";
        default: break;
        }
        if (node->chapter != 2) {
            return "story/dialogue_bg";
        }
        if (node->title.find("地点H") != std::string::npos ||
            node->title.find("倉庫") != std::string::npos) {
            return "story/dialogue_bg_d";
        }
        if (node->title.find("地点I") != std::string::npos) {
            return "story/dialogue_bg_c";
        }
        return "story/dialogue_bg_b";
    }

    // Enemy art variations (user request): executives get expression /
    // pose variants per scene and the rank-and-file soldiers get
    // chapter-appropriate uniforms instead of everyone sharing the
    // scout / general art. Returns the texture key without "story/".
    std::string enemy_texture_name(const std::string& enemy, bool boss, int chapter) {
        auto has = [&](const char* key) {
            return enemy.find(key) != std::string::npos;
        };
        if (enemy == "敵A" || enemy == "敵B" ||
            enemy == "敵C") {
            return "enemy_shadow_a";
        }
        if (enemy == "敵D") {
            return "enemy_shadow_b";
        }
        if (enemy == "敵E") {
            return chapter >= 8 ? "enemy_shadow_b" : "enemy_shadow";
        }
        if (has("敵F")) {
            if (has("共演")) return "enemy_boss_friendly";
            if (has("再戦")) return "enemy_boss_angry";
            return "enemy_boss";
        }
        if (has("敵G")) return "enemy_scout_a";
        if (has("敵H")) return "enemy_scout_b";
        if (enemy == "敵I") return "enemy_noble_a";
        if (has("敵J")) {
            if (has("前哨")) return "enemy_officer_a";
            if (has("再戦")) return "enemy_officer_b";
            return "enemy_officer";
        }
        if (enemy == "敵K") return "enemy_count_a";
        if (has("地点A")) return "enemy_type_a";
        if (has("砂漠") || has("峡谷")) return "enemy_type_g";
        if (has("オアシス")) return "enemy_type_h";
        if (has("従者")) return "enemy_type_i";
        if (has("記録庫") || has("回廊") || has("敵M")) return "enemy_type_b";
        if (has("倉庫")) return "enemy_type_j";
        if (has("泉")) return "enemy_type_k";
        if (has("蔓")) return "enemy_type_l";
        if (has("庭師") || has("白薔薇")) return "enemy_type_c";
        if (has("地点D") || has("桟橋") || has("港")) return "enemy_type_d";
        if (has("汽笛")) return "enemy_type_e";
        if (has("敵L")) return "enemy_type_f";
        return boss ? "enemy_boss" : "enemy_cow";
    }

    void draw_panel(float x, float y, float w, float h, Color fill) {
        const float s = scale();
        draw_rectangle_rounded(Rect{x * s, y * s, w * s, h * s}, 0.08f, 8, fill);
        draw_rectangle_rounded_lines_ex(Rect{x * s, y * s, w * s, h * s}, 0.08f, 8, 3.0f * s,
                                        Color(255, 255, 255, 220));
    }

    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // instead of floating over the background.
    void draw_ground_shadow(float cx, float ground_y, float w) {
        const float s = scale();
        draw_rectangle_rounded(Rect{(cx - w / 2.0f) * s, (ground_y - 9.0f) * s, w * s, 18.0f * s}, 1.0f, 8,
                               Color(20, 60, 20, 110));
    }

    enum class ShopKind { Milk, Charm, Attack, Exp, Coin };
    struct ShopItem {
        const char* name;
        const char* desc;
        const char* merchant_line;
        int price;
        ShopKind kind;
        int amount = 1;
    };
    // Shop lineups differ per chapter (user request): later chapters
    // stock bundles and stronger versions at higher prices, and some
    // charms only appear in certain chapters.
    const std::vector<ShopItem>& shop_items(int chapter) {
        static const std::vector<ShopItem> CH1 = {
            {"温かいミルク", "次のバトルで敵HPが20%減る", "温かいミルクだよ。敵が弱るよ", 10, ShopKind::Milk},
            {"牛鈴のお守り", "ミス時の敵HP回復を1/5で防ぐ", "お守りがあれば、回復を防げるよ", 100, ShopKind::Charm},
            {"太鼓のバチ強化", "攻撃力アップ（永続）", "バチを強くすると、攻撃アップだよ", 50, ShopKind::Attack},
            {"経験のお守り", "EXPアップ（永続）", "経験がたくさん入るお守りだよ", 40, ShopKind::Exp},
            {"コインのお守り", "Cowコイン報酬アップ（永続）", "Cowコインが増えるお守りだよ", 40, ShopKind::Coin},
        };
        static const std::vector<ShopItem> CH2 = {
            {"温かいミルク", "次のバトルで敵HPが20%減る", "地点Hの子牛たちも大好きなミルクだよ", 15, ShopKind::Milk},
            {"ミルク3本セット", "温かいミルク3本ぶん", "まとめ買いがお得だよ", 40, ShopKind::Milk, 3},
            {"牛鈴のお守り", "ミス時の敵HP回復を1/5で防ぐ", "清めたお守りだよ", 90, ShopKind::Charm},
            {"太鼓のバチ強化", "攻撃力アップ（永続）", "硬い木で作ったバチだよ", 60, ShopKind::Attack},
            {"経験のお守り", "EXPアップ（永続）", "子牛の成長を見守るお守りだよ", 50, ShopKind::Exp},
        };
        static const std::vector<ShopItem> CH3 = {
            {"ミルク", "次のバトルで敵HPが20%減る", "新鮮なミルクだよ", 20, ShopKind::Milk},
            {"牛鈴のお守り", "ミス時の敵HP回復を1/5で防ぐ", "潮風にも負けないお守りだよ", 120, ShopKind::Charm},
            {"太鼓のバチ強化", "攻撃力アップ（永続）", "職人に削ってもらったバチだよ", 80, ShopKind::Attack},
            {"コインのお守り", "Cowコイン報酬アップ（永続）", "商人の勘が冴えるお守りだよ", 60, ShopKind::Coin},
            {"経験のお守り", "EXPアップ（永続）", "知恵が詰まったお守りだよ", 70, ShopKind::Exp},
        };
        static const std::vector<ShopItem> CH4 = {
            {"温かいミルク", "次のバトルで敵HPが20%減る", "温めたミルクだよ", 25, ShopKind::Milk},
            {"ミルク5本セット", "温かいミルク5本ぶん", "登山の備えにどうだい", 100, ShopKind::Milk, 5},
            {"牛鈴のお守り", "ミス時の敵HP回復を1/5で防ぐ", "鈴を付けたお守りだよ", 150, ShopKind::Charm},
            {"剛バチ強化", "攻撃力アップ+2（永続）", "岩をも砕く剛バチだよ", 180, ShopKind::Attack, 2},
            {"経験のお守り", "EXPアップ（永続）", "太鼓の音が聞こえるお守りだよ", 80, ShopKind::Exp},
        };
        static const std::vector<ShopItem> CH5 = {
            {"ミルク", "次のバトルで敵HPが20%減る", "雲の上で冷やしたミルクだよ", 30, ShopKind::Milk},
            {"牛鈴のお守り", "ミス時の敵HP回復を1/5で防ぐ", "鈴のお守りだよ", 200, ShopKind::Charm},
            {"太鼓のバチ強化", "攻撃力アップ（永続）", "丈夫なバチだよ", 120, ShopKind::Attack},
            {"コインのお守り", "Cowコイン報酬アップ（永続）", "商人が置いていったお守りだよ", 90, ShopKind::Coin},
            {"経験のお守り", "EXPアップ（永続）", "知恵のお守りだよ", 100, ShopKind::Exp},
        };
        static const std::vector<ShopItem> CH6 = {
            {"氷山ミルク", "次のバトルで敵HPが20%減る", "最後のミルクだよ", 40, ShopKind::Milk},
            {"ミルク10本セット", "温かいミルク10本ぶん", "全部持っていきな。応援してるよ", 300, ShopKind::Milk, 10},
            {"牛鈴のお守り", "ミス時の敵HP回復を1/5で防ぐ", "音が澄むお守りだよ", 250, ShopKind::Charm},
            {"剛バチ強化", "攻撃力アップ+2（永続）", "仕上げの剛バチだよ", 250, ShopKind::Attack, 2},
            {"コインのお守り", "Cowコイン報酬アップ（永続）", "帰ってきたらまた買っておくれ", 120, ShopKind::Coin},
        };
        switch (chapter) {
        case 2: return CH2;
        case 3: return CH3;
        case 4: return CH4;
        case 5: return CH5;
        case 6: return CH5;
        case 7: return CH6;
        case 8: return CH6;
        default: return CH1;
        }
    }

    std::string replace_all(std::string text, const std::string& from, const std::string& to) {
        size_t pos = 0;
        while ((pos = text.find(from, pos)) != std::string::npos) {
            text.replace(pos, from.size(), to);
            pos += to.size();
        }
        return text;
    }

    std::string difficulty_label(int difficulty) {
        switch (difficulty) {
        case 0: return "かんたん（梅）";
        case 1: return "ふつう（竹）";
        case 2: return "むずかしい（松）";
        case 3: return "おに（鬼）";
        case 4: return "おに（裏）";
        default: return "難易度" + std::to_string(difficulty);
        }
    }

    // Song title (TITLEJA preferred) and star level for the node's course,
    // read from the .tja header for the battle-intro panel.
    void song_info(const fs::path& song, int difficulty, std::string& title, int& level) {
        title = song.stem().string();
        level = -1;
        // Distribution build: the chart lives in the encrypted story
        // pack, so read its header from the decrypted entry instead of
        // a plain file (otherwise the panel falls back to the English
        // file name and TITLEJA is never seen).
        std::string text;
        if (const auto bytes = cowpack::read_entry(song)) {
            text.assign(bytes->begin(), bytes->end());
        } else {
            std::ifstream in(song, std::ios::binary);
            if (!in) {
                return;
            }
            text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
            static_cast<unsigned char>(text[1]) == 0xBB &&
            static_cast<unsigned char>(text[2]) == 0xBF) {
            text.erase(0, 3);
        }
        std::istringstream in(utf8_from_utf8_or_sjis(text));
        static const char* COURSES[] = {"Easy", "Normal", "Hard", "Oni", "Edit"};
        const std::string want = difficulty >= 0 && difficulty < 5 ? COURSES[difficulty] : "";
        std::string line;
        std::string title_ja;
        bool in_course = false;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            auto value = [&](const char* key) -> std::string {
                const std::string prefix = std::string(key) + ":";
                return line.rfind(prefix, 0) == 0 ? line.substr(prefix.size()) : "";
            };
            if (std::string v = value("TITLEJA"); !v.empty()) {
                title_ja = v;
            } else if (std::string v = value("TITLE"); !v.empty() && title_ja.empty()) {
                title = v;
            } else if (std::string v = value("COURSE"); !v.empty()) {
                in_course = v == want;
            } else if (in_course) {
                if (std::string v = value("LEVEL"); !v.empty()) {
                    level = std::atoi(v.c_str());
                    break;
                }
            }
        }
        if (!title_ja.empty()) {
            title = title_ja;
        }
    }

    // Story SE: existing skin sounds reused under story_* names (temporary
    // reuse, replace before publishing like the other story assets).
    // Assignments are listed in docs/cowtaiko-story.md.
    void play_se(const char* name, float gain = 1.0f) {
        if (audio.has_sound(name)) {
            audio.play_sound(name, VolumePreset::SOUND, gain);
        }
    }

    void load_story_sounds() {
        struct SeDef { const char* path; const char* name; };
        constexpr SeDef DEFS[] = {
            {"Sounds/global/timer_blip.ogg", "story_se_select"},
            {"Sounds/dan_select/confirm_box.ogg", "story_se_decide"},
            {"Sounds/song_select/cancel.ogg", "story_se_cancel"},
            {"Sounds/campaign/kinotake_se_popup.ogg", "story_se_popup"},
            {"Sounds/reward_shop/se_shopopen.ogg", "story_se_shop_open"},
            {"Sounds/reward_shop/se_casher.ogg", "story_se_buy"},
            {"Sounds/reward_shop/se_get.ogg", "story_se_get"},
            {"Sounds/reward_shop/se_medalfall.ogg", "story_se_coin"},
            {"Sounds/entry/bncoin_notenough.ogg", "story_se_buy_fail"},
            {"Sounds/battle_result/se_lvup.ogg", "story_se_levelup"},
            {"Sounds/battle_result/vo_lvup.ogg", "story_se_levelup_voice"},
            {"Sounds/battle_result/jingle_win.ogg", "story_se_win"},
            {"Sounds/battle_result/jingle_boss.ogg", "story_se_win_boss"},
            {"Sounds/dan_result/atmos_fail.ogg", "story_se_lose"},
            {"Sounds/game_over/jingle.ogg", "story_se_ending"},
            {"Sounds/battle_result/se_complete.ogg", "story_se_cleared"},
            {"Sounds/result/crown.ogg", "story_se_crown"},
            {"Sounds/song_select/battle_story/se_boss_title.ogg", "story_se_shadow"},
            {"Sounds/game/enso_battle/se_boss_knock.ogg", "story_se_boss_knock"},
            {"Sounds/game/enso_battle/se_boss_shake.ogg", "story_se_miss"},
            {"Sounds/game/enso_battle/se_boss_land.ogg", "story_se_boss_land"},
            {"Sounds/campaign/kinotake_se_tsuzumi.ogg", "story_se_battle_start"},
            {"Sounds/song_select/voice_start_song_1p.ogg", "story_se_start_voice"},
            // vo_stage_don is "次のステージに進めるよ！", not a start voice
            {"Sounds/battle_result/vo_stage_don.ogg", "story_se_next_stage"},
            {"Sounds/song_select/voice_battle_begin.ogg", "story_se_boss_voice"},
        };
        for (const SeDef& def : DEFS) {
            if (!audio.has_sound(def.name)) {
                audio.load_sound(resolve_skin_path(def.path), def.name);
            }
        }
    }

} // namespace

const story_data::Node* StoryScreen::current_node() const {
    if (active_node != NO_NODE) {
        if (const story_data::Node* node = story_data::chapter().find(active_node)) {
            return node;
        }
    }
    return story_data::chapter().find(story_data::save().node);
}

std::string StoryScreen::speaker_name(const std::string& speaker) const {
    if (speaker == "player") {
        return player_name;
    }
    return speaker;
}

void StoryScreen::on_screen_start() {
    Screen::on_screen_start();
    cowtaiko::unlock_init(cowtaiko::song_paths(*global_data.config, CowTaikoMode::Official));
    story_data::load_save();
    for (const int cleared : story_data::save().cleared_chapters) {
        cowtaiko::record_story_clear(cleared);
    }
    player_name = scores_manager.player_1_data.username;
    if (player_name.empty()) {
        player_name = "旅人";
    }
    if (story_data::save().difficulty_level == 4 && !hidden_level_unlocked(player_name)) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        story_data::save().difficulty_level = 3;
        story_data::store_save();
    }
    reset_freeze = false;
    state = State::Map;
    volume_choice = 0;
    difficulty_return = State::Map;
    if (!global_data.story_battle.pending_result && !auto_start_end_roll &&
        !story_data::save().final_reset) {
        // Story mode opens on the volume (チャプター) select; picking
        // a volume goes to the usual map (user request). Returning
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        // start skip it so those flows stay as they were.
        state = State::VolumeSelect;
    }
    message.clear();
    {
        auto pd = scores_manager.get_player_data(get_player_id(global_data.player_num));
        hero = make_chara_from_player_data(pd ? &*pd : nullptr);
        if (pd) {
            hero->set_don_colors(pd->chara_color_1, pd->chara_color_2, pd->chara_color_3);
            hero->apply_face(pd->chara_face_index);
        } else {
            hero->set_don_colors(chara_default_color_1(global_data.player_num),
                                 chara_default_color_2(global_data.player_num), {249, 240, 225, 255});
        }
        hero_anim = AnimIndex::DON_NORMAL;
        hero->set_anim(hero_anim);
    }
    load_story_sounds();
    if (global_data.story_battle.pending_result) {
        apply_battle_result();
    }
    if (story_data::save().final_reset) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        selected_node = -1;
        active_node = NO_NODE;
    } else if (selected_node == NO_NODE) {
        selected_node = story_data::save().node;
    }
    audio.load_sound(resolve_skin_path("Sounds/campaign/kinotake_bgm.ogg"), "story_bgm_map");
    audio.load_sound(resolve_skin_path("Sounds/entry/name_select_bgm.ogg"), "story_bgm_dialogue");
    audio.load_sound(resolve_skin_path("Sounds/reward_shop/shop_bgm.ogg"), "story_bgm_shop");
    audio.load_sound(resolve_skin_path("Sounds/dan_result/bgm.ogg"), "story_bgm_ending");
    audio.load_sound(resolve_skin_path("Sounds/result/bgm.ogg"), "story_bgm_cleared");
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // The freeze buzz slices this track.
    audio.load_sound(resolve_skin_path("Sounds/story/reset.ogg"), "story_bgm_reset");
    for (const char* bgm : {"story_bgm_map", "story_bgm_dialogue", "story_bgm_shop",
                            "story_bgm_ending", "story_bgm_cleared", "story_bgm_reset"}) {
        audio.set_sound_loop(bgm, true);
    }
    current_bgm.clear();
    update_bgm();
    if (auto_start_end_roll) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        // the map / dialogue / panel in between.
        fade_phase = FadePhase::None;
        pending = Pending::None;
        return;
    }
    fade_phase = FadePhase::In;
    fade_start_ms = get_current_ms();
}

void StoryScreen::start_reset_freeze() {
    if (reset_freeze) {
        return;
    }
    reset_freeze = true;
    reset_freeze_start_ms = get_current_ms();
    reset_freeze_bgm_pos =
        !current_bgm.empty() && audio.has_sound(current_bgm)
            ? audio.get_sound_time_played(current_bgm)
            : 0.0f;
    if (!current_bgm.empty() && audio.has_sound(current_bgm)) {
        // Loop a 40ms slice of the BGM at the freeze point,
        // butt-joined with no crossfade (user freeze guide:
        // 30-60ms slice repeated gaplessly, then sudden silence).
        // Pitch untouched, no added beep.
        audio.set_sound_loop(current_bgm, true);
        audio.set_sound_loop_region(current_bgm, reset_freeze_bgm_pos,
                                    reset_freeze_bgm_pos + 0.040f);
        audio.seek_sound(current_bgm, reset_freeze_bgm_pos);
    }
    fade_phase = FadePhase::None;
    pending = Pending::None;
}

void StoryScreen::finish_reset_freeze() {
    // Cut the buzz dead (no fade) before exiting.
    if (!current_bgm.empty() && audio.has_sound(current_bgm)) {
        audio.stop_sound(current_bgm);
    }
    story_data::SaveData& save = story_data::save();
    save.final_reset = true;
    save.chapter = 1;
    save.node = -1;
    selected_node = -1;
    active_node = NO_NODE;
    story_data::store_save();
    std::_Exit(0);
}

void StoryScreen::advance_to(int next_id) {
    story_data::SaveData& save = story_data::save();
    const story_data::Node* from = story_data::chapter().find(active_node);
    if (active_node != NO_NODE &&
        std::find(save.visited_nodes.begin(), save.visited_nodes.end(), active_node) ==
            save.visited_nodes.end()) {
        save.visited_nodes.push_back(active_node);
    }
    if (from && from->id == 55 && !hidden_level_single_boss()) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        // replaying used to skip the exit, so the game did not close.
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        // THERE IS NO GAME style): the game actually exits here.
        // On the next launch the story map looks brand new -- only
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        // Freeze first (white wash + stuttering BGM), exit after;
        // finish_reset_freeze() writes the fake-reset save.
        start_reset_freeze();
        return;
    }
    if (replaying) {
        // Revisiting a cleared stage: back to the map, progress untouched.
        replaying = false;
        selected_node = active_node;
        active_node = NO_NODE;
        state = State::Map;
        story_data::store_save();
        return;
    }
    // Converging branch routes (chapter 2): if the next node was
    // already done the other way round, skip ahead instead.
    if (from && from->next_alt >= 0 &&
        std::find(save.visited_nodes.begin(), save.visited_nodes.end(), next_id) !=
            save.visited_nodes.end()) {
        next_id = from->next_alt;
    }
    if (hidden_level_skipped_node(next_id)) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        // that would land there (e.g. a save left mid-final-boss on
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        next_id = 57;
    }
    if (!replaying && next_id == 55 && story_data::chapter().find(next_id)) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        save.node = next_id;
        save.chapter = story_data::chapter().find(next_id)->chapter;
        selected_node = next_id;
        active_node = next_id;
        line_index = 0;
        message.clear();
        state = State::Dialogue;
        story_data::store_save();
        return;
    }
    const int from_id = active_node;
    active_node = NO_NODE;
    if (next_id < 0 || !story_data::chapter().find(next_id)) {
        save.chapter_cleared = true;
        if (from) {
            const int cleared_chapter =
                from->clear_chapter > 0 ? from->clear_chapter : from->chapter;
            story_data::mark_chapter_cleared(cleared_chapter);
            cowtaiko::record_story_clear(cleared_chapter, story_data::save().difficulty_level);
            if (cleared_chapter == 8) {
                record_final_clear(true);
            }
        }
        cleared_node = from_id;
        state = State::Cleared;
        play_se("story_se_cleared");
        play_se("story_se_crown");
        play_se("story_se_get");
    } else {
        save.node = next_id;
        save.chapter = story_data::chapter().find(next_id)->chapter;
        selected_node = next_id;
        state = State::Map;
    }
    story_data::store_save();
}

void StoryScreen::request_transition(Pending action, int next_id) {
    if (fade_phase != FadePhase::None) {
        return;
    }
    pending = action;
    pending_next = next_id;
    fade_phase = FadePhase::Out;
    fade_start_ms = get_current_ms();
}

std::optional<Screens> StoryScreen::run_pending() {
    const Pending action = pending;
    pending = Pending::None;
    switch (action) {
    case Pending::EnterNode:
        enter_node();
        break;
    case Pending::Advance:
        advance_to(pending_next);
        break;
    case Pending::Battle: {
        const story_data::Node* node = current_node();
        if (node) {
            stop_bgm();
            return start_battle(*node);
        }
        break;
    }
    case Pending::ToBattleIntro: {
        state = State::BattleIntro;
        play_se("story_se_popup", 0.8f);
        intro_song_title.clear();
        intro_song_level = -1;
        intro_song_difficulty = -1;
        if (const story_data::Node* node = current_node()) {
            int difficulty = node->difficulty;
            const fs::path song = effective_battle_song(*node, player_name, difficulty);
            intro_song_difficulty = difficulty;
            if (!song.empty()) {
                song_info(song, difficulty, intro_song_title, intro_song_level);
            }
        }
        break;
    }
    case Pending::ToMap:
        state = State::Map;
        break;
    case Pending::ToVolumeSelect:
        state = State::VolumeSelect;
        break;
    case Pending::ToCleared:
        state = State::Cleared;
        play_se("story_se_cleared");
        play_se("story_se_crown");
        play_se("story_se_get");
        break;
    case Pending::ExitEntry:
        stop_bgm();
        return on_screen_end(Screens::ENTRY);
    case Pending::None:
        break;
    }
    update_bgm();
    return std::nullopt;
}

// Per-scene BGM from the skin's existing tracks (temporary reuse, replace
// before publishing like the other story assets). Battle uses its own
// song, so story BGM stops before the battle screen starts.
void StoryScreen::update_bgm() {
    std::string want;
    switch (state) {
    case State::Map:
    case State::Branch: want = "story_bgm_map"; break;
    case State::Dialogue:
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        want = active_node == 55 ? "story_bgm_reset" : "story_bgm_dialogue";
        break;
    case State::BattleIntro: want = "story_bgm_dialogue"; break;
    case State::Shop: want = "story_bgm_shop"; break;
    case State::BadEnd: want = "story_bgm_ending"; break;
    case State::SpecialEnd: break;
    case State::EraseConfirm:
    case State::VolumeSelect:
    case State::DifficultySelect: want = "story_bgm_map"; break;
    case State::Cleared: want = "story_bgm_cleared"; break;
    }
    if (want == current_bgm) {
        return;
    }
    if (!current_bgm.empty()) {
        audio.stop_sound(current_bgm);
    }
    current_bgm = want;
    if (!want.empty() && audio.has_sound(want)) {
        audio.play_sound(want, VolumePreset::MUSIC);
    }
}

void StoryScreen::stop_bgm() {
    if (!current_bgm.empty()) {
        audio.stop_sound(current_bgm);
        current_bgm.clear();
    }
}

void StoryScreen::apply_battle_result() {
    const story_data::Node* node = current_node();
    story_data::SaveData& save = story_data::save();
    const bool won = global_data.story_battle.won;
    const int power_coins = global_data.story_battle.power_coins;
    global_data.story_battle.power_coins = 0;
    global_data.story_battle.pending_result = false;
    global_data.story_battle.active = false;
    if (!node) {
        return;
    }
    if (node->scripted_lose && won) {
        // The hidden 20000 HP was drained: special ending instead of
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        play_se("story_se_win_boss");
        play_se("story_se_cleared");
        save.lose_streak = 0;
        if (std::find(save.special_ends.begin(), save.special_ends.end(), 1) == save.special_ends.end()) {
            save.special_ends.push_back(1);
        }
        cowtaiko::add_cow_coins(power_coins);
        story_data::store_save();
        state = State::SpecialEnd;
        line_index = 0;
        message.clear();
        return;
    }
    if (node->scripted_lose) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        // lose streak; show the after-dialogue and move on.
        play_se("story_se_lose");
        save.lose_streak = 0;
        cowtaiko::add_cow_coins(power_coins);
        story_data::store_save();
        if (!node->win_lines.empty()) {
            state = State::Dialogue;
            line_index = 0;
            message = "LOSE_EVENT:";
            return;
        }
        advance_to(node->next);
        return;
    }
    if (won) {
        play_se(node->boss ? "story_se_win_boss" : "story_se_win");
        play_se("story_se_coin", 0.8f);
        play_se("story_se_next_stage"); // 次のステージに進めるよ！
        save.lose_streak = 0;
        const int exp = node->exp_reward + save.exp_bonus * 10;
        const int coins = node->coin_reward + save.coin_bonus * 5 + power_coins;
        const int levels = story_data::add_exp(exp);
        cowtaiko::add_cow_coins(coins);
        save.milk += node->milk_reward;
        save.charm += node->charm_reward;
        message = "勝利！ EXP+" + std::to_string(exp) + "　Cowコイン+" + std::to_string(coins);
        if (node->milk_reward > 0) {
            message += "　温かいミルク+" + std::to_string(node->milk_reward);
        }
        if (node->charm_reward > 0) {
            message += "　牛鈴のお守り+" + std::to_string(node->charm_reward);
        }
        if (levels > 0) {
            play_se("story_se_levelup");
            play_se("story_se_levelup_voice");
            message += "　レベル" + std::to_string(save.level) + "になった！";
        }
        story_data::store_save();
        const int end_roll_id =
            node->id == 56 || (hidden_level_single_boss() && node->id == 53)
                ? 57
                : -1;
        if (!replaying && end_roll_id >= 0 &&
            story_data::chapter().find(end_roll_id) &&
            is_end_roll_node(*story_data::chapter().find(end_roll_id))) {
            // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
            // with no win dialogue / map / condition panel in between.
            save.node = end_roll_id;
            save.chapter = story_data::chapter().find(end_roll_id)->chapter;
            selected_node = end_roll_id;
            active_node = end_roll_id;
            state = State::Map;
            auto_start_end_roll = true;
            story_data::store_save();
            return;
        }
        if (is_end_roll_node(*node)) {
            // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
            // card has shown): straight back to mode select, no win dialogue /
            // goal / chapter-clear screen in between (user request).
            save.chapter_cleared = true;
            story_data::mark_chapter_cleared(node->chapter);
            cowtaiko::record_story_clear(node->chapter, save.difficulty_level);
            if (node->chapter == 8) {
                record_final_clear(!replaying);
            }
            if (story_data::chapter().find(node->next)) {
                save.node = node->next;
                save.chapter = story_data::chapter().find(node->next)->chapter;
                selected_node = node->next;
            }
            active_node = NO_NODE;
            story_data::store_save();
            // Reward first: the chapter-clear screen shows the title
            // and the song unlock (goal node's unlockSong); pressing
            // Don there goes to mode select (goal next is -1).
            cleared_node = save.node;
            state = State::Cleared;
            play_se("story_se_cleared");
            play_se("story_se_crown");
            play_se("story_se_get");
            return;
        }
        if (!node->win_lines.empty()) {
            state = State::Dialogue;
            line_index = 0;
            // win dialogue is stored on the battle node; flagged by message
            message = "WIN:" + message;
            return;
        }
        advance_to(node->next);
        return;
    }
    // defeat: level and coins are kept; only the streak grows
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    if (node->chapter == 1) {
        ++save.lose_streak;
    }
    if (save.lose_streak >= 100) {
        if (std::find(save.bad_ends.begin(), save.bad_ends.end(), 1) == save.bad_ends.end()) {
            save.bad_ends.push_back(1);
        }
        save.lose_streak = 99; // after viewing, retry from just before the 100th loss
        story_data::store_save();
        play_se("story_se_ending");
        state = State::BadEnd;
        line_index = 0;
        message.clear();
        return;
    }
    play_se("story_se_lose");
    cowtaiko::add_cow_coins(power_coins);
    message = "負けてしまった…もう一度挑戦しよう　Cowコイン+" + std::to_string(power_coins);
    story_data::store_save();
    state = State::Map;
}

std::optional<Screens> StoryScreen::start_battle(const story_data::Node& node) {
    int difficulty = node.difficulty;
    const fs::path song = effective_battle_song(node, player_name, difficulty);
    if (song.empty()) {
        message = "曲が見つからない（cowtaiko/story.json の song を確認）";
        state = State::Map;
        return std::nullopt;
    }
    SessionData& session = global_data.session_data[static_cast<int>(global_data.player_num)];
    session.selected_song = song;
    session.selected_difficulty = difficulty;
    session.song_title = song.stem().string();
    session.song_subtitle = node.enemy;
    global_data.story_battle.active = true;
    global_data.story_battle.pending_result = false;
    global_data.story_battle.won = false;
    global_data.story_battle.node_id = node.id;
    global_data.story_battle.enemy = node.enemy;
    global_data.story_battle.boss = node.boss;
    global_data.story_battle.score_battle =
        node.boss && node.chapter == 8 && !node.scripted_lose;
    global_data.story_battle.end_roll = is_end_roll_node(node);
    global_data.story_battle.difficulty_multiplier = story_difficulty_multiplier(player_name);
    global_data.story_battle.chapter = node.chapter;
    global_data.story_battle.difficulty_level = story_level();
    // Enemy HP is on the story damage scale (GOOD = 2), so the
    // displayed damage is exactly what comes off the HP bar.
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // HP scales up as chapters advance. Per-note damage is scaled
    // by the chart's note count in BattleGameScreen::on_note.
    const double chapter_hp_scale = node.chapter <= 1 ? 1.0
                                    : node.chapter == 2 ? 1.1
                                    : node.chapter == 3 ? 1.25
                                    : node.chapter == 4 ? 1.5
                                    : node.chapter == 5 ? 1.8
                                    : node.chapter == 6 ? 2.0
                                    : node.chapter == 7 ? 2.1
                                                        : 2.2;
    int hp = static_cast<int>(node.enemy_hp * chapter_hp_scale * story_hp_scale()) *
             global_data.story_battle.difficulty_multiplier;
    story_data::SaveData& save = story_data::save();
    if (node.scripted_lose) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        // multiplier and milk do not apply). Draining it all is the
        // special ending.
        hp = 20000;
    } else if (save.milk > 0 && !global_data.story_battle.score_battle &&
               !global_data.story_battle.end_roll) {
        --save.milk;
        hp = hp * 4 / 5;
        story_data::store_save();
    }
    if (global_data.story_battle.score_battle || global_data.story_battle.end_roll) {
        hp = 1; // no enemy HP in the final boss score battle / end roll
    }
    global_data.story_battle.enemy_hp_max = hp;
    return on_screen_end(Screens::STORY_GAME);
}

void StoryScreen::enter_node() {
    stage3_prologue_intro = false;
    active_node = selected_node != NO_NODE ? selected_node : story_data::save().node;
    if (active_node == -1 && story_data::save().final_reset) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        const int target = hidden_level_single_boss() ? 53 : 56;
        stage3_prologue_intro = target == 56;
        story_data::save().final_reset = false;
        story_data::save().chapter = hidden_level_single_boss() ? 8 : 6;
        story_data::save().node = target;
        selected_node = target;
        active_node = target;
        story_data::store_save();
    }
    if (hidden_level_skipped_node(active_node)) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        // enterable (e.g. a save left there on another difficulty);
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        selected_node = 53;
        active_node = 53;
    }
    replaying = active_node != story_data::save().node ||
                (story_data::save().chapter_cleared &&
                 story_data::chapter().find(active_node) &&
                 story_data::chapter().find(active_node)->type == story_data::NodeType::Goal);
    const story_data::Node* node = current_node();
    if (!node) {
        return;
    }
    message.clear();
    line_index = 0;
    choice = 0;
    shop_index = 0;
    switch (node->type) {
    case story_data::NodeType::Shop:
        state = State::Shop;
        play_se("story_se_shop_open");
        break;
    case story_data::NodeType::Branch:
        state = State::Branch;
        break;
    case story_data::NodeType::Goal:
        state = State::Dialogue;
        break;
    case story_data::NodeType::Battle:
    case story_data::NodeType::Dialogue:
        state = State::Dialogue;
        break;
    }
}

std::optional<Screens> StoryScreen::update() {
    if (auto result = Screen::update()) {
        return result;
    }
    if (reset_freeze) {
        // Frozen: no hero / input updates. The BGM loops a
        // 40ms region in the audio mixer (reference freeze
        // buzz); pitch is left alone. After a little over 3s
        // of white wash, exit for real.
        const double now = get_current_ms();
#ifdef _WIN32
        if (!reset_freeze_dialog_shown &&
            now - reset_freeze_start_ms >= 1800.0) {
            // Real Windows dialog on top of the white wash; it
            // blocks this thread (the audio mixer keeps buzzing),
            // and closing it ends the game like the real thing.
            reset_freeze_dialog_shown = true;
            win32_show_not_responding_dialog();
            finish_reset_freeze();
        }
#endif
        if (now - reset_freeze_start_ms >= 3300.0) {
            finish_reset_freeze();
        }
        return std::nullopt;
    }
    if (hero) {
        hero->update(get_current_ms());
    }
    if (auto_start_end_roll) {
        auto_start_end_roll = false;
        if (const story_data::Node* node = story_data::chapter().find(active_node)) {
            stop_bgm();
            return start_battle(*node);
        }
    }
    if (fade_phase != FadePhase::None) {
        constexpr double FADE_MS = 250.0;
        if (get_current_ms() - fade_start_ms >= FADE_MS) {
            if (fade_phase == FadePhase::Out) {
                fade_phase = FadePhase::In;
                fade_start_ms = get_current_ms();
                if (auto result = run_pending()) {
                    return result;
                }
            } else {
                fade_phase = FadePhase::None;
            }
        }
        return std::nullopt;
    }
    const story_data::Node* node = current_node();
    const bool confirm = menu_confirm_pressed();
    const bool left = menu_left_pressed();
    const bool right = menu_right_pressed();
    const bool back = check_key_pressed(global_data.config->keys.back_key);
    if constexpr (STORY_DEBUG) {
        // Temporary auto-play for story battles (Debug only; the
        // modifier screen stays closed in story / normal play).
        if ((state == State::Map || state == State::BattleIntro) &&
            key_pressed(SDL_SCANCODE_F8)) {
            global_data.story_battle.debug_auto_play =
                !global_data.story_battle.debug_auto_play;
            message = global_data.story_battle.debug_auto_play
                          ? "【Debug】オートON（F8で切替）"
                          : "【Debug】オートOFF（F8で切替）";
            audio.play_sound("kat", VolumePreset::HITSOUND);
        }
    }

    switch (state) {
    case State::VolumeSelect: {
        const std::vector<story_data::Volume>& volumes = story_data::chapter().volumes;
        const int count = std::max(1, static_cast<int>(volumes.size()));
        volume_choice = std::clamp(volume_choice, 0, count - 1);
        if (key_pressed(SDL_SCANCODE_F9) && story_data::save().difficulty_level != 0) {
            choice = std::min(story_level(), story_level_count(player_name)) - 1;
            difficulty_return = State::VolumeSelect;
            state = State::DifficultySelect;
            play_se("story_se_popup", 0.7f);
            break;
        }
        if (left || right) {
            volume_choice = (volume_choice + (right ? 1 : count - 1)) % count;
            audio.play_sound("kat", VolumePreset::HITSOUND);
            play_se("story_se_select", 0.6f);
            message.clear();
        } else if (back) {
            play_se("story_se_cancel");
            request_transition(Pending::ExitEntry);
        } else if (confirm && !volumes.empty()) {
            const story_data::Volume& volume = volumes[volume_choice];
            if (!volume.unlocked) {
                audio.play_sound("kat", VolumePreset::HITSOUND);
                play_se("story_se_buy_fail");
                message = "まだ遊べないよ　COMING SOON";
                break;
            }
            audio.play_sound("don", VolumePreset::HITSOUND);
            play_se("story_se_decide");
            message.clear();
            if (story_data::save().difficulty_level == 0) {
                // First entry: difficulty first, then the map.
                choice = 1; // default: normal
                difficulty_return = State::Map;
                state = State::DifficultySelect;
                play_se("story_se_popup", 0.7f);
            } else {
                request_transition(Pending::ToMap);
            }
        }
        break;
    }
    case State::Map: {
        if (!story_data::save().final_reset && key_pressed(SDL_SCANCODE_F9)) {
            choice = std::min(story_level(), story_level_count(player_name)) - 1;
            difficulty_return = State::Map;
            state = State::DifficultySelect;
            play_se("story_se_popup", 0.7f);
            break;
        }
        if (!story_data::save().final_reset && key_pressed(SDL_SCANCODE_DELETE)) {
            choice = 0; // default: cancel (mis-tap guard)
            state = State::EraseConfirm;
            play_se("story_se_popup", 0.7f);
            break;
        }
        if (back) {
            play_se("story_se_cancel");
            // Back from the map returns to the volume select; the
            // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
            request_transition(story_data::save().final_reset ? Pending::ExitEntry
                                                               : Pending::ToVolumeSelect);
        }
        if (left || right) {
            // Left/right kat moves the cursor over unlocked stages
            // (cleared ones included, so they can be revisited).
            const story_data::SaveData& save = story_data::save();
            std::vector<int> unlocked;
            if (save.final_reset) {
                unlocked.push_back(-1); // fake reset: prologue only
            }
            for (const story_data::Node& n : story_data::chapter().nodes) {
                if (save.final_reset) {
                    break;
                }
                if (hidden_level_skipped_node(n.id)) {
                    continue; // EX hard: no final-boss stages 2/3
                }
                if constexpr (STORY_DEBUG) {
                    // Debug: free map movement, locked stages included.
                    // Entering one counts as a replay, so progress is
                    // not rewound or skipped.
                    unlocked.push_back(n.id);
                    continue;
                }
                // Visited stages plus the current one. Listing by node
                // order would also unlock the unchosen branch route
                // (chapter 2 warehouse / spring) as if it were done.
                const bool visited =
                    std::find(save.visited_nodes.begin(), save.visited_nodes.end(), n.id) !=
                    save.visited_nodes.end();
                if (save.visited_nodes.empty()) {
                    unlocked.push_back(n.id);
                    if (!save.chapter_cleared && n.id == save.node) {
                        break;
                    }
                } else if (visited || n.id == save.node ||
                           story_data::is_chapter_cleared(n.chapter)) {
                    unlocked.push_back(n.id);
                }
            }
            if (!unlocked.empty()) {
                auto it = std::find(unlocked.begin(), unlocked.end(), selected_node);
                size_t index = it == unlocked.end() ? unlocked.size() - 1
                                                    : static_cast<size_t>(it - unlocked.begin());
                if (left && index > 0) {
                    --index;
                } else if (right && index + 1 < unlocked.size()) {
                    ++index;
                } else if constexpr (STORY_DEBUG) {
                    // Wrap around the whole map in Debug.
                    if (left) {
                        index = unlocked.size() - 1;
                    } else if (right) {
                        index = 0;
                    }
                }
                if (unlocked[index] != selected_node) {
                    selected_node = unlocked[index];
                    audio.play_sound("kat", VolumePreset::HITSOUND);
                    play_se("story_se_select", 0.6f);
                    message.clear();
                }
            }
        }
        const story_data::Node* selected =
            story_data::chapter().find(selected_node != NO_NODE ? selected_node : story_data::save().node);
        if (confirm && selected) {
            node = selected;
            audio.play_sound("don", VolumePreset::HITSOUND);
            play_se("story_se_decide");
            play_se("story_se_popup", 0.7f);
            if (node->type == story_data::NodeType::Goal &&
                story_data::is_chapter_cleared(
                    node->clear_chapter > 0 ? node->clear_chapter : node->chapter)) {
                cleared_node = node->id;
                request_transition(Pending::ToCleared);
            } else {
                request_transition(Pending::EnterNode);
            }
        }
        break;
    }
    case State::Dialogue: {
        if (!node) {
            state = State::Map;
            break;
        }
        const bool win_dialogue = message.rfind("WIN:", 0) == 0 || message.rfind("LOSE_EVENT:", 0) == 0;
        const auto lines = effective_dialogue_lines(*node, win_dialogue, player_name,
                                        stage3_prologue_intro);
        if (confirm) {
            audio.play_sound("don", VolumePreset::HITSOUND);
            ++line_index;
            if (line_index < lines.size() && lines[line_index].speaker == "敵E") {
                play_se("story_se_shadow");
            }
            if (line_index >= lines.size()) {
                if (node->id == 55 && !win_dialogue &&
                    !hidden_level_single_boss()) {
                    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
                    // fade: keep the last line on screen under the
                    // white wash.
                    line_index = lines.empty() ? 0 : lines.size() - 1;
                    start_reset_freeze();
                    break;
                }
                play_se("story_se_decide");
                if (win_dialogue) {
                    message = message.rfind("WIN:", 0) == 0 ? message.substr(4) : "";
                    request_transition(Pending::Advance, node->next);
                    if (state == State::Map) {
                        // keep the victory message visible on the map
                    }
                } else if (node->type == story_data::NodeType::Battle) {
                    // Show the song / difficulty / win-condition panel first;
                    // don on the panel starts the battle.
                    request_transition(Pending::ToBattleIntro);
                } else if (node->type == story_data::NodeType::Goal) {
                    const int cleared =
                        node->clear_chapter > 0 ? node->clear_chapter : node->chapter;
                    story_data::mark_chapter_cleared(cleared);
                    cowtaiko::record_story_clear(cleared, story_data::save().difficulty_level);
                    if (cleared == 8) {
                        record_final_clear(!replaying);
                    }
                    if (node->next < 0) {
                        story_data::save().chapter_cleared = true;
                    }
                    cleared_node = node->id;
                    story_data::store_save();
                    request_transition(Pending::ToCleared);
                } else {
                    request_transition(Pending::Advance, node->next);
                }
            }
        }
        break;
    }
    case State::BattleIntro:
        if (confirm) {
            audio.play_sound("don", VolumePreset::HITSOUND);
            play_se("story_se_decide");
            request_transition(Pending::Battle);
        } else if (back) {
            play_se("story_se_cancel");
            request_transition(Pending::ToMap);
        }
        break;
    case State::Shop: {
        const std::vector<ShopItem>& items = shop_items(node ? node->chapter : 1);
        const int shop_count = static_cast<int>(items.size());
        if (left) {
            shop_index = (shop_index + shop_count) % (shop_count + 1);
            audio.play_sound("kat", VolumePreset::HITSOUND);
            play_se("story_se_select", 0.6f);
        } else if (right) {
            shop_index = (shop_index + 1) % (shop_count + 1);
            audio.play_sound("kat", VolumePreset::HITSOUND);
            play_se("story_se_select", 0.6f);
        } else if (confirm && node) {
            audio.play_sound("don", VolumePreset::HITSOUND);
            if (shop_index >= shop_count) {
                play_se("story_se_cancel");
                request_transition(Pending::Advance, node->next);
            } else {
                const ShopItem& item = items[shop_index];
                if (cowtaiko::cow_coins() < item.price) {
                    play_se("story_se_buy_fail");
                    message = "Cowコインが足りないモー";
                } else {
                    cowtaiko::add_cow_coins(-item.price);
                    story_data::SaveData& save = story_data::save();
                    switch (item.kind) {
                    case ShopKind::Milk: save.milk += item.amount; break;
                    case ShopKind::Charm: save.charm += item.amount; break;
                    case ShopKind::Attack: save.atk_bonus += item.amount; break;
                    case ShopKind::Exp: save.exp_bonus += item.amount; break;
                    case ShopKind::Coin: save.coin_bonus += item.amount; break;
                    }
                    story_data::store_save();
                    play_se("story_se_buy");
                    play_se("story_se_get");
                    play_se("story_se_coin", 0.7f);
                    message = std::string(item.name) + "を買った！";
                }
            }
        } else if (back) {
            play_se("story_se_cancel");
            request_transition(Pending::ToMap);
        }
        break;
    }
    case State::Branch:
        if (left || right) {
            choice = 1 - choice;
            audio.play_sound("kat", VolumePreset::HITSOUND);
            play_se("story_se_select", 0.6f);
        } else if (confirm && node) {
            audio.play_sound("don", VolumePreset::HITSOUND);
            play_se("story_se_decide");
            const int target = choice == 0 ? node->next_a : node->next_b;
            if (replaying) {
                // Revisiting the branch: play the chosen route as a
                // replay (progress untouched) instead of ignoring it.
                selected_node = target;
                request_transition(Pending::EnterNode);
            } else {
                request_transition(Pending::Advance, target);
            }
        }
        break;
    case State::BadEnd:
        if (confirm) {
            audio.play_sound("don", VolumePreset::HITSOUND);
            ++line_index;
            if (line_index >= 12) {
                message = "バッドエンドその1 回収！";
                request_transition(Pending::ToMap);
            }
        }
        break;
    case State::SpecialEnd:
        if (confirm) {
            audio.play_sound("don", VolumePreset::HITSOUND);
            ++line_index;
            if (line_index >= 8) {
                message = "特殊エンディングその1 回収！";
                if (node) {
                    request_transition(Pending::Advance, node->next);
                } else {
                    request_transition(Pending::ToMap);
                }
            }
        }
        break;
    case State::DifficultySelect: {
        const int level_count = story_level_count(player_name);
        choice = std::clamp(choice, 0, level_count - 1);
        if (left) {
            choice = (choice + level_count - 1) % level_count;
            audio.play_sound("kat", VolumePreset::HITSOUND);
            play_se("story_se_select", 0.6f);
        } else if (right) {
            choice = (choice + 1) % level_count;
            audio.play_sound("kat", VolumePreset::HITSOUND);
            play_se("story_se_select", 0.6f);
        } else if (back && (story_data::save().difficulty_level != 0 ||
                            difficulty_return == State::VolumeSelect)) {
            play_se("story_se_cancel");
            state = difficulty_return;
        } else if (confirm) {
            audio.play_sound("don", VolumePreset::HITSOUND);
            play_se("story_se_decide");
            story_data::save().difficulty_level = choice + 1;
            story_data::store_save();
            message = std::string("難易度：") + story_level_name(choice + 1);
            state = difficulty_return;
        }
        break;
    }
    case State::EraseConfirm:
        if (left || right) {
            choice = 1 - choice;
            audio.play_sound("kat", VolumePreset::HITSOUND);
            play_se("story_se_select", 0.6f);
        } else if (back) {
            play_se("story_se_cancel");
            state = State::Map;
        } else if (confirm) {
            audio.play_sound("don", VolumePreset::HITSOUND);
            if (choice == 1) {
                story_data::erase_save();
                selected_node = story_data::save().node;
                active_node = NO_NODE;
                replaying = false;
                message = "ストーリーデータを消去したよ";
                play_se("story_se_ending");
            } else {
                play_se("story_se_cancel");
            }
            state = State::Map;
        }
        break;
    case State::Cleared:
        if (confirm || back) {
            play_se(back ? "story_se_cancel" : "story_se_decide");
            const story_data::Node* goal = story_data::chapter().find(cleared_node);
            if (!back && goal && goal->next >= 0 &&
                story_data::chapter().find(goal->next)) {
                if (story_data::save().node == goal->id) {
                    // Chapter done: step into the next chapter's map.
                    active_node = goal->id;
                    replaying = false;
                    request_transition(Pending::Advance, goal->next);
                } else {
                    request_transition(Pending::ToMap);
                }
            } else {
                request_transition(Pending::ExitEntry);
            }
        }
        break;
    }
    return std::nullopt;
}

void StoryScreen::draw_hero(float x, float y, float scale_mul, AnimIndex anim, bool mirror) {
    if (!hero) {
        return;
    }
    if (anim != hero_anim) {
        hero_anim = anim;
        hero->set_anim(anim);
    }
    hero->set_mirror(mirror);
    const float s = scale();
    hero->draw(x * s, y * s, scale_mul);
}

void StoryScreen::draw_hud() {
    const story_data::SaveData& save = story_data::save();
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    const bool fresh = save.final_reset;
    draw_panel(24, 20, 500, 64, Color(0, 0, 0, 150));
    draw_story_text(player_name + "　Lv" + std::to_string(fresh ? 1 : save.level) + "　EXP " +
                  std::to_string(fresh ? 0 : save.exp) + "/" +
                  std::to_string(story_data::exp_for_next_level(fresh ? 1 : save.level)),
              42, 28, 26, Color::WHITE);
    draw_story_text("Cowコイン " + std::to_string(fresh ? 0 : cowtaiko::cow_coins()) + "　ミルク" +
                  std::to_string(fresh ? 0 : save.milk) +
                  "　お守り" + std::to_string(fresh ? 0 : save.charm),
              42, 56, 22, Color(255, 230, 150, 255));
    if (fresh) {
        return;
    }
    if (!save.special_ends.empty()) {
        std::string text = "特殊エンディング回収";
        for (const int number : save.special_ends) {
            text += " その" + std::to_string(number);
        }
        const float panel_y = save.bad_ends.empty() ? 20.0f : 72.0f;
        draw_panel(872, panel_y, 384, 44, Color(0, 0, 0, 150));
        draw_story_text(text, 892, panel_y + 8, 22, Color(255, 230, 150, 255));
    }
    if (!save.bad_ends.empty()) {
        std::string text = "バッドエンド回収:";
        for (const int number : save.bad_ends) {
            text += " その" + std::to_string(number);
        }
        draw_panel(872, 20, 384, 44, Color(0, 0, 0, 150));
        draw_story_text(text, 892, 28, 22, Color(220, 200, 255, 255));
    }
}

void StoryScreen::draw_map() {
    const story_data::SaveData& save = story_data::save();
    const story_data::Node* selected_node_ptr =
        story_data::chapter().find(selected_node != NO_NODE ? selected_node : save.node);
    const int map_chapter = selected_node_ptr ? selected_node_ptr->chapter : save.chapter;
    draw_background(map_background(map_chapter), "story/map_bg");
    if (!save.final_reset) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        // really looks like the data was wiped (user request).
        draw_story_text(story_data::chapter().title_for(map_chapter), 0, 92, 40, Color::WHITE, true);
    }
    // Layer order: background -> chapter title -> node icons ->
    // hero -> node label -> message/HUD. The hero and label are
    // drawn after every icon so neighbouring nodes never cover them.
    const story_data::Node* current_node = nullptr;
    float current_x = 0.0f;
    float current_y = 0.0f;
    for (const story_data::Node& node : story_data::chapter().nodes) {
        if (save.final_reset && node.id != -1) {
            continue; // fake reset: only the prologue exists
        }
        if (hidden_level_skipped_node(node.id)) {
            continue; // EX hard: single final-boss battle only
        }
        if (node.chapter != map_chapter) {
            continue;
        }
        const float x = node.map_x * 1280.0f - 36;
        const float y = node.map_y * 720.0f - 36;
        const bool current = node.id == (selected_node != NO_NODE ? selected_node : save.node);
        const bool done =
            !save.final_reset &&
            (std::find(save.visited_nodes.begin(), save.visited_nodes.end(), node.id) !=
                 save.visited_nodes.end() ||
             story_data::is_chapter_cleared(node.chapter));
        std::string icon = "story/node_talk";
        switch (node.type) {
        case story_data::NodeType::Battle: icon = "story/node_battle"; break;
        case story_data::NodeType::Shop: icon = "story/node_shop"; break;
        case story_data::NodeType::Branch: icon = "story/node_branch"; break;
        case story_data::NodeType::Goal: icon = "story/node_goal"; break;
        case story_data::NodeType::Dialogue: break;
        }
        if (done && !current) {
            icon = "story/node_clear";
        }
        const float size = current ? 96.0f : 64.0f;
        draw_image(icon, x + (72 - size) / 2, y + (72 - size) / 2, size, size);
        if (current) {
            current_node = &node;
            current_x = x;
            current_y = y;
        }
    }
    if (current_node) {
        // Don-chan alone on the map, feet on the node centre,
        // above every node icon.
        draw_ground_shadow(current_x + 36, current_y + 40, 120);
        draw_hero(current_x + 36, current_y + 44, 0.62f, AnimIndex::DON_NORMAL);
        if (!save.final_reset) {
            const float panel_x = std::clamp(current_x - 130.0f, 16.0f, 920.0f);
            const float panel_y = current_y > 520.0f ? current_y - 128.0f : current_y + 84.0f;
            draw_panel(panel_x, panel_y, 340, 46, Color(0, 0, 0, 170));
            // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
            // name on the map so the reset stays a surprise.
            draw_story_text(current_node->id == 55 ? "？？？" : current_node->title,
                            panel_x + 18, panel_y + 8, 24, Color::WHITE);
        }
    }
    if (!message.empty() && message.rfind("WIN:", 0) != 0) {
        draw_panel(240, 640, 800, 52, Color(0, 0, 0, 170));
        draw_story_text(message, 0, 652, 26, Color(255, 240, 180, 255), true);
    } else {
        draw_story_text(save.final_reset
                            ? "ドンで進む　戻るキーでエントリーへ"
                            : STORY_DEBUG
                            ? "左右カッでステージ選択（Debug: 未解禁も可）　F8でオート切替　ドンで進む"
                            : "左右カッでステージ選択　ドンで進む　戻るキーでチャプター選択へ　F9で難易度　Deleteキーでデータ消去",
                        0, 676, 24, Color::WHITE, true);
    }
    draw_hud();
}

void StoryScreen::draw_erase_confirm() {
    draw_map();
    draw_panel(290, 190, 700, 340, Color(20, 16, 28, 245));
    draw_story_text("ストーリーデータを消去する？", 0, 222, 36, Color(255, 120, 120, 255), true);
    draw_story_text("進行・レベル・アイテム・回収記録が", 0, 282, 26, Color::WHITE, true);
    draw_story_text("すべて消えて、最初からになります。", 0, 318, 26, Color::WHITE, true);
    draw_story_text("Cowコインと称号は消えません。", 0, 354, 24, Color(255, 230, 150, 255), true);
    const Color sel(255, 210, 80, 255);
    draw_story_text(choice == 0 ? "▶ やめる" : "　 やめる", 400, 420, 32,
                    choice == 0 ? sel : Color::WHITE);
    draw_story_text(choice == 1 ? "▶ 消去する" : "　 消去する", 660, 420, 32,
                    choice == 1 ? Color(255, 120, 120, 255) : Color::WHITE);
    draw_story_text("左右カッで選択　ドンで決定　戻るキーでキャンセル", 0, 486, 22,
                    Color(200, 200, 210, 255), true);
}

void StoryScreen::draw_difficulty_select() {
    draw_background(scene_background(current_node()), "story/map_bg");
    draw_panel(240, 150, 800, 420, Color(20, 16, 28, 245));
    draw_story_text("ストーリーの難易度を選んでね", 0, 190, 38, Color::WHITE, true);
    const char* names[4] = {"イージー", "ノーマル", "ハード", "？？？"};
    const char* descs[4] = {"譜面が1段階やさしく、敵HPと条件もゆるい",
                            "いつもの難しさ",
                            "譜面が1段階むずかしく、敵HPと条件もきつい",
                            "？？？"};
    const int level_count = story_level_count(player_name);
    const Color sel(255, 210, 80, 255);
    const float start_x = level_count == 4 ? 245.0f : 330.0f;
    const float step_x = level_count == 4 ? 182.0f : 230.0f;
    const int name_size = level_count == 4 ? 33 : 36;
    for (int i = 0; i < level_count; ++i) {
        const float x = start_x + i * step_x;
        draw_story_text(choice == i ? ">" : "　", x, 300, name_size, sel);
        draw_story_text(names[i], x + 40, 300, name_size, choice == i ? sel : Color::WHITE);
    }
    draw_story_text(descs[choice], 0, 400, 26, Color(255, 230, 150, 255), true);
    draw_story_text("左右カッで選択　ドンで決定（あとからF9で変更できるよ）", 0, 500, 22,
                    Color(200, 200, 210, 255), true);
    draw_hud();
}

void StoryScreen::draw_volume_select() {
    // Volume (チャプター) select: the story entry screen. Picking a
    // volume goes to the usual map; chapters live inside a volume.
    // Flat, vivid, glossy cards in the PyTaikoGreen touch, and every
    // letter is font-drawn (nothing baked into images).
    const float s = scale();
    auto rect = [&](float x, float y, float w, float h, float roundness, Color color) {
        draw_rectangle_rounded(Rect{x * s, y * s, w * s, h * s}, roundness, 8, color);
    };
    auto rect_lines = [&](float x, float y, float w, float h, float roundness,
                          float thickness, Color color) {
        draw_rectangle_rounded_lines_ex(Rect{x * s, y * s, w * s, h * s}, roundness, 8,
                                        thickness * s, color);
    };
    auto centered = [&](const std::string& text, float cx, float y, int size, Color color) {
        draw_story_text(text, cx - story_text_width(text, size) / 2.0f, y, size, color);
    };

    draw_background("story/map_bg", "story/map_bg");

    // Title ribbon: glossy green, white border.
    rect(386, 42, 508, 84, 0.5f, Color(0, 90, 45, 160));
    rect(380, 34, 520, 84, 0.5f, Color(0, 176, 80, 255));
    rect(392, 40, 496, 34, 0.5f, Color(255, 255, 255, 70));
    rect_lines(380, 34, 520, 84, 0.5f, 4.0f, Color::WHITE);
    centered("チャプターをえらぶ", 640, 52, 42, Color::WHITE);

    const std::vector<story_data::Volume>& volumes = story_data::chapter().volumes;
    const int count = std::max(1, static_cast<int>(volumes.size()));
    const float card_w = count <= 3 ? 340.0f : 300.0f;
    const float gap = 30.0f;
    const float total_w = card_w * count + gap * (count - 1);
    const float start_x = (1280.0f - total_w) / 2.0f;
    const double now = get_current_ms();
    for (int i = 0; i < count; ++i) {
        const story_data::Volume volume =
            volumes.empty() ? story_data::Volume{} : volumes[i];
        const bool selected = i == volume_choice;
        const float bounce = selected ? static_cast<float>(std::sin(now / 280.0)) * 5.0f : 0.0f;
        const float x = start_x + i * (card_w + gap);
        const float y = (selected ? 132.0f : 152.0f) + bounce;
        const float h = selected ? 344.0f : 320.0f;
        const float cx = x + card_w / 2.0f;

        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        rect(x + 6, y + 10, card_w, h, 0.07f, Color(0, 60, 30, 130));
        rect(x, y, card_w, h, 0.07f,
             volume.unlocked ? Color(255, 252, 240, 255) : Color(205, 208, 215, 255));
        rect_lines(x, y, card_w, h, 0.07f, selected ? 7.0f : 4.0f,
                   selected ? Color(255, 200, 40, 255) : Color::WHITE);

        // Card art.
        const float art_x = x + 16, art_y = y + 16, art_w = card_w - 32, art_h = 150;
        if (volume.unlocked && !volume.background.empty()) {
            draw_image(volume.background, art_x, art_y, art_w, art_h);
        } else {
            rect(art_x, art_y, art_w, art_h, 0.06f, Color(120, 126, 138, 255));
            centered("？？？", cx, art_y + 62, 64, Color(235, 238, 245, 255));
        }
        rect(art_x + 6, art_y + 6, art_w - 12, 52, 0.5f, Color(255, 255, 255, 55));
        rect_lines(art_x, art_y, art_w, art_h, 0.06f, 3.0f, Color::WHITE);

        if (!volume.unlocked) {
            // Padlock drawn from shapes (no baked-in art).
            const float lock_cx = cx, lock_y = art_y + art_h - 58;
            rect_lines(lock_cx - 24, lock_y - 34, 48, 48, 0.45f, 9.0f,
                       Color(240, 243, 248, 255));
            rect(lock_cx - 34, lock_y, 68, 54, 0.18f, Color(255, 200, 40, 255));
            rect(lock_cx - 34, lock_y, 68, 18, 0.5f, Color(255, 255, 255, 80));
            rect(lock_cx - 6, lock_y + 16, 12, 24, 0.5f, Color(90, 70, 20, 255));
        }

        // Text band.
        const float band_y = y + h - 150;
        rect(x + 12, band_y, card_w - 24, 138, 0.08f,
             volume.unlocked ? Color(0, 176, 80, 255) : Color(140, 146, 158, 255));
        rect(x + 18, band_y + 6, card_w - 36, 40, 0.5f, Color(255, 255, 255, 60));
        centered("チャプター" + std::to_string(volume.number), cx, band_y + 10, 38,
                 Color::WHITE);
        centered(volume.title, cx, band_y + 56, 32, Color(255, 244, 190, 255));
        if (volume.unlocked) {
            int cleared = 0;
            for (const int chapter_number : volume.chapters) {
                if (story_data::is_chapter_cleared(chapter_number)) {
                    ++cleared;
                }
            }
            std::string progress = volume.subtitle;
            if (!volume.chapters.empty()) {
                progress += "　クリア " + std::to_string(cleared) + "/" +
                            std::to_string(volume.chapters.size()) + "章";
            }
            centered(progress, cx, band_y + 98, 22, Color::WHITE);
            if (!volume.chapters.empty() &&
                cleared == static_cast<int>(volume.chapters.size())) {
                rect(cx - 74, y - 18, 148, 42, 0.5f, Color(255, 170, 30, 255));
                rect_lines(cx - 74, y - 18, 148, 42, 0.5f, 3.0f, Color::WHITE);
                centered("クリア！", cx, y - 11, 26, Color::WHITE);
            }
        } else {
            centered("COMING SOON", cx, band_y + 98, 24, Color(240, 243, 248, 255));
        }
        if (selected) {
            centered("▼", cx, y - 52, 34, Color(255, 170, 30, 255));
        }
    }

    // あらすじ (synopsis) of the selected volume, font-drawn like
    // everything else here, so first-time players know who everyone
    // is before the story starts (user request).
    {
        const story_data::Volume selected_volume =
            volumes.empty() ? story_data::Volume{}
                            : volumes[std::clamp(volume_choice, 0, count - 1)];
        rect(236, 500, 820, 164, 0.06f, Color(0, 60, 30, 130));
        rect(230, 492, 820, 164, 0.06f, Color(255, 252, 240, 242));
        rect_lines(230, 492, 820, 164, 0.06f, 4.0f, Color(0, 176, 80, 255));
        rect(262, 476, 124, 38, 0.5f, Color(0, 176, 80, 255));
        rect_lines(262, 476, 124, 38, 0.5f, 3.0f, Color::WHITE);
        centered("あらすじ", 324, 483, 24, Color::WHITE);
        if (selected_volume.synopsis.empty()) {
            centered("？？？", 640, 548, 36, Color(120, 126, 138, 255));
        } else {
            float line_y = 512.0f;
            for (const std::string& line : selected_volume.synopsis) {
                centered(line, 640, line_y, 22, Color(50, 40, 35, 255));
                line_y += 24.0f;
            }
        }
    }

    draw_ground_shadow(118, 664, 130);
    draw_hero(118, 668, 0.66f, AnimIndex::DON_NORMAL);
    if (!message.empty()) {
        draw_panel(340, 596, 600, 50, Color(0, 0, 0, 170));
        draw_story_text(message, 0, 607, 26, Color(255, 240, 180, 255), true);
    }
    draw_story_text(story_data::save().difficulty_level != 0
                        ? "左右カッで選択　ドンで決定　戻るキーでエントリーへ　F9で難易度"
                        : "左右カッで選択　ドンで決定　戻るキーでエントリーへ",
                    0, 676, 24, Color::WHITE, true);
    draw_hud();
}

void StoryScreen::draw_dialogue() {
    const story_data::Node* node = current_node();
    // Dialogue-only background with a clear flat ground line (the map
    // background made characters look like they were floating).
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // returns with the real dialogue.
    const bool prologue_bg = stage3_prologue_intro && node && node->id == 56 &&
                             line_index < 3;
    draw_background(prologue_bg ? "story/dialogue_bg" : scene_background(node),
                    "story/dialogue_bg");
    if (!node) {
        return;
    }
    const bool win_dialogue = message.rfind("WIN:", 0) == 0 || message.rfind("LOSE_EVENT:", 0) == 0;
    const auto lines = effective_dialogue_lines(*node, win_dialogue, player_name,
                                        stage3_prologue_intro);
    if (line_index >= lines.size()) {
        return;
    }
    const story_data::DialogueLine& line = lines[line_index];
    std::string portrait = "story/calf";
    if (line.speaker == "村長") {
        portrait = "story/chief_cow";
    } else if (line.speaker == "村人A") {
        portrait = "story/ushio_cow";
    } else if (line.speaker == "村人") {
        portrait = "story/villager_cow";
    } else if (line.speaker == "敵I") {
        portrait = "story/enemy_noble_b";
    } else if (line.speaker == "先生" || line.speaker == "村人B") {
        portrait = "story/villager_cow";
    } else if (line.speaker == "敵F") {
        portrait = node->chapter >= 7 ? "story/enemy_boss_friendly"
                   : node->chapter == 5 ? "story/enemy_boss_angry"
                                        : "story/enemy_boss";
    } else if (line.speaker == "敵J") {
        portrait = node->chapter >= 5 ? "story/enemy_officer_b"
                                      : "story/enemy_officer_a";
    } else if (line.speaker == "敵K") {
        portrait = node->chapter >= 5 ? "story/enemy_count_b"
                                      : "story/enemy_count_a";
    } else if (line.speaker == "敵D") {
        portrait = "story/enemy_shadow_b";
    } else if (line.speaker == "敵G" || line.speaker == "兵士") {
        portrait = win_dialogue ? "story/enemy_scout_b"
                   : node->title.find("桜") != std::string::npos
                       ? "story/enemy_scout_a"
                       : "story/enemy_cow";
    } else if (line.speaker == "敵E") {
        portrait = "story/enemy_shadow";
    }
    // Don-chan always stands on the left; the speaker faces him from
    // the right.
    draw_ground_shadow(250, 478, 260);
    draw_hero(250, 492, 1.3f,
              line.speaker == "player" ? AnimIndex::DON_NORMAL
              : win_dialogue ? AnimIndex::DON_RESULT_CLEAR_LOOP
              : line.speaker == "敵E" ? AnimIndex::DON_MISS_NORMAL
                                          : AnimIndex::DON_NORM_LOOP);
    if (line.speaker != "player" && line.speaker != "ナレーション") {
        draw_ground_shadow(1026, 478, 210);
        if (portrait.rfind("story/enemy_shadow", 0) == 0) {
            // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
            // clipped at the image edge); draw it larger and higher
            // so the character keeps its size and ground line.
            draw_image(portrait, 866, 126, 320, 400);
        } else {
            draw_image(portrait, 882, 148, 288, 360);
        }
    }
    draw_image("story/dialogue_frame", 90, 500, 1100, 190);
    draw_story_text(speaker_name(line.speaker), 140, 524, 30, Color(160, 90, 30, 255));
    const std::string text = replace_all(line.text, "主人公", player_name);
    draw_story_text(text, 140, 572, 36, Color(50, 40, 35, 255));
    draw_story_text("ドンで次へ", 1030, 648, 22, Color(120, 100, 80, 255));
    draw_hud();
}

void StoryScreen::draw_battle_intro() {
    const story_data::Node* node = current_node();
    draw_background(scene_background(node), "story/dialogue_bg");
    if (!node) {
        return;
    }
    draw_ground_shadow(190, 478, 260);
    draw_hero(190, 492, 1.3f, AnimIndex::DON_SELECT_LOOP);
    draw_ground_shadow(1090, 478, 230);
    {
        const std::string enemy_art =
            "story/" + enemy_texture_name(node->enemy, node->boss, node->chapter);
        if (enemy_art.rfind("story/enemy_shadow", 0) == 0) {
            draw_image(enemy_art, 930, 126, 320, 400); // padded art, see draw_dialogue
        } else {
            draw_image(enemy_art, 946, 148, 288, 360);
        }
    }
    // Panel: song, difficulty and the condition that defeats this enemy
    // (set per battle in story.json "winCondition"; bosses differ).
    // Vita-style condition panel: song title, then the clear condition
    // on a coloured band, before the chart starts flowing.
    draw_panel(320, 110, 640, 440, Color(255, 252, 240, 245));
    draw_story_text(node->boss ? "ボスバトル" : "演奏バトル", 0, 132, 40,
                    node->boss ? Color(200, 40, 40, 255) : Color(50, 40, 35, 255), true);
    draw_story_text(node->enemy, 0, 190, 32, Color(110, 90, 70, 255), true);
    {
        // Shrink long song titles to fit the panel (640 wide).
        const std::string title =
            intro_song_title.empty() ? std::string("？？？") : intro_song_title;
        int title_size = 46;
        while (title_size > 20) {
            Font font = font_manager.get_font(title, title_size);
            const Vec2 dim = measure_text_ex(font, title.c_str(),
                                             static_cast<float>(title_size), 1.0f);
            if (dim.x <= 600.0f) {
                break;
            }
            title_size -= 2;
        }
        draw_story_text(title, 0, 246, title_size, Color(50, 40, 35, 255), true);
    }
    std::string diff = difficulty_label(
        intro_song_difficulty >= 0 ? intro_song_difficulty : node->difficulty);
    if (intro_song_level > 0) {
        diff += "　★" + std::to_string(intro_song_level);
    }
    draw_story_text(diff, 0, 312, 30, Color(110, 90, 70, 255), true);
    draw_panel(350, 372, 580, 76, node->boss ? Color(200, 40, 40, 255) : Color(240, 130, 30, 255));
    {
        // Shrink long win-condition labels to fit inside the band
        // (580 wide, keep 20px padding on each side).
        const std::string label = effective_win_label(*node, player_name);
        int label_size = 34;
        while (label_size > 16) {
            Font font = font_manager.get_font(label, label_size);
            const Vec2 dim = measure_text_ex(font, label.c_str(),
                                             static_cast<float>(label_size), 1.0f);
            if (dim.x <= 540.0f) {
                break;
            }
            label_size -= 2;
        }
        draw_story_text(label, 0, 372 + (76 - label_size) / 2, label_size,
                        Color::WHITE, true);
    }
    draw_story_text("報酬：EXP+" + std::to_string(node->exp_reward) + "　Cowコイン+" +
                        std::to_string(node->coin_reward),
                    0, 478, 26, Color(110, 90, 70, 255), true);
    draw_story_text("ドンでスタート　戻るキーでマップへ", 0, 612, 28, Color::WHITE, true);
    draw_hud();
}

void StoryScreen::draw_shop() {
    draw_image("story/map_bg", 0, 0, 1280, 720);
    draw_story_text("用品店", 0, 100, 44, Color::WHITE, true);
    draw_image("story/chief_cow", 70, 250, 268, 335);
    // Merchant speech box above the shopkeeper; line follows selection.
    const story_data::Node* node = current_node();
    const std::vector<ShopItem>& items = shop_items(node ? node->chapter : 1);
    const int shop_count = static_cast<int>(items.size());
    draw_panel(36, 128, 372, 104, Color(255, 252, 240, 240));
    draw_story_text("村長", 56, 140, 24, Color(160, 90, 30, 255));
    draw_story_text(shop_index < shop_count ? items[shop_index].merchant_line
                                            : "また来ておくれ。気をつけてね",
                    56, 176, 24,
                    Color(50, 40, 35, 255));
    draw_ground_shadow(204, 678, 200);
    draw_hero(204, 690, 0.85f, AnimIndex::DON_GENERAL1P_ITEM_LOOP);
    for (int i = 0; i <= shop_count; ++i) {
        const float y = 190.0f + i * 74.0f;
        const bool selected = i == shop_index;
        draw_panel(430, y, 720, 62, selected ? Color(255, 190, 60, 235) : Color(255, 252, 240, 225));
        if (i < shop_count) {
            draw_story_text(std::string(items[i].name) + "　" + std::to_string(items[i].price) + "コイン", 460,
                      y + 6, 28, Color(50, 40, 35, 255));
            draw_story_text(items[i].desc, 460, y + 36, 20, Color(110, 90, 70, 255));
        } else {
            draw_story_text("店を出て先へ進む", 460, y + 14, 28, Color(50, 40, 35, 255));
        }
    }
    if (!message.empty()) {
        draw_story_text(message, 0, 652, 26, Color::WHITE, true);
    }
    draw_hud();
}

void StoryScreen::draw_branch() {
    const story_data::Node* node = current_node();
    draw_background(scene_background(node), "story/map_bg");
    draw_image("story/calf", 650, 190, 200, 250);
    draw_hero(430, 330, 1.0f, AnimIndex::DON_SELECT_LOOP);
    draw_story_text("どっちへ行く？", 0, 120, 42, Color::WHITE, true);
    if (node) {
        draw_panel(180, 500, 400, 80, choice == 0 ? Color(255, 190, 60, 235) : Color(255, 252, 240, 225));
        draw_story_text(node->choice_a, 210, 524, 30, Color(50, 40, 35, 255));
        draw_panel(700, 500, 400, 80, choice == 1 ? Color(255, 190, 60, 235) : Color(255, 252, 240, 225));
        draw_story_text(node->choice_b, 730, 524, 30, Color(50, 40, 35, 255));
    }
    draw_hud();
}

void StoryScreen::draw_bad_end() {
    static const story_data::DialogueLine LINES[] = {
        {"相棒", "大丈夫？"},
        {"player", "太鼓が……重いドン……"},
        {"ナレーション", "静かな日々が続いた。"},
    };
    draw_image("story/ending_bg", 0, 0, 1280, 720);
    draw_story_text("？？？　その1", 0, 80, 42, Color(230, 225, 255, 255), true);
    draw_image("story/calf", 90, 190, 300, 375);
    draw_hero(760, 350, 1.1f, AnimIndex::DON_RESULT_FAILURE_LOOP);
    if (line_index < 12) {
        const auto& line = LINES[line_index];
        draw_image("story/dialogue_frame", 90, 500, 1100, 190);
        draw_story_text(speaker_name(line.speaker), 140, 524, 30, Color(160, 90, 30, 255));
        draw_story_text(line.text, 140, 572, 36, Color(50, 40, 35, 255));
    }
}

void StoryScreen::draw_special_end() {
    static const story_data::DialogueLine LINES[] = {
        {"敵E", "……"},
        {"player", "やったドン！"},
        {"ナレーション", "音が戻ってきた。"},
    };
    draw_image("story/map_bg", 0, 0, 1280, 720);
    draw_story_text("？？？　その1", 0, 80, 42,
                    Color(255, 230, 150, 255), true);
    draw_ground_shadow(300, 478, 210);
    draw_image("story/enemy_shadow", 140, 126, 320, 400);
    draw_ground_shadow(640, 478, 210);
    draw_image("story/calf", 520, 148, 240, 300);
    draw_ground_shadow(980, 478, 260);
    draw_hero(980, 492, 1.3f, AnimIndex::DON_RESULT_FULL_LOOP);
    if (line_index < 8) {
        const auto& line = LINES[line_index];
        draw_image("story/dialogue_frame", 90, 500, 1100, 190);
        draw_story_text(speaker_name(line.speaker), 140, 524, 30, Color(160, 90, 30, 255));
        draw_story_text(replace_all(line.text, "主人公", player_name), 140, 572, 36,
                        Color(50, 40, 35, 255));
        draw_story_text("ドンで次へ", 1030, 648, 22, Color(120, 100, 80, 255));
    }
    draw_hud();
}

void StoryScreen::draw_cleared() {
    const story_data::Node* goal = story_data::chapter().find(cleared_node);
    const int cleared = goal ? (goal->clear_chapter > 0 ? goal->clear_chapter : goal->chapter) : 1;
    draw_background(map_background(cleared), "story/map_bg");
    draw_story_text("第" + std::to_string(cleared) + "章クリア！", 0, 96, 56, Color::WHITE, true);
    draw_story_text(goal && !goal->clear_text.empty() ? goal->clear_text
                                                     : "章をクリアした。",
                    0, 168, 30, Color::WHITE, true);
    draw_ground_shadow(500, 608, 280);
    draw_image("story/calf", 360, 210, 280, 400);
    draw_ground_shadow(850, 608, 300);
    draw_hero(850, 612, 1.2f, AnimIndex::DON_RESULT_FULL_LOOP);
    if (const char* title = story_title_for_chapter(cleared); title[0] != '\0') {
        draw_story_text(std::string("称号「") + title + "」を手に入れた！", 0, 448, 30,
                        Color(255, 240, 180, 255), true);
    }
    // Chapter-clear unlock: the boss song joins normal play
    // (unlock.json story condition for this chapter).
    if (goal && !goal->unlock_song.empty()) {
        draw_panel(240, 492, 800, 118, Color(255, 190, 60, 240));
        draw_story_text("演奏ゲームで遊べる楽曲が増えたドン！", 0, 510, 32,
                        Color(50, 40, 35, 255), true);
        draw_story_text(goal->unlock_song, 0, 554, 38,
                        Color(200, 40, 40, 255), true);
    }
    draw_story_text(goal && goal->next >= 0 ? "ドンで次の章へ" : "ドンでエントリーへ戻る",
                    0, 652, 26, Color::WHITE, true);
    draw_hud();
}

void StoryScreen::draw() {
    clear_background(Color::BLACK);
    switch (state) {
    case State::VolumeSelect: draw_volume_select(); break;
    case State::Map: draw_map(); break;
    case State::Dialogue: draw_dialogue(); break;
    case State::BattleIntro: draw_battle_intro(); break;
    case State::Shop: draw_shop(); break;
    case State::Branch: draw_branch(); break;
    case State::BadEnd: draw_bad_end(); break;
    case State::SpecialEnd: draw_special_end(); break;
    case State::Cleared: draw_cleared(); break;
    case State::EraseConfirm: draw_erase_confirm(); break;
    case State::DifficultySelect: draw_difficulty_select(); break;
    }
    if (fade_phase != FadePhase::None) {
        constexpr double FADE_MS = 250.0;
        const double t = std::clamp((get_current_ms() - fade_start_ms) / FADE_MS, 0.0, 1.0);
        const double alpha = fade_phase == FadePhase::Out ? t : 1.0 - t;
        draw_rectangle(Rect{0, 0, static_cast<float>(tex.screen_width), static_cast<float>(tex.screen_height)},
                       Color(0, 0, 0, static_cast<unsigned char>(alpha * 255.0)));
    }
    if (reset_freeze) {
        // Windows "not responding" white wash: snaps on in ~0.5s (user request), then holds while the dialog shows.
        const double t = std::clamp(
            (get_current_ms() - reset_freeze_start_ms) / 500.0, 0.0, 1.0);
        draw_rectangle(Rect{0, 0, static_cast<float>(tex.screen_width), static_cast<float>(tex.screen_height)},
                       Color(245, 245, 245, static_cast<unsigned char>(t * 235.0)));
    }
}

// ---- story battle ----
// The battle itself is the enso_battle screen (BattleGameScreen): the
// story enemy is fielded as a single enemy -- a boss only when the
// node is a boss (normal enemies are smaller, with no boss staging) --
// so the enemy display, HP gauge, hit effects and stage all come from
// enso_battle. Story only supplies
// the setup (stage / HP / attack from level and items), the miss heal,
// and the win/lose hand-back through global_data.story_battle.

Modifiers StoryGameScreen::get_player_modifiers(PlayerNum pn) {
    // Exactly the normal-play modifiers (note speed included); the
    // enso_battle subdiff left in the session must not leak into story.
    Modifiers modifiers = GameScreen::get_player_modifiers(pn);
    modifiers.subdiff = 0;
    // Auto in story is Debug-only (F8 on the map / battle intro);
    // Release builds ignore the flag entirely.
    modifiers.auto_play =
        global_data.force_auto_play ||
        (STORY_DEBUG && global_data.story_battle.debug_auto_play);
    return modifiers;
}

BattleGameScreen::Setup StoryGameScreen::battle_setup() const {
    Setup setup;
    setup.stage = global_data.story_battle.boss ? 2 : 1;
    setup.boss = global_data.story_battle.boss;
    setup.score_battle = global_data.story_battle.score_battle;
    setup.end_roll = global_data.story_battle.end_roll;
    setup.boss_hp_max = std::max(1, global_data.story_battle.enemy_hp_max);
    setup.boss_hp = setup.boss_hp_max;
    const story_data::SaveData& save = story_data::save();
    // Story damage uses its own weakened formula (GOOD 2 / OK 1, big
    // +2; see BattleGameScreen::on_note), not enso_battle's attack
    // scale. `attack` carries only the level/bachi bonus added to it.
    setup.attack = (save.level - 1) + save.atk_bonus;
    setup.skill_damage = 20 + setup.attack * 5;
    // Special moves are usable in story battles too: the gauge fills as
    // usual and firing one deals skill damage to the enemy. No chests /
    // orbs, and nothing is submitted.
    setup.skill_slots = {0, 1, 2};
    setup.moves = 3;
    if (setup.end_roll) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        setup.skill_slots.clear();
        setup.moves = 0;
        setup.boss = false;
        setup.story_enemy = "end_roll";
        return setup;
    }
    {
        const story_data::Node* battle_node =
            story_data::chapter().find(global_data.story_battle.node_id);
        setup.story_enemy = enemy_texture_name(
            global_data.story_battle.enemy, global_data.story_battle.boss,
            battle_node ? battle_node->chapter : 0);
    }
    // Battle background follows the chapter/scene, like dialogue.
    if (const story_data::Node* node =
            story_data::chapter().find(global_data.story_battle.node_id)) {
        setup.story_background = scene_background(node);
    }
    return setup;
}

void StoryGameScreen::on_battle_note(const Note& note, Judgments judgment) {
    if (ended) {
        return;
    }
    if (judgment == Judgments::GOOD) {
        ++good_count;
    } else if (judgment == Judgments::OK) {
        ++ok_count;
    } else if (judgment == Judgments::BAD) {
        ++miss_count;
    }
    if (end_roll()) {
        return; // credits only: no hit SE, no enemy heal
    }
    // enso_battle already plays its own hit/skill/boss SE through the
    // overlay; story adds only what it lacks, throttled so dense charts
    // do not turn into noise.
    const double now = get_current_ms();
    const bool big = note.type == NoteType::DON_L || note.type == NoteType::KAT_L;
    if (judgment == Judgments::GOOD && big && now - last_hit_se_ms >= 150.0) {
        last_hit_se_ms = now;
        play_se("story_se_boss_knock", 0.9f);
    }
    if (judgment != Judgments::BAD) {
        return;
    }
    if (now - last_miss_se_ms >= 300.0) {
        last_miss_se_ms = now;
        play_se("story_se_miss", 0.7f);
    }
    if (score_battle()) {
        return; // no enemy HP to heal in the final boss score battle
    }
    // The enemy takes a little sound back. Each cowbell charm held has
    // a 1-in-5 chance to negate that heal (independent per charm).
    bool negated = false;
    static std::mt19937 rng{std::random_device{}()};
    for (int i = 0; i < story_data::save().charm && !negated; ++i) {
        negated = std::uniform_int_distribution<int>(0, 4)(rng) == 0;
    }
    if (!negated) {
        heal_boss(1); // scaled to story damage (GOOD = 2)
    }
}

void StoryGameScreen::create_players() {
    if (!score_battle()) {
        GameScreen::create_players();
        return;
    }
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // lane with the AI battle machinery -- autoplay whose judgments
    // come from AIBrain rates that track the player's own tally.
    const PlayerNum human_seat = global_data.player_num;
    const PlayerNum ai_seat = human_seat == PlayerNum::P1 ? PlayerNum::P2 : PlayerNum::P1;
    const int human_index = static_cast<int>(human_seat);
    const int ai_index = static_cast<int>(ai_seat);
    global_data.session_data[ai_index] = global_data.session_data[human_index];
    const int difficulty = global_data.session_data[human_index].selected_difficulty;
    const fs::path song = global_data.session_data[human_index].selected_song;
    parser_2p = SongParser(song, static_cast<int>(start_delay), ai_seat);

    Modifiers human_mods = get_player_modifiers(human_seat);
    Modifiers ai_mods = human_mods; // same speed / chart options as the player
    ai_mods.auto_play = true;
    players.push_back(std::make_unique<Player>(parser, human_seat, difficulty, false, human_mods));
    players.back()->allow_papamama();
    players.push_back(std::make_unique<Player>(parser_2p, ai_seat, difficulty, true, ai_mods));

    Player& ai = *players[1];
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // darkened. Its nameplate mirrors 1P: title band + enemy name.
    {
        PlayerData shadow;
        if (auto pd = scores_manager.get_player_data(get_player_id(human_seat))) {
            shadow = *pd;
        }
        shadow.username = global_data.story_battle.enemy;
        shadow.title = "？？？";
        shadow.chara_color_1 = Color{35, 35, 48, 255};
        shadow.chara_color_2 = Color{20, 20, 28, 255};
        shadow.chara_color_3 = Color{90, 90, 110, 255};
        ai.apply_replay_appearance(shadow);
    }
    ai.hide_gauge = true;
    ai.hide_score_counter = true; // scores are shown in the story HUD
    ai.hide_ending_anim = true;
    ai.skip_ending_anim = true;
    ai.use_lane_cover("battle_2p_lane_cover");
    ai.use_ai_lane(false);
    // The bottom panel was just the drum icon (user: 下側寂しい).
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // and its nameplate, paired with the 1P panel above.
    ai.show_full_lane_panel();
    players[0]->kusudama_partner = players[1].get();
    players[1]->kusudama_partner = players[0].get();

    const int node_id = global_data.story_battle.node_id;
    ai_brain = AIBrain{};
    ai_brain.condition = global_data.story_battle.difficulty_multiplier > 1 ? 0.99
                         : node_id == 53 ? 0.93
                         : node_id == 54 ? 0.96
                                         : 0.99;
    ai.autoplay_judge = [this](const Note&) {
        AITally tally{good_count, ok_count, miss_count,
                      players.empty() ? 0 : players[0]->result().drumroll};
        return ai_pick_judgment(ai_brain.rates(tally),
                                std::uniform_real_distribution<double>(0.0, 1.0)(ai_rng));
    };
    apply_personal_best(*players[0]);
    set_players_audio_end();
}

void StoryGameScreen::initialize_chart(const fs::path& song) {
    ended = false;
    clock_held = false;
    good_count = 0;
    ok_count = 0;
    miss_count = 0;
    prev_boss_hp = -1;
    BattleGameScreen::initialize_chart(song);
}

void StoryGameScreen::on_screen_start() {
    BattleGameScreen::on_screen_start();
    // Hold the chart clock until the transition fade has finished, so
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    clock.pause(get_current_ms());
    clock_held = true;
    // Show the soul (norma) gauge in story battles (user request);
    // enso_battle hides it, story does not.
    if (!players.empty()) {
        players[0]->hide_gauge = false;
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        // gauge script would read as a 2P lane and mirror the gauge
        // vertically. Keep the normal 1P orientation above the lane.
        players[0]->force_gauge_top_orientation = end_roll();
    }
    tex.load_folders("story", {"story"}); // Moko / story enemy for the overlay
    load_story_sounds();
    if (!end_roll()) {
        play_se(global_data.story_battle.boss ? "story_se_shadow" : "story_se_battle_start");
        play_se(global_data.story_battle.boss ? "story_se_boss_voice" : "story_se_start_voice");
    }
}

std::optional<Screens> StoryGameScreen::update() {
    if (clock_held && transition && transition->is_finished()) {
        clock_held = false;
        if (clock.is_paused()) {
            clock.resume(get_current_ms());
        }
    }
    auto next = BattleGameScreen::update();
    // Enemy HP milestones: a knock at half, a heavier land at a quarter.
    const int hp = score_battle() ? 0 : boss_hp_value();
    const int hp_max = boss_hp_max_value();
    if (prev_boss_hp >= 0 && hp_max > 0 && hp < prev_boss_hp) {
        if (prev_boss_hp > hp_max / 2 && hp <= hp_max / 2 && hp > 0) {
            play_se("story_se_boss_knock");
        } else if (prev_boss_hp > hp_max / 4 && hp <= hp_max / 4 && hp > 0) {
            play_se("story_se_boss_land");
        }
    }
    prev_boss_hp = hp;
    if (!ended && !players.empty() && clock.position() >= players[0]->end_time) {
        ended = true;
        // Win condition is per battle (story.json "winCondition"):
        // normal enemies fall when their HP reaches 0, the chapter boss
        // needs a GOOD count instead.
        bool won = boss_hp_value() <= 0;
        if (const story_data::Node* node =
                story_data::chapter().find(global_data.story_battle.node_id)) {
            if (score_battle()) {
                // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
                won = players.size() > 1 &&
                      players[0]->get_score() > players[1]->get_score();
                if (node->id == 54) {
                    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
                    won = won && players[0]->get_result_score().total_drumroll >= 20;
                }
                if (global_data.story_battle.difficulty_multiplier > 1) {
                    won = won && miss_count == 0 && ok_count <= 2;
                }
            } else if (global_data.story_battle.difficulty_multiplier > 1 && node->boss &&
                node->chapter == 8 && !node->scripted_lose) {
                // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
                won = miss_count == 0 && ok_count <= 2;
            } else if (node->scripted_lose || node->win_type == "lose") {
                // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
                // was drained to 0 (special ending).
                won = boss_hp_value() <= 0;
            } else if (node->win_type == "good") {
                won = good_count >= story_data::effective_win_min_good(
                                *node, global_data.story_battle.difficulty_multiplier * story_level_scale());
            } else if (node->win_type == "hp_good") {
                won = won && good_count >= story_data::effective_win_min_good(
                                   *node, global_data.story_battle.difficulty_multiplier * story_level_scale());
            } else if (node->win_type == "hp_miss") {
                won = won && miss_count <= story_data::effective_win_max_miss(
                                   *node, global_data.story_battle.difficulty_multiplier * story_level_scale());
            } else if (node->win_type == "exam") {
                // Combined boss exam (chapter 3+): every set limit must
                // hold; enemy HP does not decide it.
                const int mult = global_data.story_battle.difficulty_multiplier;
                const int roll_count = players.empty() ? 0 : players[0]->get_result_score().total_drumroll;
                won = true;
                if (node->win_max_ok >= 0) won = won && ok_count <= story_data::effective_win_max_ok(*node, mult);
                if (node->win_max_miss >= 0) won = won && miss_count <= story_data::effective_win_max_miss(*node, mult);
                if (node->win_min_roll >= 0) won = won && roll_count >= story_data::effective_win_min_roll(*node, mult);
                if (node->win_min_good >= 0) won = won && good_count >= story_data::effective_win_min_good(*node, mult);
            }
        }
        if (end_roll()) {
            won = true; // the credits cannot be failed
        } else {
            // Every story battle also requires a norma (gauge) clear
            // on top of its own win condition (user request).
            const bool norma_clear =
                !players.empty() && players[0]->gauge && players[0]->gauge->get_is_clear();
            won = won && norma_clear;
        }
        global_data.story_battle.won = won;
        // The enso "battle power" number is granted as Cow coins instead.
        global_data.story_battle.power_coins =
            end_roll() ? 0
            : score_battle() && players.size() > 1
                ? std::max(0, players[0]->get_score() - players[1]->get_score()) / 10000
                : battle_power_value();
        global_data.story_battle.pending_result = true;
    }
    return next;
}

// Song title exactly as in normal play: the skin's song-info block
// (top right). The enemy name / HP moved above the life gauge at the
// top left and the win condition to the bottom right, so the title
// (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
// credits only, with no song-info block.
void StoryGameScreen::draw_overlay(bool /*with_song_info*/) {
    if (end_roll() && !players.empty()) {
        // "To be continued...?" is not part of the scrolling credits
        // (user request): once the song ends, fade the whole screen
        // to black and show it big, centred, fading in on the black.
        // The result transition (8.5s after the end, 3s on fast
        // transitions) then carries on to the reward screen.
        const double since_end = clock.position() - players[0]->end_time;
        if (since_end >= 0.0) {
            const double black = std::clamp(since_end / 1200.0, 0.0, 1.0);
            draw_rectangle(Rect{0, 0, static_cast<float>(tex.screen_width),
                                static_cast<float>(tex.screen_height)},
                           Color(0, 0, 0, static_cast<uint8_t>(black * 255.0)));
            const double text_fade = std::clamp((since_end - 1000.0) / 800.0, 0.0, 1.0);
            if (text_fade > 0.0) {
                draw_story_text("To be continued...?", 0, 300, 72,
                                Color(255, 255, 255, static_cast<uint8_t>(text_fade * 255.0)),
                                true);
            }
        }
    }
    GameScreen::draw_overlay(!end_roll());
}

void StoryGameScreen::draw_battle_hud() {
    if (end_roll()) {
        return; // credits only: no HP / coin / condition HUD
    }
    if (score_battle() && players.size() > 1) {
        // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
        const int mine = players[0]->get_score();
        const int theirs = players[1]->get_score();
        draw_story_text("あなた " + std::to_string(mine) + "　" +
                            global_data.story_battle.enemy + " " + std::to_string(theirs),
                        16, 18, 26, Color::WHITE);
        const int diff = mine - theirs;
        draw_story_text(std::string("スコア差 ") + (diff >= 0 ? "+" : "") +
                            std::to_string(diff) +
                            (global_data.story_battle.difficulty_multiplier > 1
                                 ? "（可" + std::to_string(ok_count) + " 不可" +
                                       std::to_string(miss_count) + "）"
                                 : ""),
                        16, 52, 22, Color(255, 240, 180, 255));
        if (global_data.story_battle.node_id == 54) {
            draw_story_text("連打 " +
                                std::to_string(players[0]->get_result_score().total_drumroll) +
                                " / 20",
                            16, 84, 22, Color(255, 240, 180, 255));
        }
        return;
    }
    // Cow coins earned so far (the old battle-power number), where the
    // enso power panel used to be.
    draw_story_text("Cowコイン +" + std::to_string(battle_power_value()), 16, 178, 26,
                    Color(255, 210, 60, 255));
    // enemy name + numeric HP above the life gauge at the top left;
    // drawn under the overlay front layer so the end curtain covers it
    {
        const story_data::Node* hud_node =
            story_data::chapter().find(global_data.story_battle.node_id);
        if (hud_node && hud_node->scripted_lose) {
            // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
            // enso_battle overlay too).
            draw_story_text(global_data.story_battle.enemy + "　HP ？？？", 32, 16, 26, Color::WHITE);
        } else {
            draw_story_text(global_data.story_battle.enemy + "　HP " +
                                std::to_string(std::max(0, boss_hp_value())) + " / " +
                                std::to_string(boss_hp_max_value()),
                            32, 16, 26, Color::WHITE);
        }
    }
    if (const story_data::Node* node = story_data::chapter().find(global_data.story_battle.node_id)) {
        std::string cond =
            global_data.story_battle.difficulty_multiplier > 1 && node->boss &&
                    node->chapter == 8 && !node->scripted_lose
                ? "不可0・可2以下で完奏！（可" + std::to_string(ok_count) + " 不可" +
                      std::to_string(miss_count) + "）"
                : story_data::win_condition_label(
                      *node, global_data.story_battle.difficulty_multiplier * story_level_scale());
        if (node->win_type == "good" || node->win_type == "hp_good") {
            cond += "（良 " + std::to_string(good_count) + " / " + std::to_string(story_data::effective_win_min_good(
                               *node, global_data.story_battle.difficulty_multiplier * story_level_scale())) + "）";
        } else if (node->win_type == "exam") {
            const int mult = global_data.story_battle.difficulty_multiplier;
            const int roll_count = players.empty() ? 0 : players[0]->get_result_score().total_drumroll;
            cond += "（可" + std::to_string(ok_count) + " 不可" + std::to_string(miss_count) +
                    " 連打" + std::to_string(roll_count) + "）";
            (void)mult;
        }
        // Win condition at the bottom right.
        draw_story_text_right(cond, 1264, 648, 22, Color(255, 240, 180, 255));
    }
}

void StoryGameScreen::draw_players() {
    if (!end_roll() || players.empty()) {
        GameScreen::draw_players();
        return;
    }
    // (story details are kept in the private data; see PUBLIC_TREE_MANIFEST.md)
    // screen, leaving everything above it for backgrounds + credits.
    players[0]->draw(clock.position(), 0, END_ROLL_LANE_Y);
}

void StoryGameScreen::draw_battle_back() {
    if (!end_roll() || players.empty()) {
        return;
    }
    const float s = scale();
    const double end_ms = std::max(1.0, players[0]->end_time);
    const double progress = std::clamp(clock.position() / end_ms, 0.0, 1.0);

    // Backgrounds change above the lane as the credits roll: one
    // chapter scene after another, crossfading between them.
    static const char* BACKGROUNDS[] = {
        "story/map_bg",                 // chapter 1 pasture
        "story/dialogue_bg_b", // chapter 2 silence forest
        "story/map_bg_3",             // chapter 3 port
        "story/dialogue_bg_ch4",        // chapter 4 ruins
        "story/map_bg_5",             // chapter 5 sky fortress
        "story/dialogue_bg_z",      // final chapter iceberg
        "story/map_bg_z",           // final chapter map
    };
    constexpr int BG_COUNT = static_cast<int>(sizeof(BACKGROUNDS) / sizeof(BACKGROUNDS[0]));
    const double seg = progress * (BG_COUNT - 1);
    const int index = std::min(BG_COUNT - 2, static_cast<int>(seg));
    const double frac = seg - index;
    const double fade = std::clamp((frac - 0.72) / 0.28, 0.0, 1.0);
    auto draw_bg = [&](const char* name, double alpha) {
        if (alpha <= 0.0 || !tex.has_texture(name)) {
            return;
        }
        TextureObject* obj = tex.get_texture(name);
        if (!obj || obj->width <= 0 || obj->height <= 0) {
            return;
        }
        const float img_scale = (1280.0f * s) / static_cast<float>(obj->width);
        tex.draw_texture(obj, {.scale = img_scale,
                               .x = 0,
                               .y = 0,
                               .x2 = 0,
                               .y2 = 720.0f * s - static_cast<float>(obj->height) * img_scale,
                               .fade = alpha});
    };
    draw_bg(BACKGROUNDS[index], 1.0);
    draw_bg(BACKGROUNDS[index + 1], fade);

    // Dark veil over the credit area so the text stays readable on
    // bright art. Credits stop above the clear gauge band (the gauge
    // art reaches 56px above the lane) instead of scrolling under it.
    constexpr float LANE_TOP = END_ROLL_LANE_Y - 56.0f;
    draw_rectangle(Rect{0, 0, static_cast<float>(tex.screen_width), LANE_TOP * s},
                   Color(10, 10, 25, 115));

    struct CreditLine {
        const char* text;
        int size;
        float gap; // space before the next line
    };
    static const CreditLine CREDITS[] = {
        {"CowTaiko ストーリーモード", 44, 92},
        {"エンドロール", 34, 96},
        {"制作", 26, 48},
        {"CowTaiko contributors", 36, 84},
        {"ベース", 26, 48},
        {"YataiDON (Yonokid)", 32, 84},
        {"Thank you for playing!", 40, 110},
    };
    float total = 0.0f;
    for (const CreditLine& line : CREDITS) {
        total += line.gap;
    }
    // Scroll upward through the area above the lane, timed to the song.
    float y = static_cast<float>(LANE_TOP + 30.0 - progress * (total + LANE_TOP + 90.0));
    for (const CreditLine& line : CREDITS) {
        if (y > -70.0f && y < LANE_TOP - 8.0f) {
            draw_story_text(line.text, 0, y, line.size, Color::WHITE, true);
        }
        y += line.gap;
    }
}
