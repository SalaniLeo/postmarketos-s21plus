#!/usr/bin/env python3
import subprocess
import sys

result = subprocess.run(['ssh', '-o', 'BatchMode=yes', '-o', 'ConnectTimeout=6',
                         '-o', 'ServerAliveInterval=5', '-o', 'ServerAliveCountMax=2',
                         'user@172.16.42.1', 'python3 -u -'], input=sys.stdin.buffer.read())
raise SystemExit(result.returncode)
