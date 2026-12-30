#include "gd_platform.h"

#include <stddef.h>
#include <string.h>

#include "main.h"
#include "ili9341.h"
#include "stmpe811.h"


/* ==========================================================================
 * Section 1: Platform HAL (LTDC, ILI9341, STMPE811 I2C3, DWT, PA0)
 * ========================================================================== */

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


/* ==========================================================================
 * Section 2: Display Driver (320x240 SRAM Canvas & SDRAM Rotation Swap)
 * ========================================================================== */

#define GD_COLOR_KEY_MAGENTA  0xF81FU

/* 320x240 RGB565 working canvas MUST reside in Main SRAM (0x20000000). */
static uint16_t g_canvas[GD_SCREEN_H][GD_SCREEN_W] __attribute__((aligned(4)));
static bool     g_flip180   = false;
static uint8_t  g_front_buf = 0U; /* 0 = FB0 active on LTDC, draw next into FB1 */

/* Crisp 8x8 ASCII font (0x20..0x7E), MSB = leftmost pixel (bit 7..0). */
static const uint8_t s_font8x8[95][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* 0x20 ' ' */
    {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00}, /* 0x21 '!' */
    {0x66,0x66,0x24,0x00,0x00,0x00,0x00,0x00}, /* 0x22 '"' */
    {0x6C,0x6C,0xFE,0x6C,0xFE,0x6C,0x6C,0x00}, /* 0x23 '#' */
    {0x18,0x3E,0x60,0x3C,0x06,0x7C,0x18,0x00}, /* 0x24 '$' */
    {0x00,0xC6,0xCC,0x18,0x30,0x66,0xC6,0x00}, /* 0x25 '%' */
    {0x38,0x6C,0x38,0x76,0xDC,0xCC,0x76,0x00}, /* 0x26 '&' */
    {0x18,0x18,0x30,0x00,0x00,0x00,0x00,0x00}, /* 0x27 ''' */
    {0x0C,0x18,0x30,0x30,0x30,0x18,0x0C,0x00}, /* 0x28 '(' */
    {0x30,0x18,0x0C,0x0C,0x0C,0x18,0x30,0x00}, /* 0x29 ')' */
    {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, /* 0x2A '*' */
    {0x00,0x18,0x18,0x7E,0x18,0x18,0x00,0x00}, /* 0x2B '+' */
    {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30}, /* 0x2C ',' */
    {0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00}, /* 0x2D '-' */
    {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00}, /* 0x2E '.' */
    {0x06,0x0C,0x18,0x30,0x60,0xC0,0x80,0x00}, /* 0x2F '/' */
    {0x7C,0xC6,0xCE,0xDE,0xF6,0xE6,0x7C,0x00}, /* 0x30 '0' */
    {0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0x00}, /* 0x31 '1' */
    {0x7C,0xC6,0x06,0x1C,0x30,0x60,0xFE,0x00}, /* 0x32 '2' */
    {0x7C,0xC6,0x06,0x3C,0x06,0xC6,0x7C,0x00}, /* 0x33 '3' */
    {0x1C,0x3C,0x6C,0xCC,0xFE,0x0C,0x0C,0x00}, /* 0x34 '4' */
    {0xFE,0xC0,0xFC,0x06,0x06,0xC6,0x7C,0x00}, /* 0x35 '5' */
    {0x3C,0x60,0xC0,0xFC,0xC6,0xC6,0x7C,0x00}, /* 0x36 '6' */
    {0xFE,0xC6,0x0C,0x18,0x30,0x30,0x30,0x00}, /* 0x37 '7' */
    {0x7C,0xC6,0xC6,0x7C,0xC6,0xC6,0x7C,0x00}, /* 0x38 '8' */
    {0x7C,0xC6,0xC6,0x7E,0x06,0x0C,0x78,0x00}, /* 0x39 '9' */
    {0x00,0x18,0x18,0x00,0x00,0x18,0x18,0x00}, /* 0x3A ':' */
    {0x00,0x18,0x18,0x00,0x00,0x18,0x18,0x30}, /* 0x3B ';' */
    {0x0C,0x18,0x30,0x60,0x30,0x18,0x0C,0x00}, /* 0x3C '<' */
    {0x00,0x00,0x7E,0x00,0x7E,0x00,0x00,0x00}, /* 0x3D '=' */
    {0x60,0x30,0x18,0x0C,0x18,0x30,0x60,0x00}, /* 0x3E '>' */
    {0x7C,0xC6,0x0C,0x18,0x18,0x00,0x18,0x00}, /* 0x3F '?' */
    {0x7C,0xC6,0xDE,0xDE,0xDC,0xC0,0x7C,0x00}, /* 0x40 '@' */
    {0x38,0x6C,0xC6,0xC6,0xFE,0xC6,0xC6,0x00}, /* 0x41 'A' */
    {0xFC,0xC6,0xC6,0xFC,0xC6,0xC6,0xFC,0x00}, /* 0x42 'B' */
    {0x7C,0xC6,0xC0,0xC0,0xC0,0xC6,0x7C,0x00}, /* 0x43 'C' */
    {0xF8,0xCC,0xC6,0xC6,0xC6,0xCC,0xF8,0x00}, /* 0x44 'D' */
    {0xFE,0xC0,0xC0,0xF8,0xC0,0xC0,0xFE,0x00}, /* 0x45 'E' */
    {0xFE,0xC0,0xC0,0xF8,0xC0,0xC0,0xC0,0x00}, /* 0x46 'F' */
    {0x7C,0xC6,0xC0,0xCE,0xC6,0xC6,0x7E,0x00}, /* 0x47 'G' */
    {0xC6,0xC6,0xC6,0xFE,0xC6,0xC6,0xC6,0x00}, /* 0x48 'H' */
    {0x7E,0x18,0x18,0x18,0x18,0x18,0x7E,0x00}, /* 0x49 'I' */
    {0x1E,0x06,0x06,0x06,0xC6,0xC6,0x7C,0x00}, /* 0x4A 'J' */
    {0xC6,0xCC,0xD8,0xF0,0xD8,0xCC,0xC6,0x00}, /* 0x4B 'K' */
    {0xC0,0xC0,0xC0,0xC0,0xC0,0xC0,0xFE,0x00}, /* 0x4C 'L' */
    {0xC6,0xEE,0xFE,0xD6,0xC6,0xC6,0xC6,0x00}, /* 0x4D 'M' */
    {0xC6,0xE6,0xF6,0xDE,0xCE,0xC6,0xC6,0x00}, /* 0x4E 'N' */
    {0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00}, /* 0x4F 'O' */
    {0xFC,0xC6,0xC6,0xFC,0xC0,0xC0,0xC0,0x00}, /* 0x50 'P' */
    {0x7C,0xC6,0xC6,0xC6,0xD6,0xCC,0x76,0x00}, /* 0x51 'Q' */
    {0xFC,0xC6,0xC6,0xFC,0xD8,0xCC,0xC6,0x00}, /* 0x52 'R' */
    {0x7C,0xC6,0xC0,0x7C,0x06,0xC6,0x7C,0x00}, /* 0x53 'S' */
    {0xFE,0x18,0x18,0x18,0x18,0x18,0x18,0x00}, /* 0x54 'T' */
    {0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00}, /* 0x55 'U' */
    {0xC6,0xC6,0xC6,0xC6,0x6C,0x38,0x10,0x00}, /* 0x56 'V' */
    {0xC6,0xC6,0xC6,0xD6,0xFE,0xEE,0xC6,0x00}, /* 0x57 'W' */
    {0xC6,0xC6,0x6C,0x38,0x6C,0xC6,0xC6,0x00}, /* 0x58 'X' */
    {0xC6,0xC6,0x6C,0x38,0x18,0x18,0x18,0x00}, /* 0x59 'Y' */
    {0xFE,0x06,0x0C,0x18,0x30,0x60,0xFE,0x00}, /* 0x5A 'Z' */
    {0x3C,0x30,0x30,0x30,0x30,0x30,0x3C,0x00}, /* 0x5B '[' */
    {0xC0,0x60,0x30,0x18,0x0C,0x06,0x02,0x00}, /* 0x5C '\' */
    {0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0x00}, /* 0x5D ']' */
    {0x10,0x38,0x6C,0xC6,0x00,0x00,0x00,0x00}, /* 0x5E '^' */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF}, /* 0x5F '_' */
    {0x30,0x18,0x0C,0x00,0x00,0x00,0x00,0x00}, /* 0x60 '`' */
    {0x00,0x00,0x78,0x0C,0x7C,0xCC,0x76,0x00}, /* 0x61 'a' */
    {0xC0,0xC0,0xDC,0xE6,0xC6,0xC6,0xDC,0x00}, /* 0x62 'b' */
    {0x00,0x00,0x7C,0xC6,0xC0,0xC6,0x7C,0x00}, /* 0x63 'c' */
    {0x06,0x06,0x76,0xCE,0xC6,0xC6,0x7E,0x00}, /* 0x64 'd' */
    {0x00,0x00,0x7C,0xC6,0xFE,0xC0,0x7C,0x00}, /* 0x65 'e' */
    {0x1C,0x30,0x7C,0x30,0x30,0x30,0x30,0x00}, /* 0x66 'f' */
    {0x00,0x00,0x76,0xCE,0xC6,0x7E,0x06,0x7C}, /* 0x67 'g' */
    {0xC0,0xC0,0xDC,0xE6,0xC6,0xC6,0xC6,0x00}, /* 0x68 'h' */
    {0x18,0x00,0x38,0x18,0x18,0x18,0x3C,0x00}, /* 0x69 'i' */
    {0x0C,0x00,0x1C,0x0C,0x0C,0xCC,0xCC,0x78}, /* 0x6A 'j' */
    {0xC0,0xC0,0xCC,0xD8,0xF0,0xD8,0xCC,0x00}, /* 0x6B 'k' */
    {0x38,0x18,0x18,0x18,0x18,0x18,0x3C,0x00}, /* 0x6C 'l' */
    {0x00,0x00,0xEC,0xFE,0xD6,0xC6,0xC6,0x00}, /* 0x6D 'm' */
    {0x00,0x00,0xDC,0xE6,0xC6,0xC6,0xC6,0x00}, /* 0x6E 'n' */
    {0x00,0x00,0x7C,0xC6,0xC6,0xC6,0x7C,0x00}, /* 0x6F 'o' */
    {0x00,0x00,0xDC,0xE6,0xC6,0xFC,0xC0,0xC0}, /* 0x70 'p' */
    {0x00,0x00,0x76,0xCE,0xC6,0x7E,0x06,0x06}, /* 0x71 'q' */
    {0x00,0x00,0xDC,0xE6,0xC0,0xC0,0xC0,0x00}, /* 0x72 'r' */
    {0x00,0x00,0x7C,0xC0,0x7C,0x06,0xFC,0x00}, /* 0x73 's' */
    {0x30,0x30,0x7C,0x30,0x30,0x34,0x18,0x00}, /* 0x74 't' */
    {0x00,0x00,0xC6,0xC6,0xC6,0xC6,0x7E,0x00}, /* 0x75 'u' */
    {0x00,0x00,0xC6,0xC6,0x6C,0x38,0x10,0x00}, /* 0x76 'v' */
    {0x00,0x00,0xC6,0xC6,0xD6,0xFE,0x6C,0x00}, /* 0x77 'w' */
    {0x00,0x00,0xC6,0x6C,0x38,0x6C,0xC6,0x00}, /* 0x78 'x' */
    {0x00,0x00,0xC6,0xC6,0x7E,0x06,0xC6,0x7C}, /* 0x79 'y' */
    {0x00,0x00,0xFE,0x0C,0x38,0x60,0xFE,0x00}, /* 0x7A 'z' */
    {0x0E,0x18,0x18,0x70,0x18,0x18,0x0E,0x00}, /* 0x7B '{' */
    {0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x00}, /* 0x7C '|' */
    {0x70,0x18,0x18,0x0E,0x18,0x18,0x70,0x00}, /* 0x7D '}' */
    {0x76,0xDC,0x00,0x00,0x00,0x00,0x00,0x00}  /* 0x7E '~' */
};

