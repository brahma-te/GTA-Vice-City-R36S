/* Double-buffered GLES presentation for the two local SDL2 ports. */
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <GLES3/gl32.h>
#include <EGL/egl.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include "fps.h"
#include "thermal.h"
#include "thermal_input.h"
#include "gl_prepare.h"
#include "vulkan/blocks.h"
#ifdef ENABLE_CLIP
extern void *clip_proc(const char *,void *);
extern void clip_start(void),clip_stop(void),clip_frame(void);
#endif

typedef struct {
    GLuint output, depth, game_fb;
    GLsync ready, consumed;
} Frame;
static Frame slots[2];
static unsigned sent, shown;
static SDL_Window *win;
static SDL_GLContext producer, consumer;
static pthread_t thread;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t updated=PTHREAD_COND_INITIALIZER;
static int active, stopping, initialized, state, width, height;
static void (*swap)(SDL_Window *);
static void (*drop)(SDL_GLContext);
static EGLDisplay display;
static EGLSurface surface;
static EGLContext original;
static int samples;
#ifdef TRANSFER
#include "copy2d.h"
#endif
/* These SDL ports pass 1 for "off". On this Mali driver that still selects 4x. */
int SDL_GL_SetAttribute(SDL_GLattr key,int value) {
    static int (*next)(SDL_GLattr,int);
    if (!next) next=dlsym(RTLD_NEXT,"SDL_GL_SetAttribute");
    if (key==SDL_GL_MULTISAMPLESAMPLES && value==1) value=0;
    return next(key,value);
}
extern void glFramebufferTexture2DMultisampleEXT(GLenum,GLenum,GLenum,GLuint,GLint,GLsizei);
extern void glRenderbufferStorageMultisampleEXT(GLenum,GLsizei,GLenum,GLsizei,GLsizei);
#ifdef ENABLE_QUEUE
#include "submit.h"
static int queue_requested(void) {
#ifdef DEFAULT_QUEUE
    return 1;
#else
    return getenv("GTA_QUEUE")!=NULL;
#endif
}
#else
static void finish_frame(void);
#endif
static void (*bind_framebuffer)(GLenum,GLuint);
static void game_bind(GLenum target,GLuint id) {
    if (active && !id) id=slots[sent%2].game_fb;
    bind_framebuffer(target,id);
}
void *SDL_GL_GetProcAddress(const char *name) {
    static void *(*next)(const char *);
    if (!next) next=dlsym(RTLD_NEXT,"SDL_GL_GetProcAddress");
    void *p=next(name);
    if (p && !strcmp(name,"glBindFramebuffer")) {
        bind_framebuffer=p;
        p=game_bind;
    }
#ifdef ENABLE_CLIP
    p=clip_proc(name,p);
#endif
#ifdef ENABLE_QUEUE
    if (p && queue_requested()) return intercept(name,p);
#endif
    return p;
}
static long now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1000000L+t.tv_nsec/1000;
}
/* Let the normal system governors work. Back off if sustained rendering gets hot. */
#ifdef QUEUE_CREDIT
static FILE *throttle_log;
static unsigned throttle_index;
static long current_thread(void) {
    struct timespec t;
    if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t))return -1;
    return t.tv_sec*1000000L+t.tv_nsec/1000;
}
#endif
static void cool_if_needed(void) {
    static long next_read, idle_us;
    static Thermal control;
    long t=now();
    if (t>=next_read) {
        next_read=t+100000;
        int fd=open("/sys/class/thermal/thermal_zone0/temp",O_RDONLY|O_CLOEXEC);
        char buf[24]={0};
        int temp=0;
        if (fd>=0) {
            if (read(fd,buf,sizeof(buf)-1)>0) temp=read_millidegrees(buf);
            close(fd);
        }
        idle_us=thermal_step(&control,temp);
    }
    long pause=idle_us;
#ifdef QUEUE_THERMAL
    static long previous;
#ifdef QUEUE_CREDIT
    static long prev_cpu;
    long cpu=current_thread();
    long elapsed=previous?t-previous:0;
    long busy=prev_cpu>0 && cpu>=prev_cpu?cpu-prev_cpu:-1;
#ifdef SERVICE_IDLE
    if(queue_on && previous)pause=service_idle(&control,idle_us,elapsed,busy);
#else
    if(queue_on && previous)pause=queued_idle(&control,idle_us,elapsed,busy);
#endif
    if(throttle_log)fprintf(throttle_log,"%u,%ld,%d,%d,%d,%ld,%ld\n",++throttle_index,elapsed,
              control.average,control.sustained_us,control.transient_us,pause,busy);
#else
    if(queue_on && previous)pause=queue_pause(&control,idle_us,t-previous);
#endif
#endif
    if (pause) {
        struct timespec wait={0,pause*1000};
        nanosleep(&wait,NULL);
    }
#ifdef QUEUE_THERMAL
    previous=now();
#ifdef QUEUE_CREDIT
    prev_cpu=current_thread();
#endif
#endif
}
static GLuint make_program(void) {
    const char *vs="#version 300 es\nvoid main(){"
        "vec2 pos=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
        "gl_Position=vec4(pos*2.-1.,0.,1.);}";
    const char *fs="#version 300 es\nprecision highp float;"
        "uniform highp sampler2D tex; out vec4 color;"
        "void main(){color=texelFetch(tex,ivec2(gl_FragCoord.xy),0);}";
    GLuint program=glCreateProgram();
    for (int i=0;i<2;i++) {
        GLuint shader=glCreateShader(i?GL_FRAGMENT_SHADER:GL_VERTEX_SHADER);
        glShaderSource(shader,1,i?&fs:&vs,NULL);
        glCompileShader(shader);
        glAttachShader(program,shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    GLint status=0;
    glGetProgramiv(program,GL_LINK_STATUS,&status);
    if (!status) { glDeleteProgram(program); return 0; }
    return program;
}
/* Diagnostic only. Compare RGB bytes before swap with the exact source texture.
 * Keep the images in memory and record just the difference count. */
static void verify_rgb(FILE *f,GLuint texture,unsigned frame) {
    size_t pixels=(size_t)width*height;
    GLubyte *rgb=malloc(8*pixels);
    if(!rgb) { fprintf(f,"%u,0,-1,0\n",frame);return; }
    GLubyte *source=rgb+4*pixels;
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,rgb);
    GLuint fb=0;
    glGenFramebuffers(1,&fb);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,fb);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
    int different=-1;
    if(glCheckFramebufferStatus(GL_READ_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE) {
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,source);
        different=0;
        for(size_t i=0;i<4*pixels;i+=4)
            different+=rgb[i]!=source[i] || rgb[i+1]!=source[i+1] || rgb[i+2]!=source[i+2];
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
    glDeleteFramebuffers(1,&fb);
    fprintf(f,"%u,%zu,%d,%u\n",frame,pixels,different,glGetError());
    free(rgb);
}
/* Reuse the existing screen shader and scissor a second triangle down to
 * the counter. Its texelFetch takes absolute window coordinates. The texture
 * is narrow, allocated on first use and updated only for a new reading. */
static void draw_counter(GLuint *texture,unsigned *last){
    const FpsBadge *b=fps_counter();
    if(!b)return;
    FpsSpan box=b->box;
    int bottom=height-box.y-box.h;
    if(bottom<0||width<box.x+box.w)return;
    if(!*texture){
        glGenTextures(1,texture);
        glBindTexture(GL_TEXTURE_2D,*texture);
        glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA8,LIVE_X+LIVE_W,height);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        *last=~0u;
    }else glBindTexture(GL_TEXTURE_2D,*texture);
    if(*last!=b->value){
        uint32_t rgba[LIVE_H][LIVE_W];
        for(int y=0;y<LIVE_H;y++)for(int x=0;x<LIVE_W;x++)rgba[y][x]=0xff291f0a;
        for(unsigned i=0;i<b->n;i++){
            FpsSpan r=b->pixels[i];
            for(int y=0;y<r.h;y++)for(int x=0;x<r.w;x++)
                rgba[box.h-1-(r.y-box.y+y)][r.x-box.x+x]=0xffd6ff73;
        }
        glTexSubImage2D(GL_TEXTURE_2D,0,box.x,bottom,LIVE_W,LIVE_H,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
        *last=b->value;
    }
    glEnable(GL_SCISSOR_TEST);
    glScissor(box.x,bottom,box.w,box.h);
    glDrawArrays(GL_TRIANGLES,0,3);
    glDisable(GL_SCISSOR_TEST);
}
/* Only the final surface receives the cap notification and live meter. */
static void draw_fps(void){
    FpsBadge b;
    if(!fps_badge(&b))return;
    const GLfloat bg[4]={0.04f,0.12f,0.16f,1.0f}, ink[4]={0.45f,1.0f,0.84f,1.0f};
    glEnable(GL_SCISSOR_TEST);
    glScissor(FPS_X,height-FPS_Y-FPS_H,FPS_W,FPS_H);
    glClearBufferfv(GL_COLOR,0,bg);
    for(unsigned i=0;i<b.n;i++){
        FpsSpan r=b.pixels[i];
        glScissor(r.x,height-r.y-r.h,r.w,r.h);
        glClearBufferfv(GL_COLOR,0,ink);
    }
    glDisable(GL_SCISSOR_TEST);
}
static void *present(void *unused) {
    (void)unused;
    int ok=SDL_GL_MakeCurrent(win,consumer)==0;
    if (!ok) fprintf(stderr,"GTA presenter: make current failed: %s\n",SDL_GetError());
    int attached=ok;
    GLuint program=ok?make_program():0,counter=0;
    unsigned last_reading=0;
    ok=ok && program && glIsTexture(slots[0].output) && glIsTexture(slots[1].output);
    if (ok) {
        glUseProgram(program);
        glViewport(0,0,width,height);
        glDisable(GL_DITHER);
        glUniform1i(glGetUniformLocation(program,"tex"),0);
    }
    FILE *log=getenv("GTA_MEASURE") ? fopen("display.csv","wx"):NULL;
    FILE *audit=log&&getenv("GTA_RGB_TEST") ? fopen("pixels.csv","wx"):NULL;
    if (log) fprintf(log,"frame,begin_us,end_us,error\n");
    if (audit) fprintf(audit,"frame,pixels,changed,error\n");
    pthread_mutex_lock(&lock);
    state=ok ? 1:-1;
    pthread_cond_broadcast(&updated);
    while (ok) {
        while (!stopping && sent==shown) pthread_cond_wait(&updated,&lock);
        if (stopping && sent==shown) break;
        Frame *s=&slots[shown%2];
        pthread_mutex_unlock(&lock);
        long start=now();
        if(s->ready) {
            glWaitSync(s->ready,0,GL_TIMEOUT_IGNORED);
            glDeleteSync(s->ready);
            s->ready=NULL;
        }
        glBindTexture(GL_TEXTURE_2D,s->output);
        glDrawArrays(GL_TRIANGLES,0,3);
        draw_counter(&counter,&last_reading);
        draw_fps();
        if(audit && shown%149==94) verify_rgb(audit,s->output,shown);
        /* The CPU returning from swap alone need not guarantee that the GPU
         * finished sampling this texture. Publish a fence in both directions. */
        s->consumed=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        if(!s->consumed)glFinish();
        swap(win);
        fps_presented(0);
        if (log) fprintf(log,"%u,%ld,%ld,%u\n",shown,start,now(),glGetError());
        pthread_mutex_lock(&lock);
        ++shown;
        pthread_cond_broadcast(&updated);
    }
    pthread_mutex_unlock(&lock);
    if (log) fclose(log);
    if (audit) fclose(audit);
    if(counter)glDeleteTextures(1,&counter);
    if (attached) SDL_GL_MakeCurrent(win,NULL);
    return NULL;
}
static void reset(void) {
#ifdef QUEUE_CREDIT
    if(throttle_log)fclose(throttle_log);
    throttle_log=NULL;
#endif
#ifdef ENABLE_QUEUE
    stop_queue();
    gl_finish_data();
#endif
#ifdef TRANSFER
    transfer_finish();
#endif
#ifdef ENABLE_CLIP
    clip_stop();
#endif
    if (active) {
        pthread_mutex_lock(&lock);
        stopping=1;
        pthread_cond_broadcast(&updated);
        pthread_mutex_unlock(&lock);
        pthread_join(thread,NULL);
        active=0;
    }
    if (original) {
        eglMakeCurrent(display,surface,surface,original);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        for (int i=0;i<2;i++) {
            Frame *s=&slots[i];
            if(s->consumed)glDeleteSync(s->consumed);
            if(s->ready)glDeleteSync(s->ready);
            glDeleteTextures(1,&s->output);
            glDeleteRenderbuffers(1,&s->depth);
            glDeleteFramebuffers(1,&s->game_fb);
        }
    }
    if (consumer) drop(consumer);
    consumer=NULL;
    original=EGL_NO_CONTEXT;
    if (producer) SDL_GL_MakeCurrent(win,producer);
    producer=NULL;
    memset(slots,0,sizeof(slots));
}
static int init(SDL_Window *w) {
    win=w;
    producer=SDL_GL_GetCurrentContext();
    display=eglGetCurrentDisplay();
    surface=eglGetCurrentSurface(EGL_DRAW);
    original=eglGetCurrentContext();
    if (!producer || !display || !surface || !original) return 0;
    SDL_GL_GetDrawableSize(w,&width,&height);
    if (width!=640 || height!=480) return 0;
    GLint max_samples=0;
    glGetIntegerv(GL_SAMPLES,&samples);
    glGetIntegerv(GL_MAX_SAMPLES,&max_samples);
    fprintf(stderr,"GTA presenter: display %d, max %d samples\n",samples,max_samples);
    const char *extensions=(const char*)glGetString(GL_EXTENSIONS);
    if (!extensions || !strstr(extensions,"GL_EXT_multisampled_render_to_texture")) return 0;
    int share=0;
    SDL_ClearError();
    SDL_GL_GetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT,&share);
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT,1);
    consumer=SDL_GL_CreateContext(w);
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT,share);
    if (!consumer || SDL_GL_MakeCurrent(w,producer)!=0) {
        fprintf(stderr,"GTA presenter: create/switch: %s\n",SDL_GetError()); return 0;
    }
    if (!eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,original)) {
        fprintf(stderr,"GTA presenter: no surfaceless EGL\n"); return 0;
    }
    GLint rb=0,tex=0;
    glGetIntegerv(GL_RENDERBUFFER_BINDING,&rb);
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&tex);
    int complete=1;
    for (int i=0;i<2;i++) {
        Frame *s=&slots[i];
        glGenFramebuffers(1,&s->game_fb);
        glBindFramebuffer(GL_FRAMEBUFFER,s->game_fb);
        glGenTextures(1,&s->output);
        glBindTexture(GL_TEXTURE_2D,s->output);
        glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA8,width,height);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glFramebufferTexture2DMultisampleEXT(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,s->output,0,samples);
        glGenRenderbuffers(1,&s->depth);
        glBindRenderbuffer(GL_RENDERBUFFER,s->depth);
        glRenderbufferStorageMultisampleEXT(GL_RENDERBUFFER,samples,GL_DEPTH24_STENCIL8,width,height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_STENCIL_ATTACHMENT,GL_RENDERBUFFER,s->depth);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) {
            fprintf(stderr,"GTA presenter: render framebuffer %x, error %x, %s\n",
                    glCheckFramebufferStatus(GL_FRAMEBUFFER),glGetError(),glGetString(GL_VERSION));
            complete=0;
            break;
        }
        GLint n=-1;
        glGetIntegerv(GL_SAMPLES,&n);
        fprintf(stderr,"GTA presenter: buffer %d actual %d samples\n",i,n);
        if (n!=samples) { complete=0; break; }
    }
    glBindTexture(GL_TEXTURE_2D,tex);
    glBindRenderbuffer(GL_RENDERBUFFER,rb);
    if (!complete) return 0;
    glBindFramebuffer(GL_FRAMEBUFFER,slots[0].game_fb);
    glFinish();
    sent=shown=stopping=state=0;
    if (pthread_create(&thread,NULL,present,NULL)!=0) return 0;
    active=1;
    pthread_mutex_lock(&lock);
    while (state==0) pthread_cond_wait(&updated,&lock);
    pthread_mutex_unlock(&lock);
    return state>0;
}
static void swap_game(SDL_Window *w) {
    if (!swap) swap=dlsym(RTLD_NEXT,"SDL_GL_SwapWindow");
    if (!drop) drop=dlsym(RTLD_NEXT,"SDL_GL_DeleteContext");
    if (!initialized) {
        initialized=1;
        swap(w);
        if (!init(w)) {
            fprintf(stderr,"GTA presenter disabled EGL %x: %s\n",eglGetError(),SDL_GetError());
            reset();
        } else {
            fprintf(stderr,"GTA presenter ready %dx%d\n",width,height);
#ifdef ENABLE_CLIP
            clip_start();
#endif
#ifdef TRANSFER
            transfer_start();
#endif
#ifdef ENABLE_QUEUE
            if (queue_requested()) start_queue();
            gl_prepare_data();
            if(getenv("GTA_MEASURE"))fprintf(stderr,"GLES compact stride=%u names=%u\n",QUEUE_ALIGN,NAME_BATCH);
#ifdef ENABLE_OPAQUE
            if(!queue_on){
                extern void clip_basic(void);
                clip_basic();
            }
#endif
#ifdef QUEUE_CREDIT
            throttle_index=0;
            if(getenv("GTA_MEASURE"))throttle_log=fopen("thermal.csv","wx");
            if(throttle_log)fprintf(throttle_log,"frame,work_us,average,sustained_us,transient_us,idle_us,busy_us\n");
#ifdef SERVICE_IDLE
            if(throttle_log)fprintf(stderr,"GTA queue pacing: elapsed time\n");
#endif
#endif
#endif
        }
        return;
    }
    if (!active || win!=w) { swap(w); return; }
#ifdef ENABLE_QUEUE
    if (queue_on) { submit_frame(); cool_if_needed(); return; }
#endif
#ifdef ENABLE_CLIP
    clip_frame();
#endif
    finish_frame();
    cool_if_needed();
}
void SDL_GL_SwapWindow(SDL_Window *w){
    swap_game(w);
    fps_after_frame();
}
static void finish_frame(void) {
#ifdef SCENE_REUSE
    scene_forget();
#endif
#ifdef SCENE_TRIAL
    scene_finish_frame(sent);
#endif
    Frame *s=&slots[sent%2];
    if (getenv("GTA_MEASURE")) {
        GLenum e=glGetError();
        if (e) {
            GLint fb=0;
            glGetIntegerv(GL_FRAMEBUFFER_BINDING,&fb);
            fprintf(stderr,"GTA presenter: gameplay error %x frame %u fb %d want %u\n",e,sent,fb,s->game_fb);
        }
    }
    const GLenum unused[]={GL_DEPTH_ATTACHMENT,GL_STENCIL_ATTACHMENT};
    glInvalidateFramebuffer(GL_FRAMEBUFFER,2,unused);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    if (getenv("GTA_MEASURE")) {
        GLenum e=glGetError();
        if (e) fprintf(stderr,"GTA presenter: GL error %x frame %u\n",e,sent);
    }
    s->ready=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
    if(!s->ready)glFinish();
    else glFlush();
    pthread_mutex_lock(&lock);
    ++sent;
    pthread_cond_broadcast(&updated);
    while (sent-shown>=2) pthread_cond_wait(&updated,&lock);
    pthread_mutex_unlock(&lock);
    Frame *next=&slots[sent%2];
    if(next->consumed) {
        glWaitSync(next->consumed,0,GL_TIMEOUT_IGNORED);
        glDeleteSync(next->consumed);
        next->consumed=NULL;
    }
    glBindFramebuffer(GL_FRAMEBUFFER,next->game_fb);
}
void SDL_GL_DeleteContext(SDL_GLContext ctx) {
    if (!drop) drop=dlsym(RTLD_NEXT,"SDL_GL_DeleteContext");
    if (producer && ctx==producer) { reset(); initialized=0; }
    drop(ctx);
}
