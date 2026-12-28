#pragma once
/* Coarse offsets only, from aggregate timings of local sound-effect reads.
 * The half-open ranges are in 64 KiB units. No game content or file formats.
 * Use the kernel's reclaimable file cache. Never pin memory, change the file
 * position, delay a game request or prefetch outside the startup window. */
#include <sys/mman.h>
#include <limits.h>
typedef struct { uint16_t first,end; } EffectBand;
static const EffectBand effects_3[]={
    {252,258},{268,291},{478,503},{590,602},{621,633},{729,736},
    {796,839},{928,947},{1073,1080},{1090,1103},{1112,1134},{1158,1169},
    {1194,1209},{1217,1233},
};
static const EffectBand effects_vc[]={
    {899,908},{935,939},{1308,1328},{1342,1371},{1547,1555},{1834,1843},
    {1868,1885},{1888,1891},{1960,1982},{1997,2006},{2017,2032},{2097,2109},
    {2186,2190},{2410,2413},{2485,2505},{2521,2525},{2571,2588},{2608,2612},
    {2752,2759},{2762,2778},{2790,2802},{2811,2825},{2887,2903},{3089,3110},
    {3128,3132},{3199,3206},{3213,3221},{3232,3236},{3549,3556},{3561,3573},
    {3579,3582},{3684,3688},{3745,3767},{3775,3778},{4002,4012},{4308,4320},
    {4329,4342},{4349,4359},{4368,4380},{4389,4400},{4628,4631},{5173,5191},
};
enum { EFFECT_UNIT=65536, EFFECT_SLICE=65536, EFFECT_BATCH=16, EFFECT_SECONDS=12,
       EFFECT_PAGES=EFFECT_UNIT/4096, EFFECT_MIN_FREE=128*1024*1024 };
typedef struct {
    int fd;
    const EffectBand *bands;
    unsigned count,total,index,part,issued,failed,limited;
    uint32_t since;
    struct stat file;
} EffectPlan;
static int effects_version(EffectPlan *p,const char *engine,const struct stat *st,uid_t owner){
    if(!engine||!S_ISREG(st->st_mode)||st->st_uid!=owner)return 0;
    if(!strcmp(engine,"re3")&&st->st_size==80849468){
        p->bands=effects_3;
        p->count=sizeof(effects_3)/sizeof(effects_3[0]);
    }else if(!strcmp(engine,"reVC")&&st->st_size==340245502){
        p->bands=effects_vc;
        p->count=sizeof(effects_vc)/sizeof(effects_vc[0]);
    }else return 0;
    unsigned n=0;
    for(unsigned i=0;i<p->count;i++){
        EffectBand b=p->bands[i];
        if(b.first>=b.end||(i&&p->bands[i-1].end>=b.first)||
           (off_t)b.end*EFFECT_UNIT>st->st_size)return 0;
        n+=b.end-b.first;
    }
    if(!n||n>458)return 0;
    p->total=n*EFFECT_PAGES;
    p->file=*st;
    return 1;
}
static int effects_current(const EffectPlan *p){
    struct stat st;
    return p->fd>=0&&!fstat(p->fd,&st)&&model_file_equal(&st,&p->file)&&st.st_uid==p->file.st_uid;
}
static void effects_batch(EffectPlan *p,uint64_t free_bytes,uint32_t now,ModelAdvice advise){
    if(p->fd<0||p->failed||p->limited||p->index>=p->count)return;
    if(!p->since||now<p->since||now-p->since>=EFFECT_SECONDS||free_bytes<EFFECT_MIN_FREE){
        p->limited=1;return;
    }
    if(!effects_current(p)){p->failed++;return;}
    for(unsigned i=0;i<EFFECT_BATCH&&p->index<p->count;i++){
        EffectBand b=p->bands[p->index];
        off_t at=(off_t)b.first*EFFECT_UNIT+(off_t)p->part*EFFECT_SLICE;
        if(advise(p->fd,at,EFFECT_SLICE,POSIX_FADV_WILLNEED)){
            p->failed++;return;
        }
        p->issued++;
        if(++p->part==(b.end-b.first)*(unsigned)(EFFECT_UNIT/EFFECT_SLICE)){
            p->index++;
            p->part=0;
        }
    }
}
/* mincore is sampled only for private measurement. A read-only mapping
 * without a page touch lets us count resident pages without loading them. */
