#include "gd_game.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "gd_assets_gfx.h"
#include "gd_assets_levels.h"
#include "gd_platform.h"
#include "main.h"


/* ==========================================================================
 * Section 1: Level Data & SDRAM RLE Unpacker
 * ========================================================================== */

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


/* ==========================================================================
 * Section 2: Physics Engine & World Renderer
 * ========================================================================== */

/* ==========================================================================
 * Authentic Physics Constants (Q16.16 px/frame @ 60 Hz, 1.0x Normal Speed)
 * ========================================================================== */
#define GD_SUBSTEPS            4
#define GD_GROUND_Y_PX         (GD_LEVEL_HEIGHT_TILES * GD_TILE_PX) /* 432 px */
#define GD_CAM_SCREEN_GROUND   196  /* World y=432 sits at screen y=196 (ground height 44px) */
#define GD_CAM_Y_MAX_PX        (GD_GROUND_Y_PX - GD_CAM_SCREEN_GROUND) /* 236 */
#define GD_PLAYER_SCREEN_X     96
#define GD_DEATH_FRAMES        36U
#define GD_MAX_PARTICLES       16U
#define GD_MAX_OBJ_TRACKED     512U

/* 1.0x normal speed velocities and gravities */
#define GD_VX_1X               ((q16_t)182340) /* 2.782 px/frame (~10.386 blocks/sec) */
#define GD_CUBE_GRAV           ((q16_t)27425)  /* 0x6B21 */
#define GD_CUBE_JUMP_VY        ((q16_t)353015)
#define GD_CUBE_MAX_VY         ((q16_t)481280) /* 0x75800 */
#define GD_CUBE_ORB_VY         ((q16_t)349091)
#define GD_CUBE_PAD_VY         ((q16_t)503053)
#define GD_CUBE_ROT_STEP       ((uint16_t)1280) /* 0x500 (~7 deg/frame while airborne) */

#define GD_SHIP_G_BASE         ((q16_t)10752)  /* 0x2A00 */
#define GD_SHIP_G_FALL         ((q16_t)8602)
#define GD_SHIP_G_AFTER_HOLD   ((q16_t)12902)
#define GD_SHIP_G_HOLD_FALL    ((q16_t)13440)
#define GD_SHIP_MAX_VY         ((q16_t)223696)
#define GD_SHIP_MAX_VY_HOLD    ((q16_t)279620)
#define GD_SHIP_ORB_VY         ((q16_t)280159)
#define GD_SHIP_PAD_VY         ((q16_t)251661)

typedef struct {
    q16_t    x;
    q16_t    y;
    q16_t    vx;
    q16_t    vy;
    uint16_t color;
    uint8_t  life;
} gd_particle_t;

typedef struct {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
} gd_rect_t;

static gd_world_state_t g_world;
static uint8_t          g_obj_used[GD_MAX_OBJ_TRACKED / 8U];
static uint16_t         g_next_obj_idx = 0U;
static gd_particle_t    g_particles[GD_MAX_PARTICLES];
static uint32_t         g_frame_tick = 0U;
static uint16_t         g_dyn_pal[16];

/* Checkpoint stack sits in fast 64 KB CCM RAM (CPU-only, never DMA'd). */
static gd_checkpoint_t  g_checkpoints[GD_MAX_CHECKPOINTS] __attribute__((section(".ccmram")));

static bool Physics_RectOverlap(const gd_rect_t *a, const gd_rect_t *b)
{
    return (a->x < (b->x + b->w)) && ((a->x + a->w) > b->x) &&
           (a->y < (b->y + b->h)) && ((a->y + a->h) > b->y);
}

static bool Physics_ObjIsUsed(uint16_t idx)
{
    if (idx >= GD_MAX_OBJ_TRACKED) {
        return true;
    }
    return (g_obj_used[idx >> 3] & (uint8_t)(1U << (idx & 7U))) != 0U;
}

static void Physics_ObjMarkUsed(uint16_t idx)
{
    if (idx < GD_MAX_OBJ_TRACKED) {
        g_obj_used[idx >> 3] |= (uint8_t)(1U << (idx & 7U));
    }
}

static uint16_t Physics_BlendRgb565(uint16_t c0, uint16_t c1, uint32_t t, uint32_t tmax)
{
    if ((tmax == 0U) || (t >= tmax)) {
        return c1;
    }
    if (t == 0U) {
        return c0;
    }
    uint32_t r0 = (c0 >> 11) & 0x1FU;
    uint32_t g0 = (c0 >> 5)  & 0x3FU;
    uint32_t b0 =  c0        & 0x1FU;
    uint32_t r1 = (c1 >> 11) & 0x1FU;
    uint32_t g1 = (c1 >> 5)  & 0x3FU;
    uint32_t b1 =  c1        & 0x1FU;

    uint32_t r = r0 + (((int32_t)r1 - (int32_t)r0) * (int32_t)t) / (int32_t)tmax;
    uint32_t g = g0 + (((int32_t)g1 - (int32_t)g0) * (int32_t)t) / (int32_t)tmax;
    uint32_t b = b0 + (((int32_t)b1 - (int32_t)b0) * (int32_t)t) / (int32_t)tmax;

    return (uint16_t)(((r & 0x1FU) << 11) | ((g & 0x3FU) << 5) | (b & 0x1FU));
}

static void Physics_ResetColorsFromMeta(const gd_level_meta_t *meta)
{
    g_world.colors[COL_CH_BG].current     = meta->init_bg_rgb565;
    g_world.colors[COL_CH_BG].start       = meta->init_bg_rgb565;
    g_world.colors[COL_CH_BG].target      = meta->init_bg_rgb565;
    g_world.colors[COL_CH_BG].active      = false;
    g_world.colors[COL_CH_BG].total_frames   = 0U;
    g_world.colors[COL_CH_BG].elapsed_frames = 0U;

    g_world.colors[COL_CH_GROUND].current     = meta->init_gnd_rgb565;
    g_world.colors[COL_CH_GROUND].start       = meta->init_gnd_rgb565;
    g_world.colors[COL_CH_GROUND].target      = meta->init_gnd_rgb565;
    g_world.colors[COL_CH_GROUND].active      = false;
    g_world.colors[COL_CH_GROUND].total_frames   = 0U;
    g_world.colors[COL_CH_GROUND].elapsed_frames = 0U;

    g_world.colors[COL_CH_OBJ].current     = meta->init_obj_rgb565;
    g_world.colors[COL_CH_OBJ].start       = meta->init_obj_rgb565;
    g_world.colors[COL_CH_OBJ].target      = meta->init_obj_rgb565;
    g_world.colors[COL_CH_OBJ].active      = false;
    g_world.colors[COL_CH_OBJ].total_frames   = 0U;
    g_world.colors[COL_CH_OBJ].elapsed_frames = 0U;
}

static void Physics_SpawnBurst(q16_t cx, q16_t cy, uint16_t color)
{
    for (uint32_t i = 0U; i < GD_MAX_PARTICLES; i++) {
        int32_t angle_step = (int32_t)i;
        int32_t vx = ((angle_step & 3) - 2) * Q16_FROM_INT(2) + Q16_FROM_INT((angle_step & 1) ? 1 : -1);
        int32_t vy = (((angle_step >> 2) & 3) - 2) * Q16_FROM_INT(2) - Q16_FROM_INT(1);
        g_particles[i].x     = cx;
        g_particles[i].y     = cy;
        g_particles[i].vx    = vx;
        g_particles[i].vy    = vy;
        g_particles[i].color = color;
        g_particles[i].life  = 24U + (uint8_t)(i & 7U);
    }
}

static void Physics_KillPlayer(void)
{
    if (g_world.player.dead || g_world.player.complete) {
        return;
    }
    g_world.player.dead        = true;
    g_world.player.death_timer = GD_DEATH_FRAMES;
    Physics_SpawnBurst(g_world.player.x + Q16_FROM_INT(8),
                       g_world.player.y + Q16_FROM_INT(8), 0x07E0U);
    Audio_PlaySfx(SFX_EXPLOSION);
}

static uint16_t Physics_Snap90Deg(uint16_t deg16)
{
    return (uint16_t)(((uint32_t)deg16 + 0x2000U) & 0xC000U);
}

