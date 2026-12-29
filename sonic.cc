/* SPDX-License-Identifier: BSD-3-Clause */
#include "sonic.hh"

#include <algorithm>
#include <cstring>

namespace {

/* Register numbers: R1. */
enum reg_t : uint32_t {
  CR = 0x00, DCR = 0x01, RCR = 0x02, TCR = 0x03, IMR = 0x04, ISR = 0x05,
  UTDA = 0x06, CTDA = 0x07, TPS = 0x08, TFC = 0x09, TSA0 = 0x0a, TSA1 = 0x0b,
  TFS = 0x0c, URDA = 0x0d, CRDA = 0x0e, CRBA0 = 0x0f, CRBA1 = 0x10,
  RBWC0 = 0x11, RBWC1 = 0x12, EOBC = 0x13, URRA = 0x14, RSA = 0x15,
  REA = 0x16, RRP = 0x17, RWP = 0x18, TRBA0 = 0x19, TRBA1 = 0x1a,
  TBWC0 = 0x1b, TBWC1 = 0x1c, ADDR0 = 0x1d, ADDR1 = 0x1e, LLFA = 0x1f,
  TTDA = 0x20, CEP = 0x21, CAP2 = 0x22, CAP1 = 0x23, CAP0 = 0x24, CE = 0x25,
  CDP = 0x26, CDC = 0x27, SR = 0x28, WT0 = 0x29, WT1 = 0x2a, RSC = 0x2b,
  CRCT = 0x2c, FAET = 0x2d, MPT = 0x2e, MDT = 0x2f, DCR2 = 0x3f
};

const uint16_t CR_HTX = 0x0001, CR_TXP = 0x0002, CR_RXDIS = 0x0004,
  CR_RXEN = 0x0008, CR_STP = 0x0010, CR_ST = 0x0020, CR_RST = 0x0080,
  CR_RRRA = 0x0100, CR_LCAM = 0x0200;

const uint16_t DCR_DW = 0x0020;
const uint16_t DCR2_RJCM = 0x0001;

const uint16_t RCR_PRX = 0x0001, RCR_LBK = 0x0002, RCR_CRCR = 0x0008,
  RCR_LPKT = 0x0040, RCR_BC = 0x0080, RCR_MC = 0x0100, RCR_AMC = 0x0800,
  RCR_PRO = 0x1000, RCR_BRD = 0x2000, RCR_RNT = 0x4000, RCR_ERR = 0x8000,
  RCR_CONFIG = 0xfe00;

const uint16_t TCR_PTX = 0x0001, TCR_BCM = 0x0002, TCR_PMB = 0x0008,
  TCR_CRSL = 0x0080, TCR_NCRS = 0x0100, TCR_CRCI = 0x2000, TCR_PINTR = 0x8000,
  TCR_CONFIG = 0xf000;

const uint16_t ISR_MP = 0x0002, ISR_CRC = 0x0008, ISR_RBAE = 0x0010,
  ISR_RBE = 0x0020, ISR_RDE = 0x0040, ISR_TC = 0x0080, ISR_TXER = 0x0100,
  ISR_TXDN = 0x0200, ISR_PKTRX = 0x0400, ISR_PINT = 0x0800, ISR_LCD = 0x1000;

const uint32_t MAC_LOOPBACK = 1, ENDEC_LOOPBACK = 2;

/* Bit 0 of a link field: end of list. */
const uint16_t EOL = 1;

/* No National document found gives the DP83932's own value, only that revisions
 * count up from 0 (R1, open point O1). */
const uint16_t SILICON_REVISION = 0x0000;

const uint32_t MIN_FRAME = 64;  /* with the FCS */
const uint64_t TIMER_NS = 200;  /* half the 10 MHz transmit clock: R27 */

/* A list without an end is sent forever by the chip.  Here TXP would never
 * return, so a longer list goes on at later ticks (R17). */
const uint32_t TX_BATCH = 64;
const uint64_t TX_RESUME_NS = 50000;

/* IEEE 802.3 clause 3.2.9: bits least significant first, both ends inverted. */
uint32_t fcs_of(const uint8_t *p, size_t len) {
  uint32_t crc = 0xffffffffu;
  for(size_t i = 0; i < len; i++) {
    crc ^= p[i];
    for(int b = 0; b < 8; b++) {
      crc = (crc & 1) ? (crc >> 1) ^ 0xedb88320u : (crc >> 1);
    }
  }
  return ~crc;
}

void append_fcs(std::vector<uint8_t> &pkt) {
  uint32_t fcs = fcs_of(pkt.data(), pkt.size());
  for(int i = 0; i < 4; i++) {
    pkt.push_back(static_cast<uint8_t>(fcs >> (8*i)));
  }
}

bool fcs_good(const std::vector<uint8_t> &pkt) {
  if(pkt.size() < 4) {
    return false;
  }
  size_t n = pkt.size() - 4;
  uint32_t fcs = fcs_of(pkt.data(), n);
  for(int i = 0; i < 4; i++) {
    if(pkt[n + i] != static_cast<uint8_t>(fcs >> (8*i))) {
      return false;
    }
  }
  return true;
}

bool is_broadcast(const uint8_t *a) {
  return std::all_of(a, a + 6, [](uint8_t b) { return b == 0xff; });
}

uint32_t join(uint16_t hi, uint16_t lo) {
  return (static_cast<uint32_t>(hi) << 16) | lo;
}

} // namespace

