#include "audio_engine.h"

/**
 * Hardware-Agnostic Audio Engine Skeleton
 *
 * The game loop and physics call the public API (Audio_PlayTrack, Audio_PlaySfx,
 * Audio_SetPaused, Audio_StopTrack, Audio_ServiceMixer). Once the external audio
 * device model is chosen (e.g. PAM8403/LM386 on DAC_OUT2 PA5, I2S DAC, PWM
 * buzzer, or serial MP3 module), replace the backend hooks below without touching
 * gameplay or UI code.
 */

#define GD_AUDIO_BACKEND_NONE  0U
#define GD_AUDIO_BACKEND       GD_AUDIO_BACKEND_NONE

typedef struct {
    bool          initialized;
    gd_track_id_t active_track;
    bool          track_playing;
    bool          track_loop;
    bool          paused;
    gd_sfx_id_t   last_sfx;
    uint32_t      sfx_trigger_count;
    uint32_t      underrun_count;
} gd_audio_state_t;

static gd_audio_state_t g_audio_state = {0};

void Audio_Init(void)
{
    g_audio_state.initialized       = true;
    g_audio_state.active_track      = TRACK_MENU;
    g_audio_state.track_playing     = false;
    g_audio_state.track_loop        = true;
    g_audio_state.paused            = false;
    g_audio_state.last_sfx          = SFX_LEVEL_ENTER;
    g_audio_state.sfx_trigger_count = 0U;
    g_audio_state.underrun_count    = 0U;
}

void Audio_PlayTrack(gd_track_id_t track, bool loop)
{
    if ((uint32_t)track >= (uint32_t)TRACK_COUNT) {
        return;
    }
    g_audio_state.active_track  = track;
    g_audio_state.track_loop    = loop;
    g_audio_state.track_playing = true;
    g_audio_state.paused        = false;
}

void Audio_StopTrack(void)
{
    g_audio_state.track_playing = false;
    g_audio_state.paused        = false;
}

void Audio_SetPaused(bool paused)
{
    g_audio_state.paused = paused;
}

void Audio_PlaySfx(gd_sfx_id_t sfx)
{
    if ((uint32_t)sfx >= (uint32_t)SFX_COUNT) {
        return;
    }
    g_audio_state.last_sfx = sfx;
    g_audio_state.sfx_trigger_count++;
}

void Audio_ServiceMixer(void)
{
    /* No-op while GD_AUDIO_BACKEND == GD_AUDIO_BACKEND_NONE. */
}

void Audio_OnDmaHalfCompleteISR(void)
{
    /* Hook for circular DMA half-transfer interrupt when DAC/I2S backend is enabled. */
}

void Audio_OnDmaFullCompleteISR(void)
{
    /* Hook for circular DMA full-transfer interrupt when DAC/I2S backend is enabled. */
}

uint32_t Audio_GetUnderrunCount(void)
{
    return g_audio_state.underrun_count;
}