void Physics_InitRun(uint8_t level_id, bool practice_mode, bool full_reset)
{
    const gd_level_meta_t *meta = Level_GetMeta(level_id);

    if (full_reset) {
        Level_Load(level_id);
        Physics_ClearCheckpoints();
        g_world.attempt_count = 1U;
        g_world.level_id      = level_id;
        g_world.practice_mode = practice_mode;
    } else {
        g_world.attempt_count++;
    }

    (void)memset(&g_particles, 0, sizeof(g_particles));
    (void)memset(g_obj_used, 0, sizeof(g_obj_used));

    if (!full_reset && practice_mode && (g_world.checkpoint_count > 0U)) {
        const gd_checkpoint_t *cp = &g_checkpoints[g_world.checkpoint_count - 1U];
        g_world.player         = cp->player;
        g_world.cam_x          = cp->cam_x;
        g_world.cam_y          = cp->cam_y;
        for (uint32_t c = 0U; c < COL_CH_COUNT; c++) {
            g_world.colors[c] = cp->colors[c];
        }
        g_next_obj_idx         = cp->next_obj_idx;
        g_world.run_coins_mask = cp->run_coins_mask;
        Audio_PlayTrack(TRACK_PRACTICE, true);
        return;
    }

    (void)memset(&g_world.player, 0, sizeof(g_world.player));
    g_world.player.x         = Q16_FROM_INT(0);
    g_world.player.y         = Q16_FROM_INT(GD_GROUND_Y_PX - GD_TILE_PX);
    g_world.player.vx        = GD_VX_1X;
    g_world.player.vy        = 0;
    g_world.player.width_px  = GD_TILE_PX;
    g_world.player.height_px = GD_TILE_PX;
    g_world.player.gamemode  = GD_MODE_CUBE;
    g_world.player.gravity   = GD_GRAVITY_DOWN;
    g_world.player.on_floor  = true;

    g_world.cam_x          = 0;
    g_world.cam_y          = Q16_FROM_INT(GD_CAM_Y_MAX_PX);
    g_world.run_coins_mask = 0U;
    g_next_obj_idx         = 0U;
    g_frame_tick           = 0U;
    Physics_ResetColorsFromMeta(meta);

    Audio_PlayTrack(practice_mode ? TRACK_PRACTICE : meta->song_id, true);
}

static void Physics_ApplySurfaceEjection(int32_t bx, int32_t by, int32_t bw, int32_t bh,
                                         bool is_floor_ceil)
{
    gd_player_t *p = &g_world.player;
    int32_t px = Q16_TO_INT(p->x);
    int32_t py = Q16_TO_INT(p->y);

    /* Horizontal envelope inset by 1 px so 1-block pillars keep clean edge support. */
    if ((px + 15 <= bx) || (px + 1 >= (bx + bw))) {
        return;
    }
    /* Inclusive vertical contact check so flush resting (py+16 == by) refreshes on_floor. */
    if ((py + 16 < by) || (py > (by + bh))) {
        return;
    }

    int32_t pen_top = (py + 16) - by;
    int32_t pen_bot = (by + bh) - py;
    int32_t grace   = is_floor_ceil ? 12 : 8;

    if (p->gravity == GD_GRAVITY_DOWN) {
        if ((p->vy >= 0) && (pen_top >= 0) && (pen_top <= grace)) {
            p->y        = Q16_FROM_INT(by - 16);
            p->vy       = 0;
            p->on_floor = true;
            p->falling  = false;
        } else if ((p->gamemode == GD_MODE_SHIP) && (p->vy <= 0) && (pen_bot >= 0) && (pen_bot <= grace)) {
            p->y       = Q16_FROM_INT(by + bh);
            p->vy      = 0;
            p->falling = true;
        }
    } else {
        if ((p->vy <= 0) && (pen_bot >= 0) && (pen_bot <= grace)) {
            p->y        = Q16_FROM_INT(by + bh);
            p->vy       = 0;
            p->on_floor = true;
            p->falling  = false;
        } else if ((p->gamemode == GD_MODE_SHIP) && (p->vy >= 0) && (pen_top >= 0) && (pen_top <= grace)) {
            p->y       = Q16_FROM_INT(by - 16);
            p->vy      = 0;
            p->falling = true;
        }
    }
}

static bool Physics_TileToSolidRect(gd_col_type_t col, int32_t tx, int32_t ty,
                                    gd_rect_t *out, bool *is_fc)
{
    int32_t bx = tx * GD_TILE_PX;
    int32_t by = ty * GD_TILE_PX;
    *is_fc = false;

    switch (col) {
        case COL_FULL:
            *out = (gd_rect_t){ bx, by, 16, 16 };
            return true;
        case COL_FLOOR_CEIL:
            *out = (gd_rect_t){ bx, by, 16, 16 };
            *is_fc = true;
            return true;
        case COL_SLAB_TOP:
            *out = (gd_rect_t){ bx, by, 16, 8 };
            return true;
        case COL_SLAB_BOTTOM:
            *out = (gd_rect_t){ bx, by + 8, 16, 8 };
            return true;
        case COL_SLAB_LEFT:
            *out = (gd_rect_t){ bx, by, 8, 16 };
            return true;
        case COL_SLAB_RIGHT:
            *out = (gd_rect_t){ bx + 8, by, 8, 16 };
            return true;
        default:
            return false;
    }
}

static bool Physics_TileToSpikeRect(gd_col_type_t col, int32_t tx, int32_t ty, gd_rect_t *out)
{
    int32_t bx = tx * GD_TILE_PX;
    int32_t by = ty * GD_TILE_PX;

    /* Shrunk forgiving hitboxes (2..4 px wide/tall) centered inside the hazard tip. */
    switch (col) {
        case COL_SPIKE_TOP:
            *out = (gd_rect_t){ bx + 7, by + 7, 2, 5 };
            return true;
        case COL_SPIKE_BOTTOM:
            *out = (gd_rect_t){ bx + 7, by + 4, 2, 5 };
            return true;
        case COL_SPIKE_LEFT:
            *out = (gd_rect_t){ bx + 4, by + 7, 5, 2 };
            return true;
        case COL_SPIKE_RIGHT:
            *out = (gd_rect_t){ bx + 7, by + 7, 5, 2 };
            return true;
        case COL_SMALL_SPIKE_BOTTOM:
        case COL_GROUND_SPIKE_BOTTOM:
            *out = (gd_rect_t){ bx + 6, by + 12, 4, 3 };
            return true;
        case COL_SMALL_SPIKE_TOP:
        case COL_GROUND_SPIKE_TOP:
            *out = (gd_rect_t){ bx + 6, by + 1, 4, 3 };
            return true;
        default:
            return false;
    }
}

