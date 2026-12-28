/* R36S Select + X changes the cap. Select + Y shows the presentation rate.
 * Only the game thread reads input, writes the choice or sleeps. */
#define _GNU_SOURCE
#include "fps.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/joystick.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef struct { int select,x,y,start; } Chord;
enum { NO_ACTION, CHANGE_CAP, TOGGLE_COUNTER };
typedef struct {
    int ready,root,pad,mode;
    Chord chord;
    int64_t deadline;
    unsigned fraction;
} Limiter;
static Limiter limit={.root=-1,.pad=-1};
static _Atomic uint64_t notice;
/* Even generations are disabled. A quick off/on cannot reuse a stale sample. */
static _Atomic unsigned generation;
static _Atomic uint64_t reading;
#define SECOND_NS INT64_C(1000000000)

static int64_t mono(void){
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t))return 0;
    return t.tv_sec*SECOND_NS+t.tv_nsec;
}
static int next_mode(int mode){return mode==60?0:mode==0?30:60;}
static int pressed(Chord *p,const struct js_event *e){
    if((e->type&~JS_EVENT_INIT)!=JS_EVENT_BUTTON)return 0;
    int init=e->type&JS_EVENT_INIT;
    if(e->number==12)p->select=e->value==1&&!init;
    if(e->number==13)p->start=e->value!=0;
    if(e->number!=2&&e->number!=3)return NO_ACTION;
    int *key=e->number==2?&p->x:&p->y;
    int edge=!p->x&&!p->y&&e->value==1&&!init;
    *key=e->value!=0;
    if(!edge||!p->select||p->start)return NO_ACTION;
    return e->number==2?CHANGE_CAP:TOGGLE_COUNTER;
}
static int load_mode(int dir,int *writable){
    *writable=0;
    if(dir<0)return 60;
    int fd=openat(dir,"fps.mode",O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0){*writable=errno==ENOENT;return 60;}
    struct stat st;
    char text[8]={0};ssize_t n=-1;
    if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&st.st_nlink==1&&st.st_size<=3)
        n=read(fd,text,sizeof(text));
    close(fd);
    if(n<=0||n>3||memchr(text,0,(size_t)n))return 60;
    if(text[n-1]=='\n')text[--n]=0;
    if(strcmp(text,"0")&&strcmp(text,"30")&&strcmp(text,"60"))return 60;
    *writable=1;
    return atoi(text);
}
static int save_mode(int dir,int mode){
    int ok;
    load_mode(dir,&ok);
    if(!ok)return 0;
    char name[64];
    snprintf(name,sizeof(name),".fps.mode-%ld",(long)getpid());
    int fd=openat(dir,name,O_WRONLY|O_CLOEXEC|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
    if(fd<0)return 0;
    const char *s=mode==60?"60\n":mode==30?"30\n":"0\n";
    ok=write(fd,s,strlen(s))==(ssize_t)strlen(s)&&!fsync(fd);
    if(close(fd))ok=0;
    if(ok&&!renameat(dir,name,dir,"fps.mode")){
        (void)fsync(dir);
        return 1;
    }
    unlinkat(dir,name,0);
    return 0;
}
static void announce(int saved){
    /* A single atomic snapshot avoids racing a mode switch on the render thread. */
    uint64_t end=(uint64_t)(mono()/1000+2000000);
    atomic_store_explicit(&notice,(end<<8)|(unsigned)limit.mode,memory_order_release);
    fprintf(stderr,"R36S FPS %s%s\n",limit.mode==60?"60":limit.mode==30?"30":"UNLIM",
            saved?"":" (session only)");
}
static void setup_limit(void){
    const char *root=getenv("GTA_R36S_GAME_ROOT");
    if(root&&*root=='/')limit.root=open(root,O_RDONLY|O_CLOEXEC|O_DIRECTORY|O_NOFOLLOW);
    int valid;
    limit.mode=load_mode(limit.root,&valid);
    char pad[40]={0};
    int name=open("/sys/class/input/js0/device/name",O_RDONLY|O_CLOEXEC);
    if(name>=0){
        ssize_t n=read(name,pad,sizeof(pad)-1);
        close(name);
        if(n>0&&!strcmp(pad,"GO-Super Gamepad\n"))
            limit.pad=open("/dev/input/js0",O_RDONLY|O_CLOEXEC|O_NONBLOCK);
    }
    limit.ready=1;
    announce(valid);
}
static void input(void){
    struct js_event events[32];
    /* Read only our own joystick descriptor. Never grab or inject input. */
    for(int block=0;block<4 && limit.pad>=0;block++){
        ssize_t n=read(limit.pad,events,sizeof(events));
        if(n<0&&(errno==EAGAIN||errno==EINTR))break;
        if(n<=0||n%(ssize_t)sizeof(*events)){
            close(limit.pad);limit.pad=-1;break;
        }
        for(size_t i=0;i<(size_t)n/sizeof(*events);i++){
            int action=pressed(&limit.chord,&events[i]);
            if(action==TOGGLE_COUNTER){
                atomic_fetch_add_explicit(&generation,1,memory_order_relaxed);
                continue;
            }
            if(action!=CHANGE_CAP)continue;
            limit.mode=next_mode(limit.mode);
            limit.deadline=0;limit.fraction=0;
            announce(save_mode(limit.root,limit.mode));
        }
        if((size_t)n<sizeof(events))break;
    }
}
/* Carry the fractional nanoseconds between deadlines. A slow frame can
 * consume the entire budget. Never pay for it with a burst of fast frames. */
static int64_t plan(Limiter *p,int64_t now){
    if(!p->mode||!now){p->deadline=0;p->fraction=0;return 0;}
    int64_t target=p->deadline;
    if(!target||now>target+250000||target-now>SECOND_NS/p->mode+1000000){
        target=now;
        p->fraction=0;
    }
    int64_t work=SECOND_NS+p->fraction;
    p->deadline=target+work/p->mode;
    p->fraction=(unsigned)(work%p->mode);
    return target>now?target:0;
}
void fps_after_frame(void){
    int save=errno;
    if(!limit.ready)setup_limit();
    input();
    int64_t due=plan(&limit,mono());
    if(due){
        struct timespec abs_time={.tv_sec=due/SECOND_NS,.tv_nsec=due%SECOND_NS};
        while(clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&abs_time,NULL)==EINTR){}
    }
    errno=save;
}
__attribute__((destructor)) static void fps_close(void){
    if(limit.pad>=0)close(limit.pad);
    if(limit.root>=0)close(limit.root);
}