sonic_t::sonic_t() : rba_wait(false), now(0), timer_ref(0) {
  memset(mac, 0, sizeof(mac));
  memset(regs, 0, sizeof(regs));
  memset(cam, 0, sizeof(cam));
  /* The documented reset values: R2.  The rest is undefined on the chip. */
  regs[CR] = CR_RST | CR_STP | CR_RXDIS;
  regs[TCR] = TCR_NCRS | TCR_PTX;
  regs[EOBC] = 0x02f8;
  regs[SR] = SILICON_REVISION;
}

/* The low six bytes of the address PROM, wired by Apple with each byte's bits
 * in the opposite order. */
uint8_t sonic_t::prom(uint32_t off) const {
  if(off >= 6) {
    return 0;
  }
  uint8_t r = 0;
  for(int b = 0; b < 8; b++) {
    if(mac[off] & (1u << b)) {
      r |= static_cast<uint8_t>(0x80u >> b);
    }
  }
  return r;
}

bool sonic_t::irq() const {
  return (regs[ISR] & regs[IMR]) != 0;
}

/* ---- descriptor fields: R4 ---- */

uint32_t sonic_t::field_bytes() const {
  return (regs[DCR] & DCR_DW) ? 4 : 2;
}

/* The lower half of the address is a 16-bit register that is counted up, so an
 * area never leaves its 64 KB page. */
uint32_t sonic_t::field_addr(uint16_t upper, uint16_t lower, uint32_t idx) const {
  uint32_t n = field_bytes();
  return join(upper, static_cast<uint16_t>((lower & ~(n - 1)) + idx*n));
}

/* A field is on D<15:0>.  Big endian puts that half in the higher addresses of a
 * long word, high byte first; little endian in the lower ones, low byte first. */
uint16_t sonic_t::get_field(uint16_t upper, uint16_t lower, uint32_t idx) const {
  uint8_t b[4] = {0, 0, 0, 0};
  uint32_t n = field_bytes();
  dma(field_addr(upper, lower, idx), b, n, false);
  if(little_endian) {
    return static_cast<uint16_t>((b[1] << 8) | b[0]);
  }
  return static_cast<uint16_t>((b[n-2] << 8) | b[n-1]);
}

void sonic_t::put_field(uint16_t upper, uint16_t lower, uint32_t idx, uint16_t v) {
  uint8_t b[4] = {0, 0, 0, 0};
  uint32_t n = field_bytes();
  if(little_endian) {
    b[0] = static_cast<uint8_t>(v);
    b[1] = static_cast<uint8_t>(v >> 8);
  }
  else {
    b[n-2] = static_cast<uint8_t>(v >> 8);
    b[n-1] = static_cast<uint8_t>(v);
  }
  dma(field_addr(upper, lower, idx), b, n, true);
}

/* ---- registers ---- */

uint16_t sonic_t::read(uint32_t reg) {
  reg &= 0x3f;
  switch(reg)
    {
    case WT0:
    case WT1:
      sync_timer();
      return regs[reg];
    case CAP0:
    case CAP1:
    case CAP2:
      return cam[regs[CEP]][CAP0 - reg];
    default:
      return regs[reg];
    }
}

