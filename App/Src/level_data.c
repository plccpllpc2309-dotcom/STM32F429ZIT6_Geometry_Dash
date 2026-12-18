#include "level_data.h"

#include <stddef.h>

#include "gd_assets_gfx.h"
#include "gd_assets_levels.h"
#include "platform_hal.h"

/* External SDRAM grid: [2 layers][27 rows][1024 cols] = 110,592 bytes at 0xD0050000. */
#define GD_LEVEL_STRIDE_TILES  GD_MAX_LEVEL_TILES_W
#define GD_LEVEL_LAYER_TILES   ((uint32_t)GD_LEVEL_HEIGHT_TILES * (uint32_t)GD_LEVEL_STRIDE_TILES)

static volatile uint16_t *Level_GetSdramGrid(void)
{
    return (volatile uint16_t *)GD_SDRAM_LEVEL_ADDR;
}

static void Level_DecodeRleLayer(uint8_t layer, const uint8_t *rle, uint32_t rle_size,
                                 uint16_t width_tiles, uint8_t height_tiles)
{
    volatile uint16_t *dst_base = Level_GetSdramGrid() + ((uint32_t)layer * GD_LEVEL_LAYER_TILES);
    uint32_t total_expected = (uint32_t)width_tiles * (uint32_t)height_tiles;
    uint32_t decoded        = 0U;
    uint32_t pos            = 0U;

    while (((pos + 4U) <= rle_size) && (decoded < total_expected)) {
        uint16_t mt_id = (uint16_t)rle[pos] | ((uint16_t)rle[pos + 1U] << 8);
        uint16_t run   = (uint16_t)rle[pos + 2U] | ((uint16_t)rle[pos + 3U] << 8);
        pos += 4U;

        while ((run > 0U) && (decoded < total_expected)) {
            uint32_t row = decoded / (uint32_t)width_tiles;
            uint32_t col = decoded % (uint32_t)width_tiles;
            dst_base[row * GD_LEVEL_STRIDE_TILES + col] = mt_id;
            decoded++;
            run--;
        }
    }
}

uint8_t Level_GetCount(void)
{
    return (uint8_t)GD_LEVEL_COUNT;
}

const gd_level_meta_t *Level_GetMeta(uint8_t level_id)
{
    if (level_id >= GD_LEVEL_COUNT) {
        return &g_levels[0];
    }
    return &g_levels[level_id];
}

void Level_Load(uint8_t level_id)
{
    const gd_level_meta_t *meta = Level_GetMeta(level_id);
    volatile uint32_t     *sdram32 = (volatile uint32_t *)GD_SDRAM_LEVEL_ADDR;
    uint32_t               words = (2U * GD_LEVEL_LAYER_TILES * sizeof(uint16_t)) / 4U;

    for (uint32_t i = 0U; i < words; i++) {
        sdram32[i] = 0U;
    }

    Level_DecodeRleLayer(0U, meta->l1_rle, meta->l1_rle_size,
                         meta->width_tiles, meta->height_tiles);
    Level_DecodeRleLayer(1U, meta->l2_rle, meta->l2_rle_size,
                         meta->width_tiles, meta->height_tiles);
}

uint16_t Level_GetTile(uint8_t layer, int32_t tx, int32_t ty)
{
    volatile uint16_t *grid = Level_GetSdramGrid();

    if ((layer >= 2U) || (tx < 0) || (tx >= (int32_t)GD_LEVEL_STRIDE_TILES) ||
        (ty < 0) || (ty >= (int32_t)GD_LEVEL_HEIGHT_TILES)) {
        return 0U;
    }
    return grid[((uint32_t)layer * GD_LEVEL_LAYER_TILES) +
                ((uint32_t)ty * GD_LEVEL_STRIDE_TILES) + (uint32_t)tx];
}

gd_col_type_t Level_GetTileCollision(uint16_t metatile_id)
{
    if (metatile_id >= 256U) {
        return COL_NONE;
    }
    uint8_t idx = g_mt_id_to_gfx_idx[metatile_id];
    if (idx == 0xFFU) {
        return COL_NONE;
    }
    return (gd_col_type_t)g_metatile_gfx[idx].col_type;
}
