#pragma once
/* Only advise Linux about clean 4 KiB pages of the current game's
 * model archive. No writes, cache-wide operations, or driver settings.
 * The loader records completed reads. Advice runs off the rendering and
 * loading threads, at most once per page during the process lifetime. */
#include <sys/sysinfo.h>
#include <sys/resource.h>
#include <time.h>

enum { MODEL_PAGE=4096, MODEL_VC=327487488, MODEL_PAGES=MODEL_VC/MODEL_PAGE,
       MODEL_AGE=8, MODEL_BATCH=512, MODEL_GROUPS=32 };
#define MODEL_SENT UINT32_MAX
#include "../startup_io.h"
typedef struct {
    _Atomic uint32_t page[MODEL_PAGES];
    _Atomic unsigned active,reads,again;
    unsigned configured,running;
    struct stat file;
    pthread_t worker;
} ModelHistory;
typedef struct {
    unsigned cursor,low,cycles,triggered,ranges,advised,failures;
} ModelSweep;
static ModelHistory model_history;

static int model_matches(int fd){
    struct stat current;
    return !fstat(fd,&current)&&model_file_equal(&current,&model_history.file);
}
static void model_configure(void){
    const char *enable=getenv("VKT_FILE_BUDGET");
    struct stat f;
    if(!enable||strcmp(enable,"1")||!getenv("VKT_KMS")||sysconf(_SC_PAGESIZE)!=MODEL_PAGE||
       lstat("models/gta3.img",&f)||!S_ISREG(f.st_mode)||!model_version(program_invocation_short_name,f.st_size))return;
    model_history.file=f;
    model_history.configured=1;
}
/* A previously observed page becomes ineligible on a second access.
 * Partial pages at the boundary are protected as well. */
static void model_note(ModelHistory *h,off_t at,size_t bytes,uint32_t now){
    if(!now||now>=MODEL_BUSY||at<0||at>=h->file.st_size||!bytes||
       bytes>(size_t)(h->file.st_size-at)||h->file.st_size>MODEL_VC)return;
    uint32_t begin=(uint32_t)at,end=begin+(uint32_t)bytes;
    unsigned first=begin/MODEL_PAGE,last=(end-1)/MODEL_PAGE;
    atomic_fetch_add_explicit(&h->reads,1,memory_order_relaxed);
    for(unsigned p=first;p<=last;p++){
        int full=begin<=p*MODEL_PAGE&&(p+1)*MODEL_PAGE<=end;
        uint32_t expected=0;
        if(full&&atomic_compare_exchange_strong_explicit(&h->page[p],&expected,now,
            memory_order_relaxed,memory_order_relaxed))continue;
        if(atomic_exchange_explicit(&h->page[p],MODEL_BUSY,memory_order_relaxed)==MODEL_SENT)
            atomic_fetch_add_explicit(&h->again,1,memory_order_relaxed);
    }
}
static int model_claim(_Atomic uint32_t *entry,uint32_t now){
    uint32_t prior=atomic_load_explicit(entry,memory_order_relaxed);
    /* Seconds are rounded down. Wait one additional tick at the boundary. */
    return prior&&prior<MODEL_BUSY&&now>prior&&now-prior>MODEL_AGE&&
        atomic_compare_exchange_strong_explicit(entry,&prior,MODEL_SENT,memory_order_relaxed,memory_order_relaxed);
}
static int model_pressure(ModelSweep *s,uint64_t available){
    if(available<56ull*1024*1024)s->low=1;
    else if(available>=68ull*1024*1024)s->low=0;
    return s->low;
}

