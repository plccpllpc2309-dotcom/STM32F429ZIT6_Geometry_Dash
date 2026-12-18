TARGET = Project
BUILD_DIR = build

# Default to STM32CubeIDE 2.2.0 bundled ARM GCC if PREFIX is not passed on the command line
CUBE_GCC_DIR ?= C:/ST/STM32CubeIDE_2.2.0/STM32CubeIDE/plugins/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.14.3.rel1.win32_1.0.100.202602081740/tools/bin
PREFIX ?= $(CUBE_GCC_DIR)/arm-none-eabi-

CC   = $(PREFIX)gcc
AS   = $(PREFIX)gcc -x assembler-with-cpp
CP   = $(PREFIX)objcopy
SZ   = $(PREFIX)size

CORE_SRCS   := $(wildcard Core/Src/*.c)
HAL_SRCS    := $(wildcard Drivers/STM32F4xx_HAL_Driver/Src/*.c)
BSP_SRCS    := Drivers/BSP/Components/ili9341/ili9341.c \
               Drivers/BSP/Components/stmpe811/stmpe811.c
APP_SRCS    := $(wildcard App/Src/*.c) $(wildcard App/Assets/*.c)
ASM_SRCS    := Core/Startup/startup_stm32f429zitx.s

C_SOURCES   := $(CORE_SRCS) $(HAL_SRCS) $(BSP_SRCS) $(APP_SRCS)

OBJS := $(addprefix $(BUILD_DIR)/,$(notdir $(C_SOURCES:.c=.o))) \
        $(addprefix $(BUILD_DIR)/,$(notdir $(ASM_SRCS:.s=.o)))

vpath %.c Core/Src Drivers/STM32F4xx_HAL_Driver/Src Drivers/BSP/Components/ili9341 Drivers/BSP/Components/stmpe811 App/Src App/Assets
vpath %.s Core/Startup

MCU = -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard

C_DEFS = -DUSE_HAL_DRIVER -DSTM32F429xx

C_INCLUDES = \
  -ICore/Inc \
  -IApp/Inc \
  -IApp/Assets \
  -IDrivers/STM32F4xx_HAL_Driver/Inc \
  -IDrivers/STM32F4xx_HAL_Driver/Inc/Legacy \
  -IDrivers/CMSIS/Device/ST/STM32F4xx/Include \
  -IDrivers/CMSIS/Include \
  -IDrivers/BSP/Components/Common \
  -IDrivers/BSP/Components/ili9341 \
  -IDrivers/BSP/Components/stmpe811

OPT ?= -O2
CFLAGS = $(MCU) $(C_DEFS) $(C_INCLUDES) $(OPT) -g3 -ffunction-sections -fdata-sections -Wall -Wextra -MMD -MP -MF"$(@:.o=.d)"
ASFLAGS = $(MCU) $(OPT) -g3 -ffunction-sections -fdata-sections

LDSCRIPT = STM32F429ZITX_FLASH.ld
LDFLAGS = $(MCU) -specs=nano.specs -T$(LDSCRIPT) -lc -lm -lnosys \
          -Wl,-Map=$(BUILD_DIR)/$(TARGET).map,--cref -Wl,--gc-sections

all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).hex $(BUILD_DIR)/$(TARGET).bin

$(BUILD_DIR):
	@mkdir "$(BUILD_DIR)"

$(BUILD_DIR)/%.o: %.c Makefile | $(BUILD_DIR)
	$(CC) -c $(CFLAGS) $< -o $@

$(BUILD_DIR)/%.o: %.s Makefile | $(BUILD_DIR)
	$(AS) -c $(ASFLAGS) $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(OBJS) $(LDSCRIPT) Makefile
	$(CC) $(OBJS) $(LDFLAGS) -o $@
	$(SZ) $@

$(BUILD_DIR)/$(TARGET).hex: $(BUILD_DIR)/$(TARGET).elf
	$(CP) -O ihex $< $@

$(BUILD_DIR)/$(TARGET).bin: $(BUILD_DIR)/$(TARGET).elf
	$(CP) -O binary -S $< $@

clean:
	@if exist "$(BUILD_DIR)" rmdir /s /q "$(BUILD_DIR)"

-include $(wildcard $(BUILD_DIR)/*.d)

.PHONY: all clean
