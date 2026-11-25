/* SPDX-License-Identifier: GPL-2.0-only */
#include "vendor-uapi.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <poll.h>
#include <signal.h>

static volatile sig_atomic_t stop;
static void stopped(int sig) { (void)sig; stop=1; }
struct ion_alloc { uint64_t len; uint32_t mask,flags,fd,unused; };

static void checked(int r, const char *what) {
    if (r < 0) { perror(what); exit(1); }
}
int main(int argc, char **argv) {
    signal(SIGINT,stopped); signal(SIGTERM,stopped);
    int fd = open("/dev/fb3", O_RDWR);
    checked(fd, "open fb3");
    struct exynos_displayport_data dp = {0};
    checked(ioctl(fd, DP_GET, &dp), "get timing");
    printf("current %ux%u clock=%llu, config-size=%zu win-size=%zu\n",
           dp.timings.bt.width, dp.timings.bt.height,
           (unsigned long long)dp.timings.bt.pixelclock,
           sizeof(struct decon_win_config_data), sizeof(struct decon_win_config));
    struct v4l2_dv_timings chosen = {0};
    for (unsigned i=0; i<100; i++) {
        memset(&dp,0,sizeof(dp)); dp.state=EXYNOS_DISPLAYPORT_STATE_ENUM_PRESET; dp.etimings.index=i;
        if (ioctl(fd,DP_GET,&dp)<0) {
            if (errno==EINVAL) continue;
            break;
        }
        printf("mode %u: %ux%u clock=%llu\n",i,dp.etimings.timings.bt.width,
               dp.etimings.timings.bt.height,(unsigned long long)dp.etimings.timings.bt.pixelclock);
        if (dp.etimings.timings.bt.width==1280 && dp.etimings.timings.bt.height==720 &&
            dp.etimings.timings.bt.pixelclock==74250000 && dp.etimings.timings.bt.hfrontporch==110)
            chosen=dp.etimings.timings;
    }
    fflush(stdout);
    if (argc<2) { close(fd); return 0; }
    if (!chosen.bt.width) { fprintf(stderr,"720p60 not found\n"); return 1; }
    memset(&dp,0,sizeof(dp)); dp.state=EXYNOS_DISPLAYPORT_STATE_PRESET; dp.timings=chosen;
    checked(ioctl(fd,DP_SET,&dp),"set timing");
    checked(ioctl(fd,0x4611,0),"unblank DP");
    if (!strcmp(argv[1],"mirror")) {
        int source=open("/dev/fb1",O_RDONLY), ion=open("/dev/ion",O_RDWR);
        checked(source,"open source"); checked(ion,"open ion");
        struct fb_var_screeninfo v; struct fb_fix_screeninfo f;
        checked(ioctl(source,FBIOGET_VSCREENINFO,&v),"source geometry");
        checked(ioctl(source,FBIOGET_FSCREENINFO,&f),"source stride");
        if(v.bits_per_pixel!=32) { fprintf(stderr,"source must be 32bpp\n"); return 1; }
        uint8_t *src=mmap(NULL,f.smem_len,PROT_READ,MAP_SHARED,source,0);
        if(src==MAP_FAILED) {perror("map source"); return 1;}
        struct ion_alloc a[2]={{.len=1280*720*4,.mask=1},{.len=1280*720*4,.mask=1}};
        uint32_t *pixels[2];
        for(int i=0;i<2;i++) {
            checked(ioctl(ion,_IOWR('I',0,struct ion_alloc),&a[i]),"allocate scanout");
            pixels[i]=mmap(NULL,a[i].len,PROT_READ|PROT_WRITE,MAP_SHARED,a[i].fd,0);
            if(pixels[i]==MAP_FAILED) {perror("map scanout"); return 1;}
            memset(pixels[i],0,a[i].len);
        }
        printf("mirroring %ux%u, stride %u, RGB offsets %u/%u/%u\n",v.xres,v.yres,f.line_length,v.red.offset,v.green.offset,v.blue.offset); fflush(stdout);
        unsigned frame=0;
        while(!stop) {
            checked(ioctl(source,FBIOGET_VSCREENINFO,&v),"source offset");
            if(v.xres==0 || v.yres==0 || (uint64_t)(v.yoffset+v.yres)*f.line_length>f.smem_len) break;
            unsigned h=720,w=(uint64_t)v.xres*h/v.yres;
            if(w>1280) {w=1280;h=(uint64_t)v.yres*w/v.xres;}
            unsigned left=(1280-w)/2,top=(720-h)/2,index=frame++%2;
            for(unsigned y=0;y<h;y++) {
                uint32_t *row=(uint32_t *)(src+(v.yoffset+(uint64_t)y*v.yres/h)*f.line_length);
                for(unsigned x=0;x<w;x++) {
                    uint32_t p=row[v.xoffset+(uint64_t)x*v.xres/w];
                    /* Preserve the panel's ABGR memory and use its same
                     * vendor RGBA_8888 format (the enum names are not DRM). */
                    pixels[index][(top+y)*1280+left+x]=p|0xff000000;
                }
            }
            struct decon_win_config_data c={.retire_fence=-1,.fd_odma=-1,.fps=60};
            struct decon_win_config *b=&c.config[0];
            b->state=DECON_WIN_STATE_BUFFER; b->fd_idma[0]=a[index].fd;
            b->fd_idma[1]=b->fd_idma[2]=b->fd_hdr=b->acq_fence=-1;
            b->channel=2; b->format=2; b->plane_alpha=255;
            b->src=b->dst=(struct decon_frame){.w=1280,.h=720,.f_w=1280,.f_h=720};
            checked(ioctl(fd,WIN_CONFIG,&c),"mirror frame");
            if(c.retire_fence>=0) {struct pollfd p={.fd=c.retire_fence,.events=POLLIN}; poll(&p,1,1000);close(c.retire_fence);}
            if(b->rel_fence>=0 && b->rel_fence!=c.retire_fence) close(b->rel_fence);
            if(frame==1) {puts("first mirror frame submitted");fflush(stdout);}
            usleep(66667);
        }
        close(fd);
        return 0;
    }
    struct decon_win_config_data cfg={0};
    cfg.retire_fence=-1; cfg.fd_odma=-1; cfg.fps=60;
    struct decon_win_config *w=&cfg.config[0];
    w->state=DECON_WIN_STATE_COLOR; w->color=0x00ff00;
    w->dst=(struct decon_frame){.w=1280,.h=720,.f_w=1280,.f_h=720};
    w->plane_alpha=255;
    checked(ioctl(fd,WIN_CONFIG,&cfg),"green window");
    printf("green frame submitted fence=%d\n",cfg.retire_fence); fflush(stdout);
    if(cfg.retire_fence>=0) close(cfg.retire_fence);
    for(int i=0;i<300 && !stop;i++) sleep(1);
    close(fd);
    return 0;
}
