// SPDX-License-Identifier: GPL-2.0
/* The S21+ is permanently in tablet mode; expose that through uinput. */
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
static volatile sig_atomic_t done;
static void stop(int sig) { (void)sig; done = 1; }
int main(void) {
    int fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
    if(fd < 0) { perror("uinput"); return 1; }
    if(ioctl(fd, UI_SET_EVBIT, EV_SW) || ioctl(fd, UI_SET_SWBIT, SW_TABLET_MODE)) {
        perror("uinput switch"); close(fd); return 1;
    }
    struct uinput_setup setup = {0};
    setup.id.bustype = BUS_VIRTUAL; setup.id.vendor = 0x5354; setup.id.product = 2;
    snprintf(setup.name, sizeof(setup.name), "t2s-tablet-mode");
    if(ioctl(fd, UI_DEV_SETUP, &setup) || ioctl(fd, UI_DEV_CREATE)) {
        perror("uinput create"); close(fd); return 1;
    }
    struct input_event events[2] = {0};
    events[0].type = EV_SW; events[0].code = SW_TABLET_MODE; events[0].value = 1;
    events[1].type = EV_SYN; events[1].code = SYN_REPORT;
    if(write(fd, events, sizeof(events)) != sizeof(events)) { perror("write"); return 1; }
    signal(SIGTERM, stop); signal(SIGINT, stop);
    while(!done) pause();
    ioctl(fd, UI_DEV_DESTROY); close(fd); return 0;
}
