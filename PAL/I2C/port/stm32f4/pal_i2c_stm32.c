#include "pal_i2c_stm32.h"
#include "pal_i2c_port.h"
#include "bsp_i2c.h"

typedef struct {
    PalI2cDevice device;
    unsigned depth;
    bool pending;
    bool cancelling;
    DMA_HandleTypeDef *dma;
    uint16_t address;
    PalI2cStatus result;
} Bus;

static Bus buses[BSP_I2C_NUM];

static uint32_t lock_irq(void)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    return mask;
}

PalI2cDevice *PAL_I2C_Port_Find(PalI2cId id)
{
    if ((unsigned)id >= BSP_I2C_NUM || !BSP_I2C_Get_Handle(id)) return NULL;
    return &buses[id].device;
}

static PalI2cStatus hal_result(I2C_HandleTypeDef *handle, HAL_StatusTypeDef status)
{
    if (status == HAL_OK) return PAL_I2C_STATUS_OK;
    if (status == HAL_BUSY) return PAL_I2C_STATUS_BUSY;
    uint32_t errors = handle->ErrorCode;
    if (status == HAL_TIMEOUT || (errors & HAL_I2C_ERROR_TIMEOUT)) return PAL_I2C_STATUS_TIMEOUT;
    if (errors & HAL_I2C_ERROR_ARLO) return PAL_I2C_STATUS_ARBITRATION_LOST;
    if (errors & (HAL_I2C_ERROR_BERR | HAL_I2C_ERROR_OVR)) return PAL_I2C_STATUS_BUS_ERROR;
    if (errors & HAL_I2C_ERROR_AF) return PAL_I2C_STATUS_NACK;
    if (errors & (HAL_I2C_ERROR_DMA | HAL_I2C_ERROR_DMA_PARAM)) return PAL_I2C_STATUS_DMA_ERROR;
    return PAL_I2C_STATUS_IO_ERROR;
}

static bool valid_speed(uint32_t hz)
{
    uint32_t pclk = HAL_RCC_GetPCLK1Freq();
    if (hz == 0 || hz > 400000U || I2C_MIN_PCLK_FREQ(pclk, hz)) return false;
    /* HAL masks an oversized standard-mode divider to 12 bits. */
    return hz > 100000U || ((pclk - 1U) / (2U * hz) + 1U) <= I2C_CCR_CCR;
}

PalI2cStatus PAL_I2C_Port_Bind(PalI2cId id, bool attach)
{
    I2C_HandleTypeDef *handle = BSP_I2C_Get_Handle(id);
    const BspI2cBus *board = BSP_I2C_Get_Bus(id);
    if (!board || !board->instance) return PAL_I2C_STATUS_INVALID_ID;
    if (attach) {
        if (handle->State != HAL_I2C_STATE_READY || handle->Instance != board->instance)
            return PAL_I2C_STATUS_INVALID_STATE;
        if (handle->Init.AddressingMode != I2C_ADDRESSINGMODE_7BIT)
            return PAL_I2C_STATUS_UNSUPPORTED;
        return PAL_I2C_STATUS_OK;
    }
    if (handle->State != HAL_I2C_STATE_RESET) return PAL_I2C_STATUS_INVALID_STATE;
    if (board->init.AddressingMode != I2C_ADDRESSINGMODE_7BIT || !valid_speed(board->init.ClockSpeed))
        return PAL_I2C_STATUS_UNSUPPORTED;
    handle->Instance = board->instance;
    handle->Init = board->init;
    return hal_result(handle, HAL_I2C_Init(handle));
}

static bool dma_busy(const DMA_HandleTypeDef *dma)
{
    return dma && (dma->State == HAL_DMA_STATE_BUSY || dma->State == HAL_DMA_STATE_ABORT);
}

static bool idle(const I2C_HandleTypeDef *handle)
{
    return handle->State == HAL_I2C_STATE_READY && !dma_busy(handle->hdmatx) && !dma_busy(handle->hdmarx);
}

PalI2cStatus PAL_I2C_Port_Reconfigure(PalI2cId id, const PalI2cConfig *config)
{
    I2C_HandleTypeDef *handle = BSP_I2C_Get_Handle(id);
    if (!valid_speed(config->clock_hz)) return PAL_I2C_STATUS_UNSUPPORTED;
    if (!idle(handle)) return PAL_I2C_STATUS_BUSY;
    uint32_t old_speed = handle->Init.ClockSpeed;
    handle->Init.ClockSpeed = config->clock_hz;
    HAL_StatusTypeDef status = HAL_I2C_Init(handle);
    if (status != HAL_OK) handle->Init.ClockSpeed = old_speed;
    return hal_result(handle, status);
}

PalI2cStatus PAL_I2C_Port_Release(PalI2cId id, bool detach)
{
    I2C_HandleTypeDef *handle = BSP_I2C_Get_Handle(id);
    if (!idle(handle)) return PAL_I2C_STATUS_BUSY;
    return detach ? PAL_I2C_STATUS_OK : hal_result(handle, HAL_I2C_DeInit(handle));
}

