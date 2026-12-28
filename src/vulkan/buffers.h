/* Persistent geometry stays resident. Changing geometry uses frame-owned
 * memory. Shadow copies cover updates that arrive in several pieces. */
#pragma once
enum { MAX_OBJECT=65536, MAX_UNITS=8, MAX_FBO=1024, MAX_STATIC=32 };
typedef struct {
    uint8_t *shadow;
    uint32_t size,offset,stamp,rev,filled;
    VkBuffer buf;
    int fixed;
    unsigned span;
    struct StripRun *strips;
} Geometry;
typedef struct { GLuint source; unsigned type,offset,stride; unsigned char n,norm,enabled,pad; } Attr;
typedef struct { GLuint index; Attr attrs[MAX_ATTR]; } VertexArray;
typedef struct GeoRange {
    unsigned retire,slot,start,size;
    struct GeoRange *next;
} GeoRange;
static struct {
    GeoRange *pending[RING_SIZE],*available[MAX_STATIC];
    unsigned checked,last_size,reused;
    GLuint array;
    VertexArray va;
    Geometry vbo[MAX_OBJECT];
    Buffer fixed[MAX_STATIC];
    unsigned fixed_slots,alloc,serial;
    unsigned strips,hits,misses,built,extra,extra_peak;
} geom;
static inline Geometry *bound_geom(GLenum target){
    unsigned id=target==GL_ARRAY_BUFFER?geom.array:geom.va.index;
    ASSERT(id&&id<MAX_OBJECT && (target==GL_ARRAY_BUFFER||target==GL_ELEMENT_ARRAY_BUFFER));
    return geom.vbo+id;
}
static void buffer_bind(GLenum target,GLuint id){
    ASSERT(id<MAX_OBJECT);
    if(target==GL_ARRAY_BUFFER)geom.array=id;
    else if(target==GL_ELEMENT_ARRAY_BUFFER)geom.va.index=id;
    else if(id)fail("unexpected buffer target %x",target);
}
/* A deleted mesh can still be referenced by a submitted frame. Reuse its
 * space only after recycling a completed slot, coalescing neighbors. */
/* Round allocation and retirement to the same multiple. The common
 * 24-, 32- and 36-byte layouts then use a shared binding at offset zero.
 * Large buffers still fit the original 16 MiB pool. */
static inline unsigned mesh_bytes(unsigned bytes){
    unsigned n=gpu.align_mesh?(bytes+287u)/288u*288u:0;
    return n&&n<=STATIC_CAP?n:((bytes+15u)&~15u);
}
static inline void split_offsets(unsigned dst[4],const unsigned src[4],unsigned base){
    for(unsigned i=0;i<4;i++)dst[i]=src[i]+base;
}
#include "strips.h"
static void release_fixed(Geometry *g){
    if(!g->fixed)return;
    unsigned slot=g->fixed-1,frame=gpu.index%RING_SIZE;
    ASSERT(slot<geom.fixed_slots&&g->buf==geom.fixed[slot].buf&&g->size);
    ASSERT(g->offset<=geom.fixed[slot].size&&g->span<=geom.fixed[slot].size-g->offset);
    unsigned original=mesh_bytes(g->size);
    ASSERT(g->span>=original&&geom.extra>=g->span-original);
    geom.extra-=g->span-original;forget_strips(g);
    GeoRange *r=malloc(sizeof(*r));ASSERT(r);
    *r=(GeoRange){gpu.index,slot,g->offset,g->span,geom.pending[frame]};g->span=0;
    geom.pending[frame]=r;g->fixed=0;
}
static void recycle_ranges(void){
    if(geom.checked==gpu.index+1)return;
    for(unsigned f=0;f<RING_SIZE;f++){
        GeoRange **list=geom.pending+f;
        while(*list){
            GeoRange *r=*list;
            if(gpu.index-r->retire<RING_SIZE){list=&r->next;continue;}
            *list=r->next;
            GeoRange **at=&geom.available[r->slot],*prev=NULL;
            while(*at&&(*at)->start<r->start){prev=*at;at=&prev->next;}
            if(*at){
                GeoRange *after=*at;
                ASSERT(r->start+r->size<=after->start);
                if(r->start+r->size==after->start){
                    r->size+=after->size;*at=after->next;free(after);
                }
            }
            if(prev){
                ASSERT(prev->start+prev->size<=r->start);
                if(prev->start+prev->size==r->start){
                    prev->size+=r->size;free(r);continue;
                }
            }
            r->next=*at;*at=r;
        }
    }
    geom.checked=gpu.index+1;
}
static void free_ranges(GeoRange *r){
    while(r){GeoRange *next=r->next;free(r);r=next;}
}
static void buffer_delete(GLsizei n,const GLuint *ids){
    for(int j=0;j<n;j++){
        unsigned id=ids[j];ASSERT(id<MAX_OBJECT);
        if(geom.array==id)geom.array=0;
        if(geom.va.index==id)geom.va.index=0;
        release_fixed(geom.vbo+id);free(geom.vbo[id].shadow);geom.vbo[id]=(Geometry){0};
    }
}
/* Grow in 8 MiB chunks on the small device. A single object can still
 * use the full 16 MiB. With next-fit packing, two consecutive chunks need
 * more than one chunk's worth of data, so 32 slots cover at least the
 * previous eight 16 MiB chunks, even for awkward mixtures of sizes. */
