#!/bin/sh
# Laptop: install the persistent front camera on an existing install (same as install-bundle phase "camera").
exec "$(cd "$(dirname "$0")/../../install-bundle" && pwd)/install.sh" camera
