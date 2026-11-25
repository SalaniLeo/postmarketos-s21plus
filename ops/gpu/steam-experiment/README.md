# Steam on the Galaxy S21+ (2026-11-19/20)

Deep Rock Galactic compatibility check (2026-11-20): installed, but its own log rejects
the D3D11 adapter and requires FL11.0 / Shader Model 5.0. The current accelerated
WineD3D path has only provided FL10.1; Debian has no Vulkan ICD. The game has not
launched successfully. Evidence: `../../logs/2026-11-20-deep-rock-compatibility/`.

Result: **Valve's native arm64 Steam client runs in a Debian chroot, and Windows games run from the Play button
with Proton 11.0 (ARM64)**: arm64 Wine with FEX loaded as a Wine DLL (arm64ec/wow64) for the game's x86 code,
D3D through WineD3D on Panfrost GL. Tested: Poly Bridge 2 (Unity 2022, Windows build) runs: D3D11 feature level
10.1, Steam stats/achievements work, G3D ~70 C. Native Linux x86 games go to box64; Unity/Mono Linux builds crash
there (use the Windows build via Proton instead).

Performance follow-up (2026-11-20): Poly Bridge 2's replay readbacks/pixel conversion
were the main simulation bottleneck. Replays off, Medium shadows and Default AA
reach about 84 swap submissions/s in the 1280x720 headless physics test, p95 13.9 ms.
The original Mesa stack remains selected. Steam now loads a tested r23 timer fallback
through `prepare-timer.sh` because firmware CNTFRQ reads can be zero/inconsistent.
See [measurements, limitations and recovery](../polybridge-performance/README.md).

## Steam (gamescope) session (2026-11-23, gamescope-only since 2026-11-24)

GDM session "Steam (gamescope)": only gamescope 3.17.0 (apk, DRM backend) with Steam Big Picture, no mutter,
no gnome-shell. Files: `t2s-steam-gamescope-session` (-> `/usr/local/bin/`), `steam-gamescope-t2s.desktop`
(-> `/usr/share/wayland-sessions/`), `steam-gamescope` (-> `/home/user/steam-exp/`), `card0-layer/`.
- gamescope opens the KMS node the Vulkan device reports as DRM primary; PanVK reports card1 (panfrost, no KMS).
  `card0-layer/` is an implicit Vulkan layer (installed as `/usr/local/lib/libVkLayer_t2s_card0.so` +
  `/usr/share/vulkan/implicit_layer.d/t2s_card0_layer.json`, enabled only by `T2S_GS_CARD0=1`) that reports the
  display card0 (t2s_drm) instead. Build on the phone: `gcc -O2 -shared -fPIC -I<vulkan headers> -o libVkLayer_t2s_card0.so t2s_card0_layer.c`.