void sonic_t::write(uint32_t reg, uint16_t v) {
  reg &= 0x3f;
  const bool in_reset = (regs[CR] & CR_RST) != 0;
  switch(reg)
    {
    case CR:
      command(v);
      break;
    case DCR:
      if(in_reset) {
        regs[DCR] = v & 0xbfff;
      }
      break;
    case DCR2:
      if(in_reset) {
        regs[DCR2] = v & 0xf01f;
      }
      break;
    case CE:
      if(in_reset) {
        regs[CE] = v;
      }
      break;
    case RCR:
      regs[RCR] = (v & RCR_CONFIG) | (regs[RCR] & ~RCR_CONFIG);
      break;
    case TCR:
      regs[TCR] = (v & TCR_CONFIG) | (regs[TCR] & ~TCR_CONFIG);
      break;
    case IMR:
      regs[IMR] = v & 0x7fff;
      break;
    case ISR:
      regs[ISR] &= ~v;
      resume_rba();
      break;
    case RSA:
    case REA:
    case RRP:
    case RWP:
    case CDP:
      regs[reg] = v & 0xfffe;
      break;
    case CEP:
      regs[CEP] = v & 0xf;
      break;
    case CDC:
      regs[CDC] = v & 0x1f;
      break;
    case WT0:
    case WT1:
      sync_timer();
      regs[reg] = v;
      timer_ref = now;
      break;
    case CRCT:
    case FAET:
    case MPT:
    case TPS:
      regs[reg] = ~v;  /* these latch the inverse: R1 */
      break;
    case CAP0:
    case CAP1:
    case CAP2:
    case SR:
    case MDT:
      break;  /* read only */
    default:
      if(reg < 0x30) {  /* 0x30 to 0x3e are factory test registers */
        regs[reg] = v;
      }
      break;
    }
}

/* R3 */
void sonic_t::command(uint16_t v) {
  uint16_t &cr = regs[CR];
  sync_timer();
  if(cr & CR_RST) {
    /* Leaving reset takes a write of its own; no command is seen before. */
    if(not(v & CR_RST)) {
      cr &= ~CR_RST;
    }
    return;
  }

  if(v & CR_STP) {  /* wins over ST */
    cr = (cr & ~CR_ST) | CR_STP;
  }
  else if(v & CR_ST) {
    cr = (cr & ~CR_STP) | CR_ST;
  }

  if(v & CR_RST) {
    cr &= ~(CR_LCAM | CR_RRRA | CR_TXP | CR_HTX | CR_RXEN);
    cr |= CR_RST | CR_RXDIS;
    rba_wait = false;
    return;
  }

  if(v & CR_RXDIS) {
    cr = (cr & ~CR_RXEN) | CR_RXDIS;
  }
  else if(v & CR_RXEN) {
    cr = (cr & ~CR_RXDIS) | CR_RXEN;
  }

  if(v & CR_LCAM) {
    load_cam();
  }
  if(v & CR_RRRA) {
    read_rra(true);
  }

  const bool sending = (cr & CR_TXP) != 0;
  cr |= v & (CR_TXP | CR_HTX);
  if(sending) {
    if(v & CR_HTX) {
      /* Between two packets of a long list.  CTDA has already moved on, but
       * has to show the last packet sent. */
      regs[CTDA] = regs[TTDA];
      end_transmit(ISR_TXDN);
    }
  }
  else if(v & CR_TXP) {
    run_transmitter();
  }
  else if(v & CR_HTX) {
    end_transmit(ISR_TXDN);
  }
}

/* ---- general purpose timer: R27, R28 ---- */

bool sonic_t::timer_running() const {
  return (regs[CR] & (CR_ST | CR_RST)) == CR_ST;
}

uint32_t sonic_t::timer_value() const {
  return join(regs[WT1], regs[WT0]);
}

/* Bring WT1,0 up to the last tick.  Must run before anything that changes
 * whether the timer counts. */
void sonic_t::sync_timer() {
  if(not(timer_running())) {
    timer_ref = now;
    return;
  }
  uint64_t steps = (now - timer_ref) / TIMER_NS;
  uint32_t v = timer_value();
  if(steps > v) {
    regs[ISR] |= ISR_TC;
  }
  v -= static_cast<uint32_t>(steps);
  regs[WT0] = static_cast<uint16_t>(v);
  regs[WT1] = static_cast<uint16_t>(v >> 16);
  timer_ref += steps * TIMER_NS;
}

void sonic_t::tick(uint64_t now_ns) {
  if(now_ns > now) {
    now = now_ns;
  }
  sync_timer();
  if(regs[CR] & CR_TXP) {
    run_transmitter();
  }
}

