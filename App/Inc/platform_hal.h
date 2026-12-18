#ifndef PLATFORM_HAL_H
#define PLATFORM_HAL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* SDRAM physical base partitions (8 MB total at 0xD0000000) */
#define GD_SDRAM_FB0_ADDR      0xD0000000UL /* 240*320*2 = 153,600 B */
#define GD_SDRAM_FB1_ADDR      0xD0025800UL /* 240*320*2 = 153,600 B */
#define GD_SDRAM_LEVEL_ADDR    0xD0050000UL /* 2*27*1024*2 = 110,592 B */

/**
 * @brief Initialize HAL, 180 MHz SYSCLK, PLLSAI (5.50 MHz -> ~59.89 Hz VSYNC),
 *        FMC SDRAM, LTDC + ILI9341, I2C3 (touch), PA0 button, TIM6 + DAC PA5 + DMA1,
 *        and DWT cycle counter.
 */
void Platform_Init(void);

/**
 * @brief Block in low-power WFI until the next LTDC VSYNC (~16.70 ms period).
 */
void Platform_WaitVSync(void);

/**
 * @brief Called from LTDC line/reload ISR when VSYNC occurs.
 */
void Platform_OnVSyncISR(void);

/**
 * @brief Return active hardware ticks / microseconds via DWT->CYCCNT for profiling.
 */
uint32_t Platform_GetCycles(void);
uint32_t Platform_CyclesToUs(uint32_t cycles);

/**
 * @brief Swap LTDC Layer 0 framebuffer address using Vertical Blanking Reload.
 */
void Platform_SetLTDCBufferAddress(uint32_t fb_addr);

/**
 * @brief Read raw onboard Blue User Button (PA0) active-high state.
 */
bool Platform_ReadUserButton(void);

#ifdef __cplusplus
}
#endif

#endif /* PLATFORM_HAL_H */
