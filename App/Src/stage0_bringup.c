#include "stage0_bringup.h"

#ifdef GD_STAGE0_BRINGUP

#include <stdio.h>

#include "dac.h"
#include "display_drv.h"
#include "gd_types.h"
#include "input_drv.h"
#include "main.h"
#include "platform_hal.h"
#include "tim.h"

#define S0_AUDIO_HALF_SAMPLES  512U
#define S0_AUDIO_BUF_SAMPLES   (S0_AUDIO_HALF_SAMPLES * 2U)
#define S0_SDRAM_TEST_BYTES    (64U * 1024U)

/* Button geometry in 320x240 landscape coordinates */
#define BTN_TONE_X  12
#define BTN_TONE_Y  194
#define BTN_TONE_W  140
#define BTN_TONE_H  34

#define BTN_FLIP_X  168
#define BTN_FLIP_Y  194
#define BTN_FLIP_W  140
#define BTN_FLIP_H  34

/* Circular DAC2 DMA buffer MUST reside in Main SRAM (0x20000000). */
static uint16_t          g_s0_audio_buf[S0_AUDIO_BUF_SAMPLES] __attribute__((aligned(4)));
static volatile uint8_t  g_audio_half_ready = 0U; /* bit0 = half0, bit1 = half1 */
static volatile uint32_t g_dma_irq_count    = 0U;
static volatile bool     g_tone_enabled     = true;
static volatile bool     g_tone_high        = false;
static uint32_t          g_dds_phase        = 0U;

/* 256-entry 12-bit sine wave centered at 2048 (+/- 900 counts for clean speaker headroom). */
static uint16_t s_sine_lut[256];

static void Stage0_InitSineLut(void)
{
    /* Symmetric parabolic quarter-wave approximation centered at 2048 (+/- 900). */
    for (uint32_t i = 0U; i < 64U; i++) {
        uint32_t x = i;
        uint32_t num = x * (128U - x);
        uint32_t s = (num * 900U) / 4096U;
        s_sine_lut[i]        = (uint16_t)(2048U + s);
        s_sine_lut[127U - i] = (uint16_t)(2048U + s);
        s_sine_lut[128U + i] = (uint16_t)(2048U - s);
        s_sine_lut[255U - i] = (uint16_t)(2048U - s);
    }
}

static void Stage0_FillAudioHalf(uint32_t offset)
{
    /* 16,000 Hz DDS phase increment in Q24.8 across 256-entry LUT:
     * step = (freq * 256 * 256) / 16000  => 440 Hz = 1802, 880 Hz = 3604. */
    uint32_t phase_step = g_tone_high ? 3604U : 1802U;
    bool     active     = (g_tone_enabled || g_tone_high);

    for (uint32_t i = 0U; i < S0_AUDIO_HALF_SAMPLES; i++) {
        if (active) {
            uint8_t idx = (uint8_t)((g_dds_phase >> 8) & 0xFFU);
            g_s0_audio_buf[offset + i] = s_sine_lut[idx];
            g_dds_phase += phase_step;
        } else {
            g_s0_audio_buf[offset + i] = 2048U;
        }
    }
}

void HAL_DACEx_ConvHalfCpltCallbackCh2(DAC_HandleTypeDef *hdac_ptr)
{
    (void)hdac_ptr;
    g_dma_irq_count++;
    g_audio_half_ready |= 0x01U;
}

void HAL_DACEx_ConvCpltCallbackCh2(DAC_HandleTypeDef *hdac_ptr)
{
    (void)hdac_ptr;
    g_dma_irq_count++;
    g_audio_half_ready |= 0x02U;
}

static bool Stage0_TestSdramRegion(uint32_t base_addr, uint32_t bytes)
{
    volatile uint32_t *ptr   = (volatile uint32_t *)base_addr;
    uint32_t           words = bytes / 4U;

    for (uint32_t i = 0U; i < words; i++) {
        ptr[i] = 0xA55A0000UL ^ (i * 0x01010101UL);
    }
    __DSB();

    for (uint32_t i = 0U; i < words; i++) {
        uint32_t expected = 0xA55A0000UL ^ (i * 0x01010101UL);
        if (ptr[i] != expected) {
            return false;
        }
    }
    return true;
}

