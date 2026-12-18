# Hardware port layer (ESP32-C3)

### `port_gpio.br`
GPIO set/clear/read.

Depends on: `k_types.br`

### `port_timer.br`
Polled system timer (tick source).

Depends on: `memmap_esp32c3.br`, `k_types.br`

### `port_uart.br`
UART0 driver, wired for 9600-baud HC-12 on GPIO20/21; repoint for other uses.

Depends on: `k_types.br`

### `port_buzzer.br`
Passive buzzer on GPIO5.

Depends on: `k_types.br`, `port_gpio.br`

### `port_wdt.br`
Disables both ESP32-C3 watchdogs.

Depends on: `k_types.br`

### `port_hal.br`
hal_init() wiring the port_* drivers together.

Depends on: `k_types.br`, `port_wdt.br`, `port_gpio.br`, `port_uart.br`

### `port_cpu.br`
Register save/restore context layout matching BedRock's RISC-V backend.

Depends on: `memmap_esp32c3.br`
