#ifndef GD_TYPES_H
#define GD_TYPES_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==========================================================================
 * Display & World Constants
 * ========================================================================== */
#define GD_SCREEN_W            320U
#define GD_SCREEN_H            240U
#define GD_LCD_PHYS_W          240U
#define GD_LCD_PHYS_H          320U

#define GD_TILE_PX             16
#define GD_LEVEL_HEIGHT_TILES  27
#define GD_MAX_LEVEL_TILES_W   1024
#define GD_LEVEL_COUNT         3U
#define GD_COINS_PER_LEVEL     3U
#define GD_MAX_CHECKPOINTS     64U

/* ==========================================================================
 * Q16.16 Fixed-Point Helpers
 * ========================================================================== */
typedef int32_t q16_t;

#define Q16_SHIFT              16
#define Q16_ONE                ((q16_t)(1 << Q16_SHIFT))
#define Q16_FROM_INT(x)        ((q16_t)((x) << Q16_SHIFT))
#define Q16_TO_INT(x)          ((int32_t)((x) >> Q16_SHIFT))
#define Q16_MUL(a, b)          ((q16_t)(((int64_t)(a) * (int64_t)(b)) >> Q16_SHIFT))

/* ==========================================================================
 * Core Enumerations
 * ========================================================================== */
typedef enum {
    GD_MODE_CUBE = 0,
    GD_MODE_SHIP = 1
} gd_gamemode_t;

typedef enum {
    GD_GRAVITY_DOWN = 0,
    GD_GRAVITY_UP   = 1
} gd_gravity_t;

typedef enum {
    GD_ORB_NONE     = 0,
    GD_ORB_READY    = 1,
    GD_ORB_CONSUMED = 2
} gd_orb_buf_t;

typedef enum {
    COL_NONE = 0,
    COL_FULL,
    COL_FLOOR_CEIL,
    COL_SLAB_TOP,
    COL_SLAB_BOTTOM,
    COL_SLAB_LEFT,
    COL_SLAB_RIGHT,
    COL_SPIKE_TOP,
    COL_SPIKE_BOTTOM,
    COL_SPIKE_LEFT,
    COL_SPIKE_RIGHT,
    COL_SMALL_SPIKE_TOP,
    COL_SMALL_SPIKE_BOTTOM,
    COL_GROUND_SPIKE_TOP,
    COL_GROUND_SPIKE_BOTTOM
} gd_col_type_t;

typedef enum {
    OBJ_NONE = 0,
    OBJ_SHIP_PORTAL,
    OBJ_CUBE_PORTAL,
    OBJ_COL_TRIGGER,
    OBJ_YELLOW_ORB,
    OBJ_YELLOW_PAD,
    OBJ_BLUE_GRAV_PORTAL,
    OBJ_YELLOW_GRAV_PORTAL,
    OBJ_SPIKE_V,
    OBJ_SPIKE_H,
    OBJ_HALF_SPIKE_V,
    OBJ_GROUND_SPIKE_V,
    OBJ_BLOCK_SPR,
    OBJ_SLAB_SPR,
    OBJ_COIN,
    OBJ_DECOR
} gd_obj_type_t;

typedef enum {
    COL_CH_BG     = 0,
    COL_CH_GROUND = 1,
    COL_CH_OBJ    = 2,
    COL_CH_COUNT  = 3
} gd_color_ch_t;

typedef enum {
    SCREEN_TITLE = 0,
    SCREEN_LEVEL_SELECT,
    SCREEN_PLAYING,
    SCREEN_PAUSED,
    SCREEN_COMPLETE
} gd_screen_t;

typedef enum {
    TRACK_MENU = 0,
    TRACK_PRACTICE,
    TRACK_STEREOMADNESS,
    TRACK_DRYOUT,
    TRACK_JUMPER,
    TRACK_COUNT
} gd_track_id_t;

typedef enum {
    SFX_LEVEL_ENTER = 0,
    SFX_EXPLOSION,
    SFX_LEVEL_COMPLETE,
    SFX_LEVEL_EXIT,
    SFX_COUNT
} gd_sfx_id_t;

/* ==========================================================================
 * Shared Runtime Data Structures
 * ========================================================================== */
typedef struct {
    bool    jump_held;      /* PA0 Blue User Button state (gameplay jump/fly only) */
    bool    jump_pressed;   /* Rising edge of jump_held */
    bool    touch_down;     /* Raw resistive touch active */
    bool    touch_pressed;  /* Touch rising edge */
    bool    touch_released; /* Touch falling edge */
    int16_t touch_x;        /* 0..319 in active orientation */
    int16_t touch_y;        /* 0..239 in active orientation */
} gd_input_t;

typedef struct {
    q16_t         x;
    q16_t         y;
    q16_t         vx;
    q16_t         vy;
    uint8_t       width_px;
    uint8_t       height_px;
    gd_gamemode_t gamemode;
    gd_gravity_t  gravity;
    uint16_t      rot_deg16;
    bool          on_floor;
    bool          falling;
    uint8_t       disable_jump_frames;
    gd_orb_buf_t  orb_buf;
    bool          dead;
    uint8_t       death_timer;
    bool          complete;
} gd_player_t;

typedef struct {
    uint16_t current;       /* RGB565 */
    uint16_t start;         /* RGB565 */
    uint16_t target;        /* RGB565 */
    uint16_t total_frames;
    uint16_t elapsed_frames;
    bool     active;
} gd_color_state_t;

typedef struct {
    uint8_t  normal_pct[GD_LEVEL_COUNT];
    uint8_t  practice_pct[GD_LEVEL_COUNT];
    uint8_t  coins_mask[GD_LEVEL_COUNT]; /* 3 bits per level (0..7) */
    bool     flip180;                    /* false = 90 CCW (USB LEFT) */
} gd_save_data_t;

#ifdef __cplusplus
}
#endif

#endif /* GD_TYPES_H */
