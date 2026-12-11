#ifndef PAL_I2C_ESP32C5_H
#define PAL_I2C_ESP32C5_H

#include "driver/i2c_master.h"
#include "pal_i2c_types.h"

typedef struct {
    i2c_master_bus_config_t master;
    uint32_t clock_hz;
} BspI2cBus;

/* Return NULL for an unwired logical bus. AttachInitialized requires the
 * external owner to configure this physical port with this master config
 * (in particular, trans_queue_depth == 0) and keep it alive until Detach.
 * Serialize all access to a bound bus as required by the PAL contract. */
const BspI2cBus *BSP_I2C_Get_Bus(PalI2cId id);

#endif
