#include "ui_screens.h"

#include <stdio.h>

#include "audio_engine.h"
#include "display_drv.h"
#include "gd_assets_gfx.h"
#include "input_drv.h"
#include "level_data.h"
#include "main.h"
#include "physics_engine.h"
#include "save_store.h"

/* UI Button Rectangles in 320x240 landscape coordinates */
#define BTN_TITLE_PLAY_X   80
#define BTN_TITLE_PLAY_Y   112
#define BTN_TITLE_PLAY_W   160
#define BTN_TITLE_PLAY_H   44

#define BTN_TITLE_FLIP_X   90
#define BTN_TITLE_FLIP_Y   170
#define BTN_TITLE_FLIP_W   140
#define BTN_TITLE_FLIP_H   32

#define BTN_PREV_X         10
#define BTN_PREV_Y         84
#define BTN_PREV_W         36
#define BTN_PREV_H         64

#define BTN_NEXT_X         274
#define BTN_NEXT_Y         84
#define BTN_NEXT_W         36
#define BTN_NEXT_H         64

#define BTN_LS_PLAY_X      64
#define BTN_LS_PLAY_Y      156
#define BTN_LS_PLAY_W      192
#define BTN_LS_PLAY_H      36

#define BTN_LS_BACK_X      10
#define BTN_LS_BACK_Y      202
#define BTN_LS_BACK_W      96
#define BTN_LS_BACK_H      28

#define BTN_PAUSE_X        284
#define BTN_PAUSE_Y        4
#define BTN_PAUSE_W        32
#define BTN_PAUSE_H        24

#define BTN_M_RESUME_X     80
#define BTN_M_RESUME_Y     86
#define BTN_M_RESUME_W     160
#define BTN_M_RESUME_H     34

#define BTN_M_RESTART_X    80
#define BTN_M_RESTART_Y    130
#define BTN_M_RESTART_W    160
#define BTN_M_RESTART_H    34

#define BTN_M_EXIT_X       80
#define BTN_M_EXIT_Y       174
#define BTN_M_EXIT_W       160
#define BTN_M_EXIT_H       34

static gd_screen_t g_screen       = SCREEN_TITLE;
static uint8_t     g_selected_lvl = 0U;
static uint32_t    g_ui_tick      = 0U;
static bool        g_last_dead    = false;

static void UI_DrawButton(int16_t x, int16_t y, int16_t w, int16_t h,
                          uint16_t fill, uint16_t border, const char *label, uint8_t scale)
{
    int16_t tx = (int16_t)(x + 10);
    int16_t ty = (int16_t)(y + (h - (int16_t)(8 * scale)) / 2);

    Display_FillRect(x, y, w, h, fill);
    Display_DrawRect(x, y, w, h, border);
    Display_DrawText(tx, ty, label, 0xFFFFU, scale);
}

static void UI_DrawBackdrop(uint16_t bg_col, uint16_t gnd_col)
{
    int32_t scroll = -(int32_t)(g_ui_tick & 31U);

    Display_Clear(bg_col);
    Display_FillRect(0, 196, GD_SCREEN_W, 44, gnd_col);
    for (int32_t x = scroll; x < (int32_t)GD_SCREEN_W; x += 32) {
        Display_DrawRect((int16_t)(x + 2), 202, 28, 32, 0x0000U);
    }
    Display_FillRect(0, 196, GD_SCREEN_W, 2, 0xFFFFU);
}

static void UI_StartLevel(uint8_t level_id)
{
    Audio_PlaySfx(SFX_LEVEL_ENTER);
    Physics_InitRun(level_id, false, true);
    g_last_dead = false;
    g_screen    = SCREEN_PLAYING;
}

static void UI_RunTitle(const gd_input_t *in)
{
    uint16_t rot = (uint16_t)((g_ui_tick * 512U) & 0xFFFFU);

    UI_DrawBackdrop(0x10A9U, 0x0012U);
    Display_DrawText(36, 22, "GEOMETRY DASH", 0x07E0U, 2U);
    Display_DrawText(64, 46, "STM32F429I-DISC1 EDITION", 0x07FFU, 1U);

    Display_BlitSpriteRotated(160, 82, 16U, 16U, g_spr_cube_16x16, rot, false);

    UI_DrawButton(BTN_TITLE_PLAY_X, BTN_TITLE_PLAY_Y, BTN_TITLE_PLAY_W, BTN_TITLE_PLAY_H,
                  0x04A0U, 0xFFFFU, "  PLAY", 2U);
    UI_DrawButton(BTN_TITLE_FLIP_X, BTN_TITLE_FLIP_Y, BTN_TITLE_FLIP_W, BTN_TITLE_FLIP_H,
                  0x2114U, 0xFFFFU,
                  Display_GetOrientation() ? "ORIENT: 90CW" : "ORIENT: 90CCW", 1U);

    Display_DrawText(32, 214, "TAP PLAY OR PRESS BLUE PA0 BUTTON", 0xFFE0U, 1U);

    if (in->jump_pressed ||
        (in->touch_pressed && Input_HitTest(in, BTN_TITLE_PLAY_X, BTN_TITLE_PLAY_Y,
                                            BTN_TITLE_PLAY_W, BTN_TITLE_PLAY_H))) {
        g_screen = SCREEN_LEVEL_SELECT;
        return;
    }

    if (in->touch_pressed && Input_HitTest(in, BTN_TITLE_FLIP_X, BTN_TITLE_FLIP_Y,
                                           BTN_TITLE_FLIP_W, BTN_TITLE_FLIP_H)) {
        bool flipped = !Display_GetOrientation();
        Display_SetOrientation(flipped);
        (void)Save_SetFlip180(flipped);
    }
}

