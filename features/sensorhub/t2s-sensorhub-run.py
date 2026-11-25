#!/usr/bin/python3
"""Guarded startup and supervision of the already-tested S21+ sensor stack."""
import fcntl
import glob
import os
from pathlib import Path
import signal
import struct
import subprocess
import sys
import time

ROOT = Path('/usr/lib/t2s-sensorhub')
STATE = Path('/var/lib/t2s-sensorhub')
STOP = False
ACTIVE = False
CHILDREN = {}
# Cold boot observed firmware readiness ~63 seconds after lhd started.
FIRMWARE_TIMEOUT = 120
PIDS = {'lhd': Path('/run/t2s-lhd.pid'),
        'bridge': Path('/run/t2s-accel-bridge.pid'),
        'tablet': Path('/run/t2s-tablet-mode.pid')}
EXPECTED = {'lhd': b'/vendor/bin/hw/lhd', 'bridge': b't2s-accel-bridge',
            'tablet': b't2s-tablet-mode'}


def log(msg):
    print(time.strftime('%Y-%m-%d %H:%M:%S'), msg, flush=True)


def run(*args):
    return subprocess.run(args, check=True, text=True, capture_output=True)


def pid_for(name):
    child = CHILDREN.get(name)
    if child is not None:
        # A child we just spawned can still be between fork and exec. Its
        # Popen handle is authoritative during that transition; do not spawn
        # a duplicate just because /proc/cmdline is not populated yet.
        if child.poll() is None:
            return child.pid
        CHILDREN.pop(name)
    try:
        pid = int(PIDS[name].read_text().strip())
        # env/chroot already carry lhd's path in their arguments. Accepting that
        # launcher lets start() return before exec, when /proc/cmdline can be
        # briefly empty and wait_for_hub() wrongly reports a dead daemon.
        if name == 'lhd' and Path(f'/proc/{pid}/exe').readlink().name != 'linker64':
            return None
        if pid > 1 and EXPECTED[name] in Path(f'/proc/{pid}/cmdline').read_bytes():
            os.kill(pid, 0)
            return pid
    except (OSError, ValueError):
        pass
    return None


def start(name):
    if pid_for(name):
        return
    log('Starting ' + name)
    if name == 'lhd':
        run('/bin/sh', str(ROOT / 't2s-lhd-run.sh'), 'start')
        # The background launcher passes through env/chroot before execing lhd.
        # Do not mistake that short transition for an exited daemon.
        for _ in range(50):
            if pid_for('lhd'):
                break
            time.sleep(0.1)
        else:
            raise RuntimeError('lhd did not finish starting within 5 seconds')

    else:
        argv = [str(ROOT / ('t2s-accel-bridge' if name == 'bridge' else 't2s-tablet-mode'))]
        if name == 'bridge':
            argv.append('--iio')
        proc = subprocess.Popen(argv, start_new_session=True)
        CHILDREN[name] = proc
        PIDS[name].write_text(str(proc.pid) + '\n')


def hub_ready():
    # mcu_rev is a cached value, so reading it sends no commands to the hub.
    # Its second BR01 value is populated only after firmware initialization.
    try:
        revision = Path('/sys/class/sensors/ssp_sensor/mcu_rev').read_text().strip().split(',')[-1]
        value = int(revision.removeprefix('BR01'))
        return 0 < value < 0xffffffff
    except (OSError, ValueError):
        return False


def sample_ready():
    for path in glob.glob('/sys/class/input/event*/device/name'):
        if Path(path).read_text().strip() != 't2s-accel':
            continue
        event = Path(path).parents[1].name
        with open('/dev/input/' + event, 'rb', buffering=0) as dev:
            values = [struct.unpack('6i', fcntl.ioctl(dev, 0x80184540 + axis, bytes(24)))[0]
                      for axis in range(3)]
        if sum(abs(x) for x in values) > 32:
            return True
    return False


def stop_signal(signum, frame):
    global STOP
    STOP = True


def pause(seconds):
    for _ in range(seconds):
        if STOP:
            break
        time.sleep(1)


