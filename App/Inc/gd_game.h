#ifndef GD_GAME_H
#define GD_GAME_H

#include "gd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ==========================================================================
 * Level Data Structures & API
 * ========================================================================== */
typedef struct {
    uint16_t x_px;
    uint16_t y_px;
    uint8_t  type;    /* gd_obj_type_t */
    uint8_t  flags;   /* bit0:hflip, bit1:vflip, bit2:touch_trig, bits3..5:channel */
    uint16_t param_a; /* graphic id OR target RGB565 */
    uint16_t param_b; /* duration frames OR coin index 0..2 */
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

uint8_t                Level_GetCount(void);
const gd_level_meta_t *Level_GetMeta(uint8_t level_id);
void                   Level_Load(uint8_t level_id);
uint16_t               Level_GetTile(uint8_t layer, int32_t tx, int32_t ty);
gd_col_type_t          Level_GetTileCollision(uint16_t metatile_id);

/* ==========================================================================
 * Physics Engine & World Renderer
 * ========================================================================== */
typedef struct {
    gd_player_t      player;
    q16_t            cam_x;
    q16_t            cam_y;
    gd_color_state_t colors[COL_CH_COUNT];
    uint16_t         next_obj_idx;
    uint8_t          run_coins_mask;
} gd_checkpoint_t;

typedef struct {
    gd_player_t      player;
    q16_t            cam_x;
    q16_t            cam_y;
    gd_color_state_t colors[COL_CH_COUNT];
    uint8_t          level_id;
    uint16_t         attempt_count;
    bool             practice_mode;
    uint8_t          run_coins_mask;
    uint8_t          checkpoint_count;
} gd_world_state_t;

void                    Physics_InitRun(uint8_t level_id, bool practice_mode, bool full_reset);
void                    Physics_StepFrame(const gd_input_t *in);
const gd_world_state_t *Physics_GetState(void);
uint8_t                 Physics_GetProgressPct(void);
bool                    Physics_PlaceCheckpoint(void);
bool                    Physics_DeleteLastCheckpoint(void);
void                    Physics_ClearCheckpoints(void);
uint8_t                 Physics_GetCheckpointCount(void);
const gd_checkpoint_t  *Physics_GetCheckpoint(uint8_t idx);
void                    Physics_RenderWorld(void);

/* ==========================================================================
 * UI Screens & Frame Orchestrator
 * ========================================================================== */
void        UI_Init(void);
void        UI_RunFrame(void);
gd_screen_t UI_GetScreen(void);

#ifdef __cplusplus
}
#endif

#endif /* GD_GAME_H */