/* Q14 quarter-wave sine LUT (sin(0..pi/2) * 16384), 65 entries for clean 256-step lookup. */
static const int16_t s_sin_q14_quarter[65] = {
        0,   402,   804,  1205,  1606,  2005,  2404,  2801,
     3196,  3590,  3981,  4370,  4756,  5139,  5520,  5897,
     6270,  6639,  7005,  7366,  7723,  8076,  8423,  8765,
     9102,  9434,  9760, 10080, 10394, 10702, 11003, 11297,
    11585, 11866, 12140, 12406, 12665, 12916, 13160, 13395,
    13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978,
    15137, 15286, 15426, 15557, 15679, 15791, 15893, 15986,
    16069, 16143, 16207, 16261, 16305, 16340, 16364, 16379,
    16384
};

static int32_t Display_SinQ14(uint8_t idx256)
{
    uint8_t q = idx256 & 0x3FU;
    switch (idx256 >> 6) {
        case 0: return  s_sin_q14_quarter[q];
        case 1: return  s_sin_q14_quarter[64U - q];
        case 2: return -s_sin_q14_quarter[q];
        default: return -s_sin_q14_quarter[64U - q];
    }
}

static void Display_ZeroSdramBuf(uint32_t addr)
{
    volatile uint32_t *p = (volatile uint32_t *)addr;
    uint32_t words = (GD_LCD_PHYS_W * GD_LCD_PHYS_H * 2U) / 4U;

    for (uint32_t i = 0U; i < words; i++) {
        p[i] = 0U;
    }
}

