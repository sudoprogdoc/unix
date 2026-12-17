#!/bin/bash
set -e

sudo dmesg -C
make                                    
sudo insmod tsulab.ko                   
sudo dmesg -w                                
cat /proc/tsulab                        
sudo rmmod tsulab                       
ls /proc/tsulab ; lsmod | grep tsulab   