static inline unsigned mesh_capacity(unsigned need,int lean){
    ASSERT(need>0&&need<=STATIC_CAP);
    return lean&&need<=STATIC_CAP/2?STATIC_CAP/2:STATIC_CAP;
}
static inline int fits_mesh(VkDeviceSize capacity,unsigned start,unsigned need){
    return start<=capacity&&need<=capacity-start;
}
static void upload_static(Geometry *g,const void *data,int indexed){
    ASSERT(!g->span&&!g->strips&&geom.extra<=STRIP_EXTRA);
    unsigned size=reserve_strips(g->size,STRIP_EXTRA-geom.extra,geom.strips&&indexed);
    g->span=size;geom.extra+=size-mesh_bytes(g->size);
    if(geom.extra>geom.extra_peak)geom.extra_peak=geom.extra;
    ASSERT(size<=STATIC_CAP&&geom.extra<=STRIP_EXTRA);
    recycle_ranges();
    for(unsigned i=0;i<geom.fixed_slots;i++){
        GeoRange **at=&geom.available[i];
        while(*at&&(*at)->size<size)at=&(*at)->next;
        if(!*at)continue;
        GeoRange *r=*at;
        g->buf=geom.fixed[i].buf;g->offset=r->start;g->fixed=i+1;g->stamp=0;g->rev=++geom.serial;
        memcpy((uint8_t*)geom.fixed[i].map+g->offset,data,g->size);
        geom.reused+=size;r->start+=size;r->size-=size;
        if(!r->size){*at=r->next;free(r);}
        return;
    }
    if(!geom.fixed_slots||!fits_mesh(geom.fixed[geom.fixed_slots-1].size,geom.alloc,size)){
        ASSERT(geom.fixed_slots<MAX_STATIC);
        geom.fixed[geom.fixed_slots++]=make_buffer(mesh_capacity(size,scratch.lean),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_INDEX_BUFFER_BIT,HOST_FLAGS);
        geom.alloc=0;
    }
    Buffer *b=&geom.fixed[geom.fixed_slots-1];
    ASSERT(fits_mesh(b->size,geom.alloc,size));
    g->buf=b->buf;g->offset=geom.alloc;geom.alloc+=size;
    memcpy((uint8_t*)b->map+g->offset,data,g->size);
    g->fixed=geom.fixed_slots;g->stamp=0;g->rev=++geom.serial;
}
static void buffer_data(GLenum target,GLsizeiptr size,const void *data,GLenum usage){
    Geometry *g=bound_geom(target);
    ASSERT(size>=0 && size<=(GLsizeiptr)STATIC_CAP);
    release_fixed(g);
    if(size!=g->size){
        free(g->shadow);g->shadow=NULL;g->size=size;
    }
    g->fixed=0;g->stamp=0;g->filled=data?size:0;
    if(!size){g->buf=VK_NULL_HANDLE;return;}
    if(usage==GL_STATIC_DRAW&&data){
        if(gpu.grouped&&target==GL_ELEMENT_ARRAY_BUFFER){
            if(!g->shadow){g->shadow=malloc(size);ASSERT(g->shadow);}
            memcpy(g->shadow,data,size);
        }
        upload_static(g,data,target==GL_ELEMENT_ARRAY_BUFFER);return;
    }
    if(!g->shadow){g->shadow=malloc(size);ASSERT(g->shadow);}
    if(data)memcpy(g->shadow,data,size);
    g->rev=++geom.serial;
}
static void buffer_sub(GLenum target,GLintptr off,GLsizeiptr size,const void *data){
    Geometry *g=bound_geom(target);
    if(!size)return;
    ASSERT(off>=0&&size>0&&data&&off+size<=g->size);
    if(g->fixed){
        if(!g->shadow){g->shadow=malloc(g->size);ASSERT(g->shadow);}
        for(unsigned i=0;i<geom.fixed_slots;i++)if(geom.fixed[i].buf==g->buf){
            memcpy(g->shadow,(uint8_t*)geom.fixed[i].map+g->offset,g->size);break;
        }
        release_fixed(g);
    }
    ASSERT(g->shadow);
    memcpy(g->shadow+off,data,size);
    if(g->filled<(uint32_t)(off+size))g->filled=(uint32_t)(off+size);
    g->stamp=0;g->rev=++geom.serial;
}
static inline Geometry *resident(unsigned id){
    ASSERT(id>0 && id<MAX_OBJECT);
    Geometry *g=geom.vbo+id;
    if(!g->fixed && g->stamp!=gpu.index+1){
        ASSERT(g->shadow&&g->filled);
        g->offset=ring_space(g->filled);
        memcpy((uint8_t*)gpu.ring.map+g->offset,g->shadow,g->filled);
        g->buf=gpu.ring.buf;
        g->stamp=gpu.index+1;
    }
    ASSERT(g->buf);return g;
}
static void attribute(GLuint i,GLint n,GLenum type,GLboolean norm,GLsizei stride,const void *p){
    ASSERT(i<MAX_ATTR&&n>0&&n<=4&&stride>=0&&stride<=2048&&(uintptr_t)p<=UINT32_MAX);
    Attr *a=geom.va.attrs+i;
    a->source=geom.array;a->type=type;a->n=n;a->norm=norm;a->offset=(uintptr_t)p;
    a->stride=stride?stride:n*(type==GL_FLOAT?4:type==GL_SHORT||type==GL_UNSIGNED_SHORT?2:1);
}
static void geometry_close(void){
    if(gpu.diagnostic&&geom.strips)
        fprintf(stderr,"VK strips built=%u hits=%u fallback=%u peak=%u\n",
            geom.built,geom.hits,geom.misses,geom.extra_peak);
    for(int i=0;i<MAX_OBJECT;i++){forget_strips(geom.vbo+i);free(geom.vbo[i].shadow);}
    if(gpu.diagnostic&&scratch.lean){
        unsigned long bytes=0;
        for(unsigned i=0;i<geom.fixed_slots;i++)bytes+=(unsigned long)geom.fixed[i].size;
        fprintf(stderr,"VK mesh slots=%u allocated=%lu last=%u reused=%u\n",
            geom.fixed_slots,bytes,geom.alloc,geom.reused);
    }
    for(unsigned i=0;i<geom.fixed_slots;i++)drop_buffer(geom.fixed+i);
    for(unsigned i=0;i<MAX_STATIC;i++)free_ranges(geom.available[i]);
    for(unsigned i=0;i<RING_SIZE;i++)free_ranges(geom.pending[i]);
    memset(&geom,0,sizeof(geom));
}
