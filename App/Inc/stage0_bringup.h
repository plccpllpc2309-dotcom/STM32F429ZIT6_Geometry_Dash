#ifndef STAGE0_BRINGUP_H
#define STAGE0_BRINGUP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Stage 0 Hardware Bring-up Entry Point:
 *        Tests external SDRAM, starts 16 kHz TIM6+DAC_OUT2+DMA1 circular sine
 *        tone on PA5, polls PA0 button and STMPE811 touchscreen, and renders live
 *        SMPTE color bars, telemetry, and orientation/tone controls at ~60 Hz.
 */
void Stage0_Run(void);

/**
 * @brief Diagnostic helper implemented in input_drv.c to expose raw STMPE811
 *        initialization status and last raw 12-bit touch readings.
 */
void Input_GetDebugInfo(bool *ts_ok, uint16_t *raw_x, uint16_t *raw_y);

#ifdef __cplusplus
}
#endif

#endif /* STAGE0_BRINGUP_H */
