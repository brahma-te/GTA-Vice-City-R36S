#pragma once
/* A never-sampled RGBA texture can stay in ordinary memory instead of
 * consuming a GPU image plus a staging buffer at load time. Retain the
 * supplied bytes losslessly. Decode once into a fenced transfer on use.
 * The renderer thread alone owns these blocks and the temporary buffer. */
#include <dlfcn.h>
#include "blocks.h"
enum { COLD_LEVEL=1024*1024, COLD_LIMIT=64*1024*1024, COLD_MIN=16384 };
typedef struct {
    unsigned size,raw;
    uint16_t code,width,height;
    char *data;
} ColdLevel;
typedef struct {
    void *lib;
    int (*encode)(const char *,char *,int,int,int);
    int (*decode)(const char *,char *,int,int);
    char *temp;
    unsigned mode,stored,restored,tried,valid,abandoned;
    unsigned block_levels,expanded,replayed;
    unsigned direct,transfers,compared;
    size_t used,total,saved,high,discarded,uploaded;
    uint64_t packing,reading;
} ColdCache;
static ColdCache cold;
static void cold_close(void){
    ASSERT(!cold.used&&!cold.total);
    if(cold.mode&&gpu.diagnostic){
        if(cold.direct)fprintf(stderr,"VK linear writes=%u compared=%u bytes=%zu\n",
            cold.transfers,cold.compared,cold.uploaded);
        if(cold.block_levels)fprintf(stderr,"VK blocks saved=%u expanded=%u replay=%u\n",cold.block_levels,cold.expanded,cold.replayed);
        fprintf(stderr,"VK cold levels=%u stored=%u unpacked=%u checked=%u dropped=%u peak=%zu saved=%zu unused=%zu encode_us=%llu decode_us=%llu\n",
            cold.tried,cold.stored,cold.restored,cold.valid,cold.abandoned,cold.high,cold.saved,cold.discarded,
            (unsigned long long)cold.packing/1000,(unsigned long long)cold.reading/1000);
    }
    free(cold.temp);
    if(cold.lib)dlclose(cold.lib);
    cold=(ColdCache){0};
}
static void cold_open(unsigned mode){
    if(!mode)return;
    cold.lib=dlopen("liblz4.so.1",RTLD_NOW|RTLD_LOCAL);
    if(!cold.lib)return;
    cold.encode=dlsym(cold.lib,"LZ4_compress_fast");
    cold.decode=dlsym(cold.lib,"LZ4_decompress_safe");
    if(!cold.encode||!cold.decode||!(cold.temp=malloc(COLD_LEVEL))){
        cold_close();return;
    }
    cold.mode=mode;
    cold.direct=getenv("VKT_DIRECT_STAGE")!=NULL;
}
static inline int cold_start(unsigned size,int rgb,int active){
    return cold.mode&&!rgb&&(!active||cold.mode>=2)&&size>=COLD_MIN&&size<=COLD_LEVEL&&
        cold.used<COLD_LIMIT&&cold.total<=256u*COLD_LEVEL-size;
}
static const void *cold_bytes(const ColdLevel *c,unsigned bytes){
    ASSERT(c->data&&c->size&&bytes==c->raw&&bytes<=COLD_LEVEL);
    if(c->code){
        ASSERT(4u*c->width*c->height==bytes);
        ASSERT(unpack_blocks(c->code,c->width,c->height,c->data,c->size,(void*)cold.temp,bytes/4));
        cold.expanded++;return cold.temp;
    }
    ASSERT(c->size<=bytes);
    if(c->size==bytes)return c->data;
    int n=cold.decode(c->data,cold.temp,(int)c->size,(int)bytes);
    ASSERT(n==(int)bytes);
    return cold.temp;
}
/* BC and palette decoders only write to the destination. Decode directly
 * into this frame's coherent transfer range. LZ4, whose matches can read
 * earlier output, continues to use cacheable CPU memory. */
