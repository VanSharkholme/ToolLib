#ifndef TOOLLIB_PAL_I2C_H
#define TOOLLIB_PAL_I2C_H

#include "pal_i2c_types.h"

#define PAL_I2C_WAIT_FOREVER UINT32_MAX

PalI2cStatus PAL_I2C_Init(PalI2cId id);
PalI2cStatus PAL_I2C_AttachInitialized(PalI2cId id);
PalI2cStatus PAL_I2C_Reconfigure(PalI2cId id, const PalI2cConfig *config);
PalI2cStatus PAL_I2C_DeInit(PalI2cId id);
PalI2cStatus PAL_I2C_Detach(PalI2cId id);
PalI2cStatus PAL_I2C_Cancel(PalI2cId id);

/* address is the unshifted 7-bit target address. transferred counts payload
 * bytes on success. Zero on error means the completed count is unknown.
 * Keep async buffers and context alive until completion, including cancellation. */
PalI2cStatus PAL_I2C_Transmit(PalI2cId id, uint16_t address,
    const uint8_t *data, size_t length, uint32_t timeout_ms, size_t *transferred);

PalI2cStatus PAL_I2C_StartTx(PalI2cId id, PalI2cAsyncMode mode, uint16_t address,
    const uint8_t *data, size_t length, PalI2cCompletion completion, void *context);

PalI2cStatus PAL_I2C_Receive(PalI2cId id, uint16_t address,
    uint8_t *data, size_t length, uint32_t timeout_ms, size_t *transferred);

PalI2cStatus PAL_I2C_StartRx(PalI2cId id, PalI2cAsyncMode mode, uint16_t address,
    uint8_t *data, size_t length, PalI2cCompletion completion, void *context);

PalI2cStatus PAL_I2C_MemWrite(PalI2cId id, uint16_t address, uint16_t reg, PalI2cMemWidth width,
    const uint8_t *data, size_t length, uint32_t timeout_ms, size_t *transferred);

PalI2cStatus PAL_I2C_StartMemWrite(PalI2cId id, PalI2cAsyncMode mode, uint16_t address, uint16_t reg, PalI2cMemWidth width,
    const uint8_t *data, size_t length, PalI2cCompletion completion, void *context);

PalI2cStatus PAL_I2C_MemRead(PalI2cId id, uint16_t address, uint16_t reg, PalI2cMemWidth width,
    uint8_t *data, size_t length, uint32_t timeout_ms, size_t *transferred);

PalI2cStatus PAL_I2C_StartMemRead(PalI2cId id, PalI2cAsyncMode mode, uint16_t address, uint16_t reg, PalI2cMemWidth width,
    uint8_t *data, size_t length, PalI2cCompletion completion, void *context);

#endif