void Display_Init(void)
{
    g_flip180   = false;
    g_front_buf = 0U;

    Display_Clear(0x0000U);
    Display_ZeroSdramBuf(GD_SDRAM_FB0_ADDR);
    Display_ZeroSdramBuf(GD_SDRAM_FB1_ADDR);
    Platform_SetLTDCBufferAddress(GD_SDRAM_FB0_ADDR);
}

void Display_SetOrientation(bool flip180)
{
    g_flip180 = flip180;
}

bool Display_GetOrientation(void)
{
    return g_flip180;
}

uint16_t *Display_GetCanvas(void)
{
    return &g_canvas[0][0];
}

void Display_Clear(uint16_t rgb565)
{
    uint32_t  pair = ((uint32_t)rgb565 << 16) | (uint32_t)rgb565;
    uint32_t *dst  = (uint32_t *)&g_canvas[0][0];
    uint32_t  n    = (GD_SCREEN_W * GD_SCREEN_H) / 2U;

    for (uint32_t i = 0U; i < n; i++) {
        dst[i] = pair;
    }
}

void Display_FillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t rgb565)
{
    int32_t x0 = x;
    int32_t y0 = y;
    int32_t x1 = (int32_t)x + (int32_t)w;
    int32_t y1 = (int32_t)y + (int32_t)h;

    if ((w <= 0) || (h <= 0)) {
        return;
    }
    if (x0 < 0) { x0 = 0; }
    if (y0 < 0) { y0 = 0; }
    if (x1 > (int32_t)GD_SCREEN_W) { x1 = (int32_t)GD_SCREEN_W; }
    if (y1 > (int32_t)GD_SCREEN_H) { y1 = (int32_t)GD_SCREEN_H; }
    if ((x0 >= x1) || (y0 >= y1)) {
        return;
    }

    for (int32_t row = y0; row < y1; row++) {
        uint16_t *dst = &g_canvas[row][x0];
        int32_t   cnt = x1 - x0;
        for (int32_t i = 0; i < cnt; i++) {
            dst[i] = rgb565;
        }
    }
}