static uint16_t mem_width(const PalI2cRequest *request)
{
    return request->width == PAL_I2C_MEM_16BIT ? I2C_MEMADD_SIZE_16BIT : I2C_MEMADD_SIZE_8BIT;
}

PalI2cStatus PAL_I2C_Port_Transfer(PalI2cId id, const PalI2cRequest *request, uint32_t timeout_ms)
{
    I2C_HandleTypeDef *handle = BSP_I2C_Get_Handle(id);
    if (request->length > UINT16_MAX) return PAL_I2C_STATUS_INVALID_ARGUMENT;
    if (!idle(handle)) return PAL_I2C_STATUS_BUSY;
    uint16_t address = request->address << 1;
    uint16_t size = (uint16_t)request->length;
    switch (request->operation) {
    case PAL_I2C_WRITE:
        return hal_result(handle, HAL_I2C_Master_Transmit(handle, address, (uint8_t *)request->tx, size, timeout_ms));
    case PAL_I2C_READ:
        return hal_result(handle, HAL_I2C_Master_Receive(handle, address, request->rx, size, timeout_ms));
    case PAL_I2C_MEM_WRITE:
        return hal_result(handle, HAL_I2C_Mem_Write(handle, address, request->reg, mem_width(request),
            (uint8_t *)request->tx, size, timeout_ms));
    case PAL_I2C_MEM_READ:
        return hal_result(handle, HAL_I2C_Mem_Read(handle, address, request->reg, mem_width(request),
            request->rx, size, timeout_ms));
    }
    return PAL_I2C_STATUS_INVALID_ARGUMENT;
}

static HAL_StatusTypeDef start_hal(I2C_HandleTypeDef *handle, const PalI2cRequest *request, PalI2cAsyncMode mode)
{
    uint16_t address = request->address << 1;
    uint16_t size = (uint16_t)request->length;
    switch (request->operation) {
    case PAL_I2C_WRITE:
        if (mode == PAL_I2C_ASYNC_IRQ) return HAL_I2C_Master_Transmit_IT(handle, address, (uint8_t *)request->tx, size);
        return HAL_I2C_Master_Transmit_DMA(handle, address, (uint8_t *)request->tx, size);
    case PAL_I2C_READ:
        if (mode == PAL_I2C_ASYNC_IRQ) return HAL_I2C_Master_Receive_IT(handle, address, request->rx, size);
        return HAL_I2C_Master_Receive_DMA(handle, address, request->rx, size);
    case PAL_I2C_MEM_WRITE:
        if (mode == PAL_I2C_ASYNC_IRQ) return HAL_I2C_Mem_Write_IT(handle, address, request->reg, mem_width(request), (uint8_t *)request->tx, size);
        return HAL_I2C_Mem_Write_DMA(handle, address, request->reg, mem_width(request), (uint8_t *)request->tx, size);
    case PAL_I2C_MEM_READ:
        if (mode == PAL_I2C_ASYNC_IRQ) return HAL_I2C_Mem_Read_IT(handle, address, request->reg, mem_width(request), request->rx, size);
        return HAL_I2C_Mem_Read_DMA(handle, address, request->reg, mem_width(request), request->rx, size);
    }
    return HAL_ERROR;
}

static bool dma_ready(const I2C_HandleTypeDef *handle, bool read)
{
    /* F4 I2C_ITError inspects the TX handle even during a receive. */
    const DMA_HandleTypeDef *dma = read ? handle->hdmarx : handle->hdmatx;
    return handle->hdmatx && handle->hdmarx && handle->hdmatx->State == HAL_DMA_STATE_READY &&
        handle->hdmarx->State == HAL_DMA_STATE_READY && dma->Instance && dma->Parent == handle &&
        !(dma->Instance->CR & (DMA_SxCR_DBM | DMA_SxCR_EN)) &&
        dma->State == HAL_DMA_STATE_READY && dma->Init.Mode == DMA_NORMAL &&
        dma->Init.Direction == (read ? DMA_PERIPH_TO_MEMORY : DMA_MEMORY_TO_PERIPH) &&
        dma->Init.PeriphInc == DMA_PINC_DISABLE && dma->Init.MemInc == DMA_MINC_ENABLE &&
        dma->Init.PeriphDataAlignment == DMA_PDATAALIGN_BYTE && dma->Init.MemDataAlignment == DMA_MDATAALIGN_BYTE &&
        dma->Init.FIFOMode == DMA_FIFOMODE_DISABLE;
}

/* Completions wait until the outermost HAL call returns. HAL may still
 * change interrupt enables and handle fields after its weak callbacks. */
static void leave(PalI2cId id)
{
    Bus *bus = &buses[id];
    uint32_t mask = lock_irq();
    bool deliver = --bus->depth == 0 && bus->pending && !dma_busy(bus->dma);
    PalI2cStatus result = bus->result;
    if (deliver) {
        bus->pending = false;
        bus->cancelling = false;
        bus->dma = NULL;
    }
    __set_PRIMASK(mask);
    if (deliver) PAL_I2C_Complete(id, result);
}

