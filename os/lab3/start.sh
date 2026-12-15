#!/bin/bash
set -e

make
sudo insmod ./tsulab.ko
sudo dmesg | tail -n 1
cat /proc/tsulab
sudo rmmod tsulab
sudo dmesg | tail -n 1
