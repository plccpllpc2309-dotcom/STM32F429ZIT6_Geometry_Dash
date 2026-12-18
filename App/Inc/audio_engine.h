#ifndef AUDIO_ENGINE_H
#define AUDIO_ENGINE_H

#include "gd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 16,000 Hz sample rate via TIM6 -> DAC_OUT2 (PA5) + DMA1_Stream6 circular */
#define GD_AUDIO_SAMPLE_RATE   16000U
#define GD_AUDIO_HALF_SAMPLES  512U   /* 32 ms per half-buffer */
#define GD_AUDIO_BUF_SAMPLES   (GD_AUDIO_HALF_SAMPLES * 2U)

/**
 * CRITICAL MEMORY INVARIANT (STM32F429):
 * The circular DMA ping-pong buffer (g_audio_dma_buf[GD_AUDIO_BUF_SAMPLES])
 * MUST reside in Main Internal SRAM (0x20000000), NEVER in CCM RAM (0x10000000),
 * because DMA1/DMA2 cannot access CCM RAM.
 */

/**
 * @brief Initialize XM mixer state, silence DMA buffer, and start TIM6 + DAC + DMA1.
 */
void Audio_Init(void);

/**
 * @brief Start playing an embedded .xm tracker module from pattern 0.
 */
void Audio_PlayTrack(gd_track_id_t track, bool loop);

/**
 * @brief Stop active .xm music (outputs silence midpoint 2048 for music channel).
 */
void Audio_StopTrack(void);

/**
 * @brief Pause or resume active .xm music without resetting pattern/row position.
 */
void Audio_SetPaused(bool paused);

/**
 * @brief Trigger an embedded 16 kHz PCM sound effect overlaid on music.
 */
void Audio_PlaySfx(gd_sfx_id_t sfx);

/**
 * @brief Service pending half-buffer mixing flags from the main loop (or low-prio task).
 */
void Audio_ServiceMixer(void);

/**
 * @brief DMA half-transfer and transfer-complete ISR hooks (called from DMA1_Stream6_IRQHandler).
 */
void Audio_OnDmaHalfCompleteISR(void);
void Audio_OnDmaFullCompleteISR(void);

/**
 * @brief Diagnostics: return count of missed half-buffer deadlines (target: 0).
 */
uint32_t Audio_GetUnderrunCount(void);

#ifdef __cplusplus
}
#endif

#endif /* AUDIO_ENGINE_H */
