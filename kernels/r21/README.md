# r21 - audio group

- Status: GOOD (boot level); audio function verified later on r22 (DSP boots, cards register, 2026-11-16; no playback tested)
- Built: 2026-11-16 ~12:40 UTC, parent r20. Log: ../../ops/reports/k21-build.log
- Changes: `vts-mailbox-no-mask-read.patch`, `unbound-prince-t2s.patch`, `t2s-audio-dt-enable.patch` (runtime enabler `t2s_dt_enable` for the disabled ABOX/VTS DT nodes), `abox-ctl-deadlock-fix.patch`.
- History: on the old line, loading the ABOX audio stack without the ctl-deadlock fix + udev-gate froze the phone (PulseAudio/ABOX self-deadlock).
- DTB: r18's. Images: images/ (see SHA256SUMS).
- USER CONSTRAINT: no audio output is to be played on the phone for now. Test = boots, display still OK, modules load, ALSA card registers (`/proc/asound/cards`); NO playback, no tones, no amp enable.
- Recovery: re-flash r20 (`kernels/r20/images`).

## Test result (2026-11-16 12:42)
- Flashed kernel-only: boots (#22); staged display load still OK (ops/reports/k21-load.log). abox/abox_gic/sec_audio_debug (initramfs) load as before; no ALSA card yet (ABOX/VTS DT nodes are disabled until t2s_dt_enable runs).
- t2s_dt_enable.ko and unbound_prince.ko are built (263 modules).
- NOT tested here, on purpose: the DSP bring-up (device pkg `t2s-audio.sh`: reload unbound_prince, t2s_dt_enable for vts/abox with udev held, calliope firmware boot). It needs the audio firmware (not on this bare rootfs; lives in firmware-samsung-t2s/device pkg r16), carries the old deadlock/freeze risk, and the user asked for no audio now. Do it with the userspace install, using the script's inprogress guard.
