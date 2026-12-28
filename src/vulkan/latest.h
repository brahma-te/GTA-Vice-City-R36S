#pragma once
/* Hold the visible framebuffer in the last completed slot. If another
 * complete result is already available, the older result can be recycled
 * without a flip. The slot retained by the screen must move forward too.
 * This changes ownership, never image bytes. The two GPU fences have
 * completed and the producer cannot acquire either slot until handoff.
 * Keep frame-local fences, commands, depth, descriptors and offsets put. */
static void keep_front(unsigned slot,uint32_t *fb,uint32_t *handles,uint32_t visible){
    ASSERT(slot<RING_SIZE&&visible);
    unsigned prior=(slot+RING_SIZE-1)%RING_SIZE;
    ASSERT(fb[prior]==visible&&fb[slot]!=visible);
    RenderFrame *a=&gpu.frames[prior],*b=&gpu.frames[slot];
    Shared target=a->target;a->target=b->target;b->target=target;
    GLuint screen=a->screen;a->screen=b->screen;b->screen=screen;
    uint32_t n=fb[prior];fb[prior]=fb[slot];fb[slot]=n;
    n=handles[prior];handles[prior]=handles[slot];handles[slot]=n;
}
/* Reserve at least 4 ms for the kernel flip and scheduling jitter.
 * This is only a bounded opportunity to use a later completed image.
 * Missing, stale or incompatible vblank timestamps mean no waiting. */
static inline uint64_t spare_time(uint64_t now,uint64_t last,unsigned us){
    if(!us||us>12600||!last||now<last)return 0;
    uint64_t age=now-last,limit=(uint64_t)us*1000;
    return age<limit?limit-age:0;
}
/* The display thread owns this history. Restrict extra frames to a
 * stretch of on-time flips. A long frame or a hot device restores FIFO
 * delivery immediately. Every decision uses confirmed scanout events. */
typedef struct { unsigned last,consecutive,slow,throttled; } ScanHistory;
static inline void track_scan(ScanHistory *s,unsigned seq,int active){
    if(!seq)return;
    if(!active||!s->last||seq-s->last!=1){
        s->slow+=active&&s->last&&seq-s->last>1;
        s->consecutive=0;
    }else if(s->consecutive<120)s->consecutive++;
    s->last=seq;
}
static inline unsigned opportunity(const ScanHistory *s,const RenderFrame *f,unsigned cap,
                                   unsigned warm,uint64_t now,uint64_t prior){
    if(!cap||warm||s->consecutive<10||!prior||now<prior||now-prior>6000000)return 0;
    int light=f->cpu<7000000&&f->indices<80000&&f->draws<380;
    if(!light&&s->consecutive<16)return 0;
    unsigned target=light?cap:(cap<5300?cap:5300);
    if(s->consecutive<22)target=target*3/4;
    return target;
}
static inline int warm_state(unsigned prior,int avg,int raw){
    if(avg<=0||raw<=0||raw>=77800||avg>=76500)return 1;
    if(avg<=75500&&raw<=76200)return 0;
    return !!prior;
}
static inline int gameplay(const RenderFrame *f){
    return f->copies&&f->draws>=80&&f->indices>=8000;
}
