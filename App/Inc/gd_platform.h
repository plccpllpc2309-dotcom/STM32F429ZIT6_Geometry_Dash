#ifndef GD_PLATFORM_H
#define GD_PLATFORM_H

#include "gd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ==========================================================================
 * SDRAM Physical Base Partitions (8 MB total at 0xD0000000)
 * ========================================================================== */
#define GD_SDRAM_FB0_ADDR      0xD0000000UL /* 240*320*2 = 153,600 B */
#define GD_SDRAM_FB1_ADDR      0xD0025800UL /* 240*320*2 = 153,600 B */
#define GD_SDRAM_LEVEL_ADDR    0xD0050000UL /* 2*27*1024*2 = 110,592 B */

/* Internal Flash Bank 2 Sector 23 (Save Store) */
#define GD_SAVE_FLASH_ADDR     0x081E0000UL
#define GD_SAVE_FLASH_SIZE     (128U * 1024U)
#define GD_SAVE_FLASH_SECTOR   23U
#define GD_SAVE_MAGIC          0x47443239UL /* "GD29" */

/* Audio Engine Constants (16 kHz TIM6 -> DAC_OUT2 PA5 + DMA1_Stream6) */
#define GD_AUDIO_SAMPLE_RATE   16000U
#define GD_AUDIO_HALF_SAMPLES  512U
#define GD_AUDIO_BUF_SAMPLES   (GD_AUDIO_HALF_SAMPLES * 2U)

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;
    uint32_t seq;
    uint8_t  normal_pct[GD_LEVEL_COUNT];
    uint8_t  practice_pct[GD_LEVEL_COUNT];
    uint16_t coins_flags; /* bits 0..2 coins, bit 3 flip180 */
    uint32_t crc32;
} gd_save_record_t;

_Static_assert(sizeof(gd_save_record_t) == 16, "gd_save_record_t must be 16 bytes");

/* ==========================================================================
 * Platform HAL (LTDC, ILI9341, STMPE811 I2C3, DWT, PA0)
 * ========================================================================== */
void     Platform_Init(void);
void     Platform_WaitVSync(void);
void     Platform_OnVSyncISR(void);
uint32_t Platform_GetCycles(void);
uint32_t Platform_CyclesToUs(uint32_t cycles);
void     Platform_SetLTDCBufferAddress(uint32_t fb_addr);
bool     Platform_ReadUserButton(void);

/* ==========================================================================
 * Display Driver (320x240 SRAM Canvas + Double-Buffered SDRAM Swap)
 * ========================================================================== */
void      Display_Init(void);
void      Display_SetOrientation(bool flip180);
bool      Display_GetOrientation(void);
uint16_t *Display_GetCanvas(void);
void      Display_Clear(uint16_t rgb565);
void      Display_FillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t rgb565);
void      Display_DrawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t rgb565);
void      Display_FillRectBlend(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t rgb565, uint8_t alpha_0_to_31);
void      Display_BlitSprite(int16_t x, int16_t y, uint16_t w, int16_t h,
                             const uint16_t *pixels, bool hflip, bool vflip, bool use_colorkey);
void      Display_BlitSpriteRotated(int16_t cx, int16_t cy, uint16_t w, uint16_t h,
                                    const uint16_t *pixels, uint16_t angle_deg16, bool vflip);
void      Display_DrawText(int16_t x, int16_t y, const char *str, uint16_t rgb565, uint8_t scale);
void      Display_Present(void);

/* ==========================================================================
 * Input Driver (PA0 Button + STMPE811 Resistive Touch)
 * ========================================================================== */
void Input_Init(void);
void Input_Poll(gd_input_t *out, bool hud_consumed);
bool Input_HitTest(const gd_input_t *in, int16_t x, int16_t y, int16_t w, int16_t h);

/* ==========================================================================
 * Save Store (Progress, Coins, Orientation)
 * ========================================================================== */
void Save_Init(void);
void Save_Get(gd_save_data_t *out);
bool Save_UpdateProgress(uint8_t level_id, uint8_t best_pct, bool is_practice, uint8_t new_coins_mask);
bool Save_SetFlip180(bool flip180);

/* ==========================================================================
 * Audio Engine Skeleton (Hardware-Agnostic)
 * ========================================================================== */
void     Audio_Init(void);
void     Audio_PlayTrack(gd_track_id_t track, bool loop);
void     Audio_StopTrack(void);
void     Audio_SetPaused(bool paused);
void     Audio_PlaySfx(gd_sfx_id_t sfx);
void     Audio_ServiceMixer(void);
void     Audio_OnDmaHalfCompleteISR(void);
void     Audio_OnDmaFullCompleteISR(void);
uint32_t Audio_GetUnderrunCount(void);

#ifdef __cplusplus
}
#endif

#endif /* GD_PLATFORM_H */
