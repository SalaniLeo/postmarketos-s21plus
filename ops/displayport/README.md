# USB-C DisplayPort desktop output

## Extended desktop (2026-11-19, current)

User confirmed an independent external desktop with correct colors at native
**3440x1440**, approximately **60 Hz**. GNOME exposes `Meta-0` at 3440x1440@60,
scale 1, positioned to the right of the phone screen. The hardware preset is
`V3440X1440P60`: 319.75 MHz pixel clock, totals 3600x1481, actual 59.972616 Hz.

`extended-session.py` creates a local Mutter virtual monitor and keeps its D-Bus
session alive. The current bridge consumes linear GPU DMA-BUFs through PipeWire;
Panfrost imports those buffers as EGL images and renders into four private ION
scanout buffers, performing pixel-format conversion on the GPU. DECON2 scans the
completed result. There is no CPU frame copy or CPU pixel-conversion loop in this
path. A small four-byte visibility readback follows GPU completion; startup also
tests one row of pixels. This is GPU rendering with a GPU copy, not zero-copy
scanout. Retire/release fence descriptors are closed. The link and virtual monitor
refresh at 60 Hz; rendering performance can vary with load.

The renderer logs `Mali-G57 MC14 (Panfrost)`, the expected Mesa model relabel for
this phone's Mali-G78. Software renderers are refused. Each startup verifies a
3440-column one-pixel checkerboard on the GPU. High-precision shader coordinates
are required: mediump coordinates distorted small text at this width.

The stale-frame flashing on movement stopping was a capture-buffer handling bug:
Mutter's cursor-only updates carry no new image and mark the chunk CORRUPTED. The
old GPU path read the recycled buffer's previous pixels. `frame-valid.h` rejects
those updates before queue selection, retaining the current correct image. It
also checks header corruption; zero DMA-BUF byte size alone is not considered
invalid. User confirmed that flashing stopped and static text is now correct.

## Automatic desktop/mobile switching

`dock-controller.py` watches the physical DP state at
`/sys/class/extcon/extcon0/cable.0/state`. On connect, once GNOME is unlocked, it
starts the GPU bridge. The session makes the virtual external monitor primary
with a temporary Mutter configuration. GNOME Mobile's existing primary-monitor
size detection then selects desktop layout. On disconnect, the controller stops
the bridge and removes its virtual monitor; the internal display becomes primary
and the mobile layout returns. No Shell patch or restart is needed.

User confirmed both unplug-to-mobile and reconnect-to-desktop on 2026-11-19.
GNOME autostart is installed at
`~/.config/autostart/t2s-dp-dock.desktop`; it starts the per-user watcher after
login. Initial startup waits for an unlocked session. Logs:
`~/.local/state/t2s-displayport/dock.log`. PID validation, a watcher lock, bounded
retries and trusted child tracking prevent competing display owners.

The adapter's base EDID preferred timing is 3440x1440@29.98, below its stated
50-120 Hz monitor range. Its CTA block has a native ~50 Hz DTD the vendor parser
does not expose. The preferred 30 Hz timing was rejected by the monitor. The
driver's standard CVT reduced-blanking 60 Hz preset fits the current two-lane HBR2
link and was accepted by the monitor and confirmed by the user.

Important vendor mode-switch behavior: closing `/dev/fb3` stops DECON but leaves
the DP transmitter running. Changing modes then causes underflows because its
next enable is ignored. Reconnect the cable before changing between the older
720p mirror and native desktop. Do not run both helpers concurrently.

Installed on the phone:

```sh
# Enable automatic connection handling for this login (already running).
t2s-dp-extended

# Stop the watcher and external desktop.
t2s-dp-extended stop

# Run one manual GPU session without the watcher.
t2s-dp-extended once
```

The launcher discovers the user's graphical D-Bus session over SSH and prevents
duplicate launches. Files live in `/usr/local/lib/t2s-displayport/`, wrapper in
`/usr/local/bin/t2s-dp-extended`. The per-user watcher starts automatically with
GNOME and leaves the system boot process unchanged. Stop/remove the autostart
file to disable automatic switching on future logins. The monitor configuration
is temporary. The controller also started successfully in a new graphical session
during final verification. Cold-boot autostart remains unverified; live cable
disconnect/reconnect was verified by the user.

