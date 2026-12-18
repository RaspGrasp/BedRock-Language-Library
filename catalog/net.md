# Communication & crypto

### `net_chacha.br`
Standalone ChaCha20 stream cipher (RFC 8439), encrypt-only.

Depends on: none

### `net_link.br`
Generic framed UART link layer: sync byte + type/seq/len/payload + CRC16-CCITT.

Depends on: `k_types.br`, `port_uart.br`, `port_timer.br`

### `usbsync.br`
Watches USB serial for a magic string to trigger a mode switch (e.g. update/recovery).

Depends on: none
