#ifndef UI_SCREENS_H
#define UI_SCREENS_H

#include "gd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize UI state machine, apply saved flip180 orientation,
 *        and start MENU.xm on Title screen.
 */
void UI_Init(void);

/**
 * @brief Run one 60 Hz frame of UI / Gameplay orchestration:
 *        polls inputs (respecting HUD button zones), steps physics or menu state,
 *        renders active screen to SRAM canvas, and calls Display_Present().
 */
void UI_RunFrame(void);

/**
 * @brief Return current active UI screen state.
 */
gd_screen_t UI_GetScreen(void);

#ifdef __cplusplus
}
#endif

#endif /* UI_SCREENS_H */
