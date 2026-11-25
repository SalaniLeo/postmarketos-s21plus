/* SPDX-License-Identifier: GPL-2.0-only */
/* GPU-only linear DMA-BUF copy into privately owned display buffers. */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <drm/drm_fourcc.h>

#define SCANOUT_BUFFERS 4
struct gpu_copy {
    EGLDisplay display;
    EGLContext context;
    EGLImageKHR target[SCANOUT_BUFFERS];
    GLuint texture[SCANOUT_BUFFERS], framebuffer[SCANOUT_BUFFERS], program;
    unsigned width,height;
    uint64_t diagnostic_start;
    PFNEGLCREATEIMAGEKHRPROC create_image;
    PFNEGLDESTROYIMAGEKHRPROC destroy_image;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_texture;
};
struct gpu_source {EGLImageKHR image;GLuint texture;int fd,stride;uint64_t offset;bool shm;};
static void gpu_failure(const char *s){fprintf(stderr,"GPU copy: %s (EGL 0x%x, GL 0x%x)\n",s,eglGetError(),glGetError());exit(1);}
static GLuint gpu_shader(GLenum type,const char *source){
    GLuint shader=glCreateShader(type);glShaderSource(shader,1,&source,NULL);glCompileShader(shader);
    GLint ok=0;glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(!ok){char log[1024];glGetShaderInfoLog(shader,sizeof(log),NULL,log);fprintf(stderr,"%s\n",log);gpu_failure("shader compile");}
    return shader;
}
static EGLImageKHR gpu_image(struct gpu_copy *g,int fd,int stride,uint64_t offset,uint32_t format){
    if(offset>INT32_MAX)gpu_failure("DMA-BUF offset too large");
    EGLint attrs[]={EGL_WIDTH,g->width,EGL_HEIGHT,g->height,EGL_LINUX_DRM_FOURCC_EXT,(EGLint)format,
        EGL_DMA_BUF_PLANE0_FD_EXT,fd,EGL_DMA_BUF_PLANE0_OFFSET_EXT,(EGLint)offset,
        EGL_DMA_BUF_PLANE0_PITCH_EXT,stride,EGL_NONE};
    EGLImageKHR image=g->create_image(g->display,EGL_NO_CONTEXT,EGL_LINUX_DMA_BUF_EXT,NULL,attrs);
    if(image==EGL_NO_IMAGE_KHR)gpu_failure("DMA-BUF EGL import");
    return image;
}
static void gpu_texture(struct gpu_copy *g,GLuint *texture,EGLImageKHR image){
    glGenTextures(1,texture);glBindTexture(GL_TEXTURE_2D,*texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    g->image_texture(GL_TEXTURE_2D,image);
}
static void gpu_pixel_test(struct gpu_copy *g){
    /* A native-width one-pixel checkerboard catches mediump coordinate
     * rounding that makes small text appear uneven on this display. */
    unsigned char *source=malloc(g->width*4),*result=malloc(g->width*4);
    if(!source||!result)gpu_failure("pixel test allocation");
    for(unsigned x=0;x<g->width;x++){source[x*4]=source[x*4+1]=source[x*4+2]=(x&1)?255:0;source[x*4+3]=255;}
    GLuint texture;glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,g->width,1,0,GL_RGBA,GL_UNSIGNED_BYTE,source);
    glBindFramebuffer(GL_FRAMEBUFFER,g->framebuffer[0]);
    glUniform1i(glGetUniformLocation(g->program,"swizzle"),0);glUniform1f(glGetUniformLocation(g->program,"diagnostic"),-1);
    const GLfloat vertices[]={-1,-1,1,-1,-1,1,1,1};
    glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,vertices);glEnableVertexAttribArray(0);glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    glReadPixels(0,0,g->width,1,GL_RGBA,GL_UNSIGNED_BYTE,result);
    if(glGetError()!=GL_NO_ERROR||memcmp(source,result,g->width*4))gpu_failure("native-width pixel precision regression");
    fprintf(stderr,"GPU native-width pixel test PASS (%u one-pixel columns)\n",g->width);
    glDeleteTextures(1,&texture);free(source);free(result);
}
static void gpu_init(struct gpu_copy *g,unsigned width,unsigned height,int fd[SCANOUT_BUFFERS]){
    memset(g,0,sizeof(*g));g->width=width;g->height=height;
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform=(void *)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if(!platform)gpu_failure("surfaceless display API unavailable");
    g->display=platform(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,NULL);
    if(g->display==EGL_NO_DISPLAY||!eglInitialize(g->display,NULL,NULL))gpu_failure("initialize EGL");
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint attrs[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    EGLConfig config;EGLint count=0;
    if(!eglChooseConfig(g->display,attrs,&config,1,&count)||!count)gpu_failure("choose EGL config");
    EGLint context_attrs[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};
    g->context=eglCreateContext(g->display,config,EGL_NO_CONTEXT,context_attrs);
    if(g->context==EGL_NO_CONTEXT||!eglMakeCurrent(g->display,EGL_NO_SURFACE,EGL_NO_SURFACE,g->context))gpu_failure("create GPU context");
    const char *renderer=(const char *)glGetString(GL_RENDERER);
    fprintf(stderr,"GPU copy renderer=%s\n",renderer?renderer:"UNKNOWN");
    if(!renderer||strstr(renderer,"llvmpipe")||strstr(renderer,"softpipe"))gpu_failure("software renderer refused");
    g->create_image=(void *)eglGetProcAddress("eglCreateImageKHR");
    g->destroy_image=(void *)eglGetProcAddress("eglDestroyImageKHR");
    g->image_texture=(void *)eglGetProcAddress("glEGLImageTargetTexture2DOES");
    if(!g->create_image||!g->destroy_image||!g->image_texture)gpu_failure("EGL image APIs unavailable");
    GLuint vs=gpu_shader(GL_VERTEX_SHADER,"attribute vec2 p;varying vec2 uv;void main(){uv=(p+1.0)*0.5;gl_Position=vec4(p,0.0,1.0);}");
    /* mediump normalized coordinates lose individual pixels at 3440px. */
    GLuint fs=gpu_shader(GL_FRAGMENT_SHADER,"precision highp float;uniform sampler2D image;uniform bool swizzle;uniform float diagnostic;varying vec2 uv;void main(){vec3 c=texture2D(image,uv).rgb;if(swizzle)c=c.bgr;if(diagnostic>=0.0&&uv.y<0.008)c=uv.x<diagnostic?vec3(1.0):vec3(0.0);gl_FragColor=vec4(c,1.0);}");
    g->program=glCreateProgram();glAttachShader(g->program,vs);glAttachShader(g->program,fs);glBindAttribLocation(g->program,0,"p");glLinkProgram(g->program);
    GLint ok=0;glGetProgramiv(g->program,GL_LINK_STATUS,&ok);if(!ok)gpu_failure("link shader");
    glDeleteShader(vs);glDeleteShader(fs);glUseProgram(g->program);glUniform1i(glGetUniformLocation(g->program,"image"),0);
    for(int i=0;i<SCANOUT_BUFFERS;i++){
        g->target[i]=gpu_image(g,fd[i],width*4,0,DRM_FORMAT_ABGR8888);
        gpu_texture(g,&g->texture[i],g->target[i]);
        glGenFramebuffers(1,&g->framebuffer[i]);glBindFramebuffer(GL_FRAMEBUFFER,g->framebuffer[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,g->texture[i],0);
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)gpu_failure("ION GPU render target incomplete");
    }
    glViewport(0,0,width,height);glDisable(GL_BLEND);glDisable(GL_DITHER);
    gpu_pixel_test(g);
}
static void gpu_release_source(struct gpu_copy *g,struct gpu_source *s){
    if(!s)return;
    glDeleteTextures(1,&s->texture);if(!s->shm)g->destroy_image(g->display,s->image);free(s);
}
static void gpu_render(struct gpu_copy *g,struct pw_buffer *buffer,unsigned target){
    struct spa_data *d=&buffer->buffer->datas[0];
    bool shm=d->type==SPA_DATA_MemFd||d->type==SPA_DATA_MemPtr;
    if((!shm&&(d->type!=SPA_DATA_DmaBuf||d->fd<0))||!d->chunk||d->chunk->stride<(int)g->width*4)gpu_failure("invalid source buffer");
    uint64_t offset=(uint64_t)d->mapoffset+d->chunk->offset;
    struct gpu_source *s=buffer->user_data;
    if(s&&(s->fd!=d->fd||s->stride!=d->chunk->stride||s->offset!=offset)){gpu_release_source(g,s);s=NULL;}
    if(!s){
        s=calloc(1,sizeof(*s));if(!s)gpu_failure("source cache allocation");
        s->fd=d->fd;s->stride=d->chunk->stride;s->offset=offset;s->shm=shm;
        if(shm){
            glGenTextures(1,&s->texture);glBindTexture(GL_TEXTURE_2D,s->texture);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,g->width,g->height,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
        }else{
            s->image=gpu_image(g,d->fd,s->stride,s->offset,DRM_FORMAT_XRGB8888);
            gpu_texture(g,&s->texture,s->image);
        }
        buffer->user_data=s;
    }
    glBindFramebuffer(GL_FRAMEBUFFER,g->framebuffer[target]);glBindTexture(GL_TEXTURE_2D,s->texture);
    /* Another EGL context/process has rendered into this image since our
     * last use. Rebind its storage to invalidate cached texture state. */
    if(shm){
        if(!d->data||s->stride!=(int)g->width*4||(uint64_t)d->chunk->offset+(uint64_t)g->height*s->stride>d->maxsize)gpu_failure("unsupported staged frame layout");
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,g->width,g->height,GL_RGBA,GL_UNSIGNED_BYTE,(uint8_t *)d->data+d->chunk->offset);
    }else g->image_texture(GL_TEXTURE_2D,s->image);
    glUniform1i(glGetUniformLocation(g->program,"swizzle"),shm);
    float diagnostic=-1;
    if(getenv("T2S_DP_DIAGNOSTIC")){
        struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);
        uint64_t time=(uint64_t)now.tv_sec*1000000000+now.tv_nsec;
        if(!g->diagnostic_start)g->diagnostic_start=time;
        diagnostic=(float)((time-g->diagnostic_start)%30000000000ULL)/30000000000.0;
    }
    glUniform1f(glGetUniformLocation(g->program,"diagnostic"),diagnostic);
    static const GLfloat vertices[]={-1,-1,1,-1,-1,1,1,1};
    glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,vertices);glEnableVertexAttribArray(0);
    glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    /* Complete all GPU writes before handing this private buffer to DECON. */
    glFinish();
    /* Force the legacy G78 path to make render-target writes externally
     * visible. This reads four bytes, never copies a frame through the CPU. */
    GLubyte visibility[4];glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,visibility);
    if(glGetError()!=GL_NO_ERROR)gpu_failure("GPU copy failed");
}
static void gpu_destroy(struct gpu_copy *g){
    glFinish();glDeleteFramebuffers(SCANOUT_BUFFERS,g->framebuffer);glDeleteTextures(SCANOUT_BUFFERS,g->texture);glDeleteProgram(g->program);
    for(int i=0;i<SCANOUT_BUFFERS;i++)g->destroy_image(g->display,g->target[i]);
    eglMakeCurrent(g->display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroyContext(g->display,g->context);eglTerminate(g->display);
}
