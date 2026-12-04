# I2C PAL

Use `pal_i2c.h` and link `pal_i2c`. Each ID selects a bus. Supply an unshifted
7-bit target address on every call. Transmit and Receive issue standalone
transactions. MemWrite sends the register prefix and payload in one transaction.
MemRead issues a repeated START between its prefix and read. A 16-bit register
prefix goes out most significant byte first. Blocking timeouts are milliseconds
and PAL_I2C_WAIT_FOREVER uses the HAL infinite transfer timeout. The F4 HAL has
its own initial bus-busy timeout. The F4 maximum payload is 65535 bytes.

Use Init and DeInit when the PAL owns hardware initialization. For an already
initialized peripheral use AttachInitialized and Detach. Reconfigure updates
the bus frequency for either binding. Serialize callers per bus, including
external handle users. While bound, route all transfers through the PAL.
An active async transaction returns BUSY to competing operations. On a
successful start the callback runs once, possibly before Start or Cancel
returns. Rejected starts have no callback. Keep buffers and context valid
until completion. Completion counts exclude address bytes. An error or cancel
reports zero verified bytes even if the peripheral already transferred data.

## STM32F4 integration

Select TOOLLIB_I2C_PORT=stm32f4 before adding ToolLib. The board's bsp target
exports bsp_i2c.h, links pal_i2c_contract and stm32cubemx, and supplies:

- BSP_I2C_NUM and stable HAL handles via BSP_I2C_Get_Handle(id).
- BSP_I2C_Get_Bus(id) returning const BspI2cBus*, with instance, init
  (I2C_InitTypeDef), tx_support and rx_support (PalI2cAsyncSupport).
- MSP clock/pin setup and optional IRQ/DMA routing. Unsupported IDs return NULL.
  Enable only the modes actually wired for each direction.

The F401 board currently attaches hi2c1 after MX_I2C1_Init at 400 kHz on
PB8/PB9. For interrupt transfers, enable EV and ER interrupts and bracket
each HAL call in its IRQ handler using pal_i2c_stm32.h, e.g.:

```c
PAL_I2C_STM32_BeforeIRQ(&hi2c1);
HAL_I2C_EV_IRQHandler(&hi2c1);
PAL_I2C_STM32_AfterIRQ(&hi2c1);
```

Do the same for HAL_I2C_ER_IRQHandler and each linked HAL_DMA_IRQHandler,
passing the owning I2C handle to both hooks. Use equal preemption priority for
these handlers. Leave the HAL weak callback bindings at their defaults.
Raise the BSP capability bits only after wiring these handlers. The port
supplies master/memory TX/RX, error and abort HAL callbacks. User completions
run after the HAL handler unwinds and may submit a new async request. The F4
HAL polls some flags even when starting memory DMA. Submit such requests from
a context in which the HAL tick can advance (or defer them to a task).

For DMA enable EV and ER as well, link both DMA handles via the MSP, and route
the selected streams' IRQs. The shipped F4 HAL examines the TX handle even on
RX error/abort. Use ready, normal, byte-aligned direct-mode streams with memory
increment enabled and peripheral increment disabled. Confirm stream availability
against existing SPI/UART mappings in CubeMX.

## Board acceptance

- ET6226M: transmit one control byte to 0x24, one segment byte to each of
  0x34..0x37, and receive one key byte from 0x27. Check wire address bytes
  0x48, 0x68/6A/6C/6E and 0x4F.
- MB85RC16: for an 11-bit offset use address 0x50 | (offset >> 8) and an
  8-bit register prefix offset & 0xFF. At offset 0x16F verify a repeated START
  read with address 0x51 and prefix 0x6F. On designated test storage verify a
  sequential transfer crossing 0x00FF and access to 0x07FF.
- Check ACK/NACK, STOP and repeat accesses on a logic analyzer. After enabling
  IRQ/DMA repeat all four operations in both modes and cancel then reuse the bus.

The host port supplies a controllable peripheral handler and deterministic
completion injection for native CTest runs.