static void Physics_CheckObjectsSubstep(const gd_level_meta_t *meta)
{
    gd_player_t *p = &g_world.player;
    int32_t px = Q16_TO_INT(p->x);
    int32_t py = Q16_TO_INT(p->y);
    gd_rect_t p_outer = { px + 1, py + 1, 14, 14 };

    while ((g_next_obj_idx < meta->object_count) &&
           ((int32_t)meta->objects[g_next_obj_idx].x_px < (px - 64))) {
        g_next_obj_idx++;
    }

    for (uint16_t i = g_next_obj_idx; i < meta->object_count; i++) {
        const gd_obj_inst_t *o = &meta->objects[i];
        if ((int32_t)o->x_px > (px + 48)) {
            break;
        }

        gd_obj_type_t type = (gd_obj_type_t)o->type;

        /* Color trigger can activate at exact X crossing without vertical overlap. */
        if (type == OBJ_COL_TRIGGER) {
            if (!Physics_ObjIsUsed(i)) {
                bool touch_trig = (o->flags & 0x04U) != 0U;
                bool triggered = false;
                if (!touch_trig) {
                    triggered = (px >= (int32_t)o->x_px);
                } else {
                    gd_rect_t ob = { (int32_t)o->x_px, (int32_t)o->y_px, 16, 16 };
                    triggered = Physics_RectOverlap(&p_outer, &ob);
                }
                if (triggered) {
                    uint8_t ch = (o->flags >> 3) & 0x07U;
                    if (ch < COL_CH_COUNT) {
                        gd_color_state_t *cs = &g_world.colors[ch];
                        cs->start          = cs->current;
                        cs->target         = o->param_a;
                        cs->total_frames   = o->param_b;
                        cs->elapsed_frames = 0U;
                        cs->active         = (o->param_b > 0U);
                        if (!cs->active) {
                            cs->current = o->param_a;
                        }
                    }
                    Physics_ObjMarkUsed(i);
                }
            }
            continue;
        }

        /* Solid sprite blocks/slabs handle floor/ceiling surface ejection first. */
        if ((type == OBJ_BLOCK_SPR) || (type == OBJ_SLAB_SPR)) {
            int32_t h = (type == OBJ_SLAB_SPR) ? 8 : 16;
            Physics_ApplySurfaceEjection((int32_t)o->x_px, (int32_t)o->y_px, 16, h, false);
            continue;
        }

        /* Interactive triggers & spikes */
        bool vf = (o->flags & 0x02U) != 0U;
        gd_rect_t hb = { (int32_t)o->x_px, (int32_t)o->y_px, 16, 16 };
        switch (type) {
            case OBJ_SHIP_PORTAL:
            case OBJ_CUBE_PORTAL:
                hb = (gd_rect_t){ (int32_t)o->x_px - 2, (int32_t)o->y_px - 15, 20, 46 };
                break;
            case OBJ_BLUE_GRAV_PORTAL:
            case OBJ_YELLOW_GRAV_PORTAL:
                hb = (gd_rect_t){ (int32_t)o->x_px + 1, (int32_t)o->y_px - 12, 14, 40 };
                break;
            case OBJ_YELLOW_ORB:
                hb = (gd_rect_t){ (int32_t)o->x_px - 2, (int32_t)o->y_px - 2, 20, 20 };
                break;
            case OBJ_YELLOW_PAD:
                hb = (gd_rect_t){ (int32_t)o->x_px + 2, (int32_t)o->y_px + (vf ? 0 : 12), 12, 4 };
                break;
            case OBJ_COIN:
                hb = (gd_rect_t){ (int32_t)o->x_px - 3, (int32_t)o->y_px - 3, 22, 22 };
                break;
            case OBJ_SPIKE_V:
                hb = (gd_rect_t){ (int32_t)o->x_px + 7, (int32_t)o->y_px + (vf ? 4 : 7), 2, 5 };
                break;
            case OBJ_SPIKE_H:
                hb = (gd_rect_t){ (int32_t)o->x_px + 5, (int32_t)o->y_px + 7, 6, 2 };
                break;
            case OBJ_HALF_SPIKE_V:
                hb = (gd_rect_t){ (int32_t)o->x_px + 6, (int32_t)o->y_px + (vf ? 2 : 11), 4, 3 };
                break;
            case OBJ_GROUND_SPIKE_V:
                hb = (gd_rect_t){ (int32_t)o->x_px + 6, (int32_t)o->y_px + (vf ? 0 : 12), 4, 4 };
                break;
            default:
                continue;
        }

        if (!Physics_RectOverlap(&p_outer, &hb)) {
            continue;
        }

        int32_t sign = (p->gravity == GD_GRAVITY_DOWN) ? 1 : -1;

        switch (type) {
            case OBJ_SPIKE_V:
            case OBJ_SPIKE_H:
            case OBJ_HALF_SPIKE_V:
            case OBJ_GROUND_SPIKE_V:
                Physics_KillPlayer();
                return;

            case OBJ_SHIP_PORTAL:
                if (!Physics_ObjIsUsed(i)) {
                    if (p->gamemode != GD_MODE_SHIP) {
                        p->vy /= 2;
                    }
                    p->gamemode = GD_MODE_SHIP;
                    p->on_floor = false;
                    Physics_ObjMarkUsed(i);
                }
                break;

            case OBJ_CUBE_PORTAL:
                if (!Physics_ObjIsUsed(i)) {
                    if (p->gamemode != GD_MODE_CUBE) {
                        p->vy /= 2;
                    }
                    p->gamemode = GD_MODE_CUBE;
                    p->on_floor = false;
                    Physics_ObjMarkUsed(i);
                }
                break;

            case OBJ_BLUE_GRAV_PORTAL:
                if (!Physics_ObjIsUsed(i)) {
                    if (p->gravity != GD_GRAVITY_DOWN) {
                        p->vy /= 2;
                        p->gravity  = GD_GRAVITY_DOWN;
                        p->on_floor = false;
                    }
                    Physics_ObjMarkUsed(i);
                }
                break;

            case OBJ_YELLOW_GRAV_PORTAL:
                if (!Physics_ObjIsUsed(i)) {
                    if (p->gravity != GD_GRAVITY_UP) {
                        p->vy /= 2;
                        p->gravity  = GD_GRAVITY_UP;
                        p->on_floor = false;
                    }
                    Physics_ObjMarkUsed(i);
                }
                break;

            case OBJ_YELLOW_PAD:
                if (!Physics_ObjIsUsed(i)) {
                    q16_t pad_vy = (p->gamemode == GD_MODE_SHIP) ? GD_SHIP_PAD_VY : GD_CUBE_PAD_VY;
                    p->vy       = -pad_vy * sign;
                    p->on_floor = false;
                    p->falling  = false;
                    Physics_ObjMarkUsed(i);
                }
                break;

            case OBJ_YELLOW_ORB:
                if (!Physics_ObjIsUsed(i) && (p->orb_buf == GD_ORB_READY)) {
                    q16_t orb_vy = (p->gamemode == GD_MODE_SHIP) ? GD_SHIP_ORB_VY : GD_CUBE_ORB_VY;
                    p->vy       = -orb_vy * sign;
                    p->on_floor = false;
                    p->falling  = false;
                    p->orb_buf  = GD_ORB_CONSUMED;
                    Physics_ObjMarkUsed(i);
                }
                break;

            case OBJ_COIN:
                if (!Physics_ObjIsUsed(i)) {
                    g_world.run_coins_mask |= (uint8_t)(1U << (o->param_b & 3U));
                    Physics_ObjMarkUsed(i);
                    Physics_SpawnBurst(Q16_FROM_INT((int32_t)o->x_px + 8),
                                       Q16_FROM_INT((int32_t)o->y_px + 8), 0xFFE0U);
                }
                break;

            default:
                break;
        }
    }
}

static void Physics_CheckTilesSubstep(const gd_level_meta_t *meta)
{
    gd_player_t *p = &g_world.player;
    int32_t px = Q16_TO_INT(p->x);
    int32_t py = Q16_TO_INT(p->y);

    int32_t tx0 = (px - 8) / GD_TILE_PX;
    int32_t tx1 = (px + 24) / GD_TILE_PX;
    int32_t ty0 = (py - 8) / GD_TILE_PX;
    int32_t ty1 = (py + 24) / GD_TILE_PX;

    if (tx0 < 0) { tx0 = 0; }
    if (ty0 < 0) { ty0 = 0; }
    if (ty1 >= GD_LEVEL_HEIGHT_TILES) { ty1 = GD_LEVEL_HEIGHT_TILES - 1; }

    /* Pass 1: Surface landing / ceiling slide across overlapped solid tiles. */
    for (uint8_t layer = 0U; layer < 2U; layer++) {
        for (int32_t ty = ty0; ty <= ty1; ty++) {
            for (int32_t tx = tx0; tx <= tx1; tx++) {
                uint16_t mt = Level_GetTile(layer, tx, ty);
                gd_rect_t r;
                bool is_fc = false;
                if (mt == 0U) {
                    continue;
                }
                if (Physics_TileToSolidRect(Level_GetTileCollision(mt), tx, ty, &r, &is_fc)) {
                    Physics_ApplySurfaceEjection(r.x, r.y, r.w, r.h, is_fc);
                }
            }
        }
    }

    /* Refresh player integer pos after surface ejection before inner wall & spike check. */
    px = Q16_TO_INT(p->x);
    py = Q16_TO_INT(p->y);
    gd_rect_t inner_core = { px + 6, py + 6, 4, 4 };
    gd_rect_t p_spike    = { px + 2, py + 2, 12, 12 };

    /* Pass 2: Wall crash & forgiving spike hitboxes. */
    for (uint8_t layer = 0U; layer < 2U; layer++) {
        for (int32_t ty = ty0; ty <= ty1; ty++) {
            for (int32_t tx = tx0; tx <= tx1; tx++) {
                uint16_t mt = Level_GetTile(layer, tx, ty);
                gd_col_type_t col;
                gd_rect_t r;
                bool is_fc = false;

                if (mt == 0U) {
                    continue;
                }
                col = Level_GetTileCollision(mt);

                if (Physics_TileToSolidRect(col, tx, ty, &r, &is_fc)) {
                    if (!is_fc && Physics_RectOverlap(&inner_core, &r)) {
                        Physics_KillPlayer();
                        return;
                    }
                } else if (Physics_TileToSpikeRect(col, tx, ty, &r)) {
                    if (Physics_RectOverlap(&p_spike, &r)) {
                        Physics_KillPlayer();
                        return;
                    }
                }
            }
        }
    }

    /* Check sprite block walls too after surface ejection. */
    for (uint16_t i = g_next_obj_idx; i < meta->object_count; i++) {
        const gd_obj_inst_t *o = &meta->objects[i];
        if ((int32_t)o->x_px > (px + 32)) {
            break;
        }
        if ((o->type == OBJ_BLOCK_SPR) || (o->type == OBJ_SLAB_SPR)) {
            gd_rect_t br = { (int32_t)o->x_px, (int32_t)o->y_px, 16, (o->type == OBJ_SLAB_SPR) ? 8 : 16 };
            if (Physics_RectOverlap(&inner_core, &br)) {
                Physics_KillPlayer();
                return;
            }
        }
    }
}