static void UI_RunLevelSelect(const gd_input_t *in)
{
    const gd_level_meta_t *meta = Level_GetMeta(g_selected_lvl);
    gd_save_data_t         save;
    char                   buf[48];
    bool                   playable = (g_selected_lvl == 0U) || (g_selected_lvl == 2U);

    Save_Get(&save);
    UI_DrawBackdrop(meta->init_bg_rgb565, meta->init_gnd_rgb565);

    Display_DrawText(92, 12, "SELECT LEVEL", 0xFFFFU, 1U);

    /* Center Level Card */
    Display_FillRect(54, 34, 212, 114, 0x1084U);
    Display_DrawRect(54, 34, 212, 114, 0xFFFFU);
    Display_DrawText(64, 46, meta->name, 0xFFE0U, 1U);

    (void)snprintf(buf, sizeof(buf), "%s  (%u STARS)",
                   meta->difficulty_label, (unsigned)meta->stars);
    Display_DrawText(64, 64, buf, 0x07FFU, 1U);

    /* Normal Best Bar */
    uint8_t best = save.normal_pct[g_selected_lvl];
    (void)snprintf(buf, sizeof(buf), "NORMAL BEST: %u%%", (unsigned)best);
    Display_DrawText(64, 86, buf, 0xFFFFU, 1U);
    Display_FillRect(64, 98, 192, 10, 0x0000U);
    Display_DrawRect(64, 98, 192, 10, 0xFFFFU);
    if (best > 0U) {
        int16_t fill_w = (int16_t)(((uint32_t)best * 190U) / 100U);
        Display_FillRect(65, 99, fill_w, 8, 0x07E0U);
    }

    /* Secret Coins row */
    Display_DrawText(64, 120, "COINS:", 0xFFFFU, 1U);
    for (uint8_t c = 0U; c < GD_COINS_PER_LEVEL; c++) {
        bool collected = (save.coins_mask[g_selected_lvl] & (1U << c)) != 0U;
        Display_FillRect((int16_t)(124 + c * 22), 116, 16, 16,
                         collected ? 0xFFE0U : 0x3186U);
        Display_DrawRect((int16_t)(124 + c * 22), 116, 16, 16, 0xFFFFU);
    }

    UI_DrawButton(BTN_PREV_X, BTN_PREV_Y, BTN_PREV_W, BTN_PREV_H, 0x2104U, 0xFFFFU, "<", 2U);
    UI_DrawButton(BTN_NEXT_X, BTN_NEXT_Y, BTN_NEXT_W, BTN_NEXT_H, 0x2104U, 0xFFFFU, ">", 2U);

    if (playable) {
        UI_DrawButton(BTN_LS_PLAY_X, BTN_LS_PLAY_Y, BTN_LS_PLAY_W, BTN_LS_PLAY_H,
                      0x04A0U, 0xFFFFU, "  START LEVEL", 1U);
    } else {
        UI_DrawButton(BTN_LS_PLAY_X, BTN_LS_PLAY_Y, BTN_LS_PLAY_W, BTN_LS_PLAY_H,
                      0x4208U, 0xAD55U, "   COMING NEXT", 1U);
    }

    UI_DrawButton(BTN_LS_BACK_X, BTN_LS_BACK_Y, BTN_LS_BACK_W, BTN_LS_BACK_H,
                  0x8000U, 0xFFFFU, "BACK", 1U);

    if (in->touch_pressed) {
        if (Input_HitTest(in, BTN_PREV_X, BTN_PREV_Y, BTN_PREV_W, BTN_PREV_H)) {
            g_selected_lvl = (g_selected_lvl == 0U) ? (GD_LEVEL_COUNT - 1U) : (uint8_t)(g_selected_lvl - 1U);
        } else if (Input_HitTest(in, BTN_NEXT_X, BTN_NEXT_Y, BTN_NEXT_W, BTN_NEXT_H)) {
            g_selected_lvl = (uint8_t)((g_selected_lvl + 1U) % GD_LEVEL_COUNT);
        } else if (Input_HitTest(in, BTN_LS_BACK_X, BTN_LS_BACK_Y, BTN_LS_BACK_W, BTN_LS_BACK_H)) {
            g_screen = SCREEN_TITLE;
        } else if (playable && Input_HitTest(in, BTN_LS_PLAY_X, BTN_LS_PLAY_Y,
                                             BTN_LS_PLAY_W, BTN_LS_PLAY_H)) {
            UI_StartLevel(g_selected_lvl);
        }
    } else if (playable && in->jump_pressed) {
        UI_StartLevel(g_selected_lvl);
    }
}