Build the consumer on the phone with `pipewire-dev`, EGL/GLES headers and a C
compiler. The phone lacks graphics SDK headers; the tested build copied the host's
`/usr/include/{EGL,GLES2,KHR}` into `/tmp/t2s-dp/include`. This avoided upgrading
the phone's patched Mesa libraries merely to install development headers.

```sh
gcc -Wall -Wextra -Werror -O3 -I/tmp/t2s-dp/include \
    $(pkg-config --cflags libpipewire-0.3) dp-extended.c -o dp-extended \
    $(pkg-config --libs libpipewire-0.3) -l:libEGL.so.1 -l:libGLESv2.so.2
```

Verified compilation without warnings, launcher syntax, graphical bus discovery,
duplicate-start protection, two independent logical monitors, vendor native mode
selection, GPU renderer and native-width pixel precision, frame-validity regression
checks, seven hotplug-controller tests, user-confirmed stable text/movement, and
physical unplug/reconnect with automatic layout switching. Evidence:
`../logs/2026-11-19-displayport-gpu/` and the earlier
`../logs/2026-11-19-displayport-extended/`.

Regression commands (on the phone, in this directory):

```sh
PYTHONDONTWRITEBYTECODE=1 python3 test_dock.py
gcc -Wall -Wextra -Werror -O2 $(pkg-config --cflags libpipewire-0.3) \
    test-frame.c -o test-frame
./test-frame
```

## Earlier 720p mirroring implementation

User confirmed working picture and correct colors on 2026-11-19, kernel r23,
with an Odyssey G85SD via the attached USB-C adapter (DP branch reports HDMI).

The existing Samsung driver already negotiates DP Alt Mode, reads EDID and trains
two HBR2 lanes. The custom t2s_drm driver only exposes the internal panel to GNOME,
so no compositor starts the vendor external pipeline. This helper uses the existing
DECON2 `/dev/fb3` ioctls to select advertised 1280x720@60 timing and submit frames.

The helper scales the live `/dev/fb1` panel image into letterboxed 720p output,
using two uncached system-heap ION buffers and DPP channel 2. Copying is capped at
about 15 submissions/second; this is CPU mirroring, not an extended GNOME desktop.
Retire and release fence descriptors are closed after each submission. The output
must use vendor format RGBA_8888 (2) and preserve the panel's ABGR memory order;
using format ARGB_8888 (0) produced a blue image.

## Installed commands

The older binary is `/usr/local/bin/t2s-dp-output` on the phone. Stop the hotplug
watcher before using it, and reconnect the cable before changing modes.

After stopping the current instance, start another with the display connected:

```sh
sudo /usr/local/bin/t2s-dp-output mirror
```

Stop from another SSH session:

```sh
sudo pkill -TERM -x t2s-dp-output
```

Running without arguments queries the advertised timings; `color` displays a green
test frame for up to five minutes. Do not run concurrent instances: closing a
vendor framebuffer handle disables that external pipeline. Do not unload `dpu`.

## Build

`vendor-uapi.h` copies the layouts from Proton commit
`a0d73239d600d9ec89e7ac4775d2139d4d61290e` with r23 options (16 windows,
three planes, 8K split, VOTF and MCD panel). This is specific to this vendor kernel;
it is not a general framebuffer interface. On the phone with both source files:

```sh
gcc -Wall -Wextra -O2 dp-test.c -o t2s-dp-output
sudo install -m 755 t2s-dp-output /usr/local/bin/t2s-dp-output
```

Compiled without warnings; tested actual link training, EDID mode enumeration,
window submission and user-confirmed live mirroring/colors. Evidence:
`../logs/2026-11-19-displayport/`. Native-resolution extended output was subsequently
verified as described above, including automatic cable reconnection. Cold-boot
autostart and display audio remain unverified. No kernel replacement, flash or
reboot was needed.
