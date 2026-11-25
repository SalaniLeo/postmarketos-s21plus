#!/bin/sh
# Phone: run.sh <tag> <iscap args...>  (as root). Saves pre-dmesg, program output and dmesg under /tmp/cam/logs.
tag=$1; shift
sync
dmesg -c > /tmp/cam/logs/pre-$tag.log
/tmp/cam/iscap "$@" > /tmp/cam/logs/$tag.out 2>&1
echo "rc=$?" >> /tmp/cam/logs/$tag.out
dmesg -c > /tmp/cam/logs/$tag.dmesg
sync
