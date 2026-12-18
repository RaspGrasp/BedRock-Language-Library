# BedRock Reusable Modules — pulled from the BRX bundle (flat + scalable)

Extracted from the BRX-Kernel-System-Apps package for reuse in *new* BedRock
projects instead of rewriting them from scratch. Everything here is plain
`.br` (or a host-side `.py` tool) with no dependency on BRX's own 3-image
(kernel / system / apps) ABI.

## Two layers: a flat runtime layout + a scalable catalog on top

**The code itself stays flat, on purpose.** Every `.br` file lives directly
in this folder's root, and every `include "...";` inside them was rewritten
to a bare filename (no `../` paths). BedRock resolves `include "name.br";`
against the source file's own directory first, so as long as these files
stay together in one folder (copy the whole folder into your project, e.g.
as `brc3_lib/`), every include just works with no editing — `include
"k_heap.br";` and go. **Never nest a module into a subfolder** or includes
that reference it break.

Two modules are the exception and are listed under
[Modules that are not drop-in as published](#modules-that-are-not-drop-in-as-published)
below: `k_heap.br` and `k_image.br` include `brx_abi.br` (and `k_image.br`
also `k_usb.br`), which are BRX-specific and deliberately not shipped here.

**Scale and organization live one layer up, in two places that don't touch
the code:**
- [`MODULES.json`](MODULES.json) — the machine-readable manifest: every
  module's id, category, dependencies, one-line summary, and whether it's a
  reusable drop-in or a template-only file. This is what makes the library
  scalable: to add a new module later, drop the `.br` file in the root and
  append one entry here — nothing else has to move.
- [`catalog/`](catalog/INDEX.md) — a human-readable browsable index
  generated from that manifest, one page per category
  (`catalog/port.md`, `catalog/memory.md`, `catalog/net.md`, ...), plus
  `catalog/tools.md` for the Python tools. Start at
  [`catalog/INDEX.md`](catalog/INDEX.md).

So: browse by category in `catalog/`, look a module's dependency graph up in
`MODULES.json`, but always `include` and copy from the flat root.

## What's in here

### Hardware port layer (ESP32-C3)
Register-level drivers, the part of BRX least tied to BRX itself:
- `port_gpio.br` — GPIO set/clear/read.
- `port_timer.br` — polled system timer (tick source).
- `port_uart.br` — UART0 driver, wired for a 9600-baud HC-12 radio on
  GPIO20/21; repoint the pins/baud for any other UART use.
- `port_buzzer.br` — passive buzzer on GPIO5.
- `port_wdt.br` — disables both ESP32-C3 watchdogs.
- `port_hal.br` — one `hal_init()` that wires the above together.
- `port_cpu.br` — register save/restore context layout matching BedRock's
  RISC-V backend; reusable for your own preemptive scheduler on this target.

### Display (three modules)
- `oled_ssd1306.br` — bit-banged I²C driver for the SSD1306 128x64 OLED
  (SDA=GPIO10, SCL=GPIO7, addr 0x3C). Re-pin the two `root` GPIO masks for
  different wiring.
- `font5x7.br` — 5x7 bitmap font (A-Z, digits) for text on that OLED. It
  also carries `font_col()`, which is what the ST7789 driver draws glyphs
  with. Depends on `oled_ssd1306.br`.
- `st7789.br` — bit-banged SPI driver (mode 0, MSB first) for the ST7789
  172x320 colour TFT, written for the ESP32-C3 on RISC-V: init, fill, pixel,
  RGB565 colours and text. The pin constants at the top of the file
  (`TFT_SCLK_PIN`, `TFT_MOSI_PIN`, `TFT_CS_PIN`, `TFT_DC_PIN`,
  `TFT_RES_PIN`) are placeholders chosen to avoid the GPIOs BRX itself uses;
  change them for your own wiring. Depends on `font5x7.br` and
  `k_types.br`. Its own package — README, test program, the RV32IM emulator
  used to decode the bit-banged SPI stream, and the decoded framebuffer — is
  published with the driver in the library.

### Memory management
- `k_heap.br` — first-fit heap allocator, 8-byte headers, free-block
  merging, owner tags (kernel/system/app) so you can see who holds what and
  clean up an exited task's blocks. The most broadly useful single file here
  — with one caveat: it also includes `brx_abi.br`, which is not in this
  package, so it does not compile as shipped (see below).
- `k_mem.br` — the simple bump/physical memory manager underneath it.

### Flash / storage
- `k_flash.br` — calls the ESP32-C3's ROM flash routines from BedRock via a
  small RAM trampoline that bridges BedRock's calling convention to the
  ROM's standard RISC-V one (needed because the chip itself is busy erasing/
  writing flash while this runs).
- `k_image.br` — a minimal firmware-image format (64-byte header + payload +
  CRC32) for loading a second binary out of flash at runtime. Also includes
  `brx_abi.br` and `k_usb.br`, neither of which is in this package, so it
  does not compile as shipped either (see below).

