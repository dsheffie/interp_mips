/*
 * Written from the INMOS IMS G364 datasheet (INMOS Graphics Databook, 2nd ed.,
 * 1990) and observed guest bus behaviour; see docs/g364.md.
 *
 * Functional model of the Jazz video board around the IMS G364.  See
 * g364.hh for the interface; section numbers are docs/g364.md's.
 */
#include <cstring>
#include "g364.hh"

g364_t::g364_t() {
  reset();
}

bool g364_t::claims(uint64_t pa) {
  if(pa >= G364_BASE and pa < (G364_BASE + G364_SIZE)) {
    return true;
  }
  /* board registers: page granularity, extents UNKNOWN (spec 8A.6) */
  uint64_t page = pa & ~0xFFFULL;
  return page == BOARD_PROBE0 or page == BOARD_RESET or page == BOARD_PROBE2;
}

/* Spec 3.10 model reset values: Control A = 0 (VTG off, cursor shown,
 * 1 bpp), boot = 0 (32-bit alignment), Mask = 0xFFFFFF so a guest that
 * never writes it still gets a picture, everything else 0. */
void g364_t::reset() {
  boot = 0;
  memset(timing, 0, sizeof(timing));
  mask_reg = MASK24;
  ctla = 0;
  ctlb = 0;
  tos = 0;
  memset(cursor_colors, 0, sizeof(cursor_colors));
  cursor_pos = 0;
  memset(palette, 0, sizeof(palette));
  memset(cursor_store, 0, sizeof(cursor_store));
}

/* The 0x6018_0000 strobe (spec 8A.6): every guest writes it directly
 * before the boot location, which is only legal straight after a chip
 * reset [DS 8.8.5].  Reset clears the VTG enable [DS-family 11.1.11] and
 * the chip forgets its bus alignment until the boot location is written
 * again.  Palette and datapath registers keep their contents across a
 * reset [DS-family 11.1.11], so nothing else is touched. */
void g364_t::chip_reset() {
  ctla &= ~CTLA_ENABLE_VTG;
  boot = 0;
}

/* Boot bit 6: word index on ADBus3-12 (stride 8) instead of ADBus2-11
 * (stride 4) [DS 8.10].  Only 10 index bits exist, so the index wraps
 * inside the 8 KB window; in 64-bit mode ADBus2 is not decoded, so the
 * upper word of each doubleword aliases the register (spec 2.2). */
uint32_t g364_t::stride_shift() const {
  return (boot & (1u << 6)) ? 3 : 2;
}

uint64_t g364_t::read(uint64_t pa, int sz) {
  if(pa >= G364_BASE and pa < (G364_BASE + G364_SIZE)) {
    if(sz < 4) {
      return 0;
    }
    uint32_t idx = static_cast<uint32_t>((pa - G364_BASE) >> stride_shift()) & 0x3ff;
    return reg_read(idx);
  }
  /* Board probes: return what the guest accepted (spec 8A.6).  Only the
   * 0x6000_0000 value is non-zero; everything else reads 0. */
  if(pa == BOARD_PROBE0) {
    return BOARD_PROBE0_VALUE;
  }
  return 0;
}

void g364_t::write(uint64_t pa, uint64_t v, int sz) {
  if(pa >= G364_BASE and pa < (G364_BASE + G364_SIZE)) {
    /* No byte mode on the G364 [DS 8.4]; guests never issue one. */
    if(sz < 4) {
      return;
    }
    uint32_t idx = static_cast<uint32_t>((pa - G364_BASE) >> stride_shift()) & 0x3ff;
    reg_write(idx, static_cast<uint32_t>(v) & MASK24);
    return;
  }
  if(pa == BOARD_RESET) {
    chip_reset();
    return;
  }
  /* 0x6000_0000 (byte), 0x6000_0B00, 0x6000_0D00: accepted, function
   * UNKNOWN (spec 8A.6).  Nothing reads them back, so nothing is kept. */
}

/* Every defined location reads back what was written (spec 7.2).  This
 * matters for Control A: the NT driver read-modify-writes it (8A.5). */
uint32_t g364_t::reg_read(uint32_t idx) const {
  if(idx >= REG_CURSOR_STORE) {
    return cursor_store[idx - REG_CURSOR_STORE];
  }
  if(idx >= REG_PALETTE) {
    return palette[idx - REG_PALETTE];
  }
  if(idx >= REG_CURSOR_COLOR1 and idx <= REG_CURSOR_COLOR3) {
    return cursor_colors[idx - (REG_CURSOR_COLOR1 - 1)];
  }
  if(idx == REG_LINE_START or idx == REG_TOP_OF_SCREEN) {
    return tos;
  }
  if(idx >= REG_HALF_SYNC and idx <= REG_TRANSFER_DELAY) {
    return timing[idx & 0xf];
  }
  switch(idx)
    {
    case REG_BOOT:       return boot;
    case REG_MASK:       return mask_reg;
    case REG_CONTROL_A:  return ctla;
    case REG_CONTROL_B:  return ctlb;
    case REG_CURSOR_POS: return cursor_pos;
    default:             break;
    }
  /* checksums (accumulation function unspecified, spec 3.9) and
   * reserved locations read 0 */
  return 0;
}

