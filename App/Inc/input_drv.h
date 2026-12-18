#ifndef INPUT_DRV_H
#define INPUT_DRV_H

#include "gd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize STMPE811 resistive touch controller and button edge detector.
 */
void Input_Init(void);

/**
 * @brief Sample PA0 and STMPE811 touch controller once per frame, map touch
 *        to active 320x240 landscape coordinates (honoring Display_GetOrientation),
 *        and compute pressed/released edges.
 *
 * @param out             Populated input state for this frame.
 *                        Note: jump_held / jump_pressed reflect PA0 strictly;
 *                        touchscreen is used for menus, pause, and checkpoints.
 * @param hud_consumed    Reserved for UI hit-testing callers.
 */
void Input_Poll(gd_input_t *out, bool hud_consumed);

/**
 * @brief Helper to test if a point falls inside a UI rectangle.
 */
bool Input_HitTest(const gd_input_t *in, int16_t x, int16_t y, int16_t w, int16_t h);

#ifdef __cplusplus
}
#endif

#endif /* INPUT_DRV_H */
