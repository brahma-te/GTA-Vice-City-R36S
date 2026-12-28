#pragma once
/* Allocate a small local range for each submitted slot plus a common
 * extension large enough for a whole frame. A variable-sized write can
 * cross the local boundary, so the entire write goes in one range. The
 * descriptor tail allows a full MAX_CONSTANT range at the last offset. */
enum { LOCAL_FRAME=768*1024, REGION_STEP=LOCAL_FRAME+MAX_CONSTANT,
       EXTENSION=RING_SIZE*REGION_STEP, REGION_SIZE=EXTENSION+FRAME_CAP };
_Static_assert(!(LOCAL_FRAME%16||FRAME_CAP%16||MAX_CONSTANT%16)&&
               (unsigned)LOCAL_FRAME<FRAME_CAP&&REGION_SIZE<RING_SIZE*FRAME_CAP,"frame buffer sizes");
static struct {
    unsigned enabled,extensions,waits,peak;
    RenderFrame *owner;
} regions;
static inline unsigned region_bytes(void){
    return regions.enabled?REGION_SIZE:RING_SIZE*FRAME_CAP;
}
static inline unsigned physical_offset(unsigned slot,unsigned used,unsigned size,int compact){
    ASSERT(slot<RING_SIZE&&!(used&15)&&!(size&15)&&used<=FRAME_CAP&&size<=FRAME_CAP-used);
    if(!compact)return slot*FRAME_CAP+used;
    return (used+size>LOCAL_FRAME?EXTENSION:slot*REGION_STEP)+used;
}
static inline int other_owner(RenderFrame *previous,RenderFrame *current){
    return previous&&previous!=current;
}
static void enter_region(RenderFrame *current){
    RenderFrame *prior=regions.owner;
    if(other_owner(prior,current)){
        ASSERT(prior->submitted);
        OK(vkWaitForFences(vk.dev,1,&prior->fence,VK_TRUE,5000000000ull));
        regions.waits++;
    }
    regions.owner=current;regions.extensions++;
}
static void region_stop(void){
    if(regions.enabled&&gpu.diagnostic)
        fprintf(stderr,"VK active ranges bytes=%u peak=%u extended=%u waited=%u\n",
                region_bytes(),regions.peak,regions.extensions,regions.waits);
    regions=(typeof(regions)){0};
}
