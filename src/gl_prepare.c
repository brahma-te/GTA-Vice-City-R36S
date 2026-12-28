/* The same startup read hints used by both renderers. The GL path never
 * intercepts reads or asks the kernel to discard cached data. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <sys/sysinfo.h>
#include <sys/resource.h>
#include <time.h>
#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <pthread.h>
#include "startup_io.h"
#include "startup_memory.h"
#include "vulkan/effects.h"
#include "vulkan/traffic.h"

static pthread_t reader;
static atomic_int reading;
static pthread_mutex_t lifecycle=PTHREAD_MUTEX_INITIALIZER;
static int started;
static int model_fd=-1;
static struct stat archive;
/* Resolve the asset before SDL and the game start changing the process
 * working directory. This independent descriptor never seeks or reads. */
__attribute__((constructor)) static void find_models(void){
    const char *on=getenv("VKT_TRAFFIC");
    if(!on||strcmp(on,"1")||sysconf(_SC_PAGESIZE)!=4096)return;
    int saved=errno;
    int fd=open("models/gta3.img",O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd>=0&&!fstat(fd,&archive)&&archive.st_uid==geteuid()&&S_ISREG(archive.st_mode)&&
       model_version(program_invocation_short_name,archive.st_size)){
        model_fd=fd;
    }else if(fd>=0)close(fd);
    if(getenv("GTA_MEASURE"))fprintf(stderr,"GLES archive fd=%d accepted=%d code=%d size=%lld\n",
        fd,model_fd>=0,fd<0?errno:0,(long long)archive.st_size);
    errno=saved;
}
static uint64_t memory_budget(uint64_t free_bytes){
    if(free_bytes>=EFFECT_MIN_FREE||free_bytes<32u*1024*1024)return free_bytes;
    FILE *f=fopen("/proc/meminfo","re");
    if(!f)return free_bytes;
    char s[128];
    for(int i=0;i<8&&fgets(s,sizeof(s),f);i++){
        if(!strncmp(s,"MemAvailable:",13)){
            free_bytes=startup_memory(free_bytes,s);break;
        }
    }
    fclose(f);
    return free_bytes;
}

static void *prepare(void *unused){
    (void)unused;
    (void)pthread_setname_np(pthread_self(),"gles-startup");
    (void)setpriority(PRIO_PROCESS,(id_t)syscall(SYS_gettid),10);
    EffectPlan fx,traffic={.fd=-1};
    if(model_fd>=0){
        traffic_start(&traffic,model_fd,program_invocation_short_name,&archive,geteuid(),
                      getenv("VKT_TRAFFIC"),model_clock());
    }
    effects_open(&fx);
    if(getenv("GTA_MEASURE"))effects_sample(&fx,0);
    while(atomic_load_explicit(&reading,memory_order_acquire) &&
          (traffic_pending(&traffic)||traffic_pending(&fx))){
        struct sysinfo m;
        if(sysinfo(&m)||!m.mem_unit)break;
        traffic_tick(&traffic,&fx,memory_budget((uint64_t)m.freeram*m.mem_unit),model_clock(),posix_fadvise);
        if(traffic_pending(&traffic)||traffic_pending(&fx)){
            struct timespec pause={0,200000000};
            nanosleep(&pause,NULL);
        }
    }
    if(getenv("GTA_MEASURE")){
        fprintf(stderr,"GLES warmup traffic=%u/%u sound=%u/%u limited=%u errors=%u\n",
            traffic.issued,traffic.total/EFFECT_PAGES,fx.issued,fx.total/EFFECT_PAGES,
            traffic.limited+fx.limited,traffic.failed+fx.failed);
    }
    traffic_report(&traffic,0);
    effects_finish(&fx);
    return NULL;
}
void gl_prepare_data(void){
    if(sysconf(_SC_PAGESIZE)!=4096)return;
    pthread_mutex_lock(&lifecycle);
    if(!started){
        atomic_store(&reading,1);
        started=pthread_create(&reader,NULL,prepare,NULL)==0;
        if(!started)atomic_store(&reading,0);
    }
    pthread_mutex_unlock(&lifecycle);
}
void gl_finish_data(void){
    pthread_mutex_lock(&lifecycle);
    if(started){
        atomic_store(&reading,0);
        if(!pthread_join(reader,NULL))started=0;
    }
    pthread_mutex_unlock(&lifecycle);
}
__attribute__((destructor)) static void stop_hints(void){
    gl_finish_data();
    if(model_fd>=0)close(model_fd);
}
