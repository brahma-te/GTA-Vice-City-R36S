/* The two DavOS builds check "outstanding", set "waiting", and only then
 * wait on the completion semaphore. The worker can finish before it sees
 * the registered waiter. Only the specific loop below checks both flags
 * again on an interrupted wait. Never post a signal, guess an I/O outcome,
 * or alter the worker's wait for new jobs. No engine memory is modified.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <link.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { WAKE_US=8000 };
static const struct { unsigned char id[20]; uintptr_t completed; const char *name; } builds[]={
    {{0xd5,0xf5,0x4f,0xfe,0xae,0x4f,0xdc,0x59,0x8d,0x12,0x05,0x09,0xae,0xad,0x3f,0xf2,0xe9,0x34,0x38,0xb6},0x4b9968,"re3"},
    {{0xc2,0xc7,0x38,0x34,0x55,0x11,0xdd,0x69,0xff,0xee,0xae,0xad,0x9c,0xbf,0x00,0xb0,0x05,0x51,0xfe,0x58},0x4d6bf4,"reVC"}
};
static int (*normal_wait)(sem_t *);
static int (*clock_wait)(sem_t *,clockid_t,const struct timespec *);
static uintptr_t completed_site;
static unsigned tracing;
static atomic_uint checked,expired;
static pthread_once_t setup=PTHREAD_ONCE_INIT;

static uintptr_t note_site(const unsigned char *p,size_t length) {
    while(length>=sizeof(ElfW(Nhdr))) {
        ElfW(Nhdr) note;
        memcpy(&note,p,sizeof(note));
        p+=sizeof(note);length-=sizeof(note);
        size_t name=((size_t)note.n_namesz+3)&~(size_t)3;
        size_t body=((size_t)note.n_descsz+3)&~(size_t)3;
        if(name>length || body>length-name)return 0;
        if(note.n_type==NT_GNU_BUILD_ID && note.n_namesz==4 && note.n_descsz==20 &&
           !memcmp(p,"GNU",4)) {
            for(size_t i=0;i<sizeof(builds)/sizeof(*builds);++i)
                if(!memcmp(p+name,builds[i].id,20))return builds[i].completed;
        }
        p+=name+body;length-=name+body;
    }
    return 0;
}
static int find_engine(struct dl_phdr_info *m,size_t count,void *unused) {
    (void)count;(void)unused;
    if(m->dlpi_addr!=0 || (m->dlpi_name && *m->dlpi_name))return 0;
    for(unsigned i=0;i<m->dlpi_phnum;++i) {
        const ElfW(Phdr) *p=&m->dlpi_phdr[i];
        if(p->p_type!=PT_NOTE || p->p_filesz>65536)continue;
        for(unsigned j=0;j<m->dlpi_phnum;++j) {
            const ElfW(Phdr) *mem=&m->dlpi_phdr[j];
            if(mem->p_type!=PT_LOAD || !(mem->p_flags&PF_R) ||
               p->p_vaddr<mem->p_vaddr || p->p_vaddr+ p->p_filesz>mem->p_vaddr+mem->p_filesz)continue;
            completed_site=note_site((const unsigned char*)p->p_vaddr,p->p_filesz);
            if(completed_site)return 1;
        }
    }
    return 1;
}
static void initialize_wait(void) {
    normal_wait=dlsym(RTLD_NEXT,"sem_wait");
    clock_wait=dlsym(RTLD_NEXT,"sem_clockwait");
    if(clock_wait)dl_iterate_phdr(find_engine,NULL);
    tracing=getenv("GTA_MEASURE")!=NULL;
    if(tracing && completed_site)
        for(size_t i=0;i<sizeof(builds)/sizeof(*builds);++i)
            if(builds[i].completed==completed_site)
                fprintf(stderr,"GTA stream guard active for %s\n",builds[i].name);
}
#ifdef SELECT_GROUPS
int gta_use_groups(void) {
    int saved=errno;
    pthread_once(&setup,initialize_wait);
    errno=saved;
#ifdef STRIP_LIST
    return completed_site==builds[1].completed;
#elif defined(STRIP_GROUPS)
    return completed_site==builds[0].completed || completed_site==builds[1].completed;
#else
    return completed_site==builds[0].completed;
#endif
}
#endif
static inline int wait_at(sem_t *semaphore,uintptr_t site) {
    struct timespec until;
    if(!completed_site || site!=completed_site || !clock_wait || clock_gettime(CLOCK_MONOTONIC,&until)) {
        if(normal_wait)return normal_wait(semaphore);
        errno=ENOSYS;return -1;
    }
    until.tv_nsec+=WAKE_US*1000L;
    if(until.tv_nsec>=1000000000L){++until.tv_sec;until.tv_nsec-=1000000000L;}
    atomic_thread_fence(memory_order_seq_cst);
    int rc=clock_wait(semaphore,CLOCK_MONOTONIC,&until);
    int saved=errno;
    atomic_thread_fence(memory_order_seq_cst);
    if(tracing) {
        atomic_fetch_add_explicit(&checked,1,memory_order_relaxed);
        if(rc<0 && saved==ETIMEDOUT)atomic_fetch_add_explicit(&expired,1,memory_order_relaxed);
    }
    /* Return the real failure on timeout. This verified call site re-reads
     * the flags and keeps waiting if the I/O is still outstanding. */
    errno=saved;
    return rc;
}
int sem_wait(sem_t *semaphore) {
    int before=errno;
    pthread_once(&setup,initialize_wait);
    errno=before;
    return wait_at(semaphore,(uintptr_t)__builtin_extract_return_addr(__builtin_return_address(0)));
}
__attribute__((destructor)) static void finish_wait(void) {
    if(tracing && completed_site)fflush(stdout);
    if(tracing && completed_site)
        fprintf(stderr,"GTA stream waits %u rechecks %u\n",atomic_load(&checked),atomic_load(&expired));
}