static void Physics_StepParticles(void)
{
    for (uint32_t i = 0U; i < GD_MAX_PARTICLES; i++) {
        if (g_particles[i].life > 0U) {
            g_particles[i].x += g_particles[i].vx;
            g_particles[i].y += g_particles[i].vy;
            g_particles[i].vy += Q16_ONE >> 3;
            g_particles[i].life--;
        }
    }
}

static void Physics_UpdateColors(void)
{
    for (uint32_t c = 0U; c < COL_CH_COUNT; c++) {
        gd_color_state_t *cs = &g_world.colors[c];
        if (cs->active) {
            cs->elapsed_frames++;
            cs->current = Physics_BlendRgb565(cs->start, cs->target,
                                              cs->elapsed_frames, cs->total_frames);
            if (cs->elapsed_frames >= cs->total_frames) {
                cs->current = cs->target;
                cs->active  = false;
            }
        }
    }
}

void Physics_StepFrame(const gd_input_t *in)
{
    const gd_level_meta_t *meta = Level_GetMeta(g_world.level_id);
    gd_player_t           *p    = &g_world.player;
    bool                   hold = (in != NULL) && in->jump_held;

    g_frame_tick++;
    Physics_StepParticles();

    if (p->complete) {
        return;
    }

    if (p->dead) {
        if (p->death_timer > 0U) {
            p->death_timer--;
        }
        if (p->death_timer == 0U) {
            Physics_InitRun(g_world.level_id, g_world.practice_mode, false);
        }
        return;
    }

    /* Update orb buffer state once per frame. */
    if (hold) {
        if (p->orb_buf == GD_ORB_NONE) {
            p->orb_buf = GD_ORB_READY;
        }
    } else {
        p->orb_buf = GD_ORB_NONE;
    }

    /* 4-substep motion + gravity + collision loop (matches GBA substep order). */
    q16_t step_vx = p->vx / GD_SUBSTEPS;
    for (int32_t sub = 0; sub < GD_SUBSTEPS; sub++) {
        int32_t sign = (p->gravity == GD_GRAVITY_DOWN) ? 1 : -1;
        q16_t grav;

        /* Trigger Cube jump inside substep so landing + hold launches immediately. */
        if ((p->gamemode == GD_MODE_CUBE) && p->on_floor && hold) {
            p->vy       = -GD_CUBE_JUMP_VY * sign;
            p->on_floor = false;
            p->falling  = false;
            if (p->orb_buf == GD_ORB_READY) {
                p->orb_buf = GD_ORB_CONSUMED;
            }
        }

        p->x += (sub == (GD_SUBSTEPS - 1)) ? (p->vx - step_vx * (GD_SUBSTEPS - 1)) : step_vx;
        p->y += p->vy / GD_SUBSTEPS;
        p->on_floor = false;

        if (p->gamemode == GD_MODE_CUBE) {
            grav = GD_CUBE_GRAV;
            p->vy += (grav * sign) / GD_SUBSTEPS;
            if (p->vy > GD_CUBE_MAX_VY) { p->vy = GD_CUBE_MAX_VY; }
            if (p->vy < -GD_CUBE_MAX_VY) { p->vy = -GD_CUBE_MAX_VY; }
        } else {
            p->falling = ((p->vy * sign) > 0);
            if (hold) {
                grav = p->falling ? GD_SHIP_G_HOLD_FALL : GD_SHIP_G_BASE;
                p->vy -= (grav * sign) / GD_SUBSTEPS;
            } else {
                grav = p->falling ? GD_SHIP_G_FALL : GD_SHIP_G_AFTER_HOLD;
                p->vy += (grav * sign) / GD_SUBSTEPS;
            }
            q16_t max_down = GD_SHIP_MAX_VY;
            q16_t max_up   = hold ? GD_SHIP_MAX_VY_HOLD : GD_SHIP_MAX_VY;
            if (p->gravity == GD_GRAVITY_DOWN) {
                if (p->vy > max_down) { p->vy = max_down; }
                if (p->vy < -max_up)  { p->vy = -max_up; }
            } else {
                if (p->vy < -max_down) { p->vy = -max_down; }
                if (p->vy > max_up)    { p->vy = max_up; }
            }
        }

        p->falling = ((p->vy * sign) > 0);

        /* Ground floor & top ceiling boundaries */
        int32_t max_y = (GD_GROUND_Y_PX - GD_TILE_PX) << Q16_SHIFT;
        if (p->y >= max_y) {
            p->y = max_y;
            if (p->vy > 0) {
                p->vy = 0;
            }
            if ((p->gravity == GD_GRAVITY_DOWN) && (p->vy == 0)) {
                p->on_floor = true;
                p->falling  = false;
            }
        }
        if (p->y <= 0) {
            if (p->gamemode == GD_MODE_SHIP) {
                p->y = 0;
                if (p->vy < 0) {
                    p->vy = 0;
                }
                if ((p->gravity == GD_GRAVITY_UP) && (p->vy == 0)) {
                    p->on_floor = true;
                    p->falling  = false;
                }
            } else if (p->y < -Q16_FROM_INT(32)) {
                Physics_KillPlayer();
                break;
            }
        }

        Physics_CheckObjectsSubstep(meta);
        if (p->dead) { break; }

        Physics_CheckTilesSubstep(meta);
        if (p->dead) { break; }
    }

    if (p->dead) {
        return;
    }

    /* Update cube / ship visual angle */
    if (p->gamemode == GD_MODE_CUBE) {
        int32_t rot_sign = (p->gravity == GD_GRAVITY_DOWN) ? 1 : -1;
        if (p->on_floor) {
            p->rot_deg16 = Physics_Snap90Deg(p->rot_deg16);
        } else {
            int32_t r = (int32_t)p->rot_deg16 + (int32_t)GD_CUBE_ROT_STEP * rot_sign;
            p->rot_deg16 = (uint16_t)r;
        }
    } else {
        /* Smooth tilt proportional to vy/vx (~-35..+35 deg) */
        int32_t tilt = (p->vy / 64);
        if (tilt > 6000)  { tilt = 6000; }
        if (tilt < -6000) { tilt = -6000; }
        p->rot_deg16 = (uint16_t)(tilt & 0xFFFF);
    }

    Physics_UpdateColors();

    /* Check level completion before final wall */
    int32_t end_x = ((int32_t)meta->width_tiles * GD_TILE_PX) - 152;
    if (Q16_TO_INT(p->x) >= end_x) {
        p->complete = true;
        Audio_PlaySfx(SFX_LEVEL_COMPLETE);
    }

    /* Update horizontal and smooth vertical camera */
    q16_t target_cx = p->x - Q16_FROM_INT(GD_PLAYER_SCREEN_X);
    g_world.cam_x   = (target_cx < 0) ? 0 : target_cx;

    int32_t py_px     = Q16_TO_INT(p->y);
    int32_t cy_px     = Q16_TO_INT(g_world.cam_y);
    int32_t target_cy = cy_px;

    if (p->gamemode == GD_MODE_SHIP) {
        /* Anchor normal lower Ship corridor at ground level (cam_y=236),
         * and track smoothly upward when climbing into elevated/secret
         * corridors (e.g. Stereo Madness 90-99% Coin 3 at y=208..256). */
        if (py_px < 268) {
            target_cy = py_px - 108;
        } else {
            target_cy = GD_CAM_Y_MAX_PX;
        }
    } else {
        int32_t rel_y = py_px - cy_px;
        if (rel_y < 56) {
            target_cy = py_px - 56;
        } else if (rel_y > 164) {
            target_cy = py_px - 164;
        } else if (py_px >= 340) {
            target_cy = GD_CAM_Y_MAX_PX;
        }
    }
    if (target_cy < 0) { target_cy = 0; }
    if (target_cy > GD_CAM_Y_MAX_PX) { target_cy = GD_CAM_Y_MAX_PX; }

    int32_t diff_cy = Q16_FROM_INT(target_cy) - g_world.cam_y;
    int32_t rel_now = py_px - cy_px;
    int32_t shift   = ((diff_cy < -Q16_FROM_INT(32)) || (diff_cy > Q16_FROM_INT(32)) ||
                       (rel_now < 40) || (rel_now > ((int32_t)GD_SCREEN_H - 40))) ? 2 : 3;
    g_world.cam_y += (diff_cy >> shift);

    /* Hard safety clamp so the player sprite stays visible inside screen bounds. */
    int32_t min_cam_y = py_px - ((int32_t)GD_SCREEN_H - 40);
    int32_t max_cam_y = py_px - 24;
    if (min_cam_y < 0) { min_cam_y = 0; }
    if (min_cam_y > GD_CAM_Y_MAX_PX) { min_cam_y = GD_CAM_Y_MAX_PX; }
    if (max_cam_y < 0) { max_cam_y = 0; }
    if (max_cam_y > GD_CAM_Y_MAX_PX) { max_cam_y = GD_CAM_Y_MAX_PX; }
    if (g_world.cam_y < Q16_FROM_INT(min_cam_y)) { g_world.cam_y = Q16_FROM_INT(min_cam_y); }
    if (g_world.cam_y > Q16_FROM_INT(max_cam_y)) { g_world.cam_y = Q16_FROM_INT(max_cam_y); }
    if (g_world.cam_y < 0) { g_world.cam_y = 0; }
    if (g_world.cam_y > Q16_FROM_INT(GD_CAM_Y_MAX_PX)) { g_world.cam_y = Q16_FROM_INT(GD_CAM_Y_MAX_PX); }
}

