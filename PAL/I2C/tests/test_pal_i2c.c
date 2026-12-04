#undef NDEBUG
#include <assert.h>
#include <string.h>
#include "pal_i2c.h"
#include "pal_i2c_host.h"

static uint8_t fram[2048], segments[4], control;
static unsigned completions;
static size_t count;
static PalI2cStatus last_result;
static uint8_t key;
static bool resubmit;

static PalI2cStatus emulated_devices(const PalI2cRequest *r, uint32_t timeout)
{
    if (timeout == 1) return PAL_I2C_STATUS_TIMEOUT;
    if (r->address == 0x42 && r->operation == PAL_I2C_MEM_READ &&
        r->width == PAL_I2C_MEM_16BIT && r->reg == 0x1234 && r->length == 1) {
        *r->rx = 0x5a;
        return PAL_I2C_STATUS_OK;
    }
    if (r->address == 0x27 && r->operation == PAL_I2C_READ && r->length == 1) {
        *r->rx = 0x44;
        return PAL_I2C_STATUS_OK;
    }
    if (r->operation == PAL_I2C_WRITE && r->length == 1) {
        if (r->address == 0x24) control = *r->tx;
        else if (r->address >= 0x34 && r->address <= 0x37) segments[r->address - 0x34] = *r->tx;
        else return PAL_I2C_STATUS_NACK;
        return PAL_I2C_STATUS_OK;
    }
    if (r->address >= 0x50 && r->address <= 0x57 && r->width == PAL_I2C_MEM_8BIT) {
        size_t offset = ((r->address & 7) << 8) + r->reg;
        for (size_t i = 0; i < r->length; i++) {
            if (r->operation == PAL_I2C_MEM_READ) r->rx[i] = fram[(offset+i) % sizeof fram];
            else if (r->operation == PAL_I2C_MEM_WRITE) fram[(offset+i) % sizeof fram] = r->tx[i];
            else return PAL_I2C_STATUS_IO_ERROR;
        }
        return PAL_I2C_STATUS_OK;
    }
    return PAL_I2C_STATUS_NACK;
}

static void done(PalI2cId id, PalI2cStatus result, size_t n, void *context)
{
    assert(id == PAL_I2C1 && context == &count);
    ++completions;
    count = n;
    last_result = result;
    if (resubmit) {
        resubmit = false;
        assert(PAL_I2C_StartRx(id, PAL_I2C_ASYNC_IRQ, 0x27, &key, 1, done, &count) == PAL_I2C_STATUS_OK);
    }
}

