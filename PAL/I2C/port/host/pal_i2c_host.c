#include "pal_i2c_host.h"

static PalI2cDevice bus;
static bool initialized, active, cancelling;
static PalI2cRequest pending;
static PalI2cAsyncSupport supported;
static PalI2cHostHandler emulate;

void PAL_I2C_Host_Configure(bool ready, PalI2cAsyncSupport support, PalI2cHostHandler handler)
{
    if (bus.binding != PAL_I2C_UNBOUND) return;
    initialized = ready;
    supported = support;
    emulate = handler;
}

PalI2cDevice *PAL_I2C_Port_Find(PalI2cId id)
{
    return id == PAL_I2C1 ? &bus : NULL;
}

PalI2cStatus PAL_I2C_Port_Bind(PalI2cId id, bool attach)
{
    (void)id;
    if (initialized != attach) return PAL_I2C_STATUS_INVALID_STATE;
    initialized = true;
    return PAL_I2C_STATUS_OK;
}

PalI2cStatus PAL_I2C_Port_Release(PalI2cId id, bool detach)
{
    (void)id;
    initialized = detach;
    return PAL_I2C_STATUS_OK;
}

PalI2cStatus PAL_I2C_Port_Reconfigure(PalI2cId id, const PalI2cConfig *config)
{
    (void)id;
    return config->clock_hz <= 400000U ? PAL_I2C_STATUS_OK : PAL_I2C_STATUS_UNSUPPORTED;
}

PalI2cStatus PAL_I2C_Port_Transfer(PalI2cId id, const PalI2cRequest *request, uint32_t timeout_ms)
{
    (void)id;
    if (request->length > UINT16_MAX) return PAL_I2C_STATUS_INVALID_ARGUMENT;
    return emulate ? emulate(request, timeout_ms) : PAL_I2C_STATUS_NACK;
}

PalI2cStatus PAL_I2C_Port_Start(PalI2cId id, const PalI2cRequest *request, PalI2cAsyncMode mode)
{
    (void)id;
    if (request->length > UINT16_MAX) return PAL_I2C_STATUS_INVALID_ARGUMENT;
    if (!(supported & mode)) return PAL_I2C_STATUS_UNSUPPORTED;
    pending = *request;
    active = true;
    return PAL_I2C_STATUS_OK;
}

PalI2cStatus PAL_I2C_Port_Cancel(PalI2cId id)
{
    (void)id;
    if (!active || cancelling) return PAL_I2C_STATUS_NOT_ACTIVE;
    cancelling = true;
    return PAL_I2C_STATUS_OK;
}

void PAL_I2C_Host_Finish(PalI2cStatus result)
{
    if (!active) return;
    if (cancelling) result = PAL_I2C_STATUS_CANCELLED;
    else if (result == PAL_I2C_STATUS_OK)
        result = PAL_I2C_Port_Transfer(PAL_I2C1, &pending, 0);
    active = false;
    cancelling = false;
    PAL_I2C_Complete(PAL_I2C1, result);
}