const gd_world_state_t *Physics_GetState(void)
{
    return &g_world;
}

uint8_t Physics_GetProgressPct(void)
{
    const gd_level_meta_t *meta = Level_GetMeta(g_world.level_id);
    int32_t end_x = ((int32_t)meta->width_tiles * GD_TILE_PX) - 152;
    int32_t px    = Q16_TO_INT(g_world.player.x);

    if ((end_x <= 0) || (px <= 0)) {
        return 0U;
    }
    if (px >= end_x) {
        return 100U;
    }
    return (uint8_t)(((uint32_t)px * 100U) / (uint32_t)end_x);
}

bool Physics_PlaceCheckpoint(void)
{
    if (!g_world.practice_mode || (g_world.checkpoint_count >= GD_MAX_CHECKPOINTS)) {
        return false;
    }
    gd_checkpoint_t *cp = &g_checkpoints[g_world.checkpoint_count++];
    cp->player         = g_world.player;
    cp->cam_x          = g_world.cam_x;
    cp->cam_y          = g_world.cam_y;
    for (uint32_t c = 0U; c < COL_CH_COUNT; c++) {
        cp->colors[c] = g_world.colors[c];
    }
    cp->next_obj_idx   = g_next_obj_idx;
    cp->run_coins_mask = g_world.run_coins_mask;
    return true;
}

bool Physics_DeleteLastCheckpoint(void)
{
    if (g_world.checkpoint_count == 0U) {
        return false;
    }
    g_world.checkpoint_count--;
    return true;
}

void Physics_ClearCheckpoints(void)
{
    (void)memset(g_checkpoints, 0, sizeof(g_checkpoints));
    g_world.checkpoint_count = 0U;
}

uint8_t Physics_GetCheckpointCount(void)
{
    return g_world.checkpoint_count;
}

const gd_checkpoint_t *Physics_GetCheckpoint(uint8_t idx)
{
    if (idx >= g_world.checkpoint_count) {
        return NULL;
    }
    return &g_checkpoints[idx];
}

/* ==========================================================================
 * World Renderer (into 320x240 SRAM Canvas)
 * ========================================================================== */

