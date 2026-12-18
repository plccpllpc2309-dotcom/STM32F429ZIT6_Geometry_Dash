#ifndef GD_ASSETS_GFX_H
#define GD_ASSETS_GFX_H

#include "gd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t mt_id;
    uint8_t  col_type;   /* gd_col_type_t */
    uint8_t  px4bpp[128]; /* 16x16 packed 4bpp, 2 px/byte (low nibble = even x) */
} gd_metatile_gfx_t;

#define GD_METATILE_GFX_COUNT  54U

extern const gd_metatile_gfx_t g_metatile_gfx[GD_METATILE_GFX_COUNT];
extern const uint8_t           g_mt_id_to_gfx_idx[256];

extern const uint16_t g_spr_cube_16x16[256];
extern const uint16_t g_spr_ship_16x16[256];
extern const uint16_t g_spr_coin_16x16[256];

#ifdef __cplusplus
}
#endif

#endif /* GD_ASSETS_GFX_H */