static void UI_DrawGameplayHud(const gd_world_state_t *ws, uint8_t pct)
{
    char buf[32];

    /* Top Progress Bar */
    Display_FillRect(84, 8, 120, 10, 0x0000U);
    Display_DrawRect(84, 8, 120, 10, 0xFFFFU);
    if (pct > 0U) {
        int16_t fw = (int16_t)(((uint32_t)pct * 118U) / 100U);
        Display_FillRect(85, 9, fw, 8, 0x07E0U);
    }
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)pct);
    Display_DrawText(210, 9, buf, 0xFFFFU, 1U);

    /* Attempt Banner near start of run */
    if (Q16_TO_INT(ws->player.x) < 280) {
        (void)snprintf(buf, sizeof(buf), "ATTEMPT %u", (unsigned)ws->attempt_count);
        Display_DrawText(98, 42, buf, 0xFFFFU, 1U);
    }

    /* Top-right Pause Touch Button */
    Display_FillRect(BTN_PAUSE_X, BTN_PAUSE_Y, BTN_PAUSE_W, BTN_PAUSE_H, 0x2104U);
    Display_DrawRect(BTN_PAUSE_X, BTN_PAUSE_Y, BTN_PAUSE_W, BTN_PAUSE_H, 0xFFFFU);
    Display_FillRect(BTN_PAUSE_X + 10, BTN_PAUSE_Y + 5, 4, 14, 0xFFFFU);
    Display_FillRect(BTN_PAUSE_X + 18, BTN_PAUSE_Y + 5, 4, 14, 0xFFFFU);
}

static void UI_RunPlaying(const gd_input_t *in)
{
    const gd_world_state_t *ws;
    uint8_t                 pct;

    if (in->touch_pressed && Input_HitTest(in, BTN_PAUSE_X, BTN_PAUSE_Y,
                                           BTN_PAUSE_W, BTN_PAUSE_H)) {
        Audio_SetPaused(true);
        g_screen = SCREEN_PAUSED;
        Physics_RenderWorld();
        UI_DrawGameplayHud(Physics_GetState(), Physics_GetProgressPct());
        return;
    }

    Physics_StepFrame(in);
    ws  = Physics_GetState();
    pct = Physics_GetProgressPct();

    /* Save best percentage & coins upon death transition or completion */
    if ((ws->player.dead && !g_last_dead) || ws->player.complete) {
        (void)Save_UpdateProgress(ws->level_id, pct, ws->practice_mode, ws->run_coins_mask);
    }
    g_last_dead = ws->player.dead;

    /* Board LEDs feedback during active play */
    HAL_GPIO_WritePin(LD3_GPIO_Port, LD3_Pin,
                      in->jump_held ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LD4_GPIO_Port, LD4_Pin,
                      ws->player.dead ? GPIO_PIN_SET : GPIO_PIN_RESET);

    Physics_RenderWorld();
    UI_DrawGameplayHud(ws, pct);

    if (ws->player.complete) {
        g_screen = SCREEN_COMPLETE;
    }
}

