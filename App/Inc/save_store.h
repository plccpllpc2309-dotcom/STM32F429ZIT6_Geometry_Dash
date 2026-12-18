#ifndef SAVE_STORE_H
#define SAVE_STORE_H

#include "gd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Internal Flash Bank 2 Sector 23 */
#define GD_SAVE_FLASH_ADDR     0x081E0000UL
#define GD_SAVE_FLASH_SIZE     (128U * 1024U)
#define GD_SAVE_FLASH_SECTOR   23U
#define GD_SAVE_MAGIC          0x47443239UL /* "GD29" */

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;
    uint32_t seq;
    uint8_t  normal_pct[GD_LEVEL_COUNT];
    uint8_t  practice_pct[GD_LEVEL_COUNT];
    uint16_t coins_flags; /* bits 0..2 L0, 3..5 L1, 6..8 L2, bit 9 flip180 */
    uint32_t crc32;
} gd_save_record_t;

_Static_assert(sizeof(gd_save_record_t) == 20, "gd_save_record_t must be 20 bytes");

/**
 * @brief Scan Sector 23 for the latest valid CRC32 record into RAM cache.
 *        If blank/corrupt, initializes defaults cleanly.
 */
void Save_Init(void);

/**
 * @brief Copy current cached save data to *out.
 */
void Save_Get(gd_save_data_t *out);

/**
 * @brief Update cached progress/settings and append a new record to Sector 23
 *        ONLY if values changed. Erases Sector 23 automatically when full.
 */
bool Save_UpdateProgress(uint8_t level_id, uint8_t best_pct, bool is_practice, uint8_t new_coins_mask);
bool Save_SetFlip180(bool flip180);

#ifdef __cplusplus
}
#endif

#endif /* SAVE_STORE_H */
