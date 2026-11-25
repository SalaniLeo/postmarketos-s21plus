#!/bin/sh
# Run t2svk-test on the phone (binary in /tmp/vk) against an ICD (default: the installed opt-in driver).
# No arguments = all tests in one process. Prints the G3D temperature and any GPU fault lines afterwards.
ICD=${ICD:-/usr/share/t2s-vulkan/icd.json}
ssh user@172.16.42.1 "sudo dmesg -c > /dev/null; cd /tmp/vk; export PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 VK_ICD_FILENAMES=$ICD
timeout -s INT 300 ./t2svk-test $* 2>&1 | grep -v 'WARNING: panvk'
echo G3D \$(cat /sys/class/thermal/thermal_zone3/temp); sudo dmesg | grep -i -E 'panfrost|mali|fault' | head -10"