static void UI_RunPaused(const gd_input_t *in)
{
    const gd_world_state_t *ws = Physics_GetState();
    char buf[40];

    Physics_RenderWorld();
    Display_FillRectBlend(0, 0, GD_SCREEN_W, GD_SCREEN_H, 0x0000U, 18U);

    Display_DrawText(112, 24, "PAUSED", 0xFFE0U, 2U);
    (void)snprintf(buf, sizeof(buf), "ATTEMPT %u   PROGRESS: %u%%",
                   (unsigned)ws->attempt_count, (unsigned)Physics_GetProgressPct());
    Display_DrawText(48, 56, buf, 0xFFFFU, 1U);

    UI_DrawButton(BTN_M_RESUME_X,  BTN_M_RESUME_Y,  BTN_M_RESUME_W,  BTN_M_RESUME_H,
                  0x04A0U, 0xFFFFU, "    RESUME", 1U);
    UI_DrawButton(BTN_M_RESTART_X, BTN_M_RESTART_Y, BTN_M_RESTART_W, BTN_M_RESTART_H,
                  0x0214U, 0xFFFFU, "    RESTART", 1U);
    UI_DrawButton(BTN_M_EXIT_X,    BTN_M_EXIT_Y,    BTN_M_EXIT_W,    BTN_M_EXIT_H,
                  0x8000U, 0xFFFFU, "     EXIT", 1U);

    if (in->touch_pressed) {
        if (Input_HitTest(in, BTN_M_RESUME_X, BTN_M_RESUME_Y, BTN_M_RESUME_W, BTN_M_RESUME_H)) {
            Audio_SetPaused(false);
            g_screen = SCREEN_PLAYING;
        } else if (Input_HitTest(in, BTN_M_RESTART_X, BTN_M_RESTART_Y,
                                 BTN_M_RESTART_W, BTN_M_RESTART_H)) {
            UI_StartLevel(ws->level_id);
        } else if (Input_HitTest(in, BTN_M_EXIT_X, BTN_M_EXIT_Y, BTN_M_EXIT_W, BTN_M_EXIT_H)) {
            Audio_PlaySfx(SFX_LEVEL_EXIT);
            Audio_PlayTrack(TRACK_MENU, true);
            g_screen = SCREEN_LEVEL_SELECT;
        }
    }
}

static void UI_RunComplete(const gd_input_t *in)
{
    const gd_world_state_t *ws = Physics_GetState();
    char buf[40];
    uint8_t coins = 0U;

    for (uint8_t c = 0U; c < GD_COINS_PER_LEVEL; c++) {
        if ((ws->run_coins_mask & (1U << c)) != 0U) {
            coins++;
        }
    }

    Physics_RenderWorld();
    Display_FillRectBlend(0, 0, GD_SCREEN_W, GD_SCREEN_H, 0x0000U, 18U);

    Display_DrawText(48, 28, "LEVEL COMPLETE!", 0x07E0U, 2U);
    (void)snprintf(buf, sizeof(buf), "ATTEMPTS: %u   COINS: %u/3",
                   (unsigned)ws->attempt_count, (unsigned)coins);
    Display_DrawText(56, 68, buf, 0xFFE0U, 1U);

    UI_DrawButton(BTN_M_RESTART_X, BTN_M_RESTART_Y - 12, BTN_M_RESTART_W, BTN_M_RESTART_H,
                  0x04A0U, 0xFFFFU, "    REPLAY", 1U);
    UI_DrawButton(BTN_M_EXIT_X, BTN_M_EXIT_Y - 4, BTN_M_EXIT_W, BTN_M_EXIT_H,
                  0x0214U, 0xFFFFU, "  LEVEL MENU", 1U);

    if (in->touch_pressed) {
        if (Input_HitTest(in, BTN_M_RESTART_X, BTN_M_RESTART_Y - 12,
                          BTN_M_RESTART_W, BTN_M_RESTART_H)) {
            UI_StartLevel(ws->level_id);
        } else if (Input_HitTest(in, BTN_M_EXIT_X, BTN_M_EXIT_Y - 4,
                                 BTN_M_EXIT_W, BTN_M_EXIT_H)) {
            Audio_PlaySfx(SFX_LEVEL_EXIT);
            Audio_PlayTrack(TRACK_MENU, true);
            g_screen = SCREEN_LEVEL_SELECT;
        }
    } else if (in->jump_pressed) {
        Audio_PlayTrack(TRACK_MENU, true);
        g_screen = SCREEN_LEVEL_SELECT;
    }
}

void UI_Init(void)
{
    gd_save_data_t save;

    Save_Get(&save);
    Display_SetOrientation(save.flip180);
    g_selected_lvl = 0U;
    g_ui_tick      = 0U;
    g_last_dead    = false;
    g_screen       = SCREEN_TITLE;
    Audio_PlayTrack(TRACK_MENU, true);
}

void UI_RunFrame(void)
{
    gd_input_t in = {0};

    g_ui_tick++;
    Input_Poll(&in, false);

    switch (g_screen) {
        case SCREEN_TITLE:
            UI_RunTitle(&in);
            break;
        case SCREEN_LEVEL_SELECT:
            UI_RunLevelSelect(&in);
            break;
        case SCREEN_PLAYING:
            UI_RunPlaying(&in);
            break;
        case SCREEN_PAUSED:
            UI_RunPaused(&in);
            break;
        case SCREEN_COMPLETE:
            UI_RunComplete(&in);
            break;
        default:
            g_screen = SCREEN_TITLE;
            break;
    }

    Display_Present();
}

gd_screen_t UI_GetScreen(void)
{
    return g_screen;
}