void Display_DrawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t rgb565)
{
    if ((w <= 0) || (h <= 0)) {
        return;
    }
    Display_FillRect(x, y, w, 1, rgb565);
    Display_FillRect(x, y + h - 1, w, 1, rgb565);
    Display_FillRect(x, y, 1, h, rgb565);
    Display_FillRect(x + w - 1, y, 1, h, rgb565);
}

void Display_FillRectBlend(int16_t x, int16_t y, int16_t w, int16_t h,
                           uint16_t rgb565, uint8_t alpha_0_to_31)
{
    int32_t x0 = x;
    int32_t y0 = y;
    int32_t x1 = (int32_t)x + (int32_t)w;
    int32_t y1 = (int32_t)y + (int32_t)h;
    uint32_t a = (alpha_0_to_31 > 31U) ? 31U : alpha_0_to_31;
    uint32_t inv_a = 31U - a;
    uint32_t sr = (rgb565 >> 11) & 0x1FU;
    uint32_t sg = (rgb565 >> 5)  & 0x3FU;
    uint32_t sb =  rgb565        & 0x1FU;

    if ((w <= 0) || (h <= 0) || (a == 0U)) {
        return;
    }
    if (a == 31U) {
        Display_FillRect(x, y, w, h, rgb565);
        return;
    }
    if (x0 < 0) { x0 = 0; }
    if (y0 < 0) { y0 = 0; }
    if (x1 > (int32_t)GD_SCREEN_W) { x1 = (int32_t)GD_SCREEN_W; }
    if (y1 > (int32_t)GD_SCREEN_H) { y1 = (int32_t)GD_SCREEN_H; }
    if ((x0 >= x1) || (y0 >= y1)) {
        return;
    }

    for (int32_t row = y0; row < y1; row++) {
        uint16_t *dst = &g_canvas[row][0];
        for (int32_t col = x0; col < x1; col++) {
            uint16_t bg = dst[col];
            uint32_t dr = ((bg >> 11) & 0x1FU) * inv_a + sr * a;
            uint32_t dg = ((bg >> 5)  & 0x3FU) * inv_a + sg * a;
            uint32_t db = ( bg        & 0x1FU) * inv_a + sb * a;
            dst[col] = (uint16_t)(((dr / 31U) << 11) | ((dg / 31U) << 5) | (db / 31U));
        }
    }
}