static void Stage0_ServiceAudio(void)
{
    uint8_t flags = g_audio_half_ready;
    if ((flags & 0x01U) != 0U) {
        g_audio_half_ready &= (uint8_t)~0x01U;
        Stage0_FillAudioHalf(0U);
    }
    if ((flags & 0x02U) != 0U) {
        g_audio_half_ready &= (uint8_t)~0x02U;
        Stage0_FillAudioHalf(S0_AUDIO_HALF_SAMPLES);
    }
}

static void Stage0_DrawButton(int16_t x, int16_t y, int16_t w, int16_t h,
                              uint16_t fill, uint16_t border, const char *label)
{
    Display_FillRect(x, y, w, h, fill);
    Display_DrawRect(x, y, w, h, border);
    Display_DrawText((int16_t)(x + 8), (int16_t)(y + 13), label, 0xFFFFU, 1U);
}

void Stage0_Run(void)
{
    static const uint16_t smpte_colors[8] = {
        0xFFFFU, /* White   */
        0xFFE0U, /* Yellow  */
        0x07FFU, /* Cyan    */
        0x07E0U, /* Green   */
        0xF81FU, /* Magenta */
        0xF800U, /* Red     */
        0x001FU, /* Blue    */
        0x2104U  /* DarkGrey*/
    };

    bool     sdram_ok;
    bool     dma_ok = false;
    gd_input_t input = {0};
    uint32_t frame_num   = 0U;
    uint32_t last_us     = 0U;
    uint32_t vsync_hz_x10 = 600U;
    uint32_t fps_window_start_ms;
    uint32_t fps_frames  = 0U;
    char     line_buf[48];

    /* 1. Test external 8 MB SDRAM before Display_Init clears FB0/FB1. */
    sdram_ok = Stage0_TestSdramRegion(GD_SDRAM_FB0_ADDR,   S0_SDRAM_TEST_BYTES) &&
               Stage0_TestSdramRegion(GD_SDRAM_FB1_ADDR,   S0_SDRAM_TEST_BYTES) &&
               Stage0_TestSdramRegion(GD_SDRAM_LEVEL_ADDR, S0_SDRAM_TEST_BYTES);

    /* 2. Initialize framebuffer & touch driver. */
    Display_Init();
    Input_Init();

    /* 3. Start TIM6 -> DAC_OUT2 (PA5) -> DMA1_Stream6 circular audio. */
    Stage0_InitSineLut();
    Stage0_FillAudioHalf(0U);
    Stage0_FillAudioHalf(S0_AUDIO_HALF_SAMPLES);
    if (HAL_DAC_Start_DMA(&hdac, DAC_CHANNEL_2, (uint32_t *)g_s0_audio_buf,
                          S0_AUDIO_BUF_SAMPLES, DAC_ALIGN_12B_R) == HAL_OK) {
        if (HAL_TIM_Base_Start(&htim6) == HAL_OK) {
            dma_ok = true;
        }
    }

    fps_window_start_ms = HAL_GetTick();

    while (1) {
        uint32_t c_start;
        uint32_t now_ms;
        bool     ts_ok = false;
        uint16_t raw_x = 0U;
        uint16_t raw_y = 0U;

        Platform_WaitVSync();
        c_start = Platform_GetCycles();

        /* Service circular audio DMA half-buffers. */
        Stage0_ServiceAudio();

        /* Poll inputs (PA0 + STMPE811 touch). */
        Input_Poll(&input, false);
        Input_GetDebugInfo(&ts_ok, &raw_x, &raw_y);

        g_tone_high = input.jump_held;

        if (input.touch_pressed) {
            if (Input_HitTest(&input, BTN_TONE_X, BTN_TONE_Y, BTN_TONE_W, BTN_TONE_H)) {
                g_tone_enabled = !g_tone_enabled;
            } else if (Input_HitTest(&input, BTN_FLIP_X, BTN_FLIP_Y, BTN_FLIP_W, BTN_FLIP_H)) {
                Display_SetOrientation(!Display_GetOrientation());
            }
        }

        /* Board LEDs: Green (PG13) mirrors PA0, Red (PG14) blinks 1 Hz (or solid on SDRAM fail). */
        HAL_GPIO_WritePin(LD3_GPIO_Port, LD3_Pin,
                          input.jump_held ? GPIO_PIN_SET : GPIO_PIN_RESET);
        if (!sdram_ok) {
            HAL_GPIO_WritePin(LD4_GPIO_Port, LD4_Pin, GPIO_PIN_SET);
        } else {
            HAL_GPIO_WritePin(LD4_GPIO_Port, LD4_Pin,
                              ((frame_num / 30U) & 1U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
        }

        /* Clear background & draw SMPTE color bars + 1 px white border. */
        Display_Clear(0x0863U);
        for (int16_t b = 0; b < 8; b++) {
            Display_FillRect((int16_t)(b * 40), 2, 40, 24, smpte_colors[b]);
        }
        Display_DrawRect(0, 0, GD_SCREEN_W, GD_SCREEN_H, 0xFFFFU);

        Display_DrawText(10, 32, "GD-F429 STAGE 0 BRING-UP", 0xFFE0U, 1U);

        (void)snprintf(line_buf, sizeof(line_buf), "SDRAM: %s", sdram_ok ? "OK (8MB)" : "FAIL");
        Display_DrawText(10, 50, line_buf, sdram_ok ? 0x07E0U : 0xF800U, 1U);

        (void)snprintf(line_buf, sizeof(line_buf), "VSYNC: %lu.%lu HZ  DRAW: %lu US",
                       (unsigned long)(vsync_hz_x10 / 10U),
                       (unsigned long)(vsync_hz_x10 % 10U),
                       (unsigned long)last_us);
        Display_DrawText(10, 66, line_buf, 0xFFFFU, 1U);

        (void)snprintf(line_buf, sizeof(line_buf), "AUDIO PA5: %s  IRQ:%lu",
                       (dma_ok && (g_dma_irq_count > 0U)) ? "DMA OK" : "WAIT",
                       (unsigned long)g_dma_irq_count);
        Display_DrawText(10, 82, line_buf, 0x07FFU, 1U);

        (void)snprintf(line_buf, sizeof(line_buf), "TONE : %s",
                       input.jump_held ? "880 HZ (PA0)" : (g_tone_enabled ? "440 HZ" : "MUTED"));
        Display_DrawText(10, 98, line_buf, 0xFFFFU, 1U);

        (void)snprintf(line_buf, sizeof(line_buf), "PA0  : %s",
                       input.jump_held ? "PRESSED" : "RELEASED");
        Display_DrawText(10, 114, line_buf, input.jump_held ? 0x07E0U : 0xC618U, 1U);

        (void)snprintf(line_buf, sizeof(line_buf), "TOUCH: %s  X:%3d Y:%3d",
                       ts_ok ? (input.touch_down ? "DOWN" : "UP  ") : "FAIL",
                       (int)input.touch_x, (int)input.touch_y);
        Display_DrawText(10, 130, line_buf, ts_ok ? 0xFFFFU : 0xF800U, 1U);

        (void)snprintf(line_buf, sizeof(line_buf), "RAW  : %4u, %4u  ORIENT: %s",
                       (unsigned)raw_x, (unsigned)raw_y,
                       Display_GetOrientation() ? "90CW " : "90CCW");
        Display_DrawText(10, 146, line_buf, 0xBDF7U, 1U);

        Display_DrawText(10, 168, "TAP TONE/FLIP OR HOLD BLUE PA0", 0xAD55U, 1U);

        /* Draw bottom interactive buttons. */
        Stage0_DrawButton(BTN_TONE_X, BTN_TONE_Y, BTN_TONE_W, BTN_TONE_H,
                          g_tone_enabled ? 0x0360U : 0x4208U, 0xFFFFU,
                          g_tone_enabled ? "TONE: ON" : "TONE: OFF");
        Stage0_DrawButton(BTN_FLIP_X, BTN_FLIP_Y, BTN_FLIP_W, BTN_FLIP_H,
                          0x0214U, 0xFFFFU, "FLIP 180 DEG");

        /* Draw yellow crosshair at touch coordinate while touched. */
        if (input.touch_down) {
            Display_FillRect((int16_t)(input.touch_x - 8), input.touch_y, 17, 1, 0xFFE0U);
            Display_FillRect(input.touch_x, (int16_t)(input.touch_y - 8), 1, 17, 0xFFE0U);
        }

        Display_Present();
        last_us = Platform_CyclesToUs(Platform_GetCycles() - c_start);

        frame_num++;
        fps_frames++;
        now_ms = HAL_GetTick();
        if ((now_ms - fps_window_start_ms) >= 500U) {
            uint32_t dt = now_ms - fps_window_start_ms;
            if (dt > 0U) {
                vsync_hz_x10 = (fps_frames * 10000U) / dt;
            }
            fps_window_start_ms = now_ms;
            fps_frames = 0U;
        }
    }
}

#endif /* GD_STAGE0_BRINGUP */
