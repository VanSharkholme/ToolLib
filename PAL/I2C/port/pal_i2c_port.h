#ifndef TOOLLIB_PAL_I2C_PORT_H
#define TOOLLIB_PAL_I2C_PORT_H

#include <stdbool.h>
#include "pal_i2c_types.h"

typedef enum { PAL_I2C_WRITE, PAL_I2C_READ, PAL_I2C_MEM_WRITE, PAL_I2C_MEM_READ } PalI2cOperation;
typedef struct {
    PalI2cOperation operation;
    uint16_t address;
    uint16_t reg;
    PalI2cMemWidth width;
    const uint8_t *tx;
    uint8_t *rx;
    size_t length;
} PalI2cRequest;

typedef struct {
    enum { PAL_I2C_UNBOUND, PAL_I2C_OWNED, PAL_I2C_ATTACHED } binding;
    PalI2cCompletion completion;
    void *context;
    size_t length;
} PalI2cDevice;

PalI2cDevice *PAL_I2C_Port_Find(PalI2cId id);
PalI2cStatus PAL_I2C_Port_Bind(PalI2cId id, bool attach);
PalI2cStatus PAL_I2C_Port_Reconfigure(PalI2cId id, const PalI2cConfig *config);
PalI2cStatus PAL_I2C_Port_Release(PalI2cId id, bool detach);
PalI2cStatus PAL_I2C_Port_Transfer(PalI2cId id, const PalI2cRequest *request, uint32_t timeout_ms);
PalI2cStatus PAL_I2C_Port_Start(PalI2cId id, const PalI2cRequest *request, PalI2cAsyncMode mode);
PalI2cStatus PAL_I2C_Port_Cancel(PalI2cId id);
/* Port calls this once HAL has finished touching the transaction. */
void PAL_I2C_Complete(PalI2cId id, PalI2cStatus result);

#endif
