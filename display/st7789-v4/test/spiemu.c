// Single-board RV32IM emulator for ESP32-C3 BedRock binaries, with an
// ST7789 SPI decoder bolted onto the GPIO peripheral (same CPU core style
// as BRX's tools/emu/emu.c, trimmed to one board + SPI instead of I2C/UART).
// Watches the pins st7789.brx actually drives (SCLK/MOSI/CS/DC/RES as root
// constants in that file) and reconstructs the real command/pixel stream
// the compiled binary sends, byte by byte, exactly as a real ST7789 chip
// would see it. Dumps the resulting framebuffer as a PPM image.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef uint32_t u32; typedef int32_t i32; typedef uint64_t u64; typedef int64_t i64; typedef uint8_t u8; typedef uint16_t u16;

#define RAM_BASE 0x3FC80000u
#define RAM_SIZE 0x60000u
#define FL_BASE  0x42000000u
#define FL_SIZE  0x400000u
#define PER_BASE 0x60000000u
#define PER_SIZE 0x50000u

// pins from st7789.brx: TFT_SCLK_PIN=2 TFT_MOSI_PIN=6 TFT_CS_PIN=8 TFT_DC_PIN=0 TFT_RES_PIN=18
#define M_SCLK (1u<<2)
#define M_MOSI (1u<<6)
#define M_CS   (1u<<8)
#define M_DC   (1u<<0)
#define M_RES  (1u<<18)

#define CMD_CASET 0x2A
#define CMD_RASET 0x2B
#define CMD_RAMWR 0x2C

#define CANVAS_W 240
#define CANVAS_H 320

typedef struct {
  u32 x[32]; u32 pc; u64 cyc;
  u8 *ram, *fl; u32 *per;
  u32 out; // GPIO_OUT bitfield as last written via W1TS/W1TC
  int prev_sclk, prev_cs;
  u32 bitbuf; int bitcnt;
  int last_cmd, mode; // mode: 0=none,1=caset,2=raset,3=ramwr
  u8 param[4]; int param_i;
  int win_x0, win_x1, win_y0, win_y1, cur_x, cur_y;
  int ramwr_hi; // -1 = waiting for high byte
  u16 canvas[CANVAS_H][CANVAS_W];
  int res_lo_seen, res_hi_after_lo_seen; // sanity check that reset pin toggled
  u64 bytes_seen, pixels_seen;
  int misal;
} Dev;

static u32 rd(Dev *d, u32 a, int sz);
static void wr(Dev *d, u32 a, u32 v, int sz);

static void spi_process_byte(Dev *d, int dc, int byte) {
  d->bytes_seen++;
  if (!dc) { // command byte
    d->last_cmd = byte;
    d->param_i = 0;
    if (byte == CMD_CASET) d->mode = 1;
    else if (byte == CMD_RASET) d->mode = 2;
    else if (byte == CMD_RAMWR) { d->mode = 3; d->ramwr_hi = -1; d->cur_x = d->win_x0; d->cur_y = d->win_y0; }
    else d->mode = 0;
    return;
  }
  // data byte
  if (d->mode == 1) { // CASET
    d->param[d->param_i++] = (u8)byte;
    if (d->param_i == 4) { d->win_x0 = (d->param[0]<<8)|d->param[1]; d->win_x1 = (d->param[2]<<8)|d->param[3]; d->mode = 0; }
  } else if (d->mode == 2) { // RASET
    d->param[d->param_i++] = (u8)byte;
    if (d->param_i == 4) { d->win_y0 = (d->param[0]<<8)|d->param[1]; d->win_y1 = (d->param[2]<<8)|d->param[3]; d->mode = 0; }
  } else if (d->mode == 3) { // RAMWR pixel stream
    if (d->ramwr_hi < 0) { d->ramwr_hi = byte; }
    else {
      u16 px = (u16)((d->ramwr_hi << 8) | byte);
      d->ramwr_hi = -1;
      if (d->cur_x >= 0 && d->cur_x < CANVAS_W && d->cur_y >= 0 && d->cur_y < CANVAS_H) {
        d->canvas[d->cur_y][d->cur_x] = px;
        d->pixels_seen++;
      }
      d->cur_x++;
      if (d->cur_x > d->win_x1) { d->cur_x = d->win_x0; d->cur_y++; }
    }
  }
  // else: parameter byte of a command we don't track (COLMOD, MADCTL, ...) -> ignored on purpose
}