def wait_for_hub():
    started = time.monotonic()
    deadline = started + FIRMWARE_TIMEOUT
    log(f'Waiting up to {FIRMWARE_TIMEOUT}s for sensor MCU firmware')
    while not STOP:
        if hub_ready():
            log(f'Sensor MCU ready after {time.monotonic() - started:.1f}s')
            return
        if not pid_for('lhd'):
            raise RuntimeError('lhd exited while waiting for MCU; inspect /var/log/t2s-lhd.log')
        if time.monotonic() >= deadline:
            raise RuntimeError(f'Sensor MCU firmware did not become ready within {FIRMWARE_TIMEOUT}s')
        pause(1)


def main():
    global ACTIVE
    STATE.mkdir(parents=True, exist_ok=True)
    pending = STATE / 'inprogress'
    disabled = STATE / 'disabled'
    if disabled.exists():
        raise RuntimeError('Sensor startup disabled by boot guard; inspect ' + str(STATE))
    if pending.exists():
        pending.rename(STATE / ('failed-' + str(time.time_ns())))
        disabled.write_text('Previous sensor startup did not reach ready. Inspect before re-enabling.\n')
        os.sync()
        raise RuntimeError('Previous incomplete startup: boot guard disabled sensors')
    pending.write_text(Path('/proc/sys/kernel/random/boot_id').read_text())
    os.sync()
    ACTIVE = True
    # Refuse a different kernel: these modules were verified for this exact build.
    release = os.uname().release
    for module, name in [('sensors_core.ko', 'sensors_core'),
                         ('broadcom-sensorhub.ko', 'broadcom_sensorhub')]:
        vermagic = run('modinfo', '-F', 'vermagic', str(ROOT / module)).stdout.split()[0]
        if vermagic != release:
            raise RuntimeError('Module kernel mismatch: ' + module)
        if not Path('/sys/module/' + name).exists():
            log('Loading ' + module)
            cmd = ['insmod', str(ROOT / module)]
            if name == 'broadcom_sensorhub':
                cmd = ['taskset', '-c', '6'] + cmd
            run(*cmd)
    start('lhd')
    wait_for_hub()
    if STOP:
        return
    start('bridge')
    start('tablet')
    # Leave the guard armed until all processes and genuine accelerometer data
    # have remained available throughout a 30-second settling interval.
    stable = 0
    for _ in range(90):
        if STOP:
            return
        for name in PIDS:
            start(name)
        if all(pid_for(name) for name in PIDS) and sample_ready():
            stable += 1
        else:
            stable = 0
        if stable >= 30:
            break
        pause(1)
    else:
        raise RuntimeError('Sensor stack did not become stable; boot guard remains armed')
    # A proxy started early at boot can expose sensors to GNOME before the
    # uinput accelerometer/tablet devices exist. Refresh discovery only after
    # those devices have stable data, so Mutter receives a fresh capability.
    run('udevadm', 'settle', '--timeout=10')
    run('rc-service', 'iio-sensor-proxy', 'restart')
    (STATE / 'ready').write_text(time.strftime('%Y-%m-%d %H:%M:%S') + '\n')
    pending.unlink()
    os.sync()
    log('Ready: live accelerometer and tablet mode available')
    while not STOP:
        for name in PIDS:
            start(name)
        pause(5)


if __name__ == '__main__':
    signal.signal(signal.SIGTERM, stop_signal)
    signal.signal(signal.SIGINT, stop_signal)
    try:
        main()
    except Exception as exc:
        log('FAILED: ' + str(exc))
        sys.exit(1)
    finally:
        # Disable accel before stopping its transport. Modules deliberately stay
        # loaded: their removal path is unsafe. No reboot or power-domain writes.
        for name in (('bridge', 'tablet') if ACTIVE else ()):
            pid = pid_for(name)
            if pid:
                try:
                    os.kill(pid, signal.SIGTERM)
                except ProcessLookupError:
                    pass
        if STOP and ACTIVE:
            time.sleep(1)
            subprocess.run(['/bin/sh', str(ROOT / 't2s-lhd-run.sh'), 'stop'], check=False)
            pending = STATE / 'inprogress'
            if pending.exists():
                pending.unlink()
