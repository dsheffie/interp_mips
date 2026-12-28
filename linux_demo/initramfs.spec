# gen_init_cpio spec for the demo initramfs; paths are relative to the kernel build directory
dir  /proc 0755 0 0
dir  /sys  0755 0 0
dir  /bin  0755 0 0
dir  /sbin 0755 0 0
dir  /usr  0755 0 0
dir  /usr/bin  0755 0 0
dir  /usr/sbin 0755 0 0
dir  /etc  0755 0 0
dir  /root 0755 0 0
dir  /tmp  0777 0 0
dir  /dev  0755 0 0
nod  /dev/console 0600 0 0 c 5 1
nod  /dev/null    0666 0 0 c 1 3
nod  /dev/zero    0666 0 0 c 1 5
nod  /dev/tty     0666 0 0 c 5 0
nod  /dev/tty1    0620 0 0 c 4 1
nod  /dev/ttyS0   0660 0 0 c 4 64
file /bin/busybox  busybox 0755 0 0
file /init         init.sh 0755 0 0