static uint16_t Physics_ScaleRgb565(uint16_t c, uint32_t num, uint32_t den)
{
    uint32_t r = ((c >> 11) & 0x1FU) * num / den;
    uint32_t g = ((c >> 5)  & 0x3FU) * num / den;
    uint32_t b = ( c        & 0x1FU) * num / den;
    if (r > 31U) { r = 31U; }
    if (g > 63U) { g = 63U; }
    if (b > 31U) { b = 31U; }
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static void Physics_BuildPalette(void)
{
    uint16_t bg  = g_world.colors[COL_CH_BG].current;
    uint16_t obj = g_world.colors[COL_CH_OBJ].current;

    g_dyn_pal[0]  = 0x0000U;
    g_dyn_pal[1]  = bg;
    g_dyn_pal[2]  = Physics_ScaleRgb565(bg, 11U, 13U);
    g_dyn_pal[3]  = Physics_ScaleRgb565(bg, 9U,  13U);
    g_dyn_pal[4]  = Physics_ScaleRgb565(bg, 7U,  13U);
    g_dyn_pal[5]  = Physics_ScaleRgb565(bg, 5U,  13U);
    g_dyn_pal[6]  = Physics_ScaleRgb565(bg, 3U,  13U);
    g_dyn_pal[7]  = 0x0841U; /* Deep outline / block interior */
    g_dyn_pal[8]  = Physics_BlendRgb565(bg, obj, 1U, 4U);
    g_dyn_pal[9]  = Physics_BlendRgb565(bg, obj, 2U, 4U);
    g_dyn_pal[10] = Physics_BlendRgb565(bg, obj, 3U, 4U);
    g_dyn_pal[11] = obj;
    g_dyn_pal[12] = Physics_ScaleRgb565(obj, 3U, 4U);
    g_dyn_pal[13] = g_dyn_pal[5];
    g_dyn_pal[14] = g_dyn_pal[6];
    g_dyn_pal[15] = 0x0000U;
}

static void Physics_BlitMetatile(uint16_t mt_id, int16_t sx, int16_t sy,
                                 bool hflip, bool vflip, int32_t playfield_bottom)
{
    if (mt_id >= 256U) {
        return;
    }
    uint8_t idx = g_mt_id_to_gfx_idx[mt_id];
    if (idx == 0xFFU) {
        return;
    }
    const uint8_t *px4   = g_metatile_gfx[idx].px4bpp;
    uint16_t      *canvas = Display_GetCanvas();

    int32_t x0 = (sx < 0) ? -sx : 0;
    int32_t y0 = (sy < 0) ? -sy : 0;
    int32_t x1 = ((sx + 16) > (int32_t)GD_SCREEN_W) ? ((int32_t)GD_SCREEN_W - sx) : 16;
    int32_t y1 = ((sy + 16) > playfield_bottom) ? (playfield_bottom - sy) : 16;

    if ((x0 >= x1) || (y0 >= y1)) {
        return;
    }

    for (int32_t py = y0; py < y1; py++) {
        int32_t   src_y   = vflip ? (15 - py) : py;
        uint16_t *dst_row = &canvas[(sy + py) * (int32_t)GD_SCREEN_W + sx];
        const uint8_t *src_row = &px4[src_y * 8];

        for (int32_t px = x0; px < x1; px++) {
            int32_t src_x = hflip ? (15 - px) : px;
            uint8_t b     = src_row[src_x >> 1];
            uint8_t ci    = ((src_x & 1) == 0) ? (b & 0x0FU) : (b >> 4);
            if (ci != 0U) {
                dst_row[px] = g_dyn_pal[ci];
            }
        }
    }
}

static void Physics_DrawParallaxBg(int32_t cam_x_px, int32_t cam_y_px, uint16_t bg_color)
{
    uint16_t grid_col = Physics_ScaleRgb565(bg_color, 10U, 13U);
    uint16_t box_col  = Physics_ScaleRgb565(bg_color, 11U, 13U);
    int32_t  off_x    = -((cam_x_px >> 2) & 63);
    int32_t  off_y    = -((cam_y_px >> 2) & 79);

    Display_Clear(bg_color);

    for (int32_t y = off_y; y < (int32_t)GD_SCREEN_H; y += 80) {
        for (int32_t x = off_x; x < (int32_t)GD_SCREEN_W; x += 64) {
            Display_FillRect((int16_t)(x + 6), (int16_t)(y + 6), 52, 52, box_col);
            Display_DrawRect((int16_t)(x + 6), (int16_t)(y + 6), 52, 52, grid_col);
        }
    }
}

static void Physics_DrawGround(int32_t cam_x_px, int32_t ground_sy, uint16_t gnd_color)
{
    if (ground_sy >= (int32_t)GD_SCREEN_H) {
        return;
    }

    uint16_t gnd_dark = Physics_ScaleRgb565(gnd_color, 9U, 13U);
    uint16_t gnd_lite = Physics_ScaleRgb565(gnd_color, 15U, 13U);
    int32_t  scroll   = -(cam_x_px & 31);
    int32_t  top_y    = (ground_sy < 0) ? 0 : ground_sy;

    Display_FillRect(0, (int16_t)top_y, GD_SCREEN_W,
                     (int16_t)((int32_t)GD_SCREEN_H - top_y), gnd_color);

    for (int32_t x = scroll; x < (int32_t)GD_SCREEN_W; x += 32) {
        Display_FillRect((int16_t)(x + 2),  (int16_t)(ground_sy + 6),  28, 16, gnd_dark);
        Display_DrawRect((int16_t)(x + 2),  (int16_t)(ground_sy + 6),  28, 16, gnd_lite);
        Display_FillRect((int16_t)(x + 14), (int16_t)(ground_sy + 24), 16, 14, gnd_dark);
    }

    /* Crisp GD ground horizon line */
    Display_FillRect(0, (int16_t)ground_sy, GD_SCREEN_W, 2, 0xFFFFU);
}

static void Physics_RenderObjects(const gd_level_meta_t *meta, int32_t cam_x_px,
                                  int32_t cam_y_px, int32_t playfield_bottom)
{
    for (uint16_t i = 0U; i < meta->object_count; i++) {
        const gd_obj_inst_t *o = &meta->objects[i];
        int32_t sx = (int32_t)o->x_px - cam_x_px;
        if (sx < -32) { continue; }
        if (sx > (int32_t)GD_SCREEN_W + 16) { break; }

        int32_t sy = (int32_t)o->y_px - cam_y_px;
        bool hf = (o->flags & 0x01U) != 0U;
        bool vf = (o->flags & 0x02U) != 0U;
        gd_obj_type_t type = (gd_obj_type_t)o->type;

        switch (type) {
            case OBJ_BLOCK_SPR:
            case OBJ_SLAB_SPR:
                Physics_BlitMetatile(o->param_a, (int16_t)sx, (int16_t)sy, hf, vf, playfield_bottom);
                break;
            case OBJ_SPIKE_V:
                Physics_BlitMetatile(vf ? 23U : 1U, (int16_t)sx, (int16_t)sy, hf, false, playfield_bottom);
                break;
            case OBJ_SPIKE_H:
                Physics_BlitMetatile(hf ? 25U : 24U, (int16_t)sx, (int16_t)sy, false, vf, playfield_bottom);
                break;
            case OBJ_HALF_SPIKE_V:
                Physics_BlitMetatile(vf ? 27U : 26U, (int16_t)sx, (int16_t)sy, hf, false, playfield_bottom);
                break;
            case OBJ_GROUND_SPIKE_V:
                Physics_BlitMetatile(vf ? 31U : 30U, (int16_t)sx, (int16_t)sy, hf, false, playfield_bottom);
                break;
            case OBJ_SHIP_PORTAL:
            case OBJ_CUBE_PORTAL:
            case OBJ_BLUE_GRAV_PORTAL:
            case OBJ_YELLOW_GRAV_PORTAL: {
                uint16_t col = (type == OBJ_SHIP_PORTAL)      ? 0xF81FU :
                               (type == OBJ_CUBE_PORTAL)      ? 0x07E0U :
                               (type == OBJ_BLUE_GRAV_PORTAL) ? 0x07FFU : 0xFFE0U;
                Display_FillRect((int16_t)(sx + 2), (int16_t)(sy - 14), 12, 44, col);
                Display_FillRect((int16_t)(sx + 5), (int16_t)(sy - 10), 6,  36, 0x0000U);
                Display_DrawRect((int16_t)(sx + 1), (int16_t)(sy - 15), 14, 46, 0xFFFFU);
                break;
            }
            case OBJ_YELLOW_ORB:
                Display_FillRect((int16_t)(sx + 2), (int16_t)(sy + 2), 12, 12, 0xFFE0U);
                Display_DrawRect((int16_t)(sx + 1), (int16_t)(sy + 1), 14, 14, 0xFFFFU);
                Display_FillRect((int16_t)(sx + 5), (int16_t)(sy + 5), 6,  6,  0xFD20U);
                break;
            case OBJ_YELLOW_PAD: {
                int16_t py_pad = (int16_t)(vf ? sy : (sy + 11));
                Display_FillRect((int16_t)(sx + 1), py_pad, 14, 5, 0xFFE0U);
                Display_FillRect((int16_t)(sx + 3), (int16_t)(py_pad + (vf ? 2 : 1)), 10, 2, 0xFFFFU);
                break;
            }
            case OBJ_COIN:
                if (!Physics_ObjIsUsed(i)) {
                    int16_t bob = (int16_t)(((g_frame_tick >> 4) & 1U) ? -1 : 1);
                    Display_BlitSprite((int16_t)sx, (int16_t)(sy + bob), 16U, 16,
                                       g_spr_coin_16x16, false, false, true);
                }
                break;
            case OBJ_DECOR: {
                uint16_t dcol = Physics_ScaleRgb565(g_world.colors[COL_CH_OBJ].current, 2U, 3U);
                Display_DrawRect((int16_t)(sx + 4), (int16_t)(sy + 4), 8, 8, dcol);
                break;
            }
            default:
                break;
        }
    }
}

void Physics_RenderWorld(void)
{
    const gd_level_meta_t *meta = Level_GetMeta(g_world.level_id);
    int32_t cam_x_px         = Q16_TO_INT(g_world.cam_x);
    int32_t cam_y_px         = Q16_TO_INT(g_world.cam_y);
    int32_t ground_sy        = GD_GROUND_Y_PX - cam_y_px;
    int32_t playfield_bottom = (ground_sy < (int32_t)GD_SCREEN_H) ? ground_sy : (int32_t)GD_SCREEN_H;

    Physics_BuildPalette();
    Physics_DrawParallaxBg(cam_x_px, cam_y_px, g_world.colors[COL_CH_BG].current);

    /* Visible tile window */
    int32_t tx0 = cam_x_px / GD_TILE_PX;
    int32_t tx1 = (cam_x_px + (int32_t)GD_SCREEN_W) / GD_TILE_PX;
    int32_t ty0 = cam_y_px / GD_TILE_PX;
    int32_t ty1 = (cam_y_px + playfield_bottom) / GD_TILE_PX;

    if (tx0 < 0) { tx0 = 0; }
    if (ty0 < 0) { ty0 = 0; }
    if (tx1 >= (int32_t)meta->width_tiles) { tx1 = (int32_t)meta->width_tiles - 1; }
    if (ty1 >= GD_LEVEL_HEIGHT_TILES) { ty1 = GD_LEVEL_HEIGHT_TILES - 1; }

    /* Draw l2 then l1 metatiles */
    for (uint8_t layer = 1U; ; layer--) {
        for (int32_t ty = ty0; ty <= ty1; ty++) {
            int16_t sy = (int16_t)(ty * GD_TILE_PX - cam_y_px);
            for (int32_t tx = tx0; tx <= tx1; tx++) {
                uint16_t mt = Level_GetTile(layer, tx, ty);
                if (mt != 0U) {
                    int16_t sx = (int16_t)(tx * GD_TILE_PX - cam_x_px);
                    Physics_BlitMetatile(mt, sx, sy, false, false, playfield_bottom);
                }
            }
        }
        if (layer == 0U) {
            break;
        }
    }

    /* Draw active sprites/objects */
    Physics_RenderObjects(meta, cam_x_px, cam_y_px, playfield_bottom);

    /* Draw player Cube or Ship */
    if (!g_world.player.dead) {
        int16_t psx = (int16_t)(Q16_TO_INT(g_world.player.x) - cam_x_px);
        int16_t psy = (int16_t)(Q16_TO_INT(g_world.player.y) - cam_y_px);
        const uint16_t *spr = (g_world.player.gamemode == GD_MODE_SHIP) ?
                              g_spr_ship_16x16 : g_spr_cube_16x16;
        bool vflip = (g_world.player.gravity == GD_GRAVITY_UP);
        Display_BlitSpriteRotated((int16_t)(psx + 8), (int16_t)(psy + 8),
                                  16U, 16U, spr, g_world.player.rot_deg16, vflip);
    }

    /* Draw death / coin particles */
    for (uint32_t i = 0U; i < GD_MAX_PARTICLES; i++) {
        if (g_particles[i].life > 0U) {
            int16_t fx = (int16_t)(Q16_TO_INT(g_particles[i].x) - cam_x_px);
            int16_t fy = (int16_t)(Q16_TO_INT(g_particles[i].y) - cam_y_px);
            if (fy < playfield_bottom) {
                Display_FillRect(fx, fy, 4, 4, g_particles[i].color);
            }
        }
    }

    /* Draw foreground ground band last so nothing clips into the ground */
    Physics_DrawGround(cam_x_px, ground_sy, g_world.colors[COL_CH_GROUND].current);
}


/* ==========================================================================
 * Section 3: UI Screens & Frame Orchestrator
 * ========================================================================== */

/* UI Button Rectangles in 320x240 landscape coordinates */
#define BTN_TITLE_PLAY_X   80
#define BTN_TITLE_PLAY_Y   112
#define BTN_TITLE_PLAY_W   160
#define BTN_TITLE_PLAY_H   44

#define BTN_TITLE_FLIP_X   90
#define BTN_TITLE_FLIP_Y   170
#define BTN_TITLE_FLIP_W   140
#define BTN_TITLE_FLIP_H   32

#define BTN_LS_PLAY_X      64
#define BTN_LS_PLAY_Y      156
#define BTN_LS_PLAY_W      192
#define BTN_LS_PLAY_H      36

#define BTN_LS_BACK_X      10
#define BTN_LS_BACK_Y      202
#define BTN_LS_BACK_W      96
#define BTN_LS_BACK_H      28

#define BTN_PAUSE_X        284
#define BTN_PAUSE_Y        4
#define BTN_PAUSE_W        32
#define BTN_PAUSE_H        24

#define BTN_M_RESUME_X     80
#define BTN_M_RESUME_Y     86
#define BTN_M_RESUME_W     160
#define BTN_M_RESUME_H     34

#define BTN_M_RESTART_X    80
#define BTN_M_RESTART_Y    130
#define BTN_M_RESTART_W    160
#define BTN_M_RESTART_H    34

#define BTN_M_EXIT_X       80
#define BTN_M_EXIT_Y       174
#define BTN_M_EXIT_W       160
#define BTN_M_EXIT_H       34

static gd_screen_t g_screen    = SCREEN_TITLE;
static uint32_t    g_ui_tick   = 0U;
static bool        g_last_dead = false;

static void UI_DrawButton(int16_t x, int16_t y, int16_t w, int16_t h,
                          uint16_t fill, uint16_t border, const char *label, uint8_t scale)
{
    int16_t tx = (int16_t)(x + 10);
    int16_t ty = (int16_t)(y + (h - (int16_t)(8 * scale)) / 2);

    Display_FillRect(x, y, w, h, fill);
    Display_DrawRect(x, y, w, h, border);
    Display_DrawText(tx, ty, label, 0xFFFFU, scale);
}

static void UI_DrawBackdrop(uint16_t bg_col, uint16_t gnd_col)
{
    int32_t scroll = -(int32_t)(g_ui_tick & 31U);

    Display_Clear(bg_col);
    Display_FillRect(0, 196, GD_SCREEN_W, 44, gnd_col);
    for (int32_t x = scroll; x < (int32_t)GD_SCREEN_W; x += 32) {
        Display_DrawRect((int16_t)(x + 2), 202, 28, 32, 0x0000U);
    }
    Display_FillRect(0, 196, GD_SCREEN_W, 2, 0xFFFFU);
}

static void UI_StartLevel(uint8_t level_id)
{
    Audio_PlaySfx(SFX_LEVEL_ENTER);
    Physics_InitRun(level_id, false, true);
    g_last_dead = false;
    g_screen    = SCREEN_PLAYING;
}

static void UI_RunTitle(const gd_input_t *in)
{
    uint16_t rot = (uint16_t)((g_ui_tick * 512U) & 0xFFFFU);

    UI_DrawBackdrop(0x10A9U, 0x0012U);
    Display_DrawText(36, 22, "GEOMETRY DASH", 0x07E0U, 2U);
    Display_DrawText(64, 46, "STM32F429I-DISC1 EDITION", 0x07FFU, 1U);

    Display_BlitSpriteRotated(160, 82, 16U, 16U, g_spr_cube_16x16, rot, false);

    UI_DrawButton(BTN_TITLE_PLAY_X, BTN_TITLE_PLAY_Y, BTN_TITLE_PLAY_W, BTN_TITLE_PLAY_H,
                  0x04A0U, 0xFFFFU, "  PLAY", 2U);
    UI_DrawButton(BTN_TITLE_FLIP_X, BTN_TITLE_FLIP_Y, BTN_TITLE_FLIP_W, BTN_TITLE_FLIP_H,
                  0x2114U, 0xFFFFU,
                  Display_GetOrientation() ? "ORIENT: 90CW" : "ORIENT: 90CCW", 1U);

    Display_DrawText(32, 214, "TAP PLAY OR PRESS BLUE PA0 BUTTON", 0xFFE0U, 1U);

    if (in->jump_pressed ||
        (in->touch_pressed && Input_HitTest(in, BTN_TITLE_PLAY_X, BTN_TITLE_PLAY_Y,
                                            BTN_TITLE_PLAY_W, BTN_TITLE_PLAY_H))) {
        g_screen = SCREEN_LEVEL_SELECT;
        return;
    }

    if (in->touch_pressed && Input_HitTest(in, BTN_TITLE_FLIP_X, BTN_TITLE_FLIP_Y,
                                           BTN_TITLE_FLIP_W, BTN_TITLE_FLIP_H)) {
        bool flipped = !Display_GetOrientation();
        Display_SetOrientation(flipped);
        (void)Save_SetFlip180(flipped);
    }
}

static void UI_RunLevelSelect(const gd_input_t *in)
{
    const gd_level_meta_t *meta = Level_GetMeta(0U);
    gd_save_data_t         save;
    char                   buf[48];

    Save_Get(&save);
    UI_DrawBackdrop(meta->init_bg_rgb565, meta->init_gnd_rgb565);

    Display_DrawText(92, 12, "SELECT LEVEL", 0xFFFFU, 1U);

    /* Center Level Card */
    Display_FillRect(54, 34, 212, 114, 0x1084U);
    Display_DrawRect(54, 34, 212, 114, 0xFFFFU);
    Display_DrawText(64, 46, meta->name, 0xFFE0U, 1U);

    (void)snprintf(buf, sizeof(buf), "%s  (%u STAR)",
                   meta->difficulty_label, (unsigned)meta->stars);
    Display_DrawText(64, 64, buf, 0x07FFU, 1U);

    /* Normal Best Bar */
    uint8_t best = save.normal_pct[0U];
    (void)snprintf(buf, sizeof(buf), "NORMAL BEST: %u%%", (unsigned)best);
    Display_DrawText(64, 86, buf, 0xFFFFU, 1U);
    Display_FillRect(64, 98, 192, 10, 0x0000U);
    Display_DrawRect(64, 98, 192, 10, 0xFFFFU);
    if (best > 0U) {
        int16_t fill_w = (int16_t)(((uint32_t)best * 190U) / 100U);
        Display_FillRect(65, 99, fill_w, 8, 0x07E0U);
    }

    /* Secret Coins row */
    Display_DrawText(64, 120, "COINS:", 0xFFFFU, 1U);
    for (uint8_t c = 0U; c < GD_COINS_PER_LEVEL; c++) {
        bool collected = (save.coins_mask[0U] & (1U << c)) != 0U;
        Display_FillRect((int16_t)(124 + c * 22), 116, 16, 16,
                         collected ? 0xFFE0U : 0x3186U);
        Display_DrawRect((int16_t)(124 + c * 22), 116, 16, 16, 0xFFFFU);
    }

    UI_DrawButton(BTN_LS_PLAY_X, BTN_LS_PLAY_Y, BTN_LS_PLAY_W, BTN_LS_PLAY_H,
                  0x04A0U, 0xFFFFU, "  START LEVEL", 1U);
    UI_DrawButton(BTN_LS_BACK_X, BTN_LS_BACK_Y, BTN_LS_BACK_W, BTN_LS_BACK_H,
                  0x8000U, 0xFFFFU, "BACK", 1U);

    if (in->touch_pressed) {
        if (Input_HitTest(in, BTN_LS_BACK_X, BTN_LS_BACK_Y, BTN_LS_BACK_W, BTN_LS_BACK_H)) {
            g_screen = SCREEN_TITLE;
        } else if (Input_HitTest(in, BTN_LS_PLAY_X, BTN_LS_PLAY_Y,
                                 BTN_LS_PLAY_W, BTN_LS_PLAY_H)) {
            UI_StartLevel(0U);
        }
    } else if (in->jump_pressed) {
        UI_StartLevel(0U);
    }
}

static void UI_DrawGameplayHud(const gd_world_state_t *ws, uint8_t pct)
{
    char buf[32];

    /* Top Progress Bar */
    Display_FillRect(84, 8, 120, 10, 0x0000U);
    Display_DrawRect(84, 8, 120, 10, 0xFFFFU);
    if (pct > 0U) {
        int16_t fw = (int16_t)(((uint32_t)pct * 118U) / 100U);
        Display_FillRect(85, 9, fw, 8, 0x07E0U);
    }
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)pct);
    Display_DrawText(210, 9, buf, 0xFFFFU, 1U);

    /* Attempt Banner near start of run */
    if (Q16_TO_INT(ws->player.x) < 280) {
        (void)snprintf(buf, sizeof(buf), "ATTEMPT %u", (unsigned)ws->attempt_count);
        Display_DrawText(98, 42, buf, 0xFFFFU, 1U);
    }

    /* Top-right Pause Touch Button */
    Display_FillRect(BTN_PAUSE_X, BTN_PAUSE_Y, BTN_PAUSE_W, BTN_PAUSE_H, 0x2104U);
    Display_DrawRect(BTN_PAUSE_X, BTN_PAUSE_Y, BTN_PAUSE_W, BTN_PAUSE_H, 0xFFFFU);
    Display_FillRect(BTN_PAUSE_X + 10, BTN_PAUSE_Y + 5, 4, 14, 0xFFFFU);
    Display_FillRect(BTN_PAUSE_X + 18, BTN_PAUSE_Y + 5, 4, 14, 0xFFFFU);
}