void g364_t::reg_write(uint32_t idx, uint32_t v) {
  if(idx >= REG_CURSOR_STORE) {
    /* 16-bit words in a 24-bit location (spec 3.8) */
    cursor_store[idx - REG_CURSOR_STORE] = static_cast<uint16_t>(v);
    return;
  }
  if(idx >= REG_PALETTE) {
    /* accessible at any time, no vblank wait needed (spec 3.7, 8A.4) */
    palette[idx - REG_PALETTE] = v;
    return;
  }
  if(idx >= REG_CURSOR_COLOR1 and idx <= REG_CURSOR_COLOR3) {
    cursor_colors[idx - (REG_CURSOR_COLOR1 - 1)] = v;
    return;
  }
  /* LineStart and Top of Screen are two views of one pointer (spec 3.5) */
  if(idx == REG_LINE_START or idx == REG_TOP_OF_SCREEN) {
    tos = v;
    return;
  }
  /* Datapath writes take effect even with the VTG running (spec 2.3
   * guidance); a real chip would corrupt them, no correct driver does it. */
  if(idx >= REG_HALF_SYNC and idx <= REG_TRANSFER_DELAY) {
    timing[idx & 0xf] = v;
    return;
  }
  switch(idx)
    {
    case REG_BOOT:
      /* Repeat writes are harmless to allow (spec 3.1). */
      boot = v;
      break;
    case REG_MASK:
      mask_reg = v;
      break;
    case REG_CONTROL_A:
      ctla = v;
      break;
    case REG_CONTROL_B:
      ctlb = v;
      break;
    case REG_CURSOR_POS:
      cursor_pos = v;
      break;
    default:
      /* checksums are read-only; reserved locations "must not be
       * written" [DS], ignore */
      break;
    }
}

uint32_t g364_t::width() const {
  return timing[REG_DISPLAY & 0xf] * 4;
}

/* VDisplay is in half lines: non-interlaced shows VDisplay/2 lines; an
 * interlaced frame shows VDisplay lines (VDisplay/2 per field), spec 3.4. */
uint32_t g364_t::height() const {
  uint32_t vd = timing[REG_VDISPLAY & 0xf];
  return interlaced() ? vd : vd / 2;
}

bool g364_t::interlaced() const {
  return (ctla & CTLA_INTERLACED) != 0;
}

/* Control A 22:20, spec 3.2.1.  24 bpp exists only interleaved. */
uint32_t g364_t::bpp() const {
  switch((ctla >> 20) & 7)
    {
    case 0: return 1;
    case 1: return 2;
    case 2: return 4;
    case 3: return 8;
    case 4: return 15;
    case 5: return 16;
    case 6: return (ctla & CTLA_INTERLEAVE) ? 24 : 0;
    default: break;
    }
  return 0;
}

/* Spec 5.4 / 8A.3: 4 bytes per transfer-address unit (inferred). */
uint64_t g364_t::fb_offset() const {
  return static_cast<uint64_t>(tos) * 4;
}

/* The G364 has no stride register (spec 5.4).  On Jazz the reload period
 * (MemInit + TransferDelay = 4096 px) is not tied to the line, so the
 * scan-out is one continuous packed byte stream (spec 8A.3): stride is the
 * packed line width, 24 bpp counting as 32 bits (spec 5.3).  If a mode
 * other than 1280x1024x8 ever looks sheared, this is the first suspect. */
uint64_t g364_t::fb_stride() const {
  uint32_t b = bpp();
  uint32_t bits = (b == 24) ? 32 : (b == 15) ? 16 : b;
  return (static_cast<uint64_t>(width()) * bits) / 8;
}

bool g364_t::vtg_enabled() const {
  return (ctla & CTLA_ENABLE_VTG) != 0;
}

bool g364_t::blanked() const {
  return (ctla & CTLA_FORCE_BLANK) != 0;
}

bool g364_t::cursor_enabled() const {
  return (ctla & CTLA_CURSOR_DISABLE) == 0;
}

/* X in 23:12, Y in 11:0, each 12-bit two's complement (spec 3.6). */
int32_t g364_t::cursor_x() const {
  return static_cast<int32_t>(cursor_pos << 8) >> 20;
}

int32_t g364_t::cursor_y() const {
  return static_cast<int32_t>(cursor_pos << 20) >> 20;
}

uint32_t g364_t::cursor_color(int n) const {
  return cursor_colors[n & 3];
}

/* Spec 3.8 (geometry settled by 8A.5): row-major, 8 words per row, pixel
 * k of a word in bits 2k+1:2k, pixel 0 leftmost, bit 2k+1 the high bit. */
