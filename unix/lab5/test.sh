#!/bin/sh
set -eu
insmod ./zeroblk.ko size_mb=64
trap 'rmmod zeroblk' EXIT
udevadm settle 2>/dev/null || sleep 1

lsblk /dev/zeroblk


dd if=/dev/zeroblk bs=1M iflag=direct status=none | cmp - /dev/zero -n 67108864
echo "OK: read returns zeros"

[ "$(blockdev --getsize64 /dev/zeroblk)" -eq 67108864 ] && echo "OK: size"

if dd if=/dev/urandom of=/dev/zeroblk bs=4k count=1 oflag=direct 2>/dev/null; then
	echo "FAIL: write succeeded"; exit 1
fi
echo "OK: write rejected"
