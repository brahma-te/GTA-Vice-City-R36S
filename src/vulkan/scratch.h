#pragma once
/* Host-coherent transfer buffers. Keep only whole 1 MiB buffers here,
 * and only after their frame fence has completed. All in-flight bytes
 * are still owned by their original command buffers. */
enum { TRANSFER_SLOTS=8 };
typedef struct {
    unsigned active,n,acquired,reused,parked,peak,lean;
    Buffer pool[TRANSFER_SLOTS];
} Scratch;
static Scratch scratch;
static inline unsigned scratch_limit(const Scratch *s){
    return s->lean?TRANSFER_SLOTS/2:TRANSFER_SLOTS;
}
static inline unsigned local_staging(const Scratch *s){
    return s->active?(s->lean?MB/2:MB):STAGING_CAP;
}
static inline int scratch_park(Scratch *s,Buffer *b){
    if(!s->active||b->size!=MB||s->n>=scratch_limit(s))return 0;
    ASSERT(b->buf&&b->mem&&b->map);
    s->pool[s->n++]=*b;
    *b=(Buffer){0};
    if(s->peak<s->n)s->peak=s->n;
    s->parked++;return 1;
}
static inline int scratch_take(Scratch *s,Buffer *b,VkDeviceSize size){
    if(!s->active||size!=MB||!s->n)return 0;
    ASSERT(!b->buf&&!b->mem&&!b->map);
    *b=s->pool[--s->n];s->pool[s->n]=(Buffer){0};
    s->reused++;return 1;
}
static inline Buffer transfer_buffer(VkDeviceSize size){
    Buffer b={0};
    if(scratch.active&&size==MB)scratch.acquired++;
    if(scratch_take(&scratch,&b,size))return b;
    return make_buffer(size,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,HOST_FLAGS);
}
static inline void scratch_start(void){
    scratch.lean=!!getenv("VKT_LEAN");
    scratch.active=getenv("VKT_SCRATCH")!=NULL;
    if(!scratch.active)return;
    /* The shared reserve is filled only up to its cache limit. */
    ASSERT(RING_SIZE<=scratch_limit(&scratch));
    for(unsigned i=0;i<RING_SIZE;i++){
        Buffer b=make_buffer(MB,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,HOST_FLAGS);
        ASSERT(scratch_park(&scratch,&b));
    }
}
static inline void scratch_close(void){
    if(scratch.active&&getenv("GTA_MEASURE"))
        fprintf(stderr,"VK scratch requests=%u reused=%u parked=%u peak=%u\n",
                scratch.acquired,scratch.reused,scratch.parked,scratch.peak);
    while(scratch.n)drop_buffer(scratch.pool+--scratch.n);
    scratch=(Scratch){0};
}