uint64_t sonic_t::next_event_ns() const {
  uint64_t t = UINT64_MAX;
  if(timer_running()) {
    /* The event is the step from 0 to FFFFFFFF, one after reaching 0. */
    t = timer_ref + (static_cast<uint64_t>(timer_value()) + 1) * TIMER_NS;
  }
  if(regs[CR] & CR_TXP) {
    t = std::min(t, now + TX_RESUME_NS);
  }
  return t;
}

/* ---- CAM and address filter ---- */

/* R5 */
void sonic_t::load_cam() {
  while(regs[CDC] != 0) {
    regs[CEP] = get_field(regs[URRA], regs[CDP], 0) & 0xf;
    for(uint32_t i = 0; i < 3; i++) {
      cam[regs[CEP]][i] = get_field(regs[URRA], regs[CDP], 1 + i);
    }
    regs[CDP] += 4 * field_bytes();
    regs[CDC]--;
  }
  regs[CE] = get_field(regs[URRA], regs[CDP], 0);
  regs[CDP] += field_bytes();
  regs[ISR] |= ISR_LCD;
}

bool sonic_t::cam_match(const uint8_t *addr) const {
  for(uint32_t e = 0; e < 16; e++) {
    if(not(regs[CE] & (1u << e))) {
      continue;
    }
    bool same = true;
    for(uint32_t i = 0; i < 3; i++) {
      /* the first byte on the wire is the less significant one: R6 */
      same = same and cam[e][i] == ((addr[2*i + 1] << 8) | addr[2*i]);
    }
    if(same) {
      return true;
    }
  }
  return false;
}

/* R7, R8 */
bool sonic_t::address_ok(const uint8_t *addr) const {
  const uint16_t rcr = regs[RCR];
  const bool hit = cam_match(addr);
  const bool wanted = is_broadcast(addr) ? (rcr & (RCR_BRD | RCR_AMC)) != 0 :
    (addr[0] & 1) ? (rcr & RCR_AMC) != 0 : (rcr & RCR_PRO) != 0;
  if(regs[DCR2] & DCR2_RJCM) {
    return not(hit) or (is_broadcast(addr) and wanted);
  }
  return hit or wanted;
}

/* ---- receive resources ---- */

/* The end of the ring and its start are the same place, and software may name
 * it either way in RWP: R10. */
uint16_t sonic_t::ring_pos(uint16_t p) const {
  return (p == regs[REA]) ? regs[RSA] : p;
}

/* R9, R10 */
void sonic_t::read_rra(bool by_command) {
  uint16_t f[4];
  for(uint32_t i = 0; i < 4; i++) {
    f[i] = get_field(regs[URRA], regs[RRP], i);
  }
  /* receive buffers are aligned to, and counted in, whole bus words */
  const bool wide = field_bytes() == 4;
  regs[CRBA0] = f[0] & (wide ? 0xfffc : 0xfffe);
  regs[CRBA1] = f[1];
  regs[RBWC0] = f[2] & (wide ? 0xfffe : 0xffff);
  regs[RBWC1] = f[3];
  regs[RRP] = ring_pos(static_cast<uint16_t>(regs[RRP] + 4 * field_bytes()));
  rba_wait = false;
  if(not(by_command)) {
    /* next buffer number, packet number back to 0: R13 */
    regs[RSC] = (regs[RSC] & 0xff00) + 0x0100;
  }
  if(ring_pos(regs[RRP]) == ring_pos(regs[RWP])) {
    regs[ISR] |= ISR_RBE;
  }
}

/* The current buffer is used up: R11. */
void sonic_t::next_rba() {
  if(regs[ISR] & ISR_RBE) {
    rba_wait = true;
    return;
  }
  read_rra(false);
}

/* Clearing RBE says that there are new descriptors, and the chip takes software
 * at its word.  It could not tell anyway: RRP and RWP are also equal when
 * software has filled the whole ring.  R12 */
void sonic_t::resume_rba() {
  if(rba_wait and not(regs[ISR] & ISR_RBE)) {
    read_rra(false);
  }
}

/* ---- transmit ---- */

void sonic_t::end_transmit(uint16_t events) {
  regs[CR] &= ~(CR_TXP | CR_HTX);
  regs[ISR] |= events;
}

void sonic_t::run_transmitter() {
  for(uint32_t i = 0; i < TX_BATCH; i++) {
    if(not(send_packet())) {
      return;
    }
  }
}

