/*
 * Written from the INMOS IMS G364 datasheet (INMOS Graphics Databook, 2nd ed.,
 * 1990) and observed guest bus behaviour; see docs/g364.md.
 *
 * Functional model of the Jazz video board: the IMS G364 colour video
 * controller (register file, palette, 64x64x2 hardware cursor, pixel
 * unpacking) plus the few board registers the guests touch around it.
 * Section numbers below ("spec 3.2", "spec 8A.6") are docs/g364.md's.
 *
 * Self-contained: no dependency on the rest of the simulator.  The
 * integrator routes guest physical accesses for which claims(pa) is true
 * to read()/write(), and calls render() once per displayed frame with a
 * pointer to the VRAM backing store (guest PA 0x4000_0000, spec 8A.3).
 *
 * Physical windows (spec 8 / 8A.1 / 8A.6):
 *   0x6008_0000-0x6008_1FFF  G364 registers.  Word index n is at
 *                            base + stride*n, stride = 4 or 8 from boot
 *                            location bit 6 (Jazz writes 0x76: stride 8).
 *                            The 24-bit value is in host bits 23:0.
 *   0x6000_0000 (R)          board probe, the guest accepted 0x10
 *   0x6000_0008 (R)          board probe, the guest accepted 0
 *   0x6000_0B00, 0x6000_0D00 (W) board registers, function UNKNOWN
 *   0x6018_0000 (W)          G364 reset strobe (inferred, spec 8A.6)
 *   0x6018_2000 (R)          board probe, the guest accepted 0
 *
 * NOT MODELLED (spec 6, 8A.7): FrameInactive / a vertical-retrace
 * interrupt.  The G364 itself has no interrupt or vblank status, and no
 * guest up to the NT logon uses a board-level one.  See VBLANK HOOK below.
 */
#ifndef __G364_HH__
#define __G364_HH__

#include <cstddef>
#include <cstdint>

class g364_t {
public:
  /* physical windows */
  static const uint64_t G364_BASE = 0x60080000ULL;
  static const uint64_t G364_SIZE = 0x2000ULL;   /* 1024 words x 8 bytes */
  static const uint64_t BOARD_PROBE0 = 0x60000000ULL;
  static const uint64_t BOARD_PROBE1 = 0x60000008ULL;
  static const uint64_t BOARD_REG_B00 = 0x60000B00ULL;
  static const uint64_t BOARD_REG_D00 = 0x60000D00ULL;
  static const uint64_t BOARD_RESET = 0x60180000ULL;
  static const uint64_t BOARD_PROBE2 = 0x60182000ULL;
  /* Value the firmware accepted for the 0x6000_0000 probe.  Weak
   * provenance: it came from the old simulator model (spec 8A.6). */
  static const uint8_t BOARD_PROBE0_VALUE = 0x10;

  /* G364 word indices (spec 3) */
  static const uint32_t REG_BOOT = 0x000;
  static const uint32_t REG_HALF_SYNC = 0x021;
  static const uint32_t REG_BACK_PORCH = 0x022;
  static const uint32_t REG_DISPLAY = 0x023;
  static const uint32_t REG_SHORT_DISPLAY = 0x024;
  static const uint32_t REG_BROAD_PULSE = 0x025;
  static const uint32_t REG_VSYNC = 0x026;
  static const uint32_t REG_VPRE_EQUALISE = 0x027;
  static const uint32_t REG_VPOST_EQUALISE = 0x028;
  static const uint32_t REG_VBLANK = 0x029;
  static const uint32_t REG_VDISPLAY = 0x02A;
  static const uint32_t REG_LINE_TIME = 0x02B;
  static const uint32_t REG_LINE_START = 0x02C;   /* alias of TOP_OF_SCREEN */
  static const uint32_t REG_MEM_INIT = 0x02D;
  static const uint32_t REG_TRANSFER_DELAY = 0x02E;
  static const uint32_t REG_MASK = 0x040;
  static const uint32_t REG_CONTROL_A = 0x060;
  static const uint32_t REG_CONTROL_B = 0x070;
  static const uint32_t REG_TOP_OF_SCREEN = 0x080;
  static const uint32_t REG_CURSOR_COLOR1 = 0x0A1;
  static const uint32_t REG_CURSOR_COLOR3 = 0x0A3;
  static const uint32_t REG_CHECKSUM0 = 0x0C0;
  static const uint32_t REG_CHECKSUM2 = 0x0C2;
  static const uint32_t REG_CURSOR_POS = 0x0C7;
  static const uint32_t REG_PALETTE = 0x100;      /* 0x100-0x1FF */
  static const uint32_t REG_CURSOR_STORE = 0x200; /* 0x200-0x3FF */

