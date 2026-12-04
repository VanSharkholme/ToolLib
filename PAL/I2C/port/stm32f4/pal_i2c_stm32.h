#ifndef TOOLLIB_PAL_I2C_STM32_H
#define TOOLLIB_PAL_I2C_STM32_H
#include "stm32f4xx_hal.h"

/* Bracket each HAL I2C EV/ER and linked DMA IRQ handler with this pair. */
void PAL_I2C_STM32_BeforeIRQ(I2C_HandleTypeDef *handle);
void PAL_I2C_STM32_AfterIRQ(I2C_HandleTypeDef *handle);
#endif