static void write_level(const ColdLevel *c,unsigned bytes,void *dst){
    ASSERT(dst&&c->data&&c->size&&bytes==c->raw&&bytes<=COLD_LEVEL);
    if(!c->code||!cold.direct){
        memcpy(dst,cold_bytes(c,bytes),bytes);
        return;
    }
    ASSERT(4u*c->width*c->height==bytes&&!((uintptr_t)dst&3u));
    ASSERT(unpack_blocks(c->code,c->width,c->height,c->data,c->size,dst,bytes/4));
    if(gpu.verify){
        /* Also exercise the old CPU destination independently. The readback
         * is CPU-only and happens before this frame's command submission. */
        ASSERT(!memcmp(dst,cold_bytes(c,bytes),bytes));
        cold.compared++;
    }else cold.expanded++;
    cold.transfers++;cold.uploaded+=bytes;
}
static int cold_store(ColdLevel *c,const void *src,unsigned bytes,int first){
    ASSERT(!c->data&&cold.mode&&src);
    if(!bytes||bytes>COLD_LEVEL||bytes>256u*COLD_LEVEL-cold.total)return 0;
    uint64_t t=gpu.diagnostic?ticks():0;
    cold.tried++;
    /* The largest mip must pay for the work. Tiny remaining mips may
     * stay plain. Never keep a non-saving first level. */
    unsigned room=COLD_LIMIT-cold.used;
    unsigned limit=first?(bytes*7u/8u):(bytes-1);
    if(limit>room)limit=room;
    int n=limit&&bytes>=512?cold.encode(src,cold.temp,(int)bytes,(int)limit,4):0;
    ASSERT(n>=0&&(unsigned)n<=limit);
    if(gpu.diagnostic)cold.packing+=ticks()-t;
    if(!n&&(first||bytes>room))return 0;
    unsigned size=n?(unsigned)n:bytes;
    char *p=malloc(size);
    if(!p)return 0;
    memcpy(p,n?(const void*)cold.temp:src,size);
    *c=(ColdLevel){.size=size,.raw=bytes,.data=p};
    cold.used+=size;cold.total+=bytes;cold.stored++;
    if(cold.used>cold.high)cold.high=cold.used;
    if(cold.total>cold.used&&cold.total-cold.used>cold.saved)cold.saved=cold.total-cold.used;
    if(gpu.verify){
        ASSERT(!memcmp(cold_bytes(c,bytes),src,bytes));
        cold.valid++;
    }
    return 1;
}
/* The game already supplies immutable blocks. Copy exactly that payload
 * instead of expanding every level, compressing it again, or holding a
 * pointer into the producer's queue. Small mips can use more than their
 * raw size. The storage limit counts real allocation bytes in either case. */
static int cold_blocks(ColdLevel *c,const void *src,unsigned code,unsigned w,unsigned h,unsigned n){
    ASSERT(!c->data);
    if(!cold.mode||!cold.temp||!src||!n||n!=block_size(code,w,h))return 0;
    unsigned raw=w*h*4u;
    if(raw>COLD_LEVEL||n>COLD_LIMIT-cold.used||raw>256u*COLD_LEVEL-cold.total)return 0;
    uint64_t t=gpu.diagnostic?ticks():0;
    cold.tried++;
    char *p=malloc(n);
    if(!p)return 0;
    memcpy(p,src,n);
    *c=(ColdLevel){.size=n,.raw=raw,.data=p,.code=code,.width=w,.height=h};
    cold.used+=n;cold.total+=raw;cold.stored++;cold.block_levels++;
    if(cold.used>cold.high)cold.high=cold.used;
    if(cold.total>cold.used&&cold.total-cold.used>cold.saved)cold.saved=cold.total-cold.used;
    if(gpu.diagnostic)cold.packing+=ticks()-t;
    if(gpu.verify){
        ASSERT(!memcmp(c->data,src,n));
        cold.valid++;
    }
    return 1;
}
static void cold_release(ColdLevel *c,int restored){
    if(!c->data)return;
    ASSERT(cold.used>=c->size&&cold.total>=c->raw);
    cold.used-=c->size;cold.total-=c->raw;
    if(restored)cold.restored++;
    else {cold.abandoned++;cold.discarded+=c->raw;}
    free(c->data);
    *c=(ColdLevel){0};
}