/* Send the packet at CTDA; true if another one follows.  R14 to R20 */
bool sonic_t::send_packet() {
  const uint16_t upper = regs[UTDA], tda = regs[CTDA] & ~EOL;
  regs[TTDA] = tda;

  const uint16_t config = get_field(upper, tda, 1) & TCR_CONFIG;
  if((config & TCR_PINTR) and not(regs[TCR] & TCR_PINTR)) {
    regs[ISR] |= ISR_PINT;  /* only as the bit goes from 0 to 1: R19 */
  }
  regs[TPS] = get_field(upper, tda, 2);
  regs[TFC] = get_field(upper, tda, 3);

  std::vector<uint8_t> pkt;
  uint32_t idx = 4;
  /* A sum that is already too large can only be a mismatch, so stop there. */
  for(uint32_t i = 0; i < regs[TFC] and pkt.size() <= regs[TPS]; i++) {
    regs[TSA0] = get_field(upper, tda, idx);
    regs[TSA1] = get_field(upper, tda, idx + 1);
    regs[TFS] = get_field(upper, tda, idx + 2);
    idx += 3;
    if(regs[TFS] != 0) {
      size_t at = pkt.size();
      pkt.resize(at + regs[TFS]);
      dma(join(regs[TSA1], regs[TSA0]), &pkt[at], regs[TFS], false);
    }
  }

  uint16_t status;
  const bool mismatch = pkt.empty() or pkt.size() != regs[TPS];
  if(mismatch) {
    status = TCR_BCM;
  }
  else {
    status = TCR_PTX;
    if(((regs[RCR] >> 9) & 3) == MAC_LOOPBACK) {
      status |= TCR_NCRS | TCR_CRSL;  /* no carrier inside the MAC: R16 */
    }
    if(not(config & TCR_CRCI) and (pkt.size() < 12 or not(cam_match(&pkt[6])))) {
      status |= TCR_PMB;
    }
    to_wire(pkt, (config & TCR_CRCI) != 0);
  }
  regs[TCR] = config | status;
  put_field(upper, tda, 0, status);  /* the collision count above it is 0 */

  if(mismatch) {
    end_transmit(ISR_TXER | ISR_TXDN);  /* CTDA stays on this packet */
    return false;
  }
  if(regs[CR] & CR_HTX) {
    end_transmit(ISR_TXDN);
    return false;
  }
  regs[CTDA] = get_field(upper, tda, idx);
  if(regs[CTDA] & EOL) {
    end_transmit(ISR_TXDN);
    return false;
  }
  return true;
}

/* R20, R21 */
void sonic_t::to_wire(std::vector<uint8_t> &pkt, bool crc_inhibit) {
  if(not(crc_inhibit)) {
    append_fcs(pkt);
  }
  const uint32_t lb = (regs[RCR] >> 9) & 3;
  if(lb != MAC_LOOPBACK and lb != ENDEC_LOOPBACK and tx_out and fcs_good(pkt)) {
    /* with a wrong FCS from software, every station would drop the frame */
    tx_out(pkt.data(), static_cast<uint32_t>(pkt.size() - 4));
  }
  if(lb != 0) {
    from_wire(pkt, true);
  }
}

/* ---- receive ---- */

bool sonic_t::can_receive() const {
  const uint32_t lb = (regs[RCR] >> 9) & 3;
  if((regs[CR] & (CR_RST | CR_RXEN)) != CR_RXEN or rba_wait
     or lb == MAC_LOOPBACK or lb == ENDEC_LOOPBACK) {
    return false;
  }
  /* The chip looks at the last link again when a frame comes: R24. */
  return not(regs[CRDA] & EOL) or not(get_field(regs[URDA], regs[LLFA], 0) & EOL);
}

void sonic_t::receive(const uint8_t *frame, uint32_t len) {
  const uint32_t lb = (regs[RCR] >> 9) & 3;
  if(lb == MAC_LOOPBACK or lb == ENDEC_LOOPBACK) {
    return;  /* the receiver listens to the transmitter instead */
  }
  /* An 802.3 sender pads to the minimum size, a virtual one need not: R22. */
  std::vector<uint8_t> pkt(frame, frame + len);
  if(pkt.size() < MIN_FRAME - 4) {
    pkt.resize(MIN_FRAME - 4, 0);
  }
  append_fcs(pkt);
  from_wire(pkt, false);
}

