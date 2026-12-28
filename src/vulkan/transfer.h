#pragma once
/* Only defer textures which have not been used by any draw. Stage their
 * original bytes once in a host-coherent transfer buffer. A draw, render
 * target or readback that needs them forces realization in the same frame.
 * Keep each buffer alive until the fence of the last referencing frame. */
enum { BURST_CHUNK=1024*1024, BURST_TARGET=512*1024, BURST_BLOCKS=9, BURST_AGE=7 };
typedef struct TransferBlock {
    Spill spill;
    unsigned refs;
} TransferBlock;
static struct {
    TransferBlock *open;
    unsigned enabled,playing,blocks,peak,retained,completed,forced,expired,planned;
    unsigned long in_flight,high_water;
} transfer;
static void *reserve_level(unsigned bytes,Level *p){
    ASSERT(bytes>0&&bytes<=BURST_CHUNK&&!p->owner);
    unsigned space=(bytes+15u)&~15u;
    TransferBlock *b=transfer.open;
    if(!b||b->spill.offset+space>BURST_CHUNK){
        b=calloc(1,sizeof(*b));ASSERT(b);
        b->spill.buffer=transfer_buffer(BURST_CHUNK);
        transfer.open=b;transfer.blocks++;
        if(transfer.blocks>transfer.peak)transfer.peak=transfer.blocks;
    }
    p->owner=b;p->buffer=b->spill.buffer.buf;p->offset=b->spill.offset;
    b->spill.offset+=space;b->refs++;
    transfer.in_flight+=bytes;
    if(transfer.in_flight>transfer.high_water)transfer.high_water=transfer.in_flight;
    return (uint8_t*)b->spill.buffer.map+p->offset;
}
static inline void remove_level(Level *p){
    cold_release(&p->cold,0);
    TransferBlock *b=p->owner;
    if(!b)return;
    ASSERT(b->refs&&transfer.blocks&&transfer.in_flight>=(unsigned)(p->w*p->h*4));
    transfer.in_flight-=p->w*p->h*4;
    p->owner=NULL;
    if(--b->refs)return;
    if(transfer.open==b)transfer.open=NULL;
    transfer.blocks--;
    /* Spill is the first member, so the frame reaper may free it directly.
     * Seal the remaining bytes against further same-frame suballocation. */
    b->spill.offset=BURST_CHUNK;
    b->spill.next=gpu.current->spills;
    gpu.current->spills=&b->spill;
}
static inline void clear_levels(Texture *t){
    if(!t->pending)return;
    for(int j=0;j<t->levels;j++)remove_level(t->pending+j);
    free(t->pending);t->pending=NULL;
}
static inline int can_defer(const Texture *t,unsigned bytes,const void *pixels){
    return transfer.enabled&&transfer.playing&&pixels&&!t->rgb&&t->width<=512&&t->height<=512&&
        t->width>=16&&t->height>=16&&bytes<=BURST_CHUNK&&gpu.current->uploads>=BURST_TARGET&&
        transfer.blocks<BURST_BLOCKS;
}
static inline int postpone(const Texture *t,unsigned submitted,unsigned frame){
    return t->pending&&t->pending->owner&&submitted>=BURST_TARGET&&
        frame-t->pending->born<BURST_AGE;
}
static inline void transfer_stop(void){
    ASSERT(!transfer.blocks&&!transfer.in_flight&&!transfer.open);
    if(transfer.enabled&&gpu.diagnostic)
        fprintf(stderr,"VK staged retained=%u completed=%u forced=%u expired=%u blocks=%u bytes=%lu\n",
                transfer.retained,transfer.completed,transfer.forced,transfer.expired,transfer.peak,transfer.high_water);
    memset(&transfer,0,sizeof(transfer));
}
