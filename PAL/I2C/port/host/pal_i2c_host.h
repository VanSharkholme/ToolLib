#ifndef TOOLLIB_PAL_I2C_HOST_H
#define TOOLLIB_PAL_I2C_HOST_H
#include "pal_i2c_port.h"

/* The emulator supplies RX data and records address/width/data as needed. */
typedef PalI2cStatus (*PalI2cHostHandler)(const PalI2cRequest *request, uint32_t timeout_ms);
void PAL_I2C_Host_Configure(bool initialized, PalI2cAsyncSupport support, PalI2cHostHandler handler);
void PAL_I2C_Host_Finish(PalI2cStatus result);
#endif
