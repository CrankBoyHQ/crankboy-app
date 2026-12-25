#include "../preferences.h"
#include "../scenes/game_scene.h"
#include "../scriptutil.h"

#include <string.h>

#define DESCRIPTION                                                               \
    "- Moves HUD to sidebar\n"                                                    \
    "- Can press Ⓐ or Ⓑ in most situations where Start/Select would be needed.\n" \
    "- Enables frame blending globally (flicker transparency effect).\n"          \
    "\nCreated by: NaOH (Sodium Hydroxide)"

#define ASSETS_DIR SCRIPT_ASSETS_DIR "trip-world/"

typedef struct ScriptData
{
    bool prev_show_sidebar;

    uint8_t prev_lives_tiles[4];
    uint8_t prev_hp_tiles[4];
    int prev_score;

    uint16_t glyphs12[0x60][12];
} ScriptData;

#define USERDATA ScriptData* data

static ScriptData* on_begin(gb_s* gb, char* header_name)
{
    ScriptData* data = allocz(ScriptData);

    force_pref(crank_mode, CRANK_MODE_OFF);
    force_pref(crank_dock_button, PREF_BUTTON_NONE);
    force_pref(crank_undock_button, PREF_BUTTON_NONE);
    lock_pref(dither_line);
    lock_pref(picture_offset);
    lock_pref(picture_offset_47);
    lock_pref(picture_offset_815);
    lock_pref(picture_squish);
    force_pref(blend_frames, true);

    game_picture_background_color = kColorBlack;
    int s = script_load_tiles12(SCRIPT_ASSETS_DIR "glyph12", data->glyphs12, 0x60);
    playdate->system->logToConsole("script tiles loaded: %d", s);

    // press A, intro cutscene
    poke_verify(2, 0x6B7C, 0x5F, 0x47);

    // press A, main menu
    poke_verify(2, 0x68EA, 0x5F, 0x47);
    poke_verify(2, 0x68AA, 0x5F, 0x47);
    poke_verify(2, 0x694C, 0x5F, 0x47);
    poke_verify(2, 0x6A62, 0x5F, 0x47);

    // press A, game over
    poke_verify(2, 0x6FF3, 0x5F, 0x47);

    // TODO: breakpoint to reduce frequency of FF9C flickering (depth inversion)

    // 0:0892: RRA for player flickering.
    // 0:0BC7: for enemy flickering?
    // 7:4D30?
    // 7:401A?
    // 7:403C?
    // 7:4EE2?

    SET_BREAKPOINTS(0);

    return data;
}

static void on_tick(gb_s* gb, ScriptData* data, int frames_elapsed)
{
    bool show_sidebar = gb->gb_reg.WY == 0x80;

    game_hide_indicator = show_sidebar;

    if (show_sidebar)
    {
        // flush left
        game_picture_x_offset = 0;

        // 100% vertical scaling
        game_picture_scaling = 0;
        game_picture_y_top = 3;
        game_picture_y_bottom = 123;
    }
    else
    {
        // standard
        game_picture_x_offset = CB_LCD_X;
        game_picture_scaling = 3;
        game_picture_y_top = 0;
        game_picture_y_bottom = LCD_HEIGHT;
    }
}

static void on_draw(gb_s* gb, ScriptData* data)
{
    bool show_sidebar = gb->gb_reg.WY == 0x80;

    if (!show_sidebar)
    {
        data->prev_show_sidebar = false;
        return;
    }

    bool full_refresh = !data->prev_show_sidebar || gbScreenRequiresFullRefresh;

    uint8_t lives_tiles[4], hp_tiles[4];
    for (int i = 0; i < 4; ++i)
    {
        lives_tiles[i] = ram_peek(0x9C0E + i);
        hp_tiles[i] = ram_peek(0x9C06 + i);
    }
    int score = script_ram_bcd(0x9C26, 6, 0x50);

    bool refresh_lives, refresh_hp, refresh_score;

    if (full_refresh)
    {
        refresh_lives = true;
        refresh_hp = true;
        refresh_score = true;
    }
    else
    {
        refresh_lives = memcmp(lives_tiles, data->prev_lives_tiles, sizeof(lives_tiles)) != 0;
        refresh_hp = memcmp(hp_tiles, data->prev_hp_tiles, sizeof(hp_tiles)) != 0;
        refresh_score = score != data->prev_score;

        // Early exit if nothing changed
        if (!refresh_lives && !refresh_hp && !refresh_score)
        {
            return;
        }
    }

    uint8_t* lcd = playdate->graphics->getFrame();
    int rowbytes = PLAYDATE_ROW_STRIDE;

    if (full_refresh)
    {
        playdate->graphics->fillRect(320, 0, 80, 240, kColorWhite);
        playdate->graphics->fillRect(320, 0, 1, 240, kColorBlack);
        playdate->graphics->fillRect(321, 0, 2, 240, (uintptr_t)&lcdp_50);

        script_draw_string12(data->glyphs12, lcd, rowbytes, "LIFE", ' ', 328, 50);
        script_draw_string12(data->glyphs12, lcd, rowbytes, "SCORE", ' ', 325, 240 - 16 - 12 - 2);

        playdate->graphics->markUpdatedRows(0, 240);
    }

    if (refresh_score)
    {
        int s = score;
        for (int i = 0; i < 6; ++i)
        {
            int d = s % 10;
            s /= 10;
            script_draw_tiles12(
                data->glyphs12, lcd, rowbytes, '0' - ' ' + d, 325 + (5 - i) * 12, 240 - 14
            );
        }

        playdate->graphics->markUpdatedRows(240 - 15, 240);
    }

    if (refresh_lives)
    {
        for (int i = 0; i < 4; ++i)
        {
            draw_vram_tile(lives_tiles[i], true, 2, 320 + 16 * i + 8, 4);
        }
        playdate->graphics->markUpdatedRows(0, 32);
    }

    if (refresh_hp)
    {
        for (int i = 0; i < 4; ++i)
        {
            draw_vram_tile(hp_tiles[i], true, 2, 320 + 16 * i + 8, 50 + 12 + 4);
        }
        playdate->graphics->markUpdatedRows(50 + 12, 50 + 12 + 32);
    }

    memcpy(data->prev_lives_tiles, lives_tiles, sizeof(lives_tiles));
    memcpy(data->prev_hp_tiles, hp_tiles, sizeof(hp_tiles));
    data->prev_score = score;
    data->prev_show_sidebar = show_sidebar;
}

static void on_end(gb_s* gb, ScriptData* data)
{
    cb_free(data);
}

static const struct ScriptRecommendedSetting trip_recommended[] = {
    {PREFBIT_framerate, 1},  // 50fps
    RECOMMENDED_SETTINGS_END,
};

static const struct ScriptRecommendedSettings trip_rec_settings = {
    .message = NULL,
    .settings = trip_recommended,
};

C_SCRIPT{
    .rom_name = "TRIP WORLD",
    .description = DESCRIPTION,
    .experimental = false,
    .toggleable = true,
    .launch_system = ScriptPreferredLaunchSystem_DMG,
    .on_begin = (CS_OnBegin)on_begin,
    .on_tick = (CS_OnTick)on_tick,
    .on_draw = (CS_OnDraw)on_draw,
    .on_end = (CS_OnEnd)on_end,
    .recommended_settings = &trip_rec_settings,
};
