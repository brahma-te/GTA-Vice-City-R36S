/* Only full, aligned reads from the matched GTA III model archive.
 * Keep on-disk bytes untouched and do not intercept other resource APIs.
 * The game reads the model stream on its dedicated loader thread. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include "indexed.h"
#include "index_api.h"

enum { PAL_SECTOR=2048, PAL_IMAGE=170891264, PAL_DIR=123392, PAL_END=PAL_IMAGE/PAL_SECTOR };
#include "model_cache.h"
static uint16_t groups_in_sector[PAL_END];
static struct stat indexed_file;
static _Atomic int indexed_enabled;
static int catalogued;
static _Atomic unsigned pal_textures,pal_calls,pal_decoded;
static __typeof__(&read) next_data;
static int index_directory(const uint8_t *p,unsigned n){
    if(n!=PAL_DIR)return 0;
    uint32_t layout=2166136261u;
    for(unsigned i=0;i<n;i++)layout=(layout^p[i])*16777619u;
    if(layout!=0x915c0932u)return 0;
    unsigned count=0;
    for(unsigned i=0;i<n;i+=32){
        unsigned start=take32(p+i),size=take32(p+i+4);
        const char *title=(const char*)p+i+8;
        size_t len=strnlen(title,24);
        if(len<=4||len==24||strcasecmp(title+len-4,".txd"))continue;
        if(start>=PAL_END||!size||size>650||size>PAL_END-start||groups_in_sector[start])return 0;
        groups_in_sector[start]=size;count++;
    }
    return count==718;
}
static int index_book(void){
    struct stat st;
    if(stat("models/gta3.img",&indexed_file)||!S_ISREG(indexed_file.st_mode)||indexed_file.st_size!=PAL_IMAGE)return 0;
    int fd=open("models/gta3.dir",O_RDONLY|O_CLOEXEC);
    if(fd<0)return 0;
    uint8_t *rows=malloc(PAL_DIR);
    int ok=rows&&!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_size==PAL_DIR&&
           pread(fd,rows,PAL_DIR,0)==PAL_DIR&&index_directory(rows,PAL_DIR);
    close(fd);
    free(rows);
    return ok;
}
static int same_index_file(int fd){
    struct stat s;
    return !fstat(fd,&s)&&s.st_ino==indexed_file.st_ino&&s.st_dev==indexed_file.st_dev&&s.st_size==PAL_IMAGE&&
           s.st_mtim.tv_sec==indexed_file.st_mtim.tv_sec&&s.st_mtim.tv_nsec==indexed_file.st_mtim.tv_nsec;
}
static unsigned index_range(unsigned start,uint8_t *buf,unsigned len){
    if(start>=PAL_IMAGE||len>PAL_IMAGE-start||start%PAL_SECTOR||len%PAL_SECTOR)return 0;
    unsigned hits=0;
    for(unsigned off=0;off<len;){
        unsigned slot=(start+off)/PAL_SECTOR;
        unsigned bytes=groups_in_sector[slot]*PAL_SECTOR;
        if(bytes&&bytes<=len-off)hits+=pal_pack(buf+off,bytes,start+off);
        off+=bytes?bytes:PAL_SECTOR;
    }
    return hits;
}
ssize_t read(int fd,void *buf,size_t len){
    __typeof__(&read) call=next_data;
    if(!call)return syscall(SYS_read,fd,buf,len);
    if(len<PAL_SECTOR||len>MODEL_VC||len%PAL_SECTOR)return call(fd,buf,len);
    int indexed=atomic_load_explicit(&indexed_enabled,memory_order_acquire)&&len<=PAL_IMAGE;
    int monitor=atomic_load_explicit(&model_history.active,memory_order_acquire);
    if(!indexed&&!monitor)return call(fd,buf,len);
    int prior=errno;
    int palette=indexed&&same_index_file(fd);
    int observe=monitor&&model_matches(fd);
    off_t pos=(palette||observe)?lseek(fd,0,SEEK_CUR):-1;
    errno=prior;
    ssize_t done=call(fd,buf,len);
    prior=errno;
    int complete=pos>=0&&pos<MODEL_VC&&done==(ssize_t)len&&lseek(fd,0,SEEK_CUR)==pos+done;
    if(observe&&complete)model_note(&model_history,pos,len,model_clock());
    if(palette&&complete&&pos<PAL_IMAGE){
        unsigned hits=index_range((unsigned)pos,buf,(unsigned)len);
        if(hits){
            atomic_fetch_add(&pal_calls,1);
            atomic_fetch_add(&pal_textures,hits);
        }
    }
    errno=prior;
    return done;
}
void index_enable(void){
    model_start();
    if(catalogued)atomic_store_explicit(&indexed_enabled,1,memory_order_release);
}
void index_disable(void){
    atomic_store_explicit(&indexed_enabled,0,memory_order_release);
    model_stop();
}
int index_colours(unsigned w,unsigned h,const void *data,unsigned n,uint32_t *out,unsigned room){
    if(!catalogued||!pal_out(w,h,data,n,out,room))return 0;
    atomic_fetch_add(&pal_decoded,1);
    return 1;
}
__attribute__((constructor))static void index_begin(void){
    int e=errno;
    next_data=dlsym(RTLD_NEXT,"read");
    if(next_data)model_configure();
    if(next_data&&getenv("VKT_KMS")&&getenv("VKT_S3TC")&&getenv("VKT_PALETTE")&&
       !strcmp(program_invocation_short_name,"re3"))
        catalogued=index_book();
    errno=e;
}
__attribute__((destructor))static void index_end(void){
    index_disable();
    if(getenv("GTA_MEASURE")&&getenv("VKT_PALETTE"))fprintf(stderr,"Index stream directory=%d calls=%u textures=%u palettes=%u decoded=%u\n",
        catalogued,atomic_load(&pal_calls),atomic_load(&pal_textures),book_count,atomic_load(&pal_decoded));
    index_release();
}
