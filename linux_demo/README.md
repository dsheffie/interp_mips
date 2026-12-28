# Linux demo: kernel and initramfs sources

The wasm demo (`wasm/build.sh`) boots a little-endian MIPS Linux kernel on the
Jazz model when no Windows NT image is available. That kernel image
(`vmlinux.32`) and the busybox inside its initramfs are GPL-2.0. This folder
holds what is needed to rebuild them.

## Kernel

- Upstream: https://github.com/torvalds/linux, commit `4549871118cf616eecdd2d939f78e3b9e1dddc48` (v7.1-rc7).
- Plus one patch: `linux-sgiwd93-sg_tablesize.patch`.
- Configuration: `linux.config` (copy to `.config`).
- The initramfs is built in (`CONFIG_INITRAMFS_SOURCE="initramfs.spec"`); put
  `initramfs.spec`, `init.sh` and the busybox binary in the kernel build directory.

Build: `make ARCH=mips CROSS_COMPILE=mips-linux-gnu- vmlinux.32`. The demo's
image reports `Linux version 7.1.0-rc7-00001-g3d72a6079717`.

## Busybox

- Upstream: https://git.busybox.net/busybox (mirror https://github.com/mirror/busybox),
  commit `371fe9f71d445d18be28c82a2a6d82115c8af19d` (1.37.0 development), unmodified.
- Configuration: `busybox.config` (copy to `.config`).

Build: statically linked (`CONFIG_STATIC=y`) with a musl-cross-make toolchain:
`mips64el-linux-musl`, gcc 9.4.0, musl 1.2.6, configured `--with-arch=mips3 --with-abi=64`:
`make CROSS_COMPILE=mips64el-linux-musl- busybox`. musl is MIT and libgcc is
covered by the GCC Runtime Library Exception, so neither adds a source obligation.

## Init

`init.sh` is the initramfs `/init` and `initramfs.spec` the `gen_init_cpio`
list; both are part of this repository.
