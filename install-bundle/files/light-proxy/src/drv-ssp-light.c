/* SPDX-License-Identifier: GPL-3.0-or-later
 * Samsung SSP calibrated light records -> the standard SensorProxy light API.
 * The TMD4912 hub record is 30 payload bytes followed by an 8-byte timestamp.
 */
#include "drivers.h"
#include "utils.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static gdouble light_scale(void);

#define SSP_ENABLE "/sys/class/sensors/ssp_sensor/enable"
#define LIGHT_BIT (G_GUINT64_CONSTANT(1) << 9)
#define RECORD_SIZE 38

typedef struct {
    char *sysfs;
    char *path;
    int fd;
    guint timer;
    gboolean owns_enable;
    unsigned char pending[RECORD_SIZE * 32];
    size_t pending_size;
} DrvData;

/* Use ONE syscall: Samsung set_sensor_delay() returns zero even on success.
 * Buffered helpers retry a zero-byte write indefinitely on this driver. */
static gboolean write_once(const char *path, const char *text) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    ssize_t n;
    int saved;
    if(fd < 0) return FALSE;
    n = write(fd, text, strlen(text)); saved = errno; close(fd); errno = saved;
    return n == 0 || n == (ssize_t)strlen(text);
}

static gboolean light_enable(DrvData *d, gboolean enable) {
    g_autofree char *text = NULL;
    g_autofree char *value = NULL;
    guint64 mask;
    if(!g_file_get_contents(SSP_ENABLE, &text, NULL, NULL)) return FALSE;
    mask = g_ascii_strtoull(text, NULL, 10);
    if(enable) {
        if(mask & LIGHT_BIT) return TRUE;
        mask |= LIGHT_BIT;
    } else {
        if(!d->owns_enable) return TRUE;
        mask &= ~LIGHT_BIT;
    }
    value = g_strdup_printf("%" G_GUINT64_FORMAT, mask);
    if(!write_once(SSP_ENABLE, value)) return FALSE;
    d->owns_enable = enable;
    return TRUE;
}

static gboolean read_light(gpointer opaque) {
    SensorDevice *sensor = opaque;
    DrvData *d = sensor->priv;
    ssize_t n;
    size_t complete;
    guint32 raw;
    LightReadings readings;
    n = read(d->fd, d->pending + d->pending_size, sizeof(d->pending) - d->pending_size);
    if(n < 0) {
        if(errno != EAGAIN && errno != EINTR)
            g_warning("SSP light read failed: %s", g_strerror(errno));
        return G_SOURCE_CONTINUE;
    }
    d->pending_size += n;
    complete = d->pending_size / RECORD_SIZE;
    if(!complete) return G_SOURCE_CONTINUE;
    /* Keep the newest complete record; lux is the first little-endian u32. */
    memcpy(&raw, d->pending + (complete - 1) * RECORD_SIZE, sizeof(raw));
    readings.level = GUINT32_FROM_LE(raw) * light_scale();
    readings.uses_lux = TRUE;
    d->pending_size -= complete * RECORD_SIZE;
    memmove(d->pending, d->pending + complete * RECORD_SIZE, d->pending_size);
    if(readings.level <= 2000000)
        sensor->callback_func(sensor, &readings, sensor->user_data);
    return G_SOURCE_CONTINUE;
}

/* Optional brightness bias: T2S_LIGHT_SCALE (e.g. 1.5) multiplies the reported lux, so GNOME's adaptive
 * brightness curve lands higher. Unset/invalid = 1.0 (unchanged). Set in /etc/conf.d/iio-sensor-proxy. */
static gdouble light_scale(void) {
    static gdouble scale = 0;
    if(scale <= 0) {
        const gchar *e = g_getenv("T2S_LIGHT_SCALE");
        scale = e ? g_ascii_strtod(e, NULL) : 1.0;
        if(scale < 0.1 || scale > 10.0) scale = 1.0;
    }
    return scale;
}

static gboolean discover(GUdevDevice *dev) {
    return g_strcmp0(g_udev_device_get_subsystem(dev), "iio") == 0 &&
           g_strcmp0(g_udev_device_get_sysfs_attr(dev, "name"), "light_sensor") == 0 &&
           g_file_test(SSP_ENABLE, G_FILE_TEST_EXISTS) &&
           g_strcmp0(g_udev_device_get_sysfs_attr(dev, "scan_elements/in_timestamp_type"),
                     "le:s152/152X2>>0") == 0;
}

static SensorDevice *open_sensor(GUdevDevice *dev) {
    SensorDevice *sensor = g_new0(SensorDevice, 1);
    DrvData *d = g_new0(DrvData, 1);
    sensor->name = g_strdup("Samsung SSP ambient light");
    sensor->priv = d;
    d->sysfs = g_strdup(g_udev_device_get_sysfs_path(dev));
    d->path = get_device_file(dev);
    d->fd = -1;
    return sensor;
}

static void set_polling(SensorDevice *sensor, gboolean enabled) {
    DrvData *d = sensor->priv;
    g_autofree char *buffer = g_build_filename(d->sysfs, "buffer", "enable", NULL);
    g_autofree char *delay = g_build_filename(d->sysfs, "poll_delay", NULL);
    if(!enabled) {
        if(d->timer) g_source_remove(d->timer);
        d->timer = 0;
        if(!light_enable(d, FALSE)) g_warning("Could not release SSP light enable bit");
        if(d->fd >= 0) close(d->fd);
        d->fd = -1; d->pending_size = 0;
        return;
    }
    if(d->timer) return;
    d->fd = open(d->path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if(d->fd < 0) { g_warning("Could not open SSP light: %s",g_strerror(errno)); return; }
    write_once(buffer, "1");
    write_once(delay, "500000000");
    if(!light_enable(d, TRUE)) {
        g_warning("Could not enable SSP light"); close(d->fd); d->fd = -1; return;
    }
    d->timer = g_timeout_add(400, read_light, sensor);
    g_source_set_name_by_id(d->timer,"SSP light readings");
}

static void close_sensor(SensorDevice *sensor) {
    DrvData *d = sensor->priv;
    g_free(d->sysfs); g_free(d->path); g_free(d); g_free(sensor);
}

SensorDriver ssp_light = {
    .driver_name = "Samsung SSP ambient light sensor",
    .type = DRIVER_TYPE_LIGHT,
    .discover = discover,
    .open = open_sensor,
    .set_polling = set_polling,
    .close = close_sensor,
};
