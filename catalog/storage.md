# Flash / firmware images

### `k_flash.br`
Calls ESP32-C3 ROM flash routines via a RAM trampoline bridging BedRock's calling convention.

Depends on: none

### `k_image.br`
Minimal firmware-image format: 64-byte header + payload + CRC32.

Depends on: `memmap_esp32c3.br`, `k_types.br`, `k_flash.br`

**Not drop-in as published.** Requires `brx_abi.br` and `k_usb.br`, neither of which is in this package: they are BRX's shared-memory ABI and its update-mode/USB layer, deliberately left out as product-specific. As published, `k_image.br` does not compile from the flat folder.