/* Reuse the previous half-second as well. The first reading takes half a
 * second, subsequent readings cover approximately one second. No polling,
 * file access, allocation or timers on the disabled path. */
typedef struct {
    uint64_t last,begin,previous_ns;
    unsigned epoch,count,previous_count;
} FpsWindow;
static FpsWindow window; /* Only the presentation thread writes this. */
void fps_presented(uint64_t timestamp_ns){
    unsigned g=atomic_load_explicit(&generation,memory_order_relaxed);
    if(!(g&1))return;
    uint64_t t=timestamp_ns?timestamp_ns:(uint64_t)mono();
    if(!t)return;
    if(window.epoch!=g||t<window.last){
        window=(FpsWindow){.last=t,.begin=t,.epoch=g};
        atomic_store_explicit(&reading,(uint64_t)g<<32,memory_order_relaxed);
        return;
    }
    if(t==window.last)return;
    window.last=t;
    window.count++;
    uint64_t elapsed=t-window.begin;
    if(elapsed<SECOND_NS/2)return;
    uint64_t duration=elapsed+window.previous_ns;
    uint64_t frames=(uint64_t)window.count+window.previous_count;
    uint64_t rate=(frames*SECOND_NS+duration/2)/duration;
    if(rate>999)rate=999;
    atomic_store_explicit(&reading,((uint64_t)g<<32)|(rate+1),memory_order_relaxed);
    window.begin=t;
    window.previous_count=window.count;
    window.previous_ns=elapsed;
    window.count=0;
}

static void label(FpsBadge *out,FpsSpan box,int scale,const char *word){
    static const char letters[]="0123456789FPSUNLIM -";
    static const unsigned char font[][7]={
        {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
        {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
        {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
        {14,17,17,15,1,1,14},
        {31,16,16,30,16,16,16},{30,17,17,30,16,16,16},{15,16,16,14,1,1,30},
        {17,17,17,17,17,17,14},{17,25,25,21,19,19,17},{16,16,16,16,16,16,31},
        {14,4,4,4,4,4,14},{17,27,21,21,17,17,17},{0},{0,0,0,14,0,0,0}
    };
    _Static_assert(sizeof(letters)-1==sizeof(font)/sizeof(*font),"font");
    int left=box.x+(box.w-((int)strlen(word)*6-1)*scale)/2;
    int top=box.y+(box.h-7*scale)/2;
    out->box=box;
    out->n=0;
    for(int i=0;i<7&&word[i];i++){
        const unsigned char *glyph=font[strchr(letters,word[i])-letters];
        for(int y=0;y<7;y++){
            for(int x=0;x<5;){
                if(!(glyph[y]&(16>>x))){x++;continue;}
                int start=x++;
                while(x<5&&(glyph[y]&(16>>x)))x++;
                out->pixels[out->n++]=(FpsSpan){left+(i*6+start)*scale,top+y*scale,(x-start)*scale,scale};
            }
        }
    }
}
static void make_badge(FpsBadge *out,unsigned mode){
    label(out,(FpsSpan){FPS_X,FPS_Y,FPS_W,FPS_H},3,mode==60?"60 FPS":mode==30?"30 FPS":"UNLIM");
}
const FpsBadge *fps_counter(void){
    unsigned g=atomic_load_explicit(&generation,memory_order_relaxed);
    if(!(g&1))return NULL;
    uint64_t n=atomic_load_explicit(&reading,memory_order_relaxed);
    unsigned v=(n>>32)==g?(unsigned)n:0;
    /* Build geometry only when the displayed integer changes. */
    static _Thread_local FpsBadge live;
    if(!live.n||live.value!=v){
        char text[12]="FPS --";
        if(v)snprintf(text,sizeof(text),"FPS %u",(v-1)%1000);
        label(&live,(FpsSpan){LIVE_X,LIVE_Y,v>100?LIVE_W:80,LIVE_H},2,text);
        live.value=v;
    }
    return &live;
}
int fps_badge(FpsBadge *out){
    uint64_t n=atomic_load_explicit(&notice,memory_order_acquire);
    if(!n)return 0;
    if((uint64_t)(mono()/1000)>=(n>>8)){
        atomic_compare_exchange_strong(&notice,&n,0);
        return 0;
    }
    make_badge(out,(unsigned)(n&255));
    return 1;
}