void Display_BlitSprite(int16_t x, int16_t y, uint16_t w, int16_t h,
                        const uint16_t *pixels, bool hflip, bool vflip, bool use_colorkey)
{
    int32_t sx0 = 0;
    int32_t sy0 = 0;
    int32_t sx1 = (int32_t)w;
    int32_t sy1 = (int32_t)h;

    if ((pixels == NULL) || (w == 0U) || (h <= 0)) {
        return;
    }
    if (x < 0) { sx0 = -x; }
    if (y < 0) { sy0 = -y; }
    if ((x + sx1) > (int32_t)GD_SCREEN_W) { sx1 = (int32_t)GD_SCREEN_W - x; }
    if ((y + sy1) > (int32_t)GD_SCREEN_H) { sy1 = (int32_t)GD_SCREEN_H - y; }
    if ((sx0 >= sx1) || (sy0 >= sy1)) {
        return;
    }

    for (int32_t py = sy0; py < sy1; py++) {
        int32_t   src_y   = vflip ? ((int32_t)h - 1 - py) : py;
        uint16_t *dst_row = &g_canvas[y + py][x];
        const uint16_t *src_row = &pixels[src_y * (int32_t)w];

        for (int32_t px = sx0; px < sx1; px++) {
            int32_t  src_x = hflip ? ((int32_t)w - 1 - px) : px;
            uint16_t color = src_row[src_x];
            if (!use_colorkey || (color != GD_COLOR_KEY_MAGENTA)) {
                dst_row[px] = color;
            }
        }
    }
}

void Display_BlitSpriteRotated(int16_t cx, int16_t cy, uint16_t w, uint16_t h,
                               const uint16_t *pixels, uint16_t angle_deg16, bool vflip)
{
    uint8_t idx = (uint8_t)(angle_deg16 >> 8);
    int32_t s   = Display_SinQ14(idx);
    int32_t c   = Display_SinQ14((uint8_t)(idx + 64U));
    int32_t hw  = (int32_t)w / 2;
    int32_t hh  = (int32_t)h / 2;
    int32_t rad = (hw > hh ? hw : hh) + 2;

    if ((pixels == NULL) || (w == 0U) || (h == 0U)) {
        return;
    }

    for (int32_t dy = -rad; dy <= rad; dy++) {
        int32_t screen_y = (int32_t)cy + dy;
        if ((screen_y < 0) || (screen_y >= (int32_t)GD_SCREEN_H)) {
            continue;
        }
        for (int32_t dx = -rad; dx <= rad; dx++) {
            int32_t screen_x = (int32_t)cx + dx;
            if ((screen_x < 0) || (screen_x >= (int32_t)GD_SCREEN_W)) {
                continue;
            }
            /* Inverse rotation maps destination pixel back into source texel space. */
            int32_t u = ((dx * c + dy * s) >> 14) + hw;
            int32_t v = ((-dx * s + dy * c) >> 14) + hh;
            if ((u >= 0) && (u < (int32_t)w) && (v >= 0) && (v < (int32_t)h)) {
                int32_t  src_v = vflip ? ((int32_t)h - 1 - v) : v;
                uint16_t color = pixels[src_v * (int32_t)w + u];
                if (color != GD_COLOR_KEY_MAGENTA) {
                    g_canvas[screen_y][screen_x] = color;
                }
            }
        }
    }
}

