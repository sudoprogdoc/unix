#!/bin/sh
set -eu

make
sudo ./test.sh                      

sudo insmod zeroblk.ko size_mb=256  
sudo hexdump -C /dev/zeroblk        
sudo rmmod zeroblk