uint32_t g364_t::cursor_pixel(int x, int y) const {
  uint16_t w = cursor_store[(y * 8 + (x >> 3)) & 0x1ff];
  return (w >> (2 * (x & 7))) & 3;
}

bool g364_t::render(const uint8_t *vram, size_t vram_bytes,
                    uint32_t *rgb, size_t rgb_pixels) const {
  uint32_t w = width();
  uint32_t h = height();
  uint32_t b = bpp();
  /* VTG stopped: no video (spec 6.4).  Leave the caller's last frame. */
  if(not vtg_enabled() or b == 0 or w == 0 or h == 0) {
    return false;
  }
  if(static_cast<size_t>(w) * h > rgb_pixels) {
    return false;
  }
  /* ForceBlank wins over everything, timing keeps running (spec 6.4). */
  if(blanked()) {
    for(size_t i = 0; i < static_cast<size_t>(w) * h; i++) {
      rgb[i] = 0;
    }
    return true;
  }

  /* Pseudo-colour: one pixel value addresses all three channels, each
   * through its own byte of the mask (spec 3.3), so fold mask + palette
   * into one 256-entry table.  True colour bypasses the mask and sends
   * each left-justified component through its own LUT channel (spec 4). */
  uint32_t lut[256];
  for(uint32_t i = 0; i < 256; i++) {
    uint32_t ir = i & ((mask_reg >> 16) & 0xff);
    uint32_t ig = i & ((mask_reg >> 8) & 0xff);
    uint32_t ib = i & (mask_reg & 0xff);
    lut[i] = (palette[ir] & 0xff0000) | (palette[ig] & 0x00ff00) | (palette[ib] & 0x0000ff);
  }

  uint64_t base = fb_offset();
  uint64_t stride = fb_stride();
  for(uint32_t y = 0; y < h; y++) {
    uint64_t line = base + y * stride;
    uint32_t *out = rgb + static_cast<size_t>(y) * w;
    for(uint32_t x = 0; x < w; x++) {
      uint32_t c = 0;
      if(b <= 8) {
        /* Little-endian ports (spec 5.1, 8A.3): first pixel in the lowest
         * byte, least-significant bits first within a byte (spec 5.2). */
        uint64_t bit = static_cast<uint64_t>(x) * b;
        uint64_t a = line + (bit >> 3);
        uint32_t byte = (a < vram_bytes) ? vram[a] : 0;
        c = lut[(byte >> (bit & 7)) & ((1u << b) - 1)];
      }
      else if(b == 24) {
        /* 4 bytes per pixel: B, G, R, unused (spec 5.3) */
        uint64_t a = line + static_cast<uint64_t>(x) * 4;
        uint32_t pb = (a + 0 < vram_bytes) ? vram[a + 0] : 0;
        uint32_t pg = (a + 1 < vram_bytes) ? vram[a + 1] : 0;
        uint32_t pr = (a + 2 < vram_bytes) ? vram[a + 2] : 0;
        c = (palette[pr] & 0xff0000) | (palette[pg] & 0x00ff00) | (palette[pb] & 0x0000ff);
      }
      else {
        uint64_t a = line + static_cast<uint64_t>(x) * 2;
        uint32_t lo = (a < vram_bytes) ? vram[a] : 0;
        uint32_t hi = (a + 1 < vram_bytes) ? vram[a + 1] : 0;
        uint32_t p = lo | (hi << 8);
        uint32_t ir, ig, ib;
        if(b == 16) {
          /* B4:G6:R6 as printed in the datasheet (spec 5.3, open q 3) */
          ib = (p & 0xf) << 4;
          ig = ((p >> 4) & 0x3f) << 2;
          ir = ((p >> 10) & 0x3f) << 2;
        }
        else {
          ib = (p & 0x1f) << 3;
          ig = ((p >> 5) & 0x1f) << 3;
          ir = ((p >> 10) & 0x1f) << 3;
        }
        c = (palette[ir] & 0xff0000) | (palette[ig] & 0x00ff00) | (palette[ib] & 0x0000ff);
      }
      out[x] = c;
    }
  }

  /* Cursor merges after the palettes and bypasses mask and main LUT
   * (spec 3.8); position is the cell's top-left, may be off-screen. */
  if(cursor_enabled()) {
    int32_t cx = cursor_x();
    int32_t cy = cursor_y();
    for(int y = 0; y < CURSOR_DIM; y++) {
      int32_t sy = cy + y;
      if(sy < 0 or sy >= static_cast<int32_t>(h)) {
        continue;
      }
      for(int x = 0; x < CURSOR_DIM; x++) {
        int32_t sx = cx + x;
        if(sx < 0 or sx >= static_cast<int32_t>(w)) {
          continue;
        }
        uint32_t v = cursor_pixel(x, y);
        if(v != 0) {
          rgb[static_cast<size_t>(sy) * w + sx] = cursor_colors[v];
        }
      }
    }
  }
  return true;
}
