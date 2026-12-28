/* The ports ask for the same directory listings repeatedly while playing.
 * Keep libc handles and cache the names for the engine's simple main-thread
 * opendir/readdir/closedir scans only. No file opens are redirected. */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <link.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
enum { INDEX_DIRS=2, INDEX_ROOT=96, INDEX_III=256, INDEX_VC=1280 };
/* Storage is zero-filled, not part of the binary. Only touched pages are
 * resident. Allow dot entries, 197/1221 Steam files and the engine cache. */
static struct dirent root_items[INDEX_ROOT],sound_items[INDEX_VC];
static int catalogue_vc;
static __typeof__(&opendir) game_open_dir;
static __typeof__(&closedir) game_close_dir;
static __typeof__(&readdir) game_read_dir;
static pthread_once_t index_once=PTHREAD_ONCE_INIT;
typedef struct {
    struct stat identity,stamp;
    DIR *active;
    unsigned live,total,pos;
    struct dirent *items;
    unsigned capacity;
} DirectoryList;
static struct {
    DirectoryList directory[INDEX_DIRS];
    int watch,started;
    unsigned reuse,refresh,changed,overflow;
    uintptr_t start,stop;
} listing={.watch=-1};
static int program_range(struct dl_phdr_info *i,size_t size,void *extra){
    (void)size;(void)extra;
    if(i->dlpi_name&&*i->dlpi_name)return 0;
    for(unsigned j=0;j<i->dlpi_phnum;j++){
        const ElfW(Phdr) *p=&i->dlpi_phdr[j];
        if(p->p_type==PT_LOAD&&(p->p_flags&PF_X)){
            listing.start=i->dlpi_addr+p->p_vaddr;
            listing.stop=listing.start+p->p_memsz;
            break;
        }
    }
    return 1;
}
static void directory_functions(void){
    game_open_dir=dlsym(RTLD_NEXT,"opendir");
    game_read_dir=dlsym(RTLD_NEXT,"readdir");
    game_close_dir=dlsym(RTLD_NEXT,"closedir");
    if(!game_open_dir||!game_read_dir||!game_close_dir)abort();
    const char *setting=getenv("VKT_CATALOG");
    int full=setting&&!strcmp(setting,"1");
    int supported=1;
#ifndef INDEX_TEST
    catalogue_vc=!strcmp(program_invocation_short_name,"reVC");
    supported=catalogue_vc?full:!strcmp(program_invocation_short_name,"re3");
#endif
    if(supported && sizeof(ino_t)>=8 && (full||(getenv("VKT_INDEX")&&getenv("VKT_KMS"))))
        dl_iterate_phdr(program_range,NULL);
}
static int begin_index(void){
    const char *dirs[2]={".",catalogue_vc?"Audio":"audio"};
#ifndef INDEX_TEST
    struct stat port;
    if(stat(catalogue_vc?"reVC":"re3",&port)||!S_ISREG(port.st_mode)||
       stat(catalogue_vc?"Audio/sfx.RAW":"audio/sfx.RAW",&port)||
       !S_ISREG(port.st_mode)||port.st_size!=(catalogue_vc?340245502:80849468))return 0;
#endif
    listing.directory[0].items=root_items;
    listing.directory[0].capacity=INDEX_ROOT;
    listing.directory[1].items=sound_items;
    listing.directory[1].capacity=catalogue_vc?INDEX_VC:INDEX_III;
    int fd=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
    if(fd<0)return 0;
    for(unsigned i=0;i<INDEX_DIRS;i++){
        struct stat *st=&listing.directory[i].identity;
        if(inotify_add_watch(fd,dirs[i],IN_CREATE|IN_DELETE|IN_MOVED_FROM|IN_MOVED_TO|
           IN_ONLYDIR|IN_DELETE_SELF|IN_MOVE_SELF|IN_ATTRIB)<0||stat(dirs[i],st)||!S_ISDIR(st->st_mode)){
            close(fd);return 0;
        }
    }
    listing.watch=fd;
    return 1;
}
static int stable_list(void){
    if(listing.watch<0)return 0;
    unsigned char events[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    /* A clean import can deliver a burst of directory events. Drain a
     * bounded number of batches and still bypass this lookup after a change.
     * More events pending simply keep the next lookup on the normal path. */
    for(unsigned pass=0;pass<16;pass++){
        ssize_t n=read(listing.watch,events,sizeof(events));
        if(n<0&&errno==EAGAIN)return pass==0;
        if(!pass){
            listing.changed++;
            for(unsigned i=0;i<INDEX_DIRS;i++)listing.directory[i].live=0;
        }
        if(n<=0)goto stop;
        for(ssize_t off=0;off<n;){
            struct inotify_event *e=(struct inotify_event*)(events+off);
            if(e->mask&(IN_Q_OVERFLOW|IN_DELETE_SELF|IN_MOVE_SELF|IN_IGNORED|IN_UNMOUNT))goto stop;
            off+=sizeof(*e)+e->len;
        }
    }
    return 0;
stop:
    close(listing.watch);listing.watch=-1;
    return 0;
}
static int same_stamp(const struct stat *a,const struct stat *b){
    return a->st_dev==b->st_dev&&a->st_ino==b->st_ino&&a->st_size==b->st_size&&
        a->st_mtim.tv_sec==b->st_mtim.tv_sec&&a->st_mtim.tv_nsec==b->st_mtim.tv_nsec&&
        a->st_ctim.tv_sec==b->st_ctim.tv_sec&&a->st_ctim.tv_nsec==b->st_ctim.tv_nsec;
}
static void list_stream(DIR *dir){
    if(!listing.started){
        listing.started=1;
        if(!begin_index())return;
    }
    if(!stable_list())return;
    struct stat state;
    if(fstat(dirfd(dir),&state)<0)return;
    for(unsigned k=0;k<INDEX_DIRS;k++){
        DirectoryList *item=listing.directory+k;
        if(item->active||state.st_dev!=item->identity.st_dev||state.st_ino!=item->identity.st_ino)continue;
        if(item->live&&same_stamp(&state,&item->stamp)){
            listing.reuse++;
        }else{
            item->live=item->total=0;
            for(;;){
                errno=0;
                struct dirent *e=game_read_dir(dir);
                if(!e){
                    if(errno)goto normal;
                    break;
                }
                if(item->total>=item->capacity||e->d_reclen>sizeof(*e)||e->d_reclen<sizeof(e->d_ino)){
                    listing.overflow++;
                    goto normal;
                }
                memcpy(&item->items[item->total++],e,e->d_reclen);
            }
            if(fstat(dirfd(dir),&item->stamp)||!same_stamp(&state,&item->stamp)||!stable_list())goto normal;
            item->live=1;listing.refresh++;
        }
        item->active=dir;item->pos=0;
        return;
normal:
        rewinddir(dir);
        return;
    }
}
static _Thread_local int index_primary;
DIR *opendir(const char *name){
    int keep=errno;
    pthread_once(&index_once,directory_functions);
    errno=keep;
    DIR *d=game_open_dir(name);
    keep=errno;
    uintptr_t caller=(uintptr_t)__builtin_return_address(0);
    if(d&&caller>=listing.start&&caller<listing.stop){
        if(!index_primary)index_primary=(pid_t)syscall(SYS_gettid)==getpid()?1:-1;
        if(index_primary==1)list_stream(d);
    }
    errno=keep;
    return d;
}
struct dirent *readdir(DIR *dir){
    if(index_primary==1){
        for(unsigned i=0;i<INDEX_DIRS;i++){
            DirectoryList *item=listing.directory+i;
            if(item->active==dir)return item->pos<item->total?item->items+item->pos++:NULL;
        }
    }
    int keep=errno;
    pthread_once(&index_once,directory_functions);errno=keep;
    return game_read_dir(dir);
}
int closedir(DIR *dir){
    if(index_primary==1){
        for(unsigned i=0;i<INDEX_DIRS;i++){
            DirectoryList *item=listing.directory+i;
            if(item->active==dir){item->active=NULL;break;}
        }
    }
    int keep=errno;
    pthread_once(&index_once,directory_functions);errno=keep;
    return game_close_dir(dir);
}
__attribute__((destructor))static void index_close(void){
    if(listing.watch>=0)close(listing.watch);
    if(listing.started&&getenv("GTA_MEASURE"))fprintf(stderr,"Index capacity=%u entries=%u\n",
        listing.directory[1].capacity,listing.directory[1].total);
    if(listing.started&&getenv("GTA_MEASURE"))fprintf(stderr,"Index cached=%u refreshed=%u changes=%u overflow=%u\n",
        listing.reuse,listing.refresh,listing.changed,listing.overflow);
}