static void enter(PalI2cId id)
{
    uint32_t mask = lock_irq();
    ++buses[id].depth;
    __set_PRIMASK(mask);
}

PalI2cStatus PAL_I2C_Port_Start(PalI2cId id, const PalI2cRequest *request, PalI2cAsyncMode mode)
{
    const BspI2cBus *board = BSP_I2C_Get_Bus(id);
    I2C_HandleTypeDef *handle = BSP_I2C_Get_Handle(id);
    bool read = request->rx != NULL;
    if (request->length > UINT16_MAX) return PAL_I2C_STATUS_INVALID_ARGUMENT;
    if (!((read ? board->rx_support : board->tx_support) & mode)) return PAL_I2C_STATUS_UNSUPPORTED;
    if (!idle(handle)) return PAL_I2C_STATUS_BUSY;
    if (mode == PAL_I2C_ASYNC_DMA && !dma_ready(handle, read)) return PAL_I2C_STATUS_UNSUPPORTED;
    enter(id);
    buses[id].address = request->address << 1;
    buses[id].dma = mode == PAL_I2C_ASYNC_DMA ? (read ? handle->hdmarx : handle->hdmatx) : NULL;
    PalI2cStatus status = hal_result(handle, start_hal(handle, request, mode));
    if (status != PAL_I2C_STATUS_OK) buses[id].dma = NULL;
    leave(id);
    return status;
}

PalI2cStatus PAL_I2C_Port_Cancel(PalI2cId id)
{
    Bus *bus = &buses[id];
    I2C_HandleTypeDef *handle = BSP_I2C_Get_Handle(id);
    uint32_t mask = lock_irq();
    if (!bus->device.completion || bus->pending || bus->cancelling) {
        __set_PRIMASK(mask);
        return PAL_I2C_STATUS_NOT_ACTIVE;
    }
    ++bus->depth;
    bus->cancelling = true;
    HAL_StatusTypeDef status = HAL_I2C_Master_Abort_IT(handle, bus->address);
    if (status != HAL_OK) bus->cancelling = false;
    __set_PRIMASK(mask);
    leave(id);
    return status == HAL_OK ? PAL_I2C_STATUS_OK : PAL_I2C_STATUS_BUSY;
}

static int find_handle(I2C_HandleTypeDef *handle)
{
    for (int i = 0; i < BSP_I2C_NUM; ++i)
        if (BSP_I2C_Get_Handle((PalI2cId)i) == handle) return i;
    return -1;
}

void PAL_I2C_STM32_BeforeIRQ(I2C_HandleTypeDef *handle)
{
    int id = find_handle(handle);
    if (id >= 0) enter((PalI2cId)id);
}

void PAL_I2C_STM32_AfterIRQ(I2C_HandleTypeDef *handle)
{
    int id = find_handle(handle);
    if (id >= 0) leave((PalI2cId)id);
}

static void finished(I2C_HandleTypeDef *handle, PalI2cStatus result)
{
    int id = find_handle(handle);
    if (id < 0) return;
    Bus *bus = &buses[id];
    if (!bus->device.completion || bus->pending) return;
    bus->result = result;
    bus->pending = true;
}

void HAL_I2C_MasterTxCpltCallback(I2C_HandleTypeDef *handle)
{
    finished(handle, PAL_I2C_STATUS_OK);
}

void HAL_I2C_MasterRxCpltCallback(I2C_HandleTypeDef *handle)
{
    finished(handle, PAL_I2C_STATUS_OK);
}

void HAL_I2C_MemTxCpltCallback(I2C_HandleTypeDef *handle)
{
    finished(handle, PAL_I2C_STATUS_OK);
}

void HAL_I2C_MemRxCpltCallback(I2C_HandleTypeDef *handle)
{
    finished(handle, PAL_I2C_STATUS_OK);
}

void HAL_I2C_AbortCpltCallback(I2C_HandleTypeDef *handle)
{
    finished(handle, PAL_I2C_STATUS_CANCELLED);
}

void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *handle)
{
    /* HAL's DMA error callback can leave the DMA request enabled and the
     * direct-mode stream busy. Stop issuing requests before releasing data. */
    int id = find_handle(handle);
    if (id >= 0 && buses[id].dma && (handle->ErrorCode & HAL_I2C_ERROR_DMA)) {
        __HAL_I2C_DISABLE_IT(handle, I2C_IT_EVT | I2C_IT_BUF | I2C_IT_ERR);
        CLEAR_BIT(handle->Instance->CR2, I2C_CR2_DMAEN | I2C_CR2_LAST);
        if (handle->Instance->SR2 & I2C_SR2_MSL) SET_BIT(handle->Instance->CR1, I2C_CR1_STOP);
        if (buses[id].dma->State == HAL_DMA_STATE_BUSY) {
            buses[id].dma->XferAbortCallback = NULL;
            HAL_DMA_Abort_IT(buses[id].dma);
        }
    }
    finished(handle, hal_result(handle, HAL_ERROR));
}
