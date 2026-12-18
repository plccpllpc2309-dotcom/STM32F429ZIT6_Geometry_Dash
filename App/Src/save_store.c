#include "save_store.h"

#include <stddef.h>
#include <string.h>

/**
 * Milestone 1 RAM-backed save cache (Bank 2 Sector 23 Flash persistence
 * will be enabled in Milestone 2 while preserving this exact API).
 */
static gd_save_data_t g_save_cache;
static bool           g_save_ready = false;

void Save_Init(void)
{
    (void)memset(&g_save_cache, 0, sizeof(g_save_cache));
    g_save_cache.flip180 = false;
    g_save_ready         = true;
}

void Save_Get(gd_save_data_t *out)
{
    if (out == NULL) {
        return;
    }
    if (!g_save_ready) {
        Save_Init();
    }
    *out = g_save_cache;
}

bool Save_UpdateProgress(uint8_t level_id, uint8_t best_pct, bool is_practice, uint8_t new_coins_mask)
{
    bool changed = false;

    if (!g_save_ready) {
        Save_Init();
    }
    if (level_id >= GD_LEVEL_COUNT) {
        return false;
    }
    if (best_pct > 100U) {
        best_pct = 100U;
    }

    if (is_practice) {
        if (best_pct > g_save_cache.practice_pct[level_id]) {
            g_save_cache.practice_pct[level_id] = best_pct;
            changed = true;
        }
    } else {
        if (best_pct > g_save_cache.normal_pct[level_id]) {
            g_save_cache.normal_pct[level_id] = best_pct;
            changed = true;
        }
    }

    uint8_t masked = (uint8_t)(new_coins_mask & 0x07U);
    if ((g_save_cache.coins_mask[level_id] | masked) != g_save_cache.coins_mask[level_id]) {
        g_save_cache.coins_mask[level_id] |= masked;
        changed = true;
    }

    return changed;
}

bool Save_SetFlip180(bool flip180)
{
    if (!g_save_ready) {
        Save_Init();
    }
    if (g_save_cache.flip180 == flip180) {
        return false;
    }
    g_save_cache.flip180 = flip180;
    return true;
}