static void Display_DrawChar(int16_t x, int16_t y, char ch, uint16_t rgb565, uint8_t scale)
{
    uint8_t idx;
    const uint8_t *glyph;

    if ((ch < ' ') || (ch > '~')) {
        ch = '?';
    }
    idx   = (uint8_t)(ch - ' ');
    glyph = s_font8x8[idx];

    for (uint8_t row = 0U; row < 8U; row++) {
        uint8_t bits = glyph[row];
        if (bits == 0U) {
            continue;
        }
        for (uint8_t col = 0U; col < 8U; col++) {
            if ((bits & (uint8_t)(0x80U >> col)) != 0U) {
                int16_t px = (int16_t)(x + (int16_t)col * (int16_t)scale);
                int16_t py = (int16_t)(y + (int16_t)row * (int16_t)scale);
                if (scale == 1U) {
                    if ((px >= 0) && (px < (int16_t)GD_SCREEN_W) &&
                        (py >= 0) && (py < (int16_t)GD_SCREEN_H)) {
                        g_canvas[py][px] = rgb565;
                    }
                } else {
                    Display_FillRect(px, py, (int16_t)scale, (int16_t)scale, rgb565);
                }
            }
        }
    }
}

void Display_DrawText(int16_t x, int16_t y, const char *str, uint16_t rgb565, uint8_t scale)
{
    int16_t cursor_x = x;
    uint8_t sc = (scale == 0U) ? 1U : scale;
    int16_t step = (int16_t)(8 * (int16_t)sc);

    if (str == NULL) {
        return;
    }
    while (*str != '\0') {
        if (*str == '\n') {
            cursor_x = x;
            y = (int16_t)(y + step);
        } else {
            Display_DrawChar(cursor_x, y, *str, rgb565, sc);
            cursor_x = (int16_t)(cursor_x + step);
        }
        str++;
    }
}

void Display_Present(void)
{
    uint32_t next_addr = (g_front_buf == 0U) ? GD_SDRAM_FB1_ADDR : GD_SDRAM_FB0_ADDR;
    volatile uint32_t *dst32 = (volatile uint32_t *)next_addr;

    if (!g_flip180) {
        /* 90 deg CCW (Mini-USB on LEFT): px = 239 - ly, py = lx */
        for (uint32_t py = 0U; py < GD_LCD_PHYS_H; py++) {
            uint32_t lx = py;
            for (uint32_t px = 0U; px < GD_LCD_PHYS_W; px += 2U) {
                uint32_t p0 = g_canvas[239U - px][lx];
                uint32_t p1 = g_canvas[238U - px][lx];
                *dst32++ = (p1 << 16) | p0;
            }
        }
    } else {
        /* 90 deg CW (Mini-USB on RIGHT): px = ly, py = 319 - lx */
        for (uint32_t py = 0U; py < GD_LCD_PHYS_H; py++) {
            uint32_t lx = 319U - py;
            for (uint32_t px = 0U; px < GD_LCD_PHYS_W; px += 2U) {
                uint32_t p0 = g_canvas[px][lx];
                uint32_t p1 = g_canvas[px + 1U][lx];
                *dst32++ = (p1 << 16) | p0;
            }
        }
    }

    __DSB();
    Platform_SetLTDCBufferAddress(next_addr);
    g_front_buf ^= 1U;
}


/* ==========================================================================
 * Section 3: Input Driver (PA0 Button & STMPE811 Resistive Touch)
 * ========================================================================== */

#define GD_TS_I2C_ADDR  0x82U

static bool     g_ts_ready       = false;
static bool     g_prev_jump      = false;
static bool     g_prev_touch     = false;
static int16_t  g_last_tx        = 0;
static int16_t  g_last_ty        = 0;
static uint16_t g_last_raw_x     = 0U;
static uint16_t g_last_raw_y     = 0U;

/**
 * @brief Convert raw 12-bit STMPE811 coordinates (ISC-RevD STM32F429I-DISC1)
 *        into active 320x240 landscape pixel coordinates.
 */