static void model_sweep(ModelHistory *h,ModelSweep *s,int fd,uint32_t now,ModelAdvice advise){
    unsigned n=h->file.st_size/MODEL_PAGE;
    if(!n||n>MODEL_PAGES||!now||now>=MODEL_BUSY||!s->low||s->failures)return;
    unsigned scanned=0,pages=0,calls=0;
    while(scanned<n&&pages<MODEL_BATCH&&calls<MODEL_GROUPS){
        if(s->cursor>=n)s->cursor=0;
        unsigned i=s->cursor++;
        scanned++;
        if(!model_claim(&h->page[i],now))continue;
        pages++;
        while(s->cursor<n&&pages<MODEL_BATCH&&scanned<n&&model_claim(&h->page[s->cursor],now)){
            s->cursor++;pages++;scanned++;
        }
        unsigned count=s->cursor-i;
        if(advise(fd,(off_t)i*MODEL_PAGE,(off_t)count*MODEL_PAGE,POSIX_FADV_DONTNEED)){
            s->failures++;break;
        }
        s->advised+=count;s->ranges++;calls++;
    }
}
_Static_assert(PAL_IMAGE==170891264 && MODEL_VC==327487488,"model sizes");
#include "effects.h"
#include "traffic.h"
/* Measurement only. Count pages without causing any archive reads. */
static void model_snapshot(const ModelHistory *h,int fd,unsigned step){
    if(!getenv("GTA_MEASURE")||h->file.st_uid!=geteuid()||!model_matches(fd))return;
    unsigned n=h->file.st_size/MODEL_PAGE;
    if(!n||n>MODEL_PAGES)return;
    size_t bytes=(size_t)n*MODEL_PAGE;
    void *base=mmap(NULL,bytes,PROT_NONE,MAP_PRIVATE,fd,0);
    if(base==MAP_FAILED)return;
    unsigned char *mask=malloc(n);
    if(mask&&!mincore(base,bytes,mask)){
        unsigned resident=0,unseen=0,single=0,returned=0,marked=0;
        for(unsigned i=0;i<n;i++){
            if(!(mask[i]&1))continue;
            uint32_t age=atomic_load_explicit(&h->page[i],memory_order_relaxed);
            resident++;
            if(!age)unseen++;
            else if(age==MODEL_SENT)returned++;
            else if(age==MODEL_BUSY)marked++;
            else single++;
        }
        fprintf(stderr,"VK bank model_step=%u resident=%u unseen=%u first=%u repeated=%u released=%u\n",
                step,resident,unseen,single,marked,returned);
    }
    free(mask);
    (void)munmap(base,bytes);
}
static void *model_worker(void *unused){
    (void)unused;
    ModelHistory *h=&model_history;
    int fd=open("models/gta3.img",O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0||!model_matches(fd)){
        if(fd>=0)close(fd);
        atomic_store(&h->active,0);
        return NULL;
    }
    pthread_setname_np(pthread_self(),"gta-model-cache");
    (void)setpriority(PRIO_PROCESS,(id_t)syscall(SYS_gettid),10);
    ModelSweep s={0};
    EffectPlan fx,traffic;
    effects_open(&fx);
    traffic_start(&traffic,fd,program_invocation_short_name,&h->file,geteuid(),
                  getenv("VKT_TRAFFIC"),model_clock());
    effects_sample(&fx,0);
    model_snapshot(h,fd,0);
    while(atomic_load_explicit(&h->active,memory_order_acquire)){
        struct timespec interval={0,200000000};
        nanosleep(&interval,NULL);
        if(!atomic_load_explicit(&h->active,memory_order_acquire))break;
        struct sysinfo m;
        if(sysinfo(&m)||!m.mem_unit)continue;
        s.cycles++;
        if(s.cycles%50==0)model_snapshot(h,fd,s.cycles);
        uint64_t free_bytes=(uint64_t)m.freeram*m.mem_unit;
        if(traffic_pending(&traffic)||traffic_pending(&fx))
            traffic_tick(&traffic,&fx,free_bytes,model_clock(),posix_fadvise);
        if(s.cycles==50||s.cycles%100==0)traffic_report(&traffic,s.cycles);
        if(fx.fd>=0){
            if(s.cycles==50||s.cycles%100==0)effects_sample(&fx,s.cycles);
            if((fx.index>=fx.count||fx.failed||fx.limited)&&!getenv("GTA_MEASURE"))
                effects_finish(&fx);
        }
        if(!model_pressure(&s,free_bytes))continue;
        if(!model_matches(fd)){s.failures++;break;}
        s.triggered++;
        model_sweep(h,&s,fd,model_clock(),posix_fadvise);
        if(s.failures)break;
    }
    effects_finish(&fx);
    traffic_report(&traffic,0);
    atomic_store(&h->active,0);
    close(fd);
    if(getenv("GTA_MEASURE"))
        fprintf(stderr,"VK model pages reads=%u checks=%u low=%u ranges=%u advised=%u again=%u errors=%u\n",
            atomic_load(&h->reads),s.cycles,s.triggered,s.ranges,s.advised,atomic_load(&h->again),s.failures);
    return NULL;
}
static pthread_mutex_t model_lifecycle=PTHREAD_MUTEX_INITIALIZER;
static void model_start(void){
    if(!model_history.configured)return;
    pthread_mutex_lock(&model_lifecycle);
    if(!model_history.running){
        atomic_store_explicit(&model_history.active,1,memory_order_release);
        if(pthread_create(&model_history.worker,NULL,model_worker,NULL)==0)model_history.running=1;
        else atomic_store(&model_history.active,0);
    }
    pthread_mutex_unlock(&model_lifecycle);
}
static void model_stop(void){
    if(!model_history.configured)return;
    pthread_mutex_lock(&model_lifecycle);
    if(model_history.running){
        atomic_store_explicit(&model_history.active,0,memory_order_release);
        if(pthread_join(model_history.worker,NULL)==0)model_history.running=0;
    }
    pthread_mutex_unlock(&model_lifecycle);
}
