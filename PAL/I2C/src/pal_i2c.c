#include "pal_i2c.h"
#include "pal_i2c_port.h"

static PalI2cStatus bind_device(PalI2cId id, bool attach)
{
    PalI2cDevice *device = PAL_I2C_Port_Find(id);
    if (!device) return PAL_I2C_STATUS_INVALID_ID;
    if (device->binding != PAL_I2C_UNBOUND) return PAL_I2C_STATUS_ALREADY_INITIALIZED;
    PalI2cStatus status = PAL_I2C_Port_Bind(id, attach);
    if (status == PAL_I2C_STATUS_OK)
        device->binding = attach ? PAL_I2C_ATTACHED : PAL_I2C_OWNED;
    return status;
}

PalI2cStatus PAL_I2C_Init(PalI2cId id) { return bind_device(id, false); }
PalI2cStatus PAL_I2C_AttachInitialized(PalI2cId id) { return bind_device(id, true); }

static PalI2cStatus idle_device(PalI2cDevice *device)
{
    if (!device) return PAL_I2C_STATUS_INVALID_ID;
    if (device->binding == PAL_I2C_UNBOUND) return PAL_I2C_STATUS_NOT_INITIALIZED;
    if (device->completion) return PAL_I2C_STATUS_BUSY;
    return PAL_I2C_STATUS_OK;
}

PalI2cStatus PAL_I2C_Reconfigure(PalI2cId id, const PalI2cConfig *config)
{
    if (!config || !config->clock_hz) return PAL_I2C_STATUS_INVALID_ARGUMENT;
    PalI2cStatus status = idle_device(PAL_I2C_Port_Find(id));
    if (status != PAL_I2C_STATUS_OK) return status;
    return PAL_I2C_Port_Reconfigure(id, config);
}

static PalI2cStatus release_device(PalI2cId id, bool detach)
{
    PalI2cDevice *device = PAL_I2C_Port_Find(id);
    PalI2cStatus status = idle_device(device);
    if (status != PAL_I2C_STATUS_OK) return status;
    if ((device->binding == PAL_I2C_ATTACHED) != detach) return PAL_I2C_STATUS_INVALID_STATE;
    status = PAL_I2C_Port_Release(id, detach);
    if (status == PAL_I2C_STATUS_OK) device->binding = PAL_I2C_UNBOUND;
    return status;
}

PalI2cStatus PAL_I2C_DeInit(PalI2cId id) { return release_device(id, false); }
PalI2cStatus PAL_I2C_Detach(PalI2cId id) { return release_device(id, true); }

static PalI2cStatus validate(const PalI2cRequest *request, PalI2cDevice *device)
{
    if (request->address > 0x7f || (!request->tx && !request->rx) || !request->length)
        return PAL_I2C_STATUS_INVALID_ARGUMENT;
    if (request->operation == PAL_I2C_MEM_READ || request->operation == PAL_I2C_MEM_WRITE) {
        if (request->width != PAL_I2C_MEM_8BIT && request->width != PAL_I2C_MEM_16BIT)
            return PAL_I2C_STATUS_INVALID_ARGUMENT;
        if (request->width == PAL_I2C_MEM_8BIT && request->reg > UINT8_MAX)
            return PAL_I2C_STATUS_INVALID_ARGUMENT;
    }
    return idle_device(device);
}

static PalI2cStatus transfer(PalI2cId id, const PalI2cRequest *request, uint32_t timeout_ms, size_t *transferred)
{
    if (!transferred) return PAL_I2C_STATUS_INVALID_ARGUMENT;
    *transferred = 0;
    PalI2cStatus status = validate(request, PAL_I2C_Port_Find(id));
    if (status != PAL_I2C_STATUS_OK) return status;
    status = PAL_I2C_Port_Transfer(id, request, timeout_ms);
    if (status == PAL_I2C_STATUS_OK) *transferred = request->length;
    return status;
}

static PalI2cStatus start(PalI2cId id, const PalI2cRequest *request, PalI2cAsyncMode mode,
    PalI2cCompletion completion, void *context)
{
    if (!completion || (mode != PAL_I2C_ASYNC_IRQ && mode != PAL_I2C_ASYNC_DMA))
        return PAL_I2C_STATUS_INVALID_ARGUMENT;
    PalI2cDevice *device = PAL_I2C_Port_Find(id);
    PalI2cStatus status = validate(request, device);
    if (status != PAL_I2C_STATUS_OK) return status;
    device->context = context;
    device->length = request->length;
    device->completion = completion;
    status = PAL_I2C_Port_Start(id, request, mode);
    if (status != PAL_I2C_STATUS_OK) device->completion = NULL;
    return status;
}