static void Input_MapRawToLandscape(uint16_t raw_x, uint16_t raw_y,
                                    int16_t *out_lx, int16_t *out_ly)
{
    int32_t y_corr;
    int32_t x_corr;
    int32_t px;
    int32_t py;
    int32_t lx;
    int32_t ly;

    /* Clamp and scale STMPE811 Y to physical portrait Y (0..319). */
    y_corr = (int32_t)raw_y;
    if (y_corr > 3700) {
        y_corr = 3700;
    } else if (y_corr < 180) {
        y_corr = 180;
    }
    py = (3700 - y_corr) / 11;
    if (py < 0) {
        py = 0;
    } else if (py >= (int32_t)GD_LCD_PHYS_H) {
        py = (int32_t)GD_LCD_PHYS_H - 1;
    }

    /* Scale STMPE811 X to physical portrait X (0..239). */
    x_corr = (raw_x <= 3000U) ? (3870 - (int32_t)raw_x) : (3800 - (int32_t)raw_x);
    px = x_corr / 15;
    if (px < 0) {
        px = 0;
    } else if (px >= (int32_t)GD_LCD_PHYS_W) {
        px = (int32_t)GD_LCD_PHYS_W - 1;
    }

    if (!Display_GetOrientation()) {
        /* 90 deg CCW (Mini-USB on LEFT): lx = py, ly = 239 - px */
        lx = py;
        ly = ((int32_t)GD_SCREEN_H - 1) - px;
    } else {
        /* 90 deg CW (Mini-USB on RIGHT): lx = 319 - py, ly = px */
        lx = ((int32_t)GD_SCREEN_W - 1) - py;
        ly = px;
    }

    *out_lx = (int16_t)lx;
    *out_ly = (int16_t)ly;
}

void Input_Init(void)
{
    uint16_t chip_id;

    g_prev_jump  = false;
    g_prev_touch = false;
    g_last_tx    = 0;
    g_last_ty    = 0;
    g_last_raw_x = 0U;
    g_last_raw_y = 0U;
    g_ts_ready   = false;

    chip_id = stmpe811_ts_drv.ReadID(GD_TS_I2C_ADDR);
    if (chip_id == STMPE811_ID) {
        stmpe811_ts_drv.Init(GD_TS_I2C_ADDR);
        stmpe811_ts_drv.Start(GD_TS_I2C_ADDR);
        g_ts_ready = true;
    }
}

void Input_Poll(gd_input_t *out, bool hud_consumed)
{
    bool jump_now;
    bool touch_now = false;

    (void)hud_consumed;
    if (out == NULL) {
        return;
    }

    /* Gameplay jump/fly is driven strictly by onboard Blue User Button (PA0). */
    jump_now = Platform_ReadUserButton();
    out->jump_held    = jump_now;
    out->jump_pressed = (jump_now && !g_prev_jump);
    g_prev_jump = jump_now;

    if (g_ts_ready && (stmpe811_ts_drv.DetectTouch(GD_TS_I2C_ADDR) != 0U)) {
        uint16_t rx = 0U;
        uint16_t ry = 0U;
        stmpe811_ts_drv.GetXY(GD_TS_I2C_ADDR, &rx, &ry);
        g_last_raw_x = rx;
        g_last_raw_y = ry;
        Input_MapRawToLandscape(rx, ry, &g_last_tx, &g_last_ty);
        touch_now = true;
    }

    out->touch_down     = touch_now;
    out->touch_pressed  = (touch_now && !g_prev_touch);
    out->touch_released = (!touch_now && g_prev_touch);
    out->touch_x        = g_last_tx;
    out->touch_y        = g_last_ty;
    g_prev_touch = touch_now;
}

bool Input_HitTest(const gd_input_t *in, int16_t x, int16_t y, int16_t w, int16_t h)
{
    if ((in == NULL) || (!in->touch_down)) {
        return false;
    }
    return ((in->touch_x >= x) && (in->touch_x < (x + w)) &&
            (in->touch_y >= y) && (in->touch_y < (y + h)));
}



/* ==========================================================================
 * Section 4: Save Store (RAM Cache; Flash Sector 23 Pending)
 * ========================================================================== */

/**
 * Milestone 1 RAM-backed save cache (Bank 2 Sector 23 Flash persistence
 * will be enabled in Milestone 2 while preserving this exact API).
 */
static gd_save_data_t g_save_cache;
static bool           g_save_ready = false;

void Save_Init(void)
{
    (void)memset(&g_save_cache, 0, sizeof(g_save_cache));
    g_save_cache.flip180 = false;
    g_save_ready         = true;
}

void Save_Get(gd_save_data_t *out)
{
    if (out == NULL) {
        return;
    }
    if (!g_save_ready) {
        Save_Init();
    }
    *out = g_save_cache;
}

