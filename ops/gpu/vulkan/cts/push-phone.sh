#!/bin/sh
# Copy the stripped deqp-vk, its data files, the runner and the case lists to the phone's tmpfs (/tmp/vk/cts).
set -e
C=${CTS:-$HOME/.cache/s21plus-cts}
D=$(cd "$(dirname "$0")" && pwd)
B=$C/build/external/vulkancts/modules/vulkan
llvm-strip -o "$C/deqp-vk.stripped" "$B/deqp-vk"
ssh user@172.16.42.1 'mkdir -p /tmp/vk/cts'
scp -q "$C/deqp-vk.stripped" user@172.16.42.1:/tmp/vk/cts/deqp-vk
scp -q "$D/cts-run.sh" "$D"/lists/*.txt user@172.16.42.1:/tmp/vk/cts/
(cd "$B" && tar cf - vulkan) | ssh user@172.16.42.1 'cd /tmp/vk/cts && tar xf -'
