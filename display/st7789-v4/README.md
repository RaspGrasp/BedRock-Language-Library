# ST7789 BedRock Driver (ESP32-C3) — screen-specific package

A standalone BedRock driver for ST7789 SPI color TFT panels — the 1.47"
172x320 module (SPI, unsoldered, ST7789 controller) you linked. Pulled out of
the larger BedRock-Reusable-Modules library as its own package, containing
only what this one driver needs.

## Files
- `st7789.brx` — the driver: init, bit-banged SPI, fill/pixel/clear, RGB565
  colors, text (`tft_text` for a numeric character-code array, `tft_text_str`
  for a real string literal — see Usage).
- `font5x7.brx` — the 5x7 bitmap font it draws text with (trimmed down to
  just `font_col()`; the original copy in the full library also carries
  unrelated OLED-drawing helpers this driver doesn't use).
- `k_types.brx` — base result codes (`OK`, `ERR`, ...).
- `test/` — the actual test program and emulator used to verify this
  driver (see below) — not needed to use the driver, kept for proof and so
  you can re-run or extend the test yourself.

All three root files include each other by bare filename, so keep them
together in one folder and just `include "st7789.brx";` from your program.

## Wiring
```
GND -> GND     VDD/VCC -> 3.3V      BL -> 3.3V (or control it yourself)
SCL -> GPIO2   (clock)              SDA -> GPIO6   (data in)
RES -> GPIO18  (reset)               DC -> GPIO0   (data/command)
CS  -> GPIO8   (chip select)
```
These are placeholder pins chosen to avoid the GPIOs BRX's own buttons/
buzzer/UART use — change `TFT_SCLK_PIN` / `TFT_MOSI_PIN` / `TFT_CS_PIN` /
`TFT_DC_PIN` / `TFT_RES_PIN` at the top of `st7789.brx` for your own wiring.

## Usage
```c
include "st7789.brx";

fn main() {
    tft_init();
    tft_clear(TFT_BLACK);
    tft_fill_rect(10, 20, 60, 40, TFT_RED);

    // A real string literal — use tft_text_str, and pass it BY REFERENCE
    // with `&` so the function gets the string's address, not its first word.
    let msg = "HI";
    tft_text_str(5, 110, &msg, 2, TFT_WHITE, TFT_BLACK, 4);

    // A plain numeric array of character codes — use tft_text, also by `&`.
    let nums = [72, 73];
    tft_text(5, 220, &nums, 2, TFT_YELLOW, TFT_BLACK, 3);

    loop { }
}
```
Always pass the array/string with `&name`, never bare `name` — a bare name
passes the value stored at the array's first element, not its address, same
as in any other pass-by-reference language.

Two text functions exist because BedRock stores the two differently:
- `tft_text(x, y, arr, len, fg, bg, scale)` — for a plain `let arr = [...];`
  numeric array, where `[]` indexing (one 32-bit word per element) is exactly
  right.
- `tft_text_str(x, y, s, len, fg, bg, scale)` — for a real `let s = "...";`
  string literal, which BedRock packs 4 ASCII bytes per 32-bit word. `[]`
  indexing always strides by a whole word, so it reads the wrong bytes on a
  packed string — `tft_text_str` instead reads the containing word with
  `peek` and shifts out the right byte, the same idiom this codebase's own
  `font5x7.brx` (the original `oled_draw_str_c`) already used for strings.

## How this was tested (a real emulator, not a guess)

1. **Built the real compiler.** `cargo build --release` on the project's own
   `compiler/` source → the actual `brc3 v4.0.0` binary, not a
   hand-simulation of what the code "should" do.
2. **Compiled a real test program** (`test/test_driver.brx`) against this
   driver to RISC-V: `brc3 test_driver.brx --target riscv -o test_driver.bin`.
   It draws a red box, a green box, a blue bar, a white "HI" (via
   `tft_text_str` on a real string) and a yellow "HI" (via `tft_text` on a
   numeric array) — same program whose output you're looking at in
   `test/final_check.png`.
3. **Wrote a cycle-accurate RV32IM emulator** (`test/spiemu.c`, built on the
   same minimal CPU core as BRX's own `tools/emu/emu.c`) that runs the
   *actual compiled machine code* instruction by instruction and watches the
   exact GPIO pins `st7789.brx` drives. It decodes the bit-banged SPI signal
   the same way a real ST7789 chip would — sampling MOSI on every SCLK
   rising edge while CS is low, splitting the bit stream into command and
   data bytes using the DC pin, tracking `CASET`/`RASET`/`RAMWR` to
   reconstruct the addressed window and the RGB565 pixel stream — and
   reconstructs a real framebuffer image from that decoded stream.
4. **Ran it and checked it against hand math**, not just "does it look
   right": total pixels written, the exact `CASET`/`RASET` window bounds
   (confirming `TFT_XOFF`'s column-offset math), and the per-color/per-glyph
   pixel counts all matched the test program's geometry exactly — e.g. the
   "HI" glyph bit-patterns at scale 4 and scale 3 came out to the same lit-
   pixel counts you get by hand from `font5x7.brx`'s bitmaps for both the
   string path and the array path.
5. **Also confirmed the reset pulse**: the emulator tracks whether `RES`
   was ever driven low and then back high, which it was.

The compiled framebuffer (`test/final_check.png`, cropped to the panel's
visible 172×320 area with the column offset already applied) is the actual
decoded output of the compiled binary, not a mockup — you can see both the
white and yellow "HI" labels rendered correctly.

## What was found and fixed (at the compiler's root, not worked around)

Testing surfaced a real issue in the **compiler** itself, not in this
driver's logic: `brc3` (pre-v4.0.0) always generated code that indexed
`name[i]` as if `name` were a fixed, compile-time data-section label —
correct for a genuine global array or string literal, but wrong whenever
`name` was instead a *function parameter* holding a runtime pointer value
(bound via `pop` in the function's prologue). Using a fixed label there
pointed at a symbol that was never defined, so every such indexed read
silently came back as `0`. This is exactly why none of the existing BRX
drivers (`oled_ssd1306.brx`'s `fb[idx]`, `net_chacha.brx`'s `cc_keyb[i]`, ...)
ever passed an array as a parameter to index elsewhere — they always
indexed a global or local array directly by name, from the function that
declared it.

**The fix was made in the compiler itself** (`src/ir/builder.rs`): the IR
builder now tracks which names are genuine array/string *data* symbols
(declared with an array literal or a string literal) versus any other name
that merely holds a pointer value — and only uses the fixed-label address
for the former, using the value held in the name's own register for
everything else. This was verified with multiple isolated regression tests
(a local array indexed in its own function, a global array indexed from
another function, an array passed by `&reference` and indexed in the
callee) to confirm the fix was correct and introduced no regressions.

`tft_text` and `tft_text_str` in this package now take the array/string as
a normal `&`-referenced parameter — the way you'd expect in any language —
instead of an earlier workaround version of this driver that routed text
through a shared global buffer to sidestep the bug. That workaround is no
longer needed and this package no longer uses it.

## Re-running the test yourself
```bash
cd test
gcc -O2 -o spiemu spiemu.c
/path/to/brc3 test_driver.brx --target riscv -o test_driver.bin
./spiemu test_driver.bin 200000000
# writes gram_full.ppm (full 240x320 GRAM) and panel_visible.ppm (cropped
# to the real 172x320 panel) — convert with e.g. ImageMagick: `convert
# panel_visible.ppm final_check.png`
```