void PAL_I2C_Complete(PalI2cId id, PalI2cStatus result)
{
    PalI2cDevice *device = PAL_I2C_Port_Find(id);
    if (!device || !device->completion) return;
    void *context = device->context;
    size_t transferred = result == PAL_I2C_STATUS_OK ? device->length : 0;
    PalI2cCompletion completion = device->completion;
    device->completion = NULL;
    completion(id, result, transferred, context);
}

PalI2cStatus PAL_I2C_Cancel(PalI2cId id)
{
    PalI2cDevice *device = PAL_I2C_Port_Find(id);
    if (!device) return PAL_I2C_STATUS_INVALID_ID;
    if (device->binding == PAL_I2C_UNBOUND) return PAL_I2C_STATUS_NOT_INITIALIZED;
    return PAL_I2C_Port_Cancel(id);
}

PalI2cStatus PAL_I2C_Transmit(PalI2cId id, uint16_t address,
    const uint8_t *data, size_t length, uint32_t timeout_ms, size_t *transferred)
{
    const PalI2cRequest request = {
        .operation = PAL_I2C_WRITE, .address = address, .tx = data, .length = length
    };
    return transfer(id, &request, timeout_ms, transferred);
}

PalI2cStatus PAL_I2C_StartTx(PalI2cId id, PalI2cAsyncMode mode, uint16_t address,
    const uint8_t *data, size_t length, PalI2cCompletion completion, void *context)
{
    const PalI2cRequest request = {
        .operation = PAL_I2C_WRITE, .address = address, .tx = data, .length = length
    };
    return start(id, &request, mode, completion, context);
}

PalI2cStatus PAL_I2C_Receive(PalI2cId id, uint16_t address,
    uint8_t *data, size_t length, uint32_t timeout_ms, size_t *transferred)
{
    const PalI2cRequest request = {
        .operation = PAL_I2C_READ, .address = address, .rx = data, .length = length
    };
    return transfer(id, &request, timeout_ms, transferred);
}

PalI2cStatus PAL_I2C_StartRx(PalI2cId id, PalI2cAsyncMode mode, uint16_t address,
    uint8_t *data, size_t length, PalI2cCompletion completion, void *context)
{
    const PalI2cRequest request = {
        .operation = PAL_I2C_READ, .address = address, .rx = data, .length = length
    };
    return start(id, &request, mode, completion, context);
}

PalI2cStatus PAL_I2C_MemWrite(PalI2cId id, uint16_t address, uint16_t reg, PalI2cMemWidth width,
    const uint8_t *data, size_t length, uint32_t timeout_ms, size_t *transferred)
{
    const PalI2cRequest request = {
        .operation = PAL_I2C_MEM_WRITE, .address = address, .tx = data, .length = length,
        .reg = reg, .width = width
    };
    return transfer(id, &request, timeout_ms, transferred);
}

PalI2cStatus PAL_I2C_StartMemWrite(PalI2cId id, PalI2cAsyncMode mode, uint16_t address, uint16_t reg, PalI2cMemWidth width,
    const uint8_t *data, size_t length, PalI2cCompletion completion, void *context)
{
    const PalI2cRequest request = {
        .operation = PAL_I2C_MEM_WRITE, .address = address, .tx = data, .length = length,
        .reg = reg, .width = width
    };
    return start(id, &request, mode, completion, context);
}

PalI2cStatus PAL_I2C_MemRead(PalI2cId id, uint16_t address, uint16_t reg, PalI2cMemWidth width,
    uint8_t *data, size_t length, uint32_t timeout_ms, size_t *transferred)
{
    const PalI2cRequest request = {
        .operation = PAL_I2C_MEM_READ, .address = address, .rx = data, .length = length,
        .reg = reg, .width = width
    };
    return transfer(id, &request, timeout_ms, transferred);
}

PalI2cStatus PAL_I2C_StartMemRead(PalI2cId id, PalI2cAsyncMode mode, uint16_t address, uint16_t reg, PalI2cMemWidth width,
    uint8_t *data, size_t length, PalI2cCompletion completion, void *context)
{
    const PalI2cRequest request = {
        .operation = PAL_I2C_MEM_READ, .address = address, .rx = data, .length = length,
        .reg = reg, .width = width
    };
    return start(id, &request, mode, completion, context);
}
