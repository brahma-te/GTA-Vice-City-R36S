#pragma once
/* A static index buffer may have space after its original bytes. Append
 * restart-separated strips there only once. Their lifetime is exactly the
 * same as the mesh, including retirement behind the original frame fence.
 * Offsets and every length are compared. Different splits need new bytes. */
enum { STRIP_EXTRA=1024*1024, STRIP_LIMIT=32 };
typedef struct StripRun {
    struct StripRun *next;
    unsigned offset,slots,start,after,lengths[4];
} StripRun;
static void forget_strips(Geometry *g){
    while(g->strips){
        StripRun *s=g->strips;g->strips=s->next;free(s);
    }
}
static inline unsigned reserve_strips(unsigned size,unsigned available,int indexed){
    unsigned n=mesh_bytes(size);
    if(!indexed||size>32*1024||size<12||(size&1))return n;
    unsigned m=mesh_bytes(2*size+64);
    return m-n<=available?m:n;
}
static inline void join_strips(uint16_t *dst,const uint16_t *in,unsigned slots,const unsigned *lengths){
    for(unsigned i=0;i<slots;i++){
        if(i)*dst++=UINT16_MAX;
        memcpy(dst,in,2u*lengths[i]);
        dst+=lengths[i];in+=lengths[i];
    }
}
static unsigned strip_offset(Geometry *g,unsigned offset,unsigned elements,unsigned slots,const unsigned *lengths){
    if(!geom.strips||!g->fixed||!g->shadow||g->size>=g->span||(g->size&1))return 0;
    ASSERT(slots>=2&&slots<=4&&!(offset&1)&&g->size&&!(g->size&1));
    unsigned tries=0;
    for(StripRun *s=g->strips;s;s=s->next){
        if(s->offset==offset&&s->slots==slots&&!memcmp(s->lengths,lengths,slots*sizeof(*lengths))){
            ASSERT(s->after-s->start==2*elements&&s->after<=g->span);
            geom.hits++;return s->start;
        }
        tries++;
    }
    unsigned start=g->strips?g->strips->after:g->size;
    if(tries>=STRIP_LIMIT||start>g->span||elements>(g->span-start)/2){
        geom.misses++;return 0;
    }
    unsigned n=0;
    for(unsigned i=0;i<slots;i++){ASSERT(lengths[i]>=3&&lengths[i]<=g->size/2);n+=lengths[i];}
    ASSERT(n+slots-1==elements&&offset<=g->filled&&2*n<=g->filled-offset);
    StripRun *s=malloc(sizeof(*s));if(!s){geom.misses++;return 0;}
    s->next=g->strips;s->offset=offset;s->slots=slots;
    s->start=start;s->after=start+2*elements;
    memcpy(s->lengths,lengths,slots*sizeof(*lengths));
    Buffer *b=geom.fixed+g->fixed-1;
    ASSERT(b->map&&b->buf==g->buf&&g->offset+g->span<=b->size);
    uint16_t *dst=(uint16_t*)((uint8_t*)b->map+g->offset+start);
    join_strips(dst,(uint16_t*)(g->shadow+offset),slots,lengths);
    g->strips=s;geom.built++;return start;
}
