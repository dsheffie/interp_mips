/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef __JAZZ_NET_HH__
#define __JAZZ_NET_HH__

#include <cstdint>
#include <string>
#include "sonic.hh"

class jazz;

/* jazz_net: the Jazz board's DP83932 SONIC at 0x80001000.  The chip is sonic_t (sonic.cc, written
 * from National's documents); this is only the board wiring around it:
 *   - registers are 16 bits wide, 4 bytes apart (register n at byte offset 4n of the 0x100 window);
 *   - BMODE is tied for little-endian byte order;
 *   - its bus master goes through the rc4030 translation table (jazz::iommu_rw);
 *   - the host side is an optional Linux TAP (--net-tap / env SONIC_TAP).  With no TAP the chip
 *     is still fully live, so the NT / Linux driver binds and starts; TX is dropped, nothing arrives. */
class jazz_net {
public:
  jazz_net(jazz *jz, uint64_t ms_insns, const std::string &tap_ifname);
  ~jazz_net();
  uint16_t read(uint32_t off);                   /* off = byte offset within the 0x100 window */
  void write(uint32_t off, uint16_t val);
  void tick(uint64_t icnt);                      /* time for the watchdog timer + TAP drain */
  bool irq() const { return chip.irq(); }
private:
  sonic_t chip;
  uint64_t ms_insns;
  uint64_t next_poll = 0;
  int tap_fd = -1;
};

#endif