static int effects_resident(const EffectPlan *p){
    if(!effects_current(p))return -1;
    size_t bytes=(size_t)p->file.st_size;
    unsigned char *base=mmap(NULL,bytes,PROT_NONE,MAP_PRIVATE,p->fd,0);
    if(base==MAP_FAILED)return -1;
    int result=0;
    for(unsigned i=0;i<p->count&&result>=0;i++){
        EffectBand b=p->bands[i];
        for(unsigned j=b.first;j<b.end;j++){
            unsigned char state[EFFECT_PAGES];
            if(mincore(base+(size_t)j*EFFECT_UNIT,EFFECT_UNIT,state)){result=-1;break;}
            for(unsigned k=0;k<EFFECT_PAGES;k++)result+=state[k]&1;
        }
    }
    if(munmap(base,bytes))result=-1;
    return result;
}
/* A case-sensitive DavOS volume has different audio directory names
 * for these two releases. Compare the resolved name as well as the file. */
static const char *effects_path(const char *engine,int absolute){
    if(!engine)return NULL;
    if(!strcmp(engine,"re3"))return absolute?"/roms/ports/gta3/audio/sfx.RAW":"audio/sfx.RAW";
    if(!strcmp(engine,"reVC"))return absolute?"/roms/ports/gtavc/Audio/sfx.RAW":"Audio/sfx.RAW";
    return NULL;
}
static int effects_location(const char *game,const char *resolved){
    const char *base=effects_path(game,1),*rel=effects_path(game,0);
    if(!base||!rel||!resolved)return 0;
    if(!strcmp(resolved,base))return 1;
    /* A standalone R36S install lives beside PortMaster's own folders.
     * Require the verified game directory, without redirected audio files. */
    const char *root=getenv("GTA_R36S_GAME_ROOT");
    char check[PATH_MAX],expected[PATH_MAX];
    if(!root||root[0]!='/'||!realpath(".",check)||strcmp(check,root))return 0;
    int n=snprintf(expected,sizeof(expected),"%s/%s",check,rel);
    return n>0&&(size_t)n<sizeof(expected)&&!strcmp(expected,resolved);
}
static void effects_open(EffectPlan *p){
    const char *enabled=getenv("VKT_SOUND_AREAS");
    *p=(EffectPlan){.fd=-1};
    if(!enabled||strcmp(enabled,"1")||sysconf(_SC_PAGESIZE)!=4096)return;
    const char *game=program_invocation_short_name;
    const char *path=effects_path(game,0);
    char resolved[PATH_MAX];
    struct stat st;
    if(!path||!realpath(path,resolved)||!effects_location(game,resolved)||
       lstat(path,&st)||!effects_version(p,game,&st,geteuid())){
        if(getenv("GTA_MEASURE"))fprintf(stderr,"VK effect bank not recognized\n");
        return;
    }
    p->fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(!effects_current(p)){
        if(getenv("GTA_MEASURE"))fprintf(stderr,"VK effect bank unavailable\n");
        if(p->fd>=0)close(p->fd);
        p->fd=-1;return;
    }
    p->since=model_clock();
}
static void effects_sample(const EffectPlan *p,unsigned step){
    if(p->fd>=0&&getenv("GTA_MEASURE"))
        fprintf(stderr,"VK effects sample=%u pages=%d total=%u issued=%u\n",
            step,effects_resident(p),p->total,p->issued);
}
static void effects_finish(EffectPlan *p){
    if(p->fd<0)return;
    if(getenv("GTA_MEASURE"))
        fprintf(stderr,"VK sfx pages=%u issued=%u limited=%u errors=%u final=%d\n",
            p->total,p->issued,p->limited,p->failed,effects_resident(p));
    close(p->fd);
    p->fd=-1;
}
