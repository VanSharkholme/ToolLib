#include <limits.h>
#include "pal_i2c_esp32c5.h"
#include "pal_i2c_port.h"
#include "pal_i2c.h"

typedef struct {
    PalI2cDevice device;
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t target;
    uint32_t clock_hz;
    uint16_t address;
} Bus;

/* The PAL contract requires serialized calls per bus. */
static Bus buses[PAL_I2C4 + 1];

static PalI2cStatus result(esp_err_t err)
{
    switch (err) {
    case ESP_OK: return PAL_I2C_STATUS_OK;
    case ESP_ERR_INVALID_ARG: return PAL_I2C_STATUS_INVALID_ARGUMENT;
    case ESP_ERR_INVALID_STATE: return PAL_I2C_STATUS_INVALID_STATE;
    case ESP_ERR_INVALID_RESPONSE: return PAL_I2C_STATUS_NACK;
    case ESP_ERR_TIMEOUT: return PAL_I2C_STATUS_TIMEOUT;
    default: return PAL_I2C_STATUS_IO_ERROR;
    }
}

PalI2cDevice *PAL_I2C_Port_Find(PalI2cId id)
{
    if ((unsigned)id > PAL_I2C4 || !BSP_I2C_Get_Bus(id)) return NULL;
    return &buses[id].device;
}

PalI2cStatus PAL_I2C_Port_Bind(PalI2cId id, bool attach)
{
    Bus *bus = &buses[id];
    const BspI2cBus *board = BSP_I2C_Get_Bus(id);
    if (!board->clock_hz || board->clock_hz > 400000 || board->master.trans_queue_depth)
        return PAL_I2C_STATUS_UNSUPPORTED;

    i2c_master_bus_handle_t handle = NULL;
    esp_err_t err = attach ? i2c_master_get_bus_handle(board->master.i2c_port, &handle)
                           : i2c_new_master_bus(&board->master, &handle);
    if (err != ESP_OK) return result(err);
    if (!handle) return PAL_I2C_STATUS_INVALID_STATE;
    bus->bus = handle;
    bus->clock_hz = board->clock_hz;
    return PAL_I2C_STATUS_OK;
}

static esp_err_t remove_target(Bus *bus)
{
    if (!bus->target) return ESP_OK;
    esp_err_t err = i2c_master_bus_rm_device(bus->target);
    if (err == ESP_OK) bus->target = NULL;
    return err;
}

PalI2cStatus PAL_I2C_Port_Reconfigure(PalI2cId id, const PalI2cConfig *config)
{
    Bus *bus = &buses[id];
    if (config->clock_hz > 400000) return PAL_I2C_STATUS_UNSUPPORTED;
    if (config->clock_hz == bus->clock_hz) return PAL_I2C_STATUS_OK;
    esp_err_t err = remove_target(bus);
    if (err == ESP_OK) bus->clock_hz = config->clock_hz;
    return result(err);
}

PalI2cStatus PAL_I2C_Port_Release(PalI2cId id, bool detach)
{
    Bus *bus = &buses[id];
    esp_err_t err = remove_target(bus);
    if (err == ESP_OK && !detach) err = i2c_del_master_bus(bus->bus);
    if (err == ESP_OK) bus->bus = NULL;
    return result(err);
}

static esp_err_t select_target(Bus *bus, uint16_t address, int timeout)
{
    esp_err_t err;
    if (bus->target) {
        if (address == bus->address) return ESP_OK;
        err = i2c_master_device_change_address(bus->target, address, timeout);
    } else {
        i2c_device_config_t config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = address,
            .scl_speed_hz = bus->clock_hz
        };
        err = i2c_master_bus_add_device(bus->bus, &config, &bus->target);
    }
    if (err == ESP_OK) bus->address = address;
    return err;
}

PalI2cStatus PAL_I2C_Port_Transfer(PalI2cId id, const PalI2cRequest *req, uint32_t timeout_ms)
{
    Bus *bus = &buses[id];
    if (timeout_ms != PAL_I2C_WAIT_FOREVER && timeout_ms > INT_MAX)
        return PAL_I2C_STATUS_INVALID_ARGUMENT;
    int timeout = timeout_ms == PAL_I2C_WAIT_FOREVER ? -1 : (int)timeout_ms;
    esp_err_t err = select_target(bus, req->address, timeout);
    if (err != ESP_OK) return result(err);

    uint8_t reg[2] = { (uint8_t)(req->reg >> 8), (uint8_t)req->reg };
    const uint8_t *prefix = req->width == PAL_I2C_MEM_16BIT ? reg : &reg[1];
    switch (req->operation) {
    case PAL_I2C_WRITE:
        err = i2c_master_transmit(bus->target, req->tx, req->length, timeout);
        break;
    case PAL_I2C_READ:
        err = i2c_master_receive(bus->target, req->rx, req->length, timeout);
        break;
    case PAL_I2C_MEM_WRITE: {
        i2c_master_transmit_multi_buffer_info_t buffers[] = {
            { .write_buffer = prefix, .buffer_size = req->width },
            { .write_buffer = req->tx, .buffer_size = req->length }
        };
        err = i2c_master_multi_buffer_transmit(bus->target, buffers, 2, timeout);
        break;
    }
    case PAL_I2C_MEM_READ:
        err = i2c_master_transmit_receive(bus->target, prefix, req->width, req->rx, req->length, timeout);
        break;
    default:
        return PAL_I2C_STATUS_INVALID_ARGUMENT;
    }
    return result(err);
}

PalI2cStatus PAL_I2C_Port_Start(PalI2cId id, const PalI2cRequest *req, PalI2cAsyncMode mode)
{
    (void)id;
    (void)req;
    (void)mode;
    return PAL_I2C_STATUS_UNSUPPORTED;
}

PalI2cStatus PAL_I2C_Port_Cancel(PalI2cId id)
{
    (void)id;
    return PAL_I2C_STATUS_NOT_ACTIVE;
}
