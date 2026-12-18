#ifndef LEVEL_DATA_H
#define LEVEL_DATA_H

#include "gd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t      x_px;
    uint16_t      y_px;
    uint8_t       type;      /* gd_obj_type_t */
    uint8_t       flags;     /* bit0:hflip, bit1:vflip, bit2:touch_trig, bits3..5:channel */
    uint16_t      param_a;   /* graphic id OR target RGB565 */
    uint16_t      param_b;   /* duration frames OR coin index 0..2 */
} gd_obj_inst_t;

typedef struct {
    uint8_t              id;
    const char          *name;
    const char          *difficulty_label;
    uint8_t              stars;
    uint16_t             width_tiles;
    uint8_t              height_tiles;
    uint16_t             init_bg_rgb565;
    uint16_t             init_gnd_rgb565;
    uint16_t             init_obj_rgb565;
    gd_track_id_t        song_id;
    const uint8_t       *l1_rle;
    uint32_t             l1_rle_size;
    const uint8_t       *l2_rle;
    uint32_t             l2_rle_size;
    const gd_obj_inst_t *objects;
    uint16_t             object_count;
} gd_level_meta_t;

/**
 * @brief Return total number of built-in levels (3).
 */
uint8_t Level_GetCount(void);

/**
 * @brief Return pointer to static ROM metadata for level_id (0..2).
 */
const gd_level_meta_t *Level_GetMeta(uint8_t level_id);

/**
 * @brief Decompress level l1 and l2 RLE streams into SDRAM (GD_SDRAM_LEVEL_ADDR)
 *        and prepare object list for level_id.
 */
void Level_Load(uint8_t level_id);

/**
 * @brief O(1) lookup of unpacked metatile ID at tile coordinate (tx, ty) in SDRAM.
 *        Returns 0 (AIR) if out of bounds.
 */
uint16_t Level_GetTile(uint8_t layer, int32_t tx, int32_t ty);

/**
 * @brief Map a metatile ID to its physical collision type.
 */
gd_col_type_t Level_GetTileCollision(uint16_t metatile_id);

#ifdef __cplusplus
}
#endif

#endif /* LEVEL_DATA_H */
