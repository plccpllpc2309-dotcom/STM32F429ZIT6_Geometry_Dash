#include "platform_hal.h"

#include "main.h"
#include "dac.h"
#include "dma.h"
#include "dma2d.h"
#include "fmc.h"
#include "gpio.h"
#include "i2c.h"
#include "ltdc.h"
#include "spi.h"
#include "tim.h"

#include "ili9341.h"
#include "stmpe811.h"

/* Active LTDC line interrupt coordinate:
 * VSYNC(2) + VBP(2) + Active(320) = 324 -> line 323 triggers at bottom of active frame. */
#define GD_LTDC_VSYNC_LINE  323U
#define GD_BUS_TIMEOUT_MS   50U

static volatile bool     g_vsync_pending = false;
static volatile uint32_t g_vsync_count   = 0U;
static bool              g_lcd_io_ready  = false;

/**
 * @brief Ensure the MEMS gyroscope chip-select stays deselected before any LCD SPI5 transfer.
 */
static void Platform_EnsureSpi5ExclusiveForLcd(void)
{
    HAL_GPIO_WritePin(NCS_MEMS_SPI_GPIO_Port, NCS_MEMS_SPI_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(RDX_GPIO_Port, RDX_Pin, GPIO_PIN_SET);
}

/* ==========================================================================
 * ST BSP ILI9341 SPI5 Link Callbacks
 * ========================================================================== */

void LCD_IO_Init(void)
{
    if (!g_lcd_io_ready) {
        g_lcd_io_ready = true;
        Platform_EnsureSpi5ExclusiveForLcd();
        HAL_GPIO_WritePin(CSX_GPIO_Port, CSX_Pin, GPIO_PIN_SET);
        HAL_GPIO_WritePin(WRX_DCX_GPIO_Port, WRX_DCX_Pin, GPIO_PIN_SET);
    }
}

void LCD_IO_WriteReg(uint8_t Reg)
{
    Platform_EnsureSpi5ExclusiveForLcd();
    HAL_GPIO_WritePin(WRX_DCX_GPIO_Port, WRX_DCX_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(CSX_GPIO_Port, CSX_Pin, GPIO_PIN_RESET);
    (void)HAL_SPI_Transmit(&hspi5, &Reg, 1U, GD_BUS_TIMEOUT_MS);
    HAL_GPIO_WritePin(CSX_GPIO_Port, CSX_Pin, GPIO_PIN_SET);
}

void LCD_IO_WriteData(uint16_t RegValue)
{
    uint8_t byte_val = (uint8_t)(RegValue & 0xFFU);

    Platform_EnsureSpi5ExclusiveForLcd();
    HAL_GPIO_WritePin(WRX_DCX_GPIO_Port, WRX_DCX_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(CSX_GPIO_Port, CSX_Pin, GPIO_PIN_RESET);
    (void)HAL_SPI_Transmit(&hspi5, &byte_val, 1U, GD_BUS_TIMEOUT_MS);
    HAL_GPIO_WritePin(CSX_GPIO_Port, CSX_Pin, GPIO_PIN_SET);
}

uint32_t LCD_IO_ReadData(uint16_t RegValue, uint8_t ReadSize)
{
    uint8_t  reg = (uint8_t)(RegValue & 0xFFU);
    uint8_t  rx[4] = {0U, 0U, 0U, 0U};
    uint32_t result = 0U;
    uint8_t  count = (ReadSize > 4U) ? 4U : ReadSize;

    Platform_EnsureSpi5ExclusiveForLcd();
    HAL_GPIO_WritePin(CSX_GPIO_Port, CSX_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(WRX_DCX_GPIO_Port, WRX_DCX_Pin, GPIO_PIN_RESET);
    (void)HAL_SPI_Transmit(&hspi5, &reg, 1U, GD_BUS_TIMEOUT_MS);
    if (count > 0U) {
        (void)HAL_SPI_Receive(&hspi5, rx, count, GD_BUS_TIMEOUT_MS);
    }
    HAL_GPIO_WritePin(WRX_DCX_GPIO_Port, WRX_DCX_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(CSX_GPIO_Port, CSX_Pin, GPIO_PIN_SET);

    for (uint8_t i = 0U; i < count; i++) {
        result |= ((uint32_t)rx[i]) << (8U * i);
    }
    return result;
}

void LCD_Delay(uint32_t Delay)
{
    HAL_Delay(Delay);
}

/* ==========================================================================
 * ST BSP STMPE811 I2C3 Link Callbacks
 * ========================================================================== */

static void Platform_I2c3Recover(void)
{
    (void)HAL_I2C_DeInit(&hi2c3);
    MX_I2C3_Init();
}

void IOE_Init(void)
{
    if (HAL_I2C_GetState(&hi2c3) == HAL_I2C_STATE_RESET) {
        MX_I2C3_Init();
    }
}

void IOE_ITConfig(void)
{
    /* Touch controller is polled once per 60 Hz frame; interrupts stay disabled. */
}

void IOE_Delay(uint32_t delay)
{
    HAL_Delay(delay);
}

void IOE_Write(uint8_t addr, uint8_t reg, uint8_t value)
{
    if (HAL_I2C_Mem_Write(&hi2c3, addr, reg, I2C_MEMADD_SIZE_8BIT,
                          &value, 1U, GD_BUS_TIMEOUT_MS) != HAL_OK) {
        Platform_I2c3Recover();
    }
}

uint8_t IOE_Read(uint8_t addr, uint8_t reg)
{
    uint8_t value = 0U;

    if (HAL_I2C_Mem_Read(&hi2c3, addr, reg, I2C_MEMADD_SIZE_8BIT,
                         &value, 1U, GD_BUS_TIMEOUT_MS) != HAL_OK) {
        Platform_I2c3Recover();
        return 0U;
    }
    return value;
}

uint16_t IOE_ReadMultiple(uint8_t addr, uint8_t reg, uint8_t *buffer, uint16_t length)
{
    if (HAL_I2C_Mem_Read(&hi2c3, addr, reg, I2C_MEMADD_SIZE_8BIT,
                         buffer, length, GD_BUS_TIMEOUT_MS) != HAL_OK) {
        Platform_I2c3Recover();
        return 1U;
    }
    return 0U;
}

/* ==========================================================================
 * LTDC Line/VSync Hook
 * ========================================================================== */

void HAL_LTDC_LineEventCallback(LTDC_HandleTypeDef *hltdc_ptr)
{
    (void)HAL_LTDC_ProgramLineEvent(hltdc_ptr, GD_LTDC_VSYNC_LINE);
    Platform_OnVSyncISR();
}

void Platform_OnVSyncISR(void)
{
    g_vsync_pending = true;
    g_vsync_count++;
}

/* ==========================================================================
 * Public Platform HAL API
 * ========================================================================== */

void Platform_Init(void)
{
    /* Deselect shared SPI5 peripherals before display initialization. */
    Platform_EnsureSpi5ExclusiveForLcd();
    HAL_GPIO_WritePin(CSX_GPIO_Port, CSX_Pin, GPIO_PIN_SET);

    /* Enable ARM Cortex-M4 DWT cycle counter for microsecond profiling. */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    /* Configure ILI9341 panel controller over SPI5 in RGB+DE interface mode. */
    ili9341_Init();
    ili9341_DisplayOn();

    /* Arm LTDC line event interrupt for deterministic ~59.89 Hz frame pacing. */
    g_vsync_pending = false;
    (void)HAL_LTDC_ProgramLineEvent(&hltdc, GD_LTDC_VSYNC_LINE);
}

void Platform_WaitVSync(void)
{
    uint32_t start_ms = HAL_GetTick();

    while (!g_vsync_pending || ((LTDC->SRCR & LTDC_SRCR_VBR) != 0U)) {
        if ((HAL_GetTick() - start_ms) >= GD_BUS_TIMEOUT_MS) {
            break;
        }
        __WFI();
    }
    g_vsync_pending = false;
}

uint32_t Platform_GetCycles(void)
{
    return DWT->CYCCNT;
}

uint32_t Platform_CyclesToUs(uint32_t cycles)
{
    return cycles / 180U;
}

void Platform_SetLTDCBufferAddress(uint32_t fb_addr)
{
    LTDC_Layer1->CFBAR = fb_addr;
    LTDC->SRCR = LTDC_SRCR_VBR;
}

bool Platform_ReadUserButton(void)
{
    return (HAL_GPIO_ReadPin(B1_GPIO_Port, B1_Pin) == GPIO_PIN_SET);
}
