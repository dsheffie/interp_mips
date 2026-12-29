/* SPDX-License-Identifier: BSD-3-Clause */
#include "jazz_net.hh"
#include "jazz.hh"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#ifdef __linux__
#include <linux/if.h>
#include <linux/if_tun.h>
#endif

/* the address in the board's MAC PROM at 0x8000b000 (jazz.cc) */
static const uint8_t jazz_mac[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};

jazz_net::jazz_net(jazz *jz, uint64_t ms_insns, const std::string &tap_ifname) : ms_insns(ms_insns) {
  memcpy(chip.mac, jazz_mac, 6);
  chip.little_endian = true;
  chip.dma = [jz](uint32_t pa, void *buf, uint32_t len, bool to_mem) {
    jz->iommu_rw(pa, static_cast<uint8_t*>(buf), len, to_mem);
  };
  chip.tx_out = [this](const uint8_t *frame, uint32_t len) {
    if(tap_fd >= 0) {
      ssize_t n = ::write(tap_fd, frame, len);
      (void)n;
    }
  };
  const char *want = tap_ifname.empty() ? getenv("SONIC_TAP") : tap_ifname.c_str();
  if(want == nullptr) {
    return;
  }
#ifdef __linux__
  int fd = ::open("/dev/net/tun", O_RDWR);
  if(fd < 0) {
    fprintf(stderr, "[jazz] sonic: open /dev/net/tun: %s; no host network\n", strerror(errno));
    return;
  }
  struct ifreq ifr;
  memset(&ifr, 0, sizeof(ifr));
  ifr.ifr_flags = IFF_TAP | IFF_NO_PI;
  strncpy(ifr.ifr_name, want, IFNAMSIZ - 1);
  if(ioctl(fd, TUNSETIFF, &ifr) < 0) {
    fprintf(stderr, "[jazz] sonic: TUNSETIFF %s: %s; no host network\n", want, strerror(errno));
    ::close(fd);
    return;
  }
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  tap_fd = fd;
  fprintf(stderr, "[jazz] sonic: tap %s\n", ifr.ifr_name);
#else
  fprintf(stderr, "[jazz] sonic: TAP needs Linux; no host network\n");
#endif
}

jazz_net::~jazz_net() {
  if(tap_fd >= 0) {
    ::close(tap_fd);
  }
}

uint16_t jazz_net::read(uint32_t off) {
  return chip.read((off >> 2) & 0x3f);
}

void jazz_net::write(uint32_t off, uint16_t val) {
  chip.write((off >> 2) & 0x3f, val);
}

void jazz_net::tick(uint64_t icnt) {
  chip.tick(icnt * 1000000ULL / ms_insns);
  /* drain the TAP about every 0.1 ms of guest time, one frame per buffer the driver has given us */
  if(tap_fd < 0 or icnt < next_poll) {
    return;
  }
  next_poll = icnt + ms_insns / 10;
  uint8_t buf[2048];
  while(chip.can_receive()) {
    ssize_t n = ::read(tap_fd, buf, sizeof(buf));
    if(n <= 0) {
      break;
    }
    chip.receive(buf, (uint32_t)n);
  }
}
