#include "input_drv.h"

#include <stddef.h>

#include "display_drv.h"
#include "platform_hal.h"
#include "stage0_bringup.h"
#include "stmpe811.h"

#define GD_TS_I2C_ADDR  0x82U

static bool     g_ts_ready       = false;
static bool     g_prev_jump      = false;
static bool     g_prev_touch     = false;
static int16_t  g_last_tx        = 0;
static int16_t  g_last_ty        = 0;
static uint16_t g_last_raw_x     = 0U;
static uint16_t g_last_raw_y     = 0U;

/**
 * @brief Convert raw 12-bit STMPE811 coordinates (ISC-RevD STM32F429I-DISC1)
 *        into active 320x240 landscape pixel coordinates.
 */
static void Input_MapRawToLandscape(uint16_t raw_x, uint16_t raw_y,
                                    int16_t *out_lx, int16_t *out_ly)
{
    int32_t y_corr;
    int32_t x_corr;
    int32_t px;
    int32_t py;
    int32_t lx;
    int32_t ly;

    /* Clamp and scale STMPE811 Y to physical portrait Y (0..319). */
    y_corr = (int32_t)raw_y;
    if (y_corr > 3700) {
        y_corr = 3700;
    } else if (y_corr < 180) {
        y_corr = 180;
    }
    py = (3700 - y_corr) / 11;
    if (py < 0) {
        py = 0;
    } else if (py >= (int32_t)GD_LCD_PHYS_H) {
        py = (int32_t)GD_LCD_PHYS_H - 1;
    }

    /* Scale STMPE811 X to physical portrait X (0..239). */
    x_corr = (raw_x <= 3000U) ? (3870 - (int32_t)raw_x) : (3800 - (int32_t)raw_x);
    px = x_corr / 15;
    if (px < 0) {
        px = 0;
    } else if (px >= (int32_t)GD_LCD_PHYS_W) {
        px = (int32_t)GD_LCD_PHYS_W - 1;
    }

    if (!Display_GetOrientation()) {
        /* 90 deg CCW (Mini-USB on LEFT): lx = py, ly = 239 - px */
        lx = py;
        ly = ((int32_t)GD_SCREEN_H - 1) - px;
    } else {
        /* 90 deg CW (Mini-USB on RIGHT): lx = 319 - py, ly = px */
        lx = ((int32_t)GD_SCREEN_W - 1) - py;
        ly = px;
    }

    *out_lx = (int16_t)lx;
    *out_ly = (int16_t)ly;
}

void Input_Init(void)
{
    uint16_t chip_id;

    g_prev_jump  = false;
    g_prev_touch = false;
    g_last_tx    = 0;
    g_last_ty    = 0;
    g_last_raw_x = 0U;
    g_last_raw_y = 0U;
    g_ts_ready   = false;

    chip_id = stmpe811_ts_drv.ReadID(GD_TS_I2C_ADDR);
    if (chip_id == STMPE811_ID) {
        stmpe811_ts_drv.Init(GD_TS_I2C_ADDR);
        stmpe811_ts_drv.Start(GD_TS_I2C_ADDR);
        g_ts_ready = true;
    }
}

void Input_Poll(gd_input_t *out, bool hud_consumed)
{
    bool jump_now;
    bool touch_now = false;

    (void)hud_consumed;
    if (out == NULL) {
        return;
    }

    /* Gameplay jump/fly is driven strictly by onboard Blue User Button (PA0). */
    jump_now = Platform_ReadUserButton();
    out->jump_held    = jump_now;
    out->jump_pressed = (jump_now && !g_prev_jump);
    g_prev_jump = jump_now;

    if (g_ts_ready && (stmpe811_ts_drv.DetectTouch(GD_TS_I2C_ADDR) != 0U)) {
        uint16_t rx = 0U;
        uint16_t ry = 0U;
        stmpe811_ts_drv.GetXY(GD_TS_I2C_ADDR, &rx, &ry);
        g_last_raw_x = rx;
        g_last_raw_y = ry;
        Input_MapRawToLandscape(rx, ry, &g_last_tx, &g_last_ty);
        touch_now = true;
    }

    out->touch_down     = touch_now;
    out->touch_pressed  = (touch_now && !g_prev_touch);
    out->touch_released = (!touch_now && g_prev_touch);
    out->touch_x        = g_last_tx;
    out->touch_y        = g_last_ty;
    g_prev_touch = touch_now;
}

bool Input_HitTest(const gd_input_t *in, int16_t x, int16_t y, int16_t w, int16_t h)
{
    if ((in == NULL) || (!in->touch_down)) {
        return false;
    }
    return ((in->touch_x >= x) && (in->touch_x < (x + w)) &&
            (in->touch_y >= y) && (in->touch_y < (y + h)));
}

void Input_GetDebugInfo(bool *ts_ok, uint16_t *raw_x, uint16_t *raw_y)
{
    if (ts_ok != NULL) {
        *ts_ok = g_ts_ready;
    }
    if (raw_x != NULL) {
        *raw_x = g_last_raw_x;
    }
    if (raw_y != NULL) {
        *raw_y = g_last_raw_y;
    }
}