bool Save_UpdateProgress(uint8_t level_id, uint8_t best_pct, bool is_practice, uint8_t new_coins_mask)
{
    bool changed = false;

    if (!g_save_ready) {
        Save_Init();
    }
    if (level_id >= GD_LEVEL_COUNT) {
        return false;
    }
    if (best_pct > 100U) {
        best_pct = 100U;
    }

    if (is_practice) {
        if (best_pct > g_save_cache.practice_pct[level_id]) {
            g_save_cache.practice_pct[level_id] = best_pct;
            changed = true;
        }
    } else {
        if (best_pct > g_save_cache.normal_pct[level_id]) {
            g_save_cache.normal_pct[level_id] = best_pct;
            changed = true;
        }
    }

    uint8_t masked = (uint8_t)(new_coins_mask & 0x07U);
    if ((g_save_cache.coins_mask[level_id] | masked) != g_save_cache.coins_mask[level_id]) {
        g_save_cache.coins_mask[level_id] |= masked;
        changed = true;
    }

    return changed;
}

bool Save_SetFlip180(bool flip180)
{
    if (!g_save_ready) {
        Save_Init();
    }
    if (g_save_cache.flip180 == flip180) {
        return false;
    }
    g_save_cache.flip180 = flip180;
    return true;
}


/* ==========================================================================
 * Section 5: Audio Engine Skeleton (Hardware-Agnostic)
 * ========================================================================== */

/**
 * Hardware-Agnostic Audio Engine Skeleton
 *
 * The game loop and physics call the public API (Audio_PlayTrack, Audio_PlaySfx,
 * Audio_SetPaused, Audio_StopTrack, Audio_ServiceMixer). Once the external audio
 * device model is chosen (e.g. PAM8403/LM386 on DAC_OUT2 PA5, I2S DAC, PWM
 * buzzer, or serial MP3 module), replace the backend hooks below without touching
 * gameplay or UI code.
 */

#define GD_AUDIO_BACKEND_NONE  0U
#define GD_AUDIO_BACKEND       GD_AUDIO_BACKEND_NONE

typedef struct {
    bool          initialized;
    gd_track_id_t active_track;
    bool          track_playing;
    bool          track_loop;
    bool          paused;
    gd_sfx_id_t   last_sfx;
    uint32_t      sfx_trigger_count;
    uint32_t      underrun_count;
} gd_audio_state_t;

static gd_audio_state_t g_audio_state = {0};

void Audio_Init(void)
{
    g_audio_state.initialized       = true;
    g_audio_state.active_track      = TRACK_MENU;
    g_audio_state.track_playing     = false;
    g_audio_state.track_loop        = true;
    g_audio_state.paused            = false;
    g_audio_state.last_sfx          = SFX_LEVEL_ENTER;
    g_audio_state.sfx_trigger_count = 0U;
    g_audio_state.underrun_count    = 0U;
}

void Audio_PlayTrack(gd_track_id_t track, bool loop)
{
    if ((uint32_t)track >= (uint32_t)TRACK_COUNT) {
        return;
    }
    g_audio_state.active_track  = track;
    g_audio_state.track_loop    = loop;
    g_audio_state.track_playing = true;
    g_audio_state.paused        = false;
}

void Audio_StopTrack(void)
{
    g_audio_state.track_playing = false;
    g_audio_state.paused        = false;
}

void Audio_SetPaused(bool paused)
{
    g_audio_state.paused = paused;
}

void Audio_PlaySfx(gd_sfx_id_t sfx)
{
    if ((uint32_t)sfx >= (uint32_t)SFX_COUNT) {
        return;
    }
    g_audio_state.last_sfx = sfx;
    g_audio_state.sfx_trigger_count++;
}

void Audio_ServiceMixer(void)
{
    /* No-op while GD_AUDIO_BACKEND == GD_AUDIO_BACKEND_NONE. */
}

void Audio_OnDmaHalfCompleteISR(void)
{
    /* Hook for circular DMA half-transfer interrupt when DAC/I2S backend is enabled. */
}

void Audio_OnDmaFullCompleteISR(void)
{
    /* Hook for circular DMA full-transfer interrupt when DAC/I2S backend is enabled. */
}

uint32_t Audio_GetUnderrunCount(void)
{
    return g_audio_state.underrun_count;
}