static void spi_clock(Dev *d) {
  int sclk = (d->out & M_SCLK) ? 1 : 0;
  int cs   = (d->out & M_CS)   ? 1 : 0;
  if (cs && !d->prev_cs) { /* CS just went high: end of transaction */ }
  if (!cs && d->prev_cs) { d->bitcnt = 0; d->bitbuf = 0; } // CS just went low: fresh byte alignment
  if (!cs && sclk && !d->prev_sclk) { // rising edge while selected
    int mosi = (d->out & M_MOSI) ? 1 : 0;
    d->bitbuf = (d->bitbuf << 1) | (u32)mosi;
    d->bitcnt++;
    if (d->bitcnt == 8) {
      int dc = (d->out & M_DC) ? 1 : 0;
      spi_process_byte(d, dc, d->bitbuf & 0xFF);
      d->bitcnt = 0; d->bitbuf = 0;
    }
  }
  if (d->out & M_RES) { if (d->res_lo_seen) d->res_hi_after_lo_seen = 1; } else { d->res_lo_seen = 1; }
  d->prev_sclk = sclk; d->prev_cs = cs;
}

static u32 mmio_r(Dev *d, u32 a) {
  switch (a) {
    case 0x6000403C: return 0xFFFFFFFFu; // GPIO_IN, unused by this driver
    case 0x60023004: return 0x20000000;
    case 0x60023040: return (u32)((d->cyc >> 32) & 0xFFFFF);
    case 0x60023044: return (u32)d->cyc;
  }
  return d->per[(a - PER_BASE) >> 2];
}
static void mmio_w(Dev *d, u32 a, u32 v) {
  if (a == 0x60004008) { d->out |= v; spi_clock(d); return; }   // GPIO_OUT_W1TS
  if (a == 0x6000400C) { d->out &= ~v; spi_clock(d); return; }  // GPIO_OUT_W1TC
  if (a == 0x60004024 || a == 0x60004028) { return; }           // GPIO enable, no-op here
  d->per[(a - PER_BASE) >> 2] = v;
}
static u32 rd(Dev *d, u32 a, int sz) {
  if (a >= PER_BASE && a < PER_BASE + PER_SIZE) return mmio_r(d, a);
  u8 *p;
  if (a >= RAM_BASE && a < RAM_BASE + RAM_SIZE) p = d->ram + (a - RAM_BASE);
  else if (a >= FL_BASE && a < FL_BASE + FL_SIZE) p = d->fl + (a - FL_BASE);
  else { static int w = 0; if (w++ < 5) fprintf(stderr, "bad read %08x pc=%08x\n", a, d->pc); return 0; }
  u32 v = 0; memcpy(&v, p, sz); return v;
}
static void wr(Dev *d, u32 a, u32 v, int sz) {
  if (a >= PER_BASE && a < PER_BASE + PER_SIZE) { mmio_w(d, a, v); return; }
  if (a >= RAM_BASE && a < RAM_BASE + RAM_SIZE) { memcpy(d->ram + (a - RAM_BASE), &v, sz); return; }
  static int w = 0; if (w++ < 5) fprintf(stderr, "bad write %08x pc=%08x\n", a, d->pc);
}
static void step(Dev *d) {
  u32 pc = d->pc, ins = rd(d, pc, 4), op = ins & 0x7F, rdn = (ins>>7)&31, f3 = (ins>>12)&7, rs1 = (ins>>15)&31, rs2 = (ins>>20)&31, f7 = ins>>25;
  u32 *x = d->x, np = pc + 4; u32 a = x[rs1], b = x[rs2];
  i32 imi = (i32)ins >> 20, ims = ((i32)(ins & 0xFE000000) >> 20) | ((ins>>7)&31);
  switch (op) {
  case 0x37: if (rdn) x[rdn] = ins & 0xFFFFF000; break;
  case 0x17: if (rdn) x[rdn] = pc + (ins & 0xFFFFF000); break;
  case 0x6F: { i32 off = ((i32)(ins & 0x80000000) >> 11) | (ins & 0xFF000) | ((ins>>9)&0x800) | ((ins>>20)&0x7FE); if (rdn) x[rdn] = pc+4; np = pc + off; break; }
  case 0x67: { u32 t = (a + imi) & ~1u; if (rdn) x[rdn] = pc+4; np = t; break; }
  case 0x63: { i32 off = ((i32)(ins & 0x80000000) >> 19) | ((ins<<4)&0x800) | ((ins>>20)&0x7E0) | ((ins>>7)&0x1E); int t = 0;
    switch (f3) { case 0: t = a==b; break; case 1: t = a!=b; break; case 4: t = (i32)a<(i32)b; break; case 5: t = (i32)a>=(i32)b; break; case 6: t = a<b; break; case 7: t = a>=b; break; }
    if (t) np = pc + off; break; }
  case 0x03: { u32 ad = a + imi, v = 0; switch (f3) { case 0: v = (i32)(int8_t)rd(d,ad,1); break; case 1: v = (i32)(int16_t)rd(d,ad,2); break; case 2: v = rd(d,ad,4); break; case 4: v = rd(d,ad,1)&0xFF; break; case 5: v = rd(d,ad,2)&0xFFFF; break; } if (rdn) x[rdn] = v; break; }
  case 0x23: { u32 ad = a + ims; wr(d, ad, b, f3==0?1:f3==1?2:4); break; }
  case 0x13: { u32 v = 0; u32 sh = rs2; switch (f3) { case 0: v = a + imi; break; case 2: v = (i32)a < imi; break; case 3: v = a < (u32)imi; break; case 4: v = a ^ imi; break; case 6: v = a | imi; break; case 7: v = a & imi; break;
    case 1: v = a << sh; break; case 5: v = (ins & 0x40000000) ? (u32)((i32)a >> sh) : a >> sh; break; } if (rdn) x[rdn] = v; break; }
  case 0x33: { u32 v = 0;
    if (f7 == 1) { switch (f3) { case 0: v = a*b; break; case 1: v = (u32)(((i64)(i32)a*(i64)(i32)b)>>32); break; case 2: v = (u32)(((i64)(i32)a*(u64)b)>>32); break; case 3: v = (u32)(((u64)a*(u64)b)>>32); break;
      case 4: v = b==0 ? 0xFFFFFFFFu : ((i32)a==INT32_MIN && (i32)b==-1) ? a : (u32)((i32)a/(i32)b); break; case 5: v = b==0 ? 0xFFFFFFFFu : a/b; break;
      case 6: v = b==0 ? a : ((i32)a==INT32_MIN && (i32)b==-1) ? 0 : (u32)((i32)a%(i32)b); break; case 7: v = b==0 ? a : a%b; break; } }
    else switch (f3) { case 0: v = (f7&0x20) ? a-b : a+b; break; case 1: v = a << (b&31); break; case 2: v = (i32)a<(i32)b; break; case 3: v = a<b; break; case 4: v = a^b; break; case 5: v = (f7&0x20) ? (u32)((i32)a>>(b&31)) : a>>(b&31); break; case 6: v = a|b; break; case 7: v = a&b; break; }
    if (rdn) x[rdn] = v; break; }
  case 0x0F: break;
  case 0x73: if (rdn) x[rdn] = 0; break;
  default: { static int w=0; if (w++<5) fprintf(stderr,"illegal instruction %08x at %08x\n", ins, pc); }
  }
  x[0] = 0; d->pc = np; d->cyc++;
}
static void write_ppm(Dev *d, const char *fn, int x0, int y0, int w, int h) {
  FILE *f = fopen(fn, "wb");
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    u16 px = d->canvas[y0+y][x0+x];
    int r5 = (px >> 11) & 0x1F, g6 = (px >> 5) & 0x3F, b5 = px & 0x1F;
    int r = (r5 * 255) / 31, g = (g6 * 255) / 63, b = (b5 * 255) / 31;
    fputc(r, f); fputc(g, f); fputc(b, f);
  }
  fclose(f);
}
int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: spiemu program.bin [max_instructions]\n"); return 1; }
  u64 maxi = argc > 2 ? strtoull(argv[2], 0, 10) : 20000000ull;
  Dev *d = calloc(1, sizeof(Dev));
  d->ram = calloc(1, RAM_SIZE); d->fl = calloc(1, FL_SIZE); d->per = calloc(1, PER_SIZE);
  FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
  fread(d->fl + 8, 1, FL_SIZE - 8, f); fclose(f);
  d->pc = FL_BASE + 8; d->prev_sclk = 0; d->prev_cs = 1; d->mode = 0; d->ramwr_hi = -1;
  u64 i;
  for (i = 0; i < maxi; i++) step(d);
  fprintf(stderr, "ran %llu instructions, pc=%08x\n", (unsigned long long)i, d->pc);
  fprintf(stderr, "SPI bytes decoded: %llu, pixels written: %llu\n", (unsigned long long)d->bytes_seen, (unsigned long long)d->pixels_seen);
  fprintf(stderr, "RES pin toggled low then high: %s\n", d->res_hi_after_lo_seen ? "yes" : "no");
  fprintf(stderr, "last window: x[%d..%d] y[%d..%d]\n", d->win_x0, d->win_x1, d->win_y0, d->win_y1);
  write_ppm(d, "gram_full.ppm", 0, 0, CANVAS_W, CANVAS_H);
  // crop to the panel's visible area per st7789.brx's TFT_XOFF/TFT_YOFF (34,0) and TFT_W/TFT_H (172,320)
  write_ppm(d, "panel_visible.ppm", 34, 0, 172, 320);
  return 0;
}