  /* Control A bits (spec 3.2) */
  static const uint32_t CTLA_ENABLE_VTG = 1u << 0;
  static const uint32_t CTLA_INTERLACED = 1u << 1;
  static const uint32_t CTLA_FORCE_BLANK = 1u << 10;
  static const uint32_t CTLA_INTERLEAVE = 1u << 18;
  static const uint32_t CTLA_CURSOR_DISABLE = 1u << 23;

  static const int CURSOR_DIM = 64;
  static const uint32_t MASK24 = 0xFFFFFFu;

  g364_t();

  /* True for the pages the spec lists (G364 window + board registers).
   * The board's real decode extents are UNKNOWN (spec 8A.6); anything
   * inside these pages that is not a listed register reads 0 and
   * ignores writes. */
  static bool claims(uint64_t pa);

  /* Guest access.  sz = 1, 2, 4 or 8 bytes.  G364 registers move a whole
   * 24-bit value in bits 23:0 (spec 2.2); the guests only use 4-byte
   * accesses, so sub-word G364 accesses read 0 and are ignored on write. */
  uint64_t read(uint64_t pa, int sz);
  void write(uint64_t pa, uint64_t v, int sz);

  /* Power-on reset to the model reset values of spec 3.10.  (The board
   * strobe at 0x6018_0000 is the narrower chip reset of spec 8A.6.) */
  void reset();

  /* Geometry derived from the timing / control registers (spec 3.4.1).
   * bpp() is 1, 2, 4, 8, 15, 16 or 24, or 0 for an illegal depth code
   * (0b111, or 24 bpp without interleave, spec 3.2.1). */
  uint32_t width() const;
  uint32_t height() const;
  uint32_t bpp() const;
  bool interlaced() const;
  /* Linear-framebuffer scan-out (spec 5.4 / 8A.3): frame base =
   * TopOfScreen * 4 bytes, stride = packed width (24 bpp = 32 bits). */
  uint64_t fb_offset() const;
  uint64_t fb_stride() const;
  bool vtg_enabled() const;
  bool blanked() const;   /* Control A ForceBlank */

  uint32_t control_a() const { return ctla; }
  uint32_t mask() const { return mask_reg; }
  uint32_t top_of_screen() const { return tos; }
  /* entry = 0x00RRGGBB (spec 3.7, settled by 8A.4) */
  uint32_t palette_entry(int i) const { return palette[i & 0xff]; }

  bool cursor_enabled() const;
  int32_t cursor_x() const;   /* top-left of the 64x64 cell, signed */
  int32_t cursor_y() const;
  uint32_t cursor_color(int n) const;   /* n = 1..3, 0x00RRGGBB */
  uint16_t cursor_word(int w) const { return cursor_store[w & 0x1ff]; }
  uint32_t cursor_pixel(int x, int y) const;   /* 0..3, spec 3.8 */

  /* Produce the displayed image, width() x height() pixels, row pitch
   * width(), each 0x00RRGGBB, hardware cursor composited.  rgb_pixels is
   * the capacity of rgb.  VRAM bytes beyond vram_bytes read as 0 (VRAM
   * size/aliasing UNKNOWN, spec 9.14).  Returns false, leaving rgb
   * untouched (so the caller can keep the last frame, spec 6.4), when the
   * VTG is off, the mode is illegal or rgb is too small. */
  bool render(const uint8_t *vram, size_t vram_bytes,
              uint32_t *rgb, size_t rgb_pixels) const;

  /* VBLANK HOOK (not implemented, spec 6.4 / 8A.7): if a guest is ever
   * found that uses a retrace interrupt, add a frame timer here that runs
   * only while vtg_enabled(), holds FrameInactive high for
   * (VPreEq+VSync+VPostEq+VBlank)/(that + VDisplay) of the frame
   * (~60 Hz, spec 8A.2), and presents its rising edge to the board's
   * interrupt logic.  The source line, enable and ack are UNKNOWN. */

private:
  uint32_t reg_read(uint32_t idx) const;
  void reg_write(uint32_t idx, uint32_t v);
  void chip_reset();
  uint32_t stride_shift() const;

  uint32_t boot;
  uint32_t timing[16];   /* indices 0x020-0x02F; 0x02C unused (tos) */
  uint32_t mask_reg;
  uint32_t ctla;
  uint32_t ctlb;
  uint32_t tos;          /* Top of Screen == LineStart (spec 3.5) */
  uint32_t cursor_colors[4];   /* [1..3] used */
  uint32_t cursor_pos;
  uint32_t palette[256];
  uint16_t cursor_store[512];
};

#endif