/* The tally counters wrap and then raise their event: R26. */
void sonic_t::tally(uint32_t reg, uint16_t event) {
  if(++regs[reg] == 0) {
    regs[ISR] |= event;
  }
}

/* pkt includes the FCS. */
void sonic_t::from_wire(std::vector<uint8_t> &pkt, bool loopback) {
  if(regs[CR] & CR_RST) {
    return;
  }
  regs[RCR] &= RCR_CONFIG;
  if(pkt.size() < 6 or not(address_ok(pkt.data()))) {
    return;
  }
  const bool bad = not(fcs_good(pkt)), runt = pkt.size() < MIN_FRAME;
  if(bad) {
    tally(CRCT, ISR_CRC);
  }
  if((bad and not(regs[RCR] & RCR_ERR)) or (runt and not(regs[RCR] & RCR_RNT))) {
    return;  /* R22: pointers and descriptors stay as they were */
  }
  if(not(regs[CR] & CR_RXEN) or rba_wait) {
    tally(MPT, ISR_MP);
    return;
  }

  const uint16_t upper = regs[URDA];
  if(regs[CRDA] & EOL) {
    /* R24: has software appended to the list since? */
    uint16_t link = get_field(upper, regs[LLFA], 0);
    if(link & EOL) {
      regs[ISR] |= ISR_RDE;
      tally(MPT, ISR_MP);
      return;
    }
    put_field(upper, regs[LLFA], 1, 0);  /* the descriptor held back */
    regs[CRDA] = link;
  }

  const uint16_t byte_count = static_cast<uint16_t>(pkt.size());
  const uint32_t n = field_bytes();
  while(pkt.size() % n) {
    pkt.push_back(0xff);  /* only whole bus words are written: R23 */
  }
  const uint32_t start = join(regs[CRBA1], regs[CRBA0]);
  const uint32_t room = join(regs[RBWC1], regs[RBWC0]);
  const uint32_t words = static_cast<uint32_t>(pkt.size() / 2);
  const uint32_t written = std::min(words, room);
  if(written != 0) {
    dma(start, pkt.data(), written * 2, true);
  }
  if(words > room) {
    regs[ISR] |= ISR_RBAE;  /* R25: no descriptor, buffer given up */
    next_rba();
    return;
  }

  regs[TRBA0] = regs[CRBA0];
  regs[TRBA1] = regs[CRBA1];
  regs[TBWC0] = regs[RBWC0];
  regs[TBWC1] = regs[RBWC1];
  const uint32_t end = start + words * 2, left = room - words;
  regs[CRBA0] = static_cast<uint16_t>(end);
  regs[CRBA1] = static_cast<uint16_t>(end >> 16);
  regs[RBWC0] = static_cast<uint16_t>(left);
  regs[RBWC1] = static_cast<uint16_t>(left >> 16);

  /* The boundary has to be crossed by this packet; a buffer that starts out
   * below it is not noticed: R11. */
  const uint32_t limit = regs[EOBC] & ~(n/2 - 1);
  const bool last = room >= limit and left < limit;

  uint16_t &rcr = regs[RCR];
  rcr |= is_broadcast(pkt.data()) ? RCR_BC : (pkt[0] & 1) ? RCR_MC : 0;
  rcr |= last ? RCR_LPKT : 0;
  rcr |= bad ? RCR_CRCR : 0;
  rcr |= loopback ? RCR_LBK : 0;
  rcr |= (bad or runt) ? 0 : RCR_PRX;

  /* R24 */
  const uint16_t rda = regs[CRDA];
  put_field(upper, rda, 0, rcr);
  put_field(upper, rda, 1, byte_count);
  put_field(upper, rda, 2, static_cast<uint16_t>(start));
  put_field(upper, rda, 3, static_cast<uint16_t>(start >> 16));
  put_field(upper, rda, 4, regs[RSC]);
  regs[ISR] |= ISR_PKTRX;
  regs[RSC] = (regs[RSC] & 0xff00) | ((regs[RSC] + 1) & 0x00ff);

  regs[LLFA] = static_cast<uint16_t>(field_addr(upper, rda, 5));
  regs[CRDA] = get_field(upper, rda, 5);
  if(regs[CRDA] & EOL) {
    regs[ISR] |= ISR_RDE;  /* and the descriptor stays the chip's */
  }
  else {
    put_field(upper, rda, 6, 0);
  }
  if(last) {
    next_rba();
  }
}
