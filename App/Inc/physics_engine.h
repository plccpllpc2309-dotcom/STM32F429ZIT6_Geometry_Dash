#ifndef PHYSICS_ENGINE_H
#define PHYSICS_ENGINE_H

#include "gd_types.h"
#include "level_data.h"

#ifdef __cplusplus
extern "C" {
#endif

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

/**
 * @brief Reset world and player state for level_id from 0% (or restore latest
 *        checkpoint if practice_mode && checkpoint_count > 0).
 */
void Physics_InitRun(uint8_t level_id, bool practice_mode, bool full_reset);

/**
 * @brief Advance physics, 4-substep collision, portals, pads, orbs, coins,
 *        color triggers, and camera by one 60 Hz frame.
 */
void Physics_StepFrame(const gd_input_t *in);

/**
 * @brief Return read-only pointer to current world/player/camera/color state.
 */
const gd_world_state_t *Physics_GetState(void);

/**
 * @brief Compute integer completion percentage (0..100) for current run.
 */
uint8_t Physics_GetProgressPct(void);

/**
 * @brief Practice Mode checkpoint stack operations.
 */
bool Physics_PlaceCheckpoint(void);
bool Physics_DeleteLastCheckpoint(void);
void Physics_ClearCheckpoints(void);
uint8_t Physics_GetCheckpointCount(void);
const gd_checkpoint_t *Physics_GetCheckpoint(uint8_t idx);

/**
 * @brief Render current world (background, ground, l2/l1 tiles, objects,
 *        checkpoints, player, death particles) into Display_GetCanvas().
 */
void Physics_RenderWorld(void);

#ifdef __cplusplus
}
#endif

#endif /* PHYSICS_ENGINE_H */