- Flags: `--force-orientation right` (panel is 1080x2400 portrait), `--force-composition` (t2s_drm rejects
  gamescope's scanout FBs: drmModeAddFB2WithModifiers EINVAL), native `-W 2400 -H 1080 -w 2400 -h 1080`.
- Frame rate (Big Picture, focus moving): r15 ~10 fps; r16 ~30 (display copy bound); + t2s_drm cached reads of
  imported buffers (../t2s-drm/README.md, hot-loaded only) ~40; + Steam GL `vblank_mode=0` (in `steam-gamescope`):
  Steam presents 59/s, panel gets ~44/s. Remaining limit: gamescope waits for each flip (copy ~3.5 ms + TE send
  ~6.5 ms) before composing the next frame. + t2s_drm zero copy (installed): ~70-72/s.
- Heat (2026-11-24): the guard stopped Steam at G3D 82 C within 35-95 s on a static-looking home screen. Cause:
  long CSS animations (home banner zoom 25 s x2, focused tile pulse 1.2 s x20) make Chromium redraw the whole UI
  every frame: ~10k GPU jobs/s from steamwebhelper, GPU at 858 MHz, 43 -> 82 C in ~40 s. Steam's Accessibility >
  Reduce Motion does not stop them. Fix: `cdp-eval.py --calm` (started by `steam-gamescope`, log `calm.log`)
  pauses every animation running 10 s or more in total, via Chromium DevTools (marker file
  `debian/home/user/.local/share/Steam/.cef-enable-remote-debugging`, port 8080 on 127.0.0.1 only). Idle:
  ~10.5k -> 0 jobs/s, GPU at 130 MHz, 40-43 C after minutes; after scrolling, transitions settle in ~5 s.
  Visible effect: the banner zoom and tile pulse stand still. Still open: any animated frame costs ~170 GPU jobs
  (full redraw), so active navigation still heats the GPU.
- Per animated frame (diag libgallium logging every batch with its flush reason, 2026-11-24): ~29 render passes,
  ~32 Mpixel of render targets (~12x the screen): a 4096x1536 pass + 8-step halving chain (mip/blur pyramid),
  2432x832/896 offscreen layers, the 27-draw 2400x1080 frame, small blits. 71% of flushes are read-after-write
  (the next pass samples the previous one: real dependencies, not driver over-flushing); clear-only passes are 9%
  of the pixels. Removing CSS filter/backdrop-filter changed nothing. Driver headroom is small; the levers are
  Steam's render resolution (gamescope -w/-h) or frame rate, both visible trade-offs.
- If gamescope fails on DRM within 20 s, the script falls back to mutter + nested gamescope (old setup).
- Smooth since driver r16 (2026-11-24): gamescope composites with a compute shader, which r15 ran on one shader core
  (~60 ms per frame, ~10 fps UI). Notes: `../../logs/2026-11-24-driver-r16-gamescope/README.md`.
- Steam's GL (ANGLE on Debian Mesa 26.1.6) loads a patched libgallium from `/usr/local/lib/t2s-gl` in the chroot
  (`LD_LIBRARY_PATH` in `steam-gamescope`): `mesa-gl/mesa-26.1.6-t2s.patch` adds the G78 (9,2,2) model entry
  (stock 26.1.6 does not know the GPU; Debian's copy only worked through `patch-mesa-g78.py`) and makes blits flush
  only batches using src/dst instead of everything (~30% fewer GPU jobs in Big Picture). Remove the
  `LD_LIBRARY_PATH` entry to go back to Debian's Mesa.
- Speaker amps muted and pulseaudio started by the session (`--exit-idle-time=-1`: without a running pulseaudio
  DRG crashes in XAudio2). Guard: stops Steam at G3D >= 82 C, or when MemAvailable + SwapFree < `MINFREE`
  (700 MiB). Cyberpunk's benchmark was OOM-killed while loading although the guard still read ~795 MiB
  (pinned GPU memory counted as available): the guard does not protect against that yet.
- Exit Steam to end the session. Log: `~/.local/state/gnome-t2s/gamescope-session.log`.
- Tried without effect: Steam `-cef-disable-gpu` (slower), `-cef-single-process` (no RAM saving),
  `PAN_MESA_DEBUG=noafbc`, ANGLE on Vulkan (`--use-angle=vulkan`: 0x0 browser window, black screen).

## How it works

| Layer | Here |
|---|---|
| Steam client | native arm64 (`steamrtarm64/`, manifest `steam_client_linuxarm64`), CEF via ANGLE on Panfrost GL |
| Windows games | Proton 11.0 (ARM64) (appid 4628740, tool `proton_11-arm64`): wine is arm64, x86/x86-64 game code runs in FEX as `libarm64ecfex.dll`/`libwow64fex.dll`. In-process FEX works with the kernel's 39-bit VA; standalone FEX does not |
| Runtime containers | pressure-vessel needs user namespaces (kernel has none): every `SteamLinuxRuntime*/_v2-entry-point` and `FEX-Emu/fex-compat-tool` is replaced by a pass-through to `~/box64-run.sh` (`install-box64-layer.sh`) |
| Linux x86 games | `box64-run.sh` runs the binary directly; binfmt hands it to box64 (git 3e5a0b5, v0.4.5, BOX32; Debian's 0.4.3 diverted) |
| x86 Proton (Proton 10 etc.) | also works through `box64-run.sh` (python3 runs `proton`, its x86_64 wine runs under box64), slower |
| D3D | `PROTON_USE_WINED3D=1` (GL 3.1 + `MESA_GL_VERSION_OVERRIDE=3.3`): up to D3D11 FL 10.1. DXVK/VKD3D need Vulkan: the chroot has no Vulkan ICD (the project's PanVK apk is musl; Debian's Mesa has no v9 PanVK), so D3D11 FL11 / D3D12 games do not run |
| Heat / RAM | Poly Bridge 2: G3D 70-81 C over 10 min, guard at 82 C (`MAXT`; kernel trips: G3D passive 88, BIG passive 85, hot 120). Steam + game ~3.9 GB (game ~1.8 GB, mostly swapped); MemAvailable ~0.9 GB, swap down to ~0.4 GB free with the desktop running |
| Steam overlay | works: `box64-run.sh` keeps the arm64 `steamrtarm64/gameoverlayrenderer.so` from Steam's `LD_PRELOAD` (the x86 ones cannot load), `run-steam.sh` creates `~/.steam/bin32`/`bin64` (Steam builds the preload path from them). Enable the FPS display in Steam: Settings -> In Game -> Performance Monitor (or In-game FPS counter); `T2S_OVERLAY=0` disables injection |

## Use it

Open **Steam** from the GNOME app grid (or run `/home/user/steam-exp/steam-phone`). Installed games appear in
the app grid as their own entries (Steam's "create shortcuts" entries, synced every 30 s while Steam runs by
`steam-phone-sync`; removed when the game is uninstalled). `steam://` links open in it too. A notification says
when the thermal guard (82 C G3D; the kernel throttles the GPU at 88 C) stopped Steam. Steam runs on CPUs 0-6, log `/home/user/steam-exp/steam.log`.
- Clicking Steam again reopens the running client's main window. The host `/usr/local/bin/steam` uses
  `steam-command`, which forwards to this same launcher instead of the older `~/steam/bin/steam` installation.
- Windows games: Settings -> Compatibility -> default tool **Proton 11.0 (ARM64)** (or per game: Properties ->
  Compatibility -> Force -> Proton 11.0 (ARM64)). Then Play. Steam installs Proton 11 ARM64 and "Steam Linux
  Runtime 4.0 - Arm64" on first use: run `./enter.sh ~/install-box64-layer.sh` after any new runtime/tool
  download (it prints "patched ..."; nothing printed = already done).
- Native Linux games with a Windows build too (Unity especially): force Proton 11.0 (ARM64), the Windows build
  works where the Linux one crashes in box64.
- Logs: `~/box64-run.log` (chroot user home), Unity: `compatdata/<appid>/pfx/drive_c/users/steamuser/AppData/LocalLow/...`.
- Stop: `kill -TERM $(pidof steam)` (never SIGKILL: Steam, the webhelper and games are GPU clients).
- Steam needs `~/.steam/sdkarm64 -> linuxarm64` (launch wrapper); `run-steam.sh` creates it.

## Findings along the way

| Item | Result |
|---|---|
| FEX standalone | not usable: `CONFIG_ARM64_VA_BITS=39`, FEX needs 48-bit |
| podman/distrobox | not usable: no `CONFIG_USER_NS`; plain `sudo chroot` + debootstrap |
| Chroot Mesa | Debian 26.1.6 lacks the G78: `patch-mesa-g78.py` relabels G57 (9,0,3) as (9,2,2) (56-byte entries; the pmaports script does not match). `glxinfo -B`: Mali-G57 MC14 (Panfrost), GL 3.1 |
| Steam startup errors 0x3009/0x3016/0x3023/0x3024/0x3029 | Steam identifies the webhelper's websocket peer with `lsof`; without it every connection is rejected |
| Client zips | backslash paths (extract with Python, not `unzip`), no mode bits (chmod ELF files) |
| box64 + Unity Linux (Poly Bridge 2) | Mono SIGSEGV: native realloc writes a box64-protected page at a fixed 0x30020d70; same on 0.4.3 and git, with or without BOX32, all DYNAREC_DIRTY modes. `BOX64_DYNAREC=0` passes but is unplayable |
| Heat | CPU-heavy steps (updates, builds) take BIG to 75-83 C; use `taskset -c 0-6` (or 0-5 for builds) |

## What is installed

| Where | What | Size |
|---|---|---|
| phone apk | `debootstrap` (pulls `debian-archive-keyring`, `dpkg`) | small |
| `/home/user/steam-exp/debian` | Debian forky arm64 + Mesa (held), box64 git in `/usr/local` (+ x86 libs in `/usr/lib/box64-*`; Debian box64 0.4.3 kept, diverted, for its binfmt files), Steam client + libs, Proton 11.0 (ARM64), Steam Linux Runtime 4.0 arm64, games | 7.8 GB with Poly Bridge 2 (Steam client ~2.2 GB, Proton 11 ARM64 1.9 GB, base ~1.6 GB, runtime 0.15 GB, game 0.7 GB) |
| `/home/user/steam-exp/` | scripts, `icons/`, `steam.log`, `guard.log` | small |
| `~/.local/share/applications/steam-phone*.desktop` | GNOME entries (Steam + one per game), default `x-scheme-handler/steam` | small |
| binfmt_misc | entries `box64`, `box32` (interpreter `/usr/bin/box64`, exists only in the chroot), registered by `enter.sh` | gone at reboot |

Cleaned 2026-11-20: Proton 10.0, runtimes scout/soldier/sniper and the FEX tool (unused with Proton 11 ARM64; Steam
reinstalls them for a native Linux x86 game: then run `./enter.sh ~/install-box64-layer.sh`), build tools, box64
source, steamcmd, x11-utils, apk `debootstrap` (+ `dpkg`, `debian-archive-keyring`). Default compat tool is
Proton 11.0 (ARM64) (`CompatToolMapping` "0" in `config/config.vdf`).

Scripts: `enter.sh umount.sh guard.sh patch-mesa-g78.py steam-phone prepare-timer.sh steam-phone-sync install-desktop.sh` go to `/home/user/steam-exp/`;
`fetch-arm64-client.sh run-steam.sh box64-run.sh install-box64-layer.sh uninstall-box64-layer.sh` to
`/home/user/steam-exp/debian/home/user/`.

| Script | Does |
|---|---|
| `steam-phone [steam://...]` | GNOME launcher: start Steam under the guard (or pass the URL to the running one), sync game entries; before a start, deletes stale Steam/FEX/Mono segments in `/dev/shm` (~880 MB had piled up) |
| `prepare-timer.sh` | host-side loader for the tested r23 module in `compat/`; checks the recorded kernel version and module hash, then enables correct timer-read emulation before Wine starts; see the performance report for rebuilding and recovery |
| `steam-phone-sync` | copy the chroot's Steam game `.desktop` entries/icons to the host menu, drop uninstalled ones, delete `/dev/shm/fex-<pid>-stats` of exited processes (FEX leaves them) |
| `install-desktop.sh` | add the Steam entry to GNOME (run once as user on the host) |
| `enter.sh [-r] [cmd]` | mount proc/sys/dev/run-user/X11, register box64 binfmt, run in the chroot as user (or root) with the session env |
| `umount.sh` | unmount everything under the chroot |
| `guard.sh` | run a command, log G3D/BIG/RAM every 5 s to `guard.log`, SIGTERM all chroot processes (and notify) at G3D >= `MAXT` (82) or after `LIMIT` s |
| `patch-mesa-g78.py` | G78 patch for the chroot's libgallium (rerun after a chroot Mesa upgrade) |
| `fetch-arm64-client.sh` | seed `~/.local/share/Steam` with the native arm64 client |
| `run-steam.sh` | start the client (first start updates then exits: start again) |
| `box64-run.sh` | the launch layer: drops runtime/FEX prefixes, runs Proton with python3 (WineD3D default, `T2S_DXVK=1` for DXVK) or x86 binaries via box64 |
| `install-box64-layer.sh` / `uninstall-box64-layer.sh` | patch / restore `fex-compat-tool` and the runtime entry points (`*.orig`) |

## Rebuild from scratch

```
sudo apk add debootstrap
mkdir -p /home/user/steam-exp && cd /home/user/steam-exp      # copy the scripts here first
sudo debootstrap --arch=arm64 --variant=minbase --include=ca-certificates,mesa-utils,mesa-utils-bin,libgl1-mesa-dri,libegl1,libgles2,python3,wget,xz-utils,file forky debian http://deb.debian.org/debian
./enter.sh -r sh -c 'useradd -u 10000 -m -s /bin/bash user; echo deb http://deb.debian.org/debian forky main contrib non-free > /etc/apt/sources.list; apt-get update'
./enter.sh -r apt-get install -y --no-install-recommends box64 unzip x11-utils lsof pciutils locales git cmake make gcc g++ \
  libxcomposite1 libxdamage1 libxfixes3 libxi6 libxrandr2 libxrender1 libxtst6 libasound2t64 libatk1.0-0t64 \
  libatk-bridge2.0-0t64 libatspi2.0-0t64 libcairo2 libcups2t64 libdbus-1-3 libglib2.0-0t64 libibus-1.0-5 libnspr4 \
  libnss3 libpango-1.0-0 libnm0 libopenal1 libpipewire-0.3-0t64 libpulse0 libgdk-pixbuf-2.0-0 libgtk2.0-0t64 libva2 \
  fonts-dejavu-core libxss1 libgbm1 libvulkan1 xdg-utils libice6 libsm6 libvdpau1 libcurl4t64 zenity libsdl2-2.0-0 \
  libfreetype6 libfontconfig1 libxcursor1 libxinerama1 libxkbcommon0 libxkbcommon-x11-0 libxxf86vm1 libgnutls30t64 \
  libudev1 libusb-1.0-0 libxshmfence1 libxcb-dri3-0 libxcb-xfixes0 libxcb-randr0 libxcb-xinput0 libgstreamer1.0-0 \
  libgstreamer-plugins-base1.0-0 libldap2 libkrb5-3 libv4l-0t64 libpcap0.8t64 libgcrypt20
./enter.sh -r sh -c 'sed -i "s/^# *en_US.UTF-8/en_US.UTF-8/" /etc/locale.gen; locale-gen; apt-mark hold mesa-libgallium libgl1-mesa-dri libegl-mesa0 libglx-mesa0'
sudo python3 -I patch-mesa-g78.py && ./enter.sh glxinfo -B
# box64 git
./enter.sh sh -c 'git clone --depth 1 https://github.com/ptitSeb/box64 ~/box64-src && mkdir ~/box64-src/build && cd ~/box64-src/build && cmake .. -DARM_DYNAREC=ON -DBOX32=ON -DBOX32_BINFMT=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo'
MAXT=75 ./guard.sh ./enter.sh sh -c 'cd ~/box64-src/build && taskset -c 0-5 make -j4'
./enter.sh -r sh -c 'cd /home/user/box64-src/build && make install && dpkg-divert --local --rename --add /usr/bin/box64 && ln -sf /usr/local/bin/box64 /usr/bin/box64'
# binfmt
sudo mount -t binfmt_misc binfmt_misc /proc/sys/fs/binfmt_misc
for f in box32 box64; do grep -v '^#' debian/usr/lib/binfmt.d/$f.conf | sudo tee /proc/sys/fs/binfmt_misc/register; done
# Steam
./enter.sh ~/fetch-arm64-client.sh
```
Then start Steam (above), log in, install Proton 11.0 (ARM64), run `./enter.sh ~/install-box64-layer.sh`.
binfmt must be registered again after every reboot (for x86 Linux games and x86 Proton only).

## Remove everything

```
cd /home/user/steam-exp
kill -TERM $(pidof steam) 2>/dev/null; sleep 15
./umount.sh                                   # must print "no mounts left"
for f in box32 box64; do echo -1 | sudo tee /proc/sys/fs/binfmt_misc/$f; done
sudo rm -rf /home/user/steam-exp              # only after umount.sh: /dev is bind-mounted inside
rm -f ~/.local/share/applications/steam-phone*.desktop; update-desktop-database ~/.local/share/applications
```

## Open items

- DXVK/VKD3D (D3D11 FL11, D3D12): needs a glibc build of the project's PanVK (patches 0001-0021) installed as an
  ICD in the chroot; GPU-fault risk on the host compositor (see ops/gpu/vulkan/README.md).
- box64 Unity/Mono bug for native Linux Unity games (report upstream with the fixed 0x30020d70 fault).
- Physical display FPS remains unmeasured; controlled headless submission rates and CPU/frame measurements are in the performance report linked above.
- Zombie `winedevice.exe` processes (parent init) stay after games are stopped with SIGTERM; no memory held.
