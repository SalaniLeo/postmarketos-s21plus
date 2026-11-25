/* SPDX-License-Identifier: GPL-2.0-only */
#include "vendor-uapi.h"
#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/buffers.h>
#include <linux/dma-buf.h>
#include <sys/mman.h>
#include <poll.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include "gpu-copy.h"
#include "frame-valid.h"

struct ion_alloc { uint64_t len; uint32_t mask,flags,fd,unused; };
struct output {
    struct pw_main_loop *loop;
    struct pw_stream *stream;
    int fb,ion,error;
    bool direct;
    bool gpu_copy;
    struct gpu_copy gpu;
    struct pw_buffer *held;
    struct pw_buffer *previous;
    unsigned width,height,index,frames;
    struct spa_fraction rate;
    struct ion_alloc allocation[SCANOUT_BUFFERS];
    uint32_t *pixels[SCANOUT_BUFFERS];
    uint64_t next_present_ns;
    int64_t last_pts;
    unsigned stale_frames;
    unsigned non_image_updates;
};
static void checked(int r,const char *s) {if(r<0){perror(s);exit(1);}}
static void quit(void *p,int sig) {(void)sig;pw_main_loop_quit(((struct output *)p)->loop);}
static void state_changed(void *p,enum pw_stream_state old,enum pw_stream_state state,const char *error) {
    (void)old;
    fprintf(stderr,"stream state=%s error=%s\n",pw_stream_state_as_string(state),error?error:"");
    if(state==PW_STREAM_STATE_ERROR) {((struct output *)p)->error=1;pw_main_loop_quit(((struct output *)p)->loop);}
}
static void format_changed(void *p,uint32_t id,const struct spa_pod *param) {
    struct output *o=p;
    if(id!=SPA_PARAM_Format || !param) return;
    struct spa_video_info_raw info={0};
    checked(spa_format_video_raw_parse(param,&info),"parse video format");
    if(o->direct && (!(info.flags & SPA_VIDEO_FLAG_MODIFIER) || info.modifier!=0)) {
        fprintf(stderr,"Direct scanout requires explicit linear DMA-BUFs\n");o->error=1;pw_main_loop_quit(o->loop);return;
    }
    if(info.size.width!=o->width||info.size.height!=o->height||info.format!=SPA_VIDEO_FORMAT_BGRx){
        fprintf(stderr,"Unexpected negotiated video format\n");o->error=1;pw_main_loop_quit(o->loop);return;
    }
    uint8_t buffer[1024];struct spa_pod_builder b=SPA_POD_BUILDER_INIT(buffer,sizeof(buffer));
    const struct spa_pod *params[]={spa_pod_builder_add_object(&b,SPA_TYPE_OBJECT_ParamBuffers,SPA_PARAM_Buffers,
        SPA_PARAM_BUFFERS_buffers,SPA_POD_CHOICE_RANGE_Int(4,2,8),
        SPA_PARAM_BUFFERS_blocks,SPA_POD_Int(1),
        SPA_PARAM_BUFFERS_size,SPA_POD_Int(o->width*o->height*4),
        SPA_PARAM_BUFFERS_stride,SPA_POD_Int(o->width*4),
        SPA_PARAM_BUFFERS_dataType,SPA_POD_CHOICE_FLAGS_Int(1<<(o->direct?SPA_DATA_DmaBuf:SPA_DATA_MemFd))),
        spa_pod_builder_add_object(&b,SPA_TYPE_OBJECT_ParamMeta,SPA_PARAM_Meta,
            SPA_PARAM_META_type,SPA_POD_Id(SPA_META_Header),SPA_PARAM_META_size,SPA_POD_Int(sizeof(struct spa_meta_header)))};
    checked(pw_stream_update_params(o->stream,params,2),"set buffers");
    fprintf(stderr,"negotiated %ux%u max %u/%u Hz BGRx\n",info.size.width,info.size.height,info.max_framerate.num,info.max_framerate.denom);
    fprintf(stderr,"transfer=%s\n",o->gpu_copy?(o->direct?"GPU DMA-BUF copy to private scanout":"GPU rendering with shared-memory capture staging"):o->direct?"GPU linear DMA-BUF direct scanout":"CPU shared-memory copy");
}
static void removed(void *p,struct pw_buffer *buffer) {
    struct output *o=p;
    if(o->gpu_copy&&buffer->user_data){gpu_release_source(&o->gpu,buffer->user_data);buffer->user_data=NULL;}
    if(o->held==buffer) {
        o->held=NULL;
        if(o->fb>=0){close(o->fb);o->fb=-1;}
        pw_main_loop_quit(o->loop);
    }
    if(o->previous==buffer)o->previous=NULL;
}
static void process(void *p) {
    struct output *o=p;
    struct pw_buffer *pb=NULL;
    /* A slow frame must not build a queue of increasingly stale images. */
    struct pw_buffer *newer;
    while((newer=pw_stream_dequeue_buffer(o->stream))!=NULL){
        if(!frame_has_pixels(newer->buffer)){
            if(++o->non_image_updates<=10 || o->non_image_updates%300==0)
                fprintf(stderr,"skipped non-image/cursor-only update count=%u\n",o->non_image_updates);
            pw_stream_queue_buffer(o->stream,newer);continue;
        }
        if(!pb){pb=newer;continue;}
        struct spa_meta_header *a=spa_buffer_find_meta_data(pb->buffer,SPA_META_Header,sizeof(*a));
        struct spa_meta_header *b=spa_buffer_find_meta_data(newer->buffer,SPA_META_Header,sizeof(*b));
        if(a&&b&&a->pts>0&&b->pts>0&&b->pts<a->pts)pw_stream_queue_buffer(o->stream,newer);
        else{pw_stream_queue_buffer(o->stream,pb);pb=newer;}
    }
    if(!pb)return;
    struct spa_meta_header *header=spa_buffer_find_meta_data(pb->buffer,SPA_META_Header,sizeof(*header));
    if(header&&header->pts>0){
        if(o->last_pts>0&&header->pts<o->last_pts){
            fprintf(stderr,"discard stale source frame seq=%llu pts=%lld previous=%lld count=%u\n",(unsigned long long)header->seq,(long long)header->pts,(long long)o->last_pts,++o->stale_frames);
            pw_stream_queue_buffer(o->stream,pb);return;
        }
        o->last_pts=header->pts;
    }
    struct spa_data *d=&pb->buffer->datas[0];
    if(o->direct&&!o->gpu_copy) {
        if(d->type!=SPA_DATA_DmaBuf || d->fd<0 || !d->chunk || d->chunk->stride<(int)o->width*4 || d->chunk->stride%4) {
            fprintf(stderr,"Invalid direct scanout buffer\n");o->error=1;
            pw_stream_queue_buffer(o->stream,pb);pw_main_loop_quit(o->loop);return;
        }
        struct pollfd ready={.fd=d->fd,.events=POLLIN};
        if(poll(&ready,1,1000)<=0 || (ready.revents&(POLLERR|POLLNVAL))) {
            fprintf(stderr,"GPU producer fence did not complete\n");o->error=1;
            pw_stream_queue_buffer(o->stream,pb);pw_main_loop_quit(o->loop);return;
        }
        unsigned stride=d->chunk->stride;
        uint64_t offset=(uint64_t)d->mapoffset+d->chunk->offset;
        if(offset%4){fprintf(stderr,"Unaligned DMA-BUF offset\n");o->error=1;pw_stream_queue_buffer(o->stream,pb);pw_main_loop_quit(o->loop);return;}
        struct decon_win_config_data c={.retire_fence=-1,.fd_odma=-1,.fps=60};
        struct decon_win_config *w=&c.config[0];
        w->state=DECON_WIN_STATE_BUFFER;w->fd_idma[0]=d->fd;
        w->fd_idma[1]=w->fd_idma[2]=w->fd_hdr=w->acq_fence=-1;
        w->channel=2;w->format=7;w->plane_alpha=255;
        w->src=(struct decon_frame){.x=(offset%stride)/4,.y=offset/stride,.w=o->width,.h=o->height,.f_w=stride/4,.f_h=o->height+offset/stride};
        w->dst=(struct decon_frame){.w=o->width,.h=o->height,.f_w=o->width,.f_h=o->height};
        checked(ioctl(o->fb,WIN_CONFIG,&c),"submit GPU desktop frame");
        int complete=1;
        if(c.retire_fence>=0){struct pollfd f={.fd=c.retire_fence,.events=POLLIN};complete=poll(&f,1,1000);close(c.retire_fence);}
        if(w->rel_fence>=0&&w->rel_fence!=c.retire_fence)close(w->rel_fence);
        /* The display continuously reads its current buffer. Return the
         * previous buffer only after replacement has latched. */
        if(complete<=0) {
            close(o->fb);o->fb=-1;
            pw_stream_queue_buffer(o->stream,pb);o->error=1;pw_main_loop_quit(o->loop);return;
        }
        if(o->previous)pw_stream_queue_buffer(o->stream,o->previous);
        o->previous=o->held;
        o->held=pb;
        if(++o->frames==1||o->frames%300==0)fprintf(stderr,"GPU frames submitted=%u fd=%lld stride=%u\n",o->frames,(long long)d->fd,stride);
        return;
    }
    if(!o->gpu_copy&&(!d->data||!d->chunk||!d->chunk->size)) {pw_stream_queue_buffer(o->stream,pb);return;}
    if(!d->chunk){pw_stream_queue_buffer(o->stream,pb);return;}
    int stride=d->chunk->stride;
    if(!o->gpu_copy&&(stride<(int)o->width*4 || (uint64_t)d->chunk->offset+(uint64_t)(o->height-1)*stride+o->width*4>d->maxsize)){
        fprintf(stderr,"Invalid frame stride/size\n");pw_stream_queue_buffer(o->stream,pb);return;
    }
    if(o->gpu_copy){
        struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);
        uint64_t current=(uint64_t)now.tv_sec*1000000000+now.tv_nsec;
        if(o->next_present_ns>current){
            struct timespec deadline={.tv_sec=o->next_present_ns/1000000000,.tv_nsec=o->next_present_ns%1000000000};
            clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&deadline,NULL);
        }else o->next_present_ns=current;
        o->next_present_ns+=(uint64_t)1000000000*o->rate.denom/o->rate.num;
    }
    unsigned n=o->index++%SCANOUT_BUFFERS;
    if(o->gpu_copy){
      gpu_render(&o->gpu,pb,n);
    }else{
    struct dma_buf_sync sync={.flags=DMA_BUF_SYNC_START|DMA_BUF_SYNC_WRITE};
    checked(ioctl(o->allocation[n].fd,DMA_BUF_IOCTL_SYNC,&sync),"begin scanout write");
    for(unsigned y=0;y<o->height;y++) {
        const uint32_t *src=(const uint32_t *)((uint8_t *)d->data+d->chunk->offset+(size_t)y*stride);
        uint32_t *dst=o->pixels[n]+(size_t)y*o->width;
        for(unsigned x=0;x<o->width;x++){uint32_t q=src[x];dst[x]=0xff000000|((q&255)<<16)|(q&0xff00)|((q>>16)&255);}
    }
    sync.flags=DMA_BUF_SYNC_END|DMA_BUF_SYNC_WRITE;
    checked(ioctl(o->allocation[n].fd,DMA_BUF_IOCTL_SYNC,&sync),"end scanout write");
    }
    pw_stream_queue_buffer(o->stream,pb);
    struct decon_win_config_data c={.retire_fence=-1,.fd_odma=-1,.fps=(o->rate.num+o->rate.denom/2)/o->rate.denom};
    struct decon_win_config *w=&c.config[0];
    w->state=DECON_WIN_STATE_BUFFER;w->fd_idma[0]=o->allocation[n].fd;
    w->fd_idma[1]=w->fd_idma[2]=w->fd_hdr=w->acq_fence=-1;
    w->channel=2;w->format=2;w->plane_alpha=255;
    w->src=w->dst=(struct decon_frame){.w=o->width,.h=o->height,.f_w=o->width,.f_h=o->height};
    checked(ioctl(o->fb,WIN_CONFIG,&c),"submit desktop frame");
    if(c.retire_fence>=0){struct pollfd f={.fd=c.retire_fence,.events=POLLIN};poll(&f,1,1000);close(c.retire_fence);}
    if(w->rel_fence>=0&&w->rel_fence!=c.retire_fence)close(w->rel_fence);
    if(++o->frames==1 || o->frames%300==0)fprintf(stderr,"desktop frames submitted=%u\n",o->frames);
}
static const struct pw_stream_events events={PW_VERSION_STREAM_EVENTS,.state_changed=state_changed,.param_changed=format_changed,.process=process,.remove_buffer=removed};
int main(int argc,char **argv) {
    if(argc!=2){fprintf(stderr,"usage: dp-extended PIPEWIRE_NODE\n");return 1;}
    struct output o={0};
    o.direct=getenv("T2S_DP_DMABUF") && strcmp(getenv("T2S_DP_DMABUF"),"0");
    o.gpu_copy=getenv("T2S_DP_GPU_COPY") && strcmp(getenv("T2S_DP_GPU_COPY"),"0");
    if(o.gpu_copy)o.direct=true;
    if(getenv("T2S_DP_SHM")&&strcmp(getenv("T2S_DP_SHM"),"0"))o.direct=false;
    o.fb=open("/dev/fb3",O_RDWR);checked(o.fb,"open DP");
    struct exynos_displayport_data dp={0};
    struct v4l2_dv_timings chosen={0};
    for(unsigned i=0;i<100;i++){
        memset(&dp,0,sizeof(dp));dp.state=EXYNOS_DISPLAYPORT_STATE_ENUM_PRESET;dp.etimings.index=i;
        if(ioctl(o.fb,DP_GET,&dp)<0){if(errno==EINVAL)continue;break;}
        struct v4l2_bt_timings *t=&dp.etimings.timings.bt;
        if(t->width==3440&&t->height==1440)chosen=dp.etimings.timings;
    }
    if(!chosen.bt.width){fprintf(stderr,"Monitor does not advertise 3440x1440\n");return 1;}
    /* The adapter's base DTD is 30 Hz, below the monitor's 50 Hz minimum.
     * Use the vendor's standard CVT reduced-blanking 60 Hz preset, which
     * fits two HBR2 lanes (319.75 MHz < 360 MHz at RGB 8 bpc). */
    chosen.bt.polarities=V4L2_DV_HSYNC_POS_POL;
    chosen.bt.pixelclock=319750000;
    chosen.bt.hfrontporch=48;chosen.bt.hsync=32;chosen.bt.hbackporch=80;
    chosen.bt.vfrontporch=3;chosen.bt.vsync=10;chosen.bt.vbackporch=28;
    o.width=chosen.bt.width;o.height=chosen.bt.height;
    unsigned ht=o.width+chosen.bt.hfrontporch+chosen.bt.hsync+chosen.bt.hbackporch;
    unsigned vt=o.height+chosen.bt.vfrontporch+chosen.bt.vsync+chosen.bt.vbackporch;
    o.rate=(struct spa_fraction){.num=chosen.bt.pixelclock,.denom=ht*vt};
    fprintf(stderr,"external mode=%ux%u clock=%llu totals=%ux%u refresh=%.6f\n",o.width,o.height,(unsigned long long)chosen.bt.pixelclock,ht,vt,(double)o.rate.num/o.rate.denom);
    memset(&dp,0,sizeof(dp));dp.state=EXYNOS_DISPLAYPORT_STATE_PRESET;dp.timings=chosen;
    checked(ioctl(o.fb,DP_SET,&dp),"set native mode");checked(ioctl(o.fb,0x4611,0),"unblank");
    if(!o.direct||o.gpu_copy){
      o.ion=open("/dev/ion",O_RDWR);checked(o.ion,"open ion");
      for(int i=0;i<SCANOUT_BUFFERS;i++){
        o.allocation[i]=(struct ion_alloc){.len=(uint64_t)o.width*o.height*4,.mask=1,.flags=o.gpu_copy?0:1};
        checked(ioctl(o.ion,_IOWR('I',0,struct ion_alloc),&o.allocation[i]),"allocate scanout");
        if(!o.gpu_copy){
          o.pixels[i]=mmap(NULL,o.allocation[i].len,PROT_READ|PROT_WRITE,MAP_SHARED,o.allocation[i].fd,0);
          if(o.pixels[i]==MAP_FAILED){perror("map scanout");return 1;}
        }
      }
    }
    if(o.gpu_copy){int fd[SCANOUT_BUFFERS];for(int i=0;i<SCANOUT_BUFFERS;i++)fd[i]=o.allocation[i].fd;gpu_init(&o.gpu,o.width,o.height,fd);}
    pw_init(&argc,&argv);o.loop=pw_main_loop_new(NULL);
    pw_loop_add_signal(pw_main_loop_get_loop(o.loop),SIGINT,quit,&o);
    pw_loop_add_signal(pw_main_loop_get_loop(o.loop),SIGTERM,quit,&o);
    o.stream=pw_stream_new_simple(pw_main_loop_get_loop(o.loop),"S21 external desktop",
        pw_properties_new(PW_KEY_MEDIA_TYPE,"Video",PW_KEY_MEDIA_CATEGORY,"Capture",PW_KEY_MEDIA_ROLE,"Screen",NULL),&events,&o);
    uint8_t buffer[1024];struct spa_pod_builder b=SPA_POD_BUILDER_INIT(buffer,sizeof(buffer));
    struct spa_rectangle size={o.width,o.height};
    struct spa_fraction variable={0,1}, capture_rate={60,1};
    struct spa_pod_frame object;
    spa_pod_builder_push_object(&b,&object,SPA_TYPE_OBJECT_Format,SPA_PARAM_EnumFormat);
    spa_pod_builder_add(&b,
        SPA_FORMAT_mediaType,SPA_POD_Id(SPA_MEDIA_TYPE_video),SPA_FORMAT_mediaSubtype,SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
        SPA_FORMAT_VIDEO_format,SPA_POD_Id(SPA_VIDEO_FORMAT_BGRx),SPA_FORMAT_VIDEO_size,SPA_POD_Rectangle(&size),
        SPA_FORMAT_VIDEO_framerate,SPA_POD_Fraction(&variable),
        SPA_FORMAT_VIDEO_maxFramerate,SPA_POD_Fraction(&capture_rate),0);
    if(o.direct){
        spa_pod_builder_prop(&b,SPA_FORMAT_VIDEO_modifier,SPA_POD_PROP_FLAG_MANDATORY);
        spa_pod_builder_long(&b,0);
    }
    const struct spa_pod *params[]={spa_pod_builder_pop(&b,&object)};
    checked(pw_stream_connect(o.stream,PW_DIRECTION_INPUT,strtoul(argv[1],NULL,10),PW_STREAM_FLAG_AUTOCONNECT|PW_STREAM_FLAG_MAP_BUFFERS,params,1),"connect stream");
    pw_main_loop_run(o.loop);
    if(o.fb>=0){close(o.fb);o.fb=-1;}
    if(o.held){pw_stream_queue_buffer(o.stream,o.held);o.held=NULL;}
    if(o.previous){pw_stream_queue_buffer(o.stream,o.previous);o.previous=NULL;}
    pw_stream_destroy(o.stream);pw_main_loop_destroy(o.loop);
    if(o.gpu_copy)gpu_destroy(&o.gpu);
    return o.error;
}
