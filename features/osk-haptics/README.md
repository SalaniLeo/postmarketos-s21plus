# osk-haptics
GNOME Shell mobile 48 has no feedbackd integration. Extension `t2s-osk-haptics@local` listens for button/touch presses
on the stage whose source is inside `Main.layoutManager.keyboardBox` (the OSK) and calls
`org.sigxcpu.Feedback.TriggerFeedback('org.gnome.Shell', 'button-pressed', {}, -1)` (timeout -1 = play once; 0 loops until stopped). Needs [haptics-vibra](../haptics-vibra/README.md).
Deploy: `./deploy.sh`, then `sudo rc-service t2s-dm restart` and log in. Status: see features/INDEX.md.

Notes (2026-11-16):
- timeout must be -1 (play once); 0 loops the effect until the next feedback (that was the "vibrates forever until next key" bug).
- Restarting t2s-vibra while feedbackd runs leaves feedbackd spinning on the deleted input device (100% CPU, D-Bus timeouts).
  Fix: kill feedbackd (it is D-Bus activated and restarts on the next request).
- Status: fix deployed, user re-test pending.