static void UI_RunPlaying(const gd_input_t *in)
{
    const gd_world_state_t *ws;
    uint8_t                 pct;

    if (in->touch_pressed && Input_HitTest(in, BTN_PAUSE_X, BTN_PAUSE_Y,
                                           BTN_PAUSE_W, BTN_PAUSE_H)) {
        Audio_SetPaused(true);
        g_screen = SCREEN_PAUSED;
        Physics_RenderWorld();
        UI_DrawGameplayHud(Physics_GetState(), Physics_GetProgressPct());
        return;
    }

    Physics_StepFrame(in);
    ws  = Physics_GetState();
    pct = Physics_GetProgressPct();

    /* Save best percentage & coins upon death transition or completion */
    if ((ws->player.dead && !g_last_dead) || ws->player.complete) {
        (void)Save_UpdateProgress(ws->level_id, pct, ws->practice_mode, ws->run_coins_mask);
    }
    g_last_dead = ws->player.dead;

    /* Board LEDs feedback during active play */
    HAL_GPIO_WritePin(LD3_GPIO_Port, LD3_Pin,
                      in->jump_held ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LD4_GPIO_Port, LD4_Pin,
                      ws->player.dead ? GPIO_PIN_SET : GPIO_PIN_RESET);

    Physics_RenderWorld();
    UI_DrawGameplayHud(ws, pct);

    if (ws->player.complete) {
        g_screen = SCREEN_COMPLETE;
    }
}

