# Third-party code

interp_mips is BSD-3 (see LICENSE) except for the code listed here, which keeps
the license of the project it came from. Each file carries the original notice.

| File | Derived from | License |
|---|---|---|
| `jazz_sonic.cc`, `jazz_sonic.hh` | QEMU `hw/net/dp8393x.c` (Copyright (c) 2008-2009 Herve Poussineau) | GPL-2.0-or-later |
| `jazz.cc`, G364 control-register decode and cursor | QEMU `hw/display/g364fb.c` (Copyright (c) 2007-2011 Herve Poussineau) | GPL-2.0-or-later |
| `jazz.cc`, R4030 reset values and tag readback | QEMU `hw/dma/rc4030.c` (Copyright (c) 2007-2013 Hervé Poussineau) | MIT |
| `jazz_esp.cc`, `jazz_esp.hh`, ESP controller | QEMU `hw/scsi/esp.c` (Copyright (c) 2005-2006 Fabrice Bellard, 2012 Herve Poussineau, 2023 Mark Cave-Ayland) | MIT |
| `osx_elf.h` (macOS builds only) | GNU C Library `elf.h` (Copyright (C) 1995-2011 Free Software Foundation, Inc.) | LGPL-2.1-or-later |

Because `jazz_sonic` is GPL-2.0-or-later, a binary built with it is covered by
the GPL as a whole.

The wasm build (`wasm/build.sh`) embeds a Linux kernel image (`vmlinux.32`)
and a busybox initramfs, both GPL-2.0. Their sources, configurations and build
steps are in `linux_demo/`.

SoftFloat 3e and capstone are fetched at build time by `CMakeLists.txt` and are
not part of this repository; both are BSD-licensed.
