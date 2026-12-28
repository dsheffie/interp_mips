#!/bin/busybox sh
# /init for the jazz-mini little-endian bring-up (r9999-el on ooo_core --jazz).
# Exercises userspace a little, prints a marker, then hands off to an interactive
# shell on the framebuffer console (tty1) -- type 'reboot -f' to restart (Jazz
# restarts through the i8042, which ooo_core --jazz treats as the end of the run).
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
/bin/busybox --install -s
mount -t proc  proc  /proc 2>/dev/null
mount -t sysfs sysfs /sys  2>/dev/null

echo
echo "==================================================="
echo "  r9999 MIPS  --  little-endian Jazz (jazz-mini)  --  busybox"
echo "==================================================="
uname -a
sed -n 's/^\(system type\|cpu model\|isa\)[^:]*: /&/p' /proc/cpuinfo
echo "endian check: $(printf '\001\002\003\004' | od -An -tx4 | tr -d ' ')   (01020304 = big, 04030201 = little)"
echo "awk: $(awk 'BEGIN { s = 0; for (i = 1; i <= 1000; i++) s += i * i; print s }')   (expect 333833500)"
echo "md5: $(echo 'the quick brown fox' | md5sum | cut -d' ' -f1)   (expect 73ab1c2afe3a63b8ab4d7da2a4ddb351)"
echo "printf: $(printf '%x' 81985529216486895)   (expect 123456789abcdef)"
echo JAZZ-MINI-DONE

# Hand off to an interactive shell on the framebuffer console (tty1), where the
# i8042 keyboard is already wired.  setsid + cttyhack give it tty1 as a controlling
# terminal (job control); stdio is redirected to tty1 so the prompt lands on the
# G364 canvas, not the serial console (/dev/console = ttyS0).
{
  printf '\033c'                                 # reset tty1: clear the boot log + any late printk redraw
  echo "==================================================="
  echo "  jazz-mini interactive shell (framebuffer / tty1)"
  echo "  type 'reboot -f' to restart"
  echo "==================================================="
} >/dev/tty1 2>&1
# setsid -c makes tty1 (our redirected fd 0) the controlling terminal, so the
# shell gets job control.  NOT cttyhack: it re-opens "the console" (= ttyS0 here)
# and would drop the shell on the serial port instead of the framebuffer VT.
exec setsid -c /bin/sh </dev/tty1 >/dev/tty1 2>&1