static void UI_RunPaused(const gd_input_t *in)
{
    const gd_world_state_t *ws = Physics_GetState();
    char buf[40];

    Physics_RenderWorld();
    Display_FillRectBlend(0, 0, GD_SCREEN_W, GD_SCREEN_H, 0x0000U, 18U);

    Display_DrawText(112, 24, "PAUSED", 0xFFE0U, 2U);
    (void)snprintf(buf, sizeof(buf), "ATTEMPT %u   PROGRESS: %u%%",
                   (unsigned)ws->attempt_count, (unsigned)Physics_GetProgressPct());
    Display_DrawText(48, 56, buf, 0xFFFFU, 1U);

    UI_DrawButton(BTN_M_RESUME_X,  BTN_M_RESUME_Y,  BTN_M_RESUME_W,  BTN_M_RESUME_H,
                  0x04A0U, 0xFFFFU, "    RESUME", 1U);
    UI_DrawButton(BTN_M_RESTART_X, BTN_M_RESTART_Y, BTN_M_RESTART_W, BTN_M_RESTART_H,
                  0x0214U, 0xFFFFU, "    RESTART", 1U);
    UI_DrawButton(BTN_M_EXIT_X,    BTN_M_EXIT_Y,    BTN_M_EXIT_W,    BTN_M_EXIT_H,
                  0x8000U, 0xFFFFU, "     EXIT", 1U);

    if (in->touch_pressed) {
        if (Input_HitTest(in, BTN_M_RESUME_X, BTN_M_RESUME_Y, BTN_M_RESUME_W, BTN_M_RESUME_H)) {
            Audio_SetPaused(false);
            g_screen = SCREEN_PLAYING;
        } else if (Input_HitTest(in, BTN_M_RESTART_X, BTN_M_RESTART_Y,
                                 BTN_M_RESTART_W, BTN_M_RESTART_H)) {
            UI_StartLevel(ws->level_id);
        } else if (Input_HitTest(in, BTN_M_EXIT_X, BTN_M_EXIT_Y, BTN_M_EXIT_W, BTN_M_EXIT_H)) {
            Audio_PlaySfx(SFX_LEVEL_EXIT);
            Audio_PlayTrack(TRACK_MENU, true);
            g_screen = SCREEN_LEVEL_SELECT;
        }
    }
}

static void UI_RunComplete(const gd_input_t *in)
{
    const gd_world_state_t *ws = Physics_GetState();
    char buf[40];
    uint8_t coins = 0U;

    for (uint8_t c = 0U; c < GD_COINS_PER_LEVEL; c++) {
        if ((ws->run_coins_mask & (1U << c)) != 0U) {
            coins++;
        }
    }

    Physics_RenderWorld();
    Display_FillRectBlend(0, 0, GD_SCREEN_W, GD_SCREEN_H, 0x0000U, 18U);

    Display_DrawText(48, 28, "LEVEL COMPLETE!", 0x07E0U, 2U);
    (void)snprintf(buf, sizeof(buf), "ATTEMPTS: %u   COINS: %u/3",
                   (unsigned)ws->attempt_count, (unsigned)coins);
    Display_DrawText(56, 68, buf, 0xFFE0U, 1U);

    UI_DrawButton(BTN_M_RESTART_X, BTN_M_RESTART_Y - 12, BTN_M_RESTART_W, BTN_M_RESTART_H,
                  0x04A0U, 0xFFFFU, "    REPLAY", 1U);
    UI_DrawButton(BTN_M_EXIT_X, BTN_M_EXIT_Y - 4, BTN_M_EXIT_W, BTN_M_EXIT_H,
                  0x0214U, 0xFFFFU, "  LEVEL MENU", 1U);

    if (in->touch_pressed) {
        if (Input_HitTest(in, BTN_M_RESTART_X, BTN_M_RESTART_Y - 12,
                          BTN_M_RESTART_W, BTN_M_RESTART_H)) {
            UI_StartLevel(ws->level_id);
        } else if (Input_HitTest(in, BTN_M_EXIT_X, BTN_M_EXIT_Y - 4,
                                 BTN_M_EXIT_W, BTN_M_EXIT_H)) {
            Audio_PlaySfx(SFX_LEVEL_EXIT);
            Audio_PlayTrack(TRACK_MENU, true);
            g_screen = SCREEN_LEVEL_SELECT;
        }
    } else if (in->jump_pressed) {
        Audio_PlayTrack(TRACK_MENU, true);
        g_screen = SCREEN_LEVEL_SELECT;
    }
}

void UI_Init(void)
{
    gd_save_data_t save;

    Save_Get(&save);
    Display_SetOrientation(save.flip180);
    g_ui_tick      = 0U;
    g_last_dead    = false;
    g_screen       = SCREEN_TITLE;
    Audio_PlayTrack(TRACK_MENU, true);
}

void UI_RunFrame(void)
{
    gd_input_t in = {0};

    g_ui_tick++;
    Input_Poll(&in, false);

    switch (g_screen) {
        case SCREEN_TITLE:
            UI_RunTitle(&in);
            break;
        case SCREEN_LEVEL_SELECT:
            UI_RunLevelSelect(&in);
            break;
        case SCREEN_PLAYING:
            UI_RunPlaying(&in);
            break;
        case SCREEN_PAUSED:
            UI_RunPaused(&in);
            break;
        case SCREEN_COMPLETE:
            UI_RunComplete(&in);
            break;
        default:
            g_screen = SCREEN_TITLE;
            break;
    }

    Display_Present();
}

gd_screen_t UI_GetScreen(void)
{
    return g_screen;
}
