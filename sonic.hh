/* SPDX-License-Identifier: BSD-3-Clause */
/* Functional model of the National DP83932 SONIC Ethernet controller on a
 * big- or little-endian bus.  Written from National's published documents
 * only; sonic_notes.md gives the source of each behavior, as rules R1, R2, ... cited
 * here. */
#ifndef __SONIC_HH__
#define __SONIC_HH__

#include <cstdint>
#include <functional>
#include <vector>

class sonic_t {
public:
  std::function<void(uint32_t pa, void *buf, uint32_t len, bool to_mem)> dma;
  std::function<void(const uint8_t *frame, uint32_t len)> tx_out;
  uint8_t mac[6];
  bool little_endian = false;  /* the BMODE pin low: R4 */

  sonic_t();
  uint16_t read(uint32_t reg);
  void write(uint32_t reg, uint16_t v);
  uint8_t prom(uint32_t off) const;
  bool irq() const;
  bool can_receive() const;
  void receive(const uint8_t *frame, uint32_t len);
  void tick(uint64_t now_ns);
  uint64_t next_event_ns() const;

  template<class A> void ckpt(A &x) {
    x.io(mac);
    x.io(little_endian);
    x.io(regs);
    x.io(cam);
    x.io(rba_wait);
    x.io(now);
    x.io(timer_ref);
  }

private:
  uint16_t regs[64];
  uint16_t cam[16][3];  /* [entry][0] holds the first two bytes on the wire */
  bool rba_wait;        /* the last buffer is used up and no other was read */
  uint64_t now;         /* time of the last tick */
  uint64_t timer_ref;   /* time at which the timer held its register value */

  uint32_t field_bytes() const;
  uint32_t field_addr(uint16_t upper, uint16_t lower, uint32_t idx) const;
  uint16_t get_field(uint16_t upper, uint16_t lower, uint32_t idx) const;
  void put_field(uint16_t upper, uint16_t lower, uint32_t idx, uint16_t v);

  void command(uint16_t v);
  void sync_timer();
  bool timer_running() const;
  uint32_t timer_value() const;

  void load_cam();
  bool cam_match(const uint8_t *addr) const;
  bool address_ok(const uint8_t *addr) const;

  uint16_t ring_pos(uint16_t p) const;
  void read_rra(bool by_command);
  void next_rba();
  void resume_rba();

  void run_transmitter();
  bool send_packet();
  void end_transmit(uint16_t events);
  void to_wire(std::vector<uint8_t> &pkt, bool crc_inhibit);
  void from_wire(std::vector<uint8_t> &pkt, bool loopback);
  void tally(uint32_t reg, uint16_t event);
};

#endif
