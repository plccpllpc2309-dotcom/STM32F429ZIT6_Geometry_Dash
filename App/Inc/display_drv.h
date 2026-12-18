#ifndef DISPLAY_DRV_H
#define DISPLAY_DRV_H

#include "gd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize internal SRAM 320x240 RGB565 canvas and double SDRAM buffers.
 */
void Display_Init(void);

/**
 * @brief Select landscape orientation:
 *        flip180 == false -> 90 deg CCW (Mini-USB on LEFT, PA0 under right thumb)
 *        flip180 == true  -> 90 deg CW  (Mini-USB on RIGHT)
 */
void Display_SetOrientation(bool flip180);
bool Display_GetOrientation(void);

/**
 * @brief Return direct pointer to 320x240 RGB565 SRAM canvas (stride = 320).
 */
uint16_t *Display_GetCanvas(void);

/* Fast 2D Primitives into 320x240 SRAM Canvas */
void Display_Clear(uint16_t rgb565);
void Display_FillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t rgb565);
void Display_DrawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t rgb565);
void Display_FillRectBlend(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t rgb565, uint8_t alpha_0_to_31);

/**
 * @brief Blit an RGB565 bitmap with optional transparent color key (0xF81F magenta)
 *        and optional horizontal/vertical flip.
 */
void Display_BlitSprite(int16_t x, int16_t y, uint16_t w, int16_t h,
                        const uint16_t *pixels, bool hflip, bool vflip, bool use_colorkey);

/**
 * @brief Blit a 16x16 sprite rotated by angle_deg16 (0..65535 = 0..360 deg).
 */
void Display_BlitSpriteRotated(int16_t cx, int16_t cy, uint16_t w, uint16_t h,
                               const uint16_t *pixels, uint16_t angle_deg16, bool vflip);

/**
 * @brief Draw crisp bitmap ASCII text (8x8 scaled by integer scale >= 1).
 */
void Display_DrawText(int16_t x, int16_t y, const char *str, uint16_t rgb565, uint8_t scale);

/**
 * @brief Rotate 320x240 SRAM canvas into inactive 240x320 SDRAM framebuffer
 *        using packed 32-bit writes, then arm LTDC VBR buffer swap.
 */
void Display_Present(void);

#ifdef __cplusplus
}
#endif

#endif /* DISPLAY_DRV_H */