int main(void)
{
    const PalI2cId id = PAL_I2C1;
    uint8_t tx[] = {1, 2, 3}, rx[3] = {0};
    size_t n;
    PalI2cConfig config = {100000};
    assert(PAL_I2C_Init(PAL_I2C2) == PAL_I2C_STATUS_INVALID_ID);
    PAL_I2C_Host_Configure(false, PAL_I2C_ASYNC_SUPPORT_NONE, emulated_devices);
    assert(PAL_I2C_AttachInitialized(id) == PAL_I2C_STATUS_INVALID_STATE);
    assert(PAL_I2C_Init(id) == PAL_I2C_STATUS_OK);
    assert(PAL_I2C_Detach(id) == PAL_I2C_STATUS_INVALID_STATE);
    assert(PAL_I2C_Reconfigure(id, &config) == PAL_I2C_STATUS_OK);
    assert(PAL_I2C_StartTx(id, PAL_I2C_ASYNC_DMA, 0x24, tx, 1, done, &count) == PAL_I2C_STATUS_UNSUPPORTED);
    assert(PAL_I2C_DeInit(id) == PAL_I2C_STATUS_OK);

    PAL_I2C_Host_Configure(true, PAL_I2C_ASYNC_SUPPORT_IRQ_DMA, emulated_devices);
    assert(PAL_I2C_AttachInitialized(id) == PAL_I2C_STATUS_OK);
    assert(PAL_I2C_AttachInitialized(id) == PAL_I2C_STATUS_ALREADY_INITIALIZED);
    assert(PAL_I2C_DeInit(id) == PAL_I2C_STATUS_INVALID_STATE);
    assert(PAL_I2C_Transmit(id, 0x24, tx, 1, 20, &n) == PAL_I2C_STATUS_OK && n == 1 && control == 1);
    for (size_t i = 0; i < 4; ++i) {
        assert(PAL_I2C_Transmit(id, 0x34+i, tx+1, 1, 20, &n) == PAL_I2C_STATUS_OK && segments[i] == 2);
    }
    assert(PAL_I2C_Receive(id, 0x27, &key, 1, 20, &n) == PAL_I2C_STATUS_OK && key == 0x44);
    assert(PAL_I2C_MemWrite(id, 0x51, 0x6f, PAL_I2C_MEM_8BIT, tx, 3, 20, &n) == PAL_I2C_STATUS_OK);
    assert(!memcmp(fram+0x16f, tx, 3));
    assert(PAL_I2C_MemRead(id, 0x51, 0x6f, PAL_I2C_MEM_8BIT, rx, 3, 20, &n) == PAL_I2C_STATUS_OK);
    assert(!memcmp(rx, tx, 3));
    assert(PAL_I2C_MemWrite(id, 0x57, 0xff, PAL_I2C_MEM_8BIT, tx, 1, 20, &n) == PAL_I2C_STATUS_OK && fram[2047] == 1);
    assert(PAL_I2C_Transmit(id, 0x80, tx, 1, 20, &n) == PAL_I2C_STATUS_INVALID_ARGUMENT && !n);
    assert(PAL_I2C_Transmit(id, 0x24, tx, 65536, 20, &n) == PAL_I2C_STATUS_INVALID_ARGUMENT);
    assert(PAL_I2C_MemRead(id, 0x50, 256, PAL_I2C_MEM_8BIT, rx, 1, 20, &n) == PAL_I2C_STATUS_INVALID_ARGUMENT);
    assert(PAL_I2C_MemRead(id, 0x42, 0x1234, PAL_I2C_MEM_16BIT, rx, 1, 20, &n) == PAL_I2C_STATUS_OK && rx[0] == 0x5a);
    assert(PAL_I2C_Receive(id, 0x27, NULL, 1, 20, &n) == PAL_I2C_STATUS_INVALID_ARGUMENT);
    assert(PAL_I2C_Transmit(id, 0x24, tx, 0, 20, &n) == PAL_I2C_STATUS_INVALID_ARGUMENT);
    assert(PAL_I2C_Transmit(id, 0x24, tx, 1, 1, &n) == PAL_I2C_STATUS_TIMEOUT && !n);
    assert(PAL_I2C_Transmit(id, 0x25, tx, 1, 20, &n) == PAL_I2C_STATUS_NACK && !n);

    assert(PAL_I2C_StartMemWrite(id, PAL_I2C_ASYNC_IRQ, 0x50, 0xff, PAL_I2C_MEM_8BIT, tx, 3, done, &count) == PAL_I2C_STATUS_OK);
    assert(PAL_I2C_Detach(id) == PAL_I2C_STATUS_BUSY);
    assert(PAL_I2C_Receive(id, 0x27, rx, 1, 20, &n) == PAL_I2C_STATUS_BUSY);
    PAL_I2C_Host_Finish(PAL_I2C_STATUS_OK);
    assert(count == 3 && completions == 1 && !memcmp(fram+255, tx, 3));
    memset(rx, 0, sizeof rx);
    assert(PAL_I2C_StartMemRead(id, PAL_I2C_ASYNC_DMA, 0x50, 0xff, PAL_I2C_MEM_8BIT, rx, 3, done, &count) == PAL_I2C_STATUS_OK);
    PAL_I2C_Host_Finish(PAL_I2C_STATUS_OK);
    assert(!memcmp(rx, tx, 3) && completions == 2);
    assert(PAL_I2C_Cancel(id) == PAL_I2C_STATUS_NOT_ACTIVE);
    assert(PAL_I2C_StartTx(id, PAL_I2C_ASYNC_DMA, 0x24, tx, 1, done, &count) == PAL_I2C_STATUS_OK);
    assert(PAL_I2C_Cancel(id) == PAL_I2C_STATUS_OK);
    resubmit = true;
    PAL_I2C_Host_Finish(PAL_I2C_STATUS_OK);
    assert(last_result == PAL_I2C_STATUS_CANCELLED && count == 0 && completions == 3);
    PAL_I2C_Host_Finish(PAL_I2C_STATUS_ARBITRATION_LOST);
    PAL_I2C_Host_Finish(PAL_I2C_STATUS_OK);
    assert(last_result == PAL_I2C_STATUS_ARBITRATION_LOST && completions == 4);
    assert(PAL_I2C_Detach(id) == PAL_I2C_STATUS_OK);
    assert(PAL_I2C_AttachInitialized(id) == PAL_I2C_STATUS_OK);
    return 0;
}