### Communication & crypto
- `net_chacha.br` — standalone ChaCha20 stream cipher (RFC 8439),
  encrypt-only, zero BRX dependency. Load a 32-byte key, set a nonce, crypt a
  byte buffer.
- `net_link.br` — generic framed link layer over UART (`0xA5` sync byte,
  type/seq/len/payload/CRC16-CCITT), written for an HC-12 radio but not
  specific to it.
- `usbsync.br` — watches USB serial RX for a magic string (`"BRXUPD"`) to
  trigger a mode switch. Reusable pattern for "type a magic word to drop
  into update/recovery mode" — just change the string.

### Scheduling & capabilities
- `k_sched.br` — small round-robin scheduler with fixed time slices, built on
  `port_timer.br` + `port_cpu.br`.
- `k_cap.br` — a flat, parallel-array capability table (type/rights/object/
  badge) — a lightweight access-control pattern.

### Service bus pattern
- `svc_types.br` + `svc_registry.br` — the minimal piece of BRX's service
  bus: stable numeric service IDs plus `svc_register(id, handler)` /
  dispatch by ID. A clean, small pattern for structuring any multi-module
  BedRock firmware.

### Base types
- `k_types.br` — the base result/error codes (`OK`, `ERR`, `ERR_NOMEM`,
  `ERR_INVAL`, `ERR_NOCAP`, `ERR_FULL`, `ERR_NOTFOUND`, ...).

### Memory map
- `memmap_esp32c3.br` — kept as a *template*, not a drop-in: it documents the
  pattern (one file is the single source of truth for every `BASE`/`STACK`/
  `DATA` root address) but the addresses are specific to BRX's own 3-image
  RAM layout. Copy it and change the addresses for your own project's layout.

### Host-side tools (`tools/`, Python, run on your PC — not BedRock includes)
- `brx_pack.py` — packs a compiled `.bin` into the header+CRC32 image format
  `k_image.br` expects.
- `brx_update.py` — talks to the serial update protocol (`INFO` / `PUT` /
  `WRITE` / `BOOT`) to flash a new image over USB.

## Modules that are not drop-in as published

The include audit above is about the flat layout, not about every file's
dependencies. Two modules pull in BRX files that are deliberately not part of
this library, so they will not compile from this folder until you supply
them:

- `k_heap.br` includes `memmap_esp32c3.br`, `brx_abi.br` and `k_types.br`.
  `brx_abi.br` is BRX's shared-memory ABI between its three separately-built
  images, listed under "left out on purpose" below because it is
  product-specific. The allocator's own code does not need it to work, but
  the file as shipped includes it, so the include has to resolve before it
  compiles.
- `k_image.br` includes `memmap_esp32c3.br`, `brx_abi.br`, `k_usb.br` and
  `k_flash.br`. `k_usb.br` is BRX's update-mode/USB layer, also left out on
  purpose. Same situation: the image format itself is small and self-
  contained, but the shipped file includes both.

Neither file is present in this package or elsewhere in the library, and
`MODULES.json` still marks both modules `"reusable": true` — that flag is
about the code being written to be reusable, not a claim that the file
compiles unmodified. If you want either one, take it from the BRX bundle
along with `brx_abi.br` (and `k_usb.br` for `k_image.br`), or delete the
unused include in your own copy.

Both also include `memmap_esp32c3.br`, which is shipped but is a template:
its `BASE`/`STACK`/`DATA` addresses are BRX's own 3-image RAM layout, so
they need changing for any other project.

## Left out on purpose (BRX-specific, not a drop-in library)

- `abi/brx_abi.br`, `abi/kapi.br`, `abi/ui.br` — BRX's own shared-memory ABI
  and phone-style widget set between its three separately-built images.
  Worth reading as a *pattern*, not including unmodified elsewhere.
- `kernel/k_boot.br` — BRX's own boot logo/animation.
- `kernel/k_svc.br`, `kernel/k_update.br`, `kernel/k_usb.br` — BRX's specific
  update-mode state machine (tightly wired to its own image slots).
- `desktop/*`, `apps/*`, `system/*` — the BRX shell, home screen and its two
  bundled apps (BIC, myM). Product-specific, not library code.
- `net/net_bic.br` — the BIC session layer (handshake, replay protection,
  inbox) on top of `net_link.br` + `net_chacha.br`; a good read for how to
  combine the two reusable net modules, but it also pulls in BRX's `kapi.br`.

## See also
`brc3_lib` (https://github.com/RaspGrasp/brc3_lib) is the project's official,
already-published package library (`gpio.br`, `serial.br`, `print.br`,
`mem_byte.br`, `delay.br`, `morse*.br`, `stat.br`, ESP32-C3 helpers, x86 host
helpers). Install any of it with `brc3 ins <name>`. The modules in this
folder are the ones that were *not* already in that library.

These modules live in two places on GitHub: `brc3_lib` keeps them flat, which is the copy to compile against, and `BedRock-Language-Library` sorts the same files into category folders for browsing - read it there, build from here.
