#pragma once
/* Prepare reusable images of known shapes during quiet frames. Only
 * the original submit thread touches this pool. Initial layout, bytes,
 * usage and format are identical to the normal path. */
#include <sys/sysinfo.h>
enum { BLANK_BANDS=4, BLANK_LEVELS=10, BLANK_SLOTS=240 };
typedef struct { unsigned demand,ready,hit,miss; } BlankShape;
static struct {
    Template slot[BLANK_SLOTS];
    BlankShape shape[BLANK_BANDS][BLANK_LEVELS];
    unsigned enabled,count,made,served,dropped,missing,failed,low,cooldown,ticks;
    unsigned pressure,peak,paused;
    unsigned recent,bursts,burst_hits,burst_peak;
    ImageSpace *held;
    unsigned bytes,high,prepared,served_bound,full,trimmed;
    unsigned mip,mip_bound,mip_hits,mip_live;
    unsigned refill,next,trials,finished;
    FILE *ages;
} blanks;
/* Prepare views in an existing image block. Never allocate a block for
 * this path. At most one block can be kept live by speculative views.
 * All slices are disjoint. No command may use a view before blank_take. */
/* The image dimensions, usage, level count and memory requirements
 * always come from creating this exact template. Do not reserve slices
 * for large chains or any image with an invalid tail. */
static inline int gap_chain(unsigned w,unsigned levels,int enabled){
    return levels==1||(enabled&&levels>=2&&levels<=7&&(w>>(levels-1))!=0&&w<=64);
}
static inline VkImageSubresourceRange gap_view(const Image *i){
    return (VkImageSubresourceRange){VK_IMAGE_ASPECT_COLOR_BIT,0,i->levels,0,1};
}
static inline int gap_candidate(const Template *t){
    const Image *im=&t->image;
    VkMemoryRequirements r=t->requirements;
    return im->img&&!im->storage&&!im->view&&!im->mem&&!t->required&&
        im->fmt==VK_FORMAT_R8G8B8A8_UNORM&&gap_chain(im->width,im->levels,blanks.mip)&&im->width==im->height&&
        (im->width==32||im->width==64||im->width==128)&&
        r.size&&r.size<=65536&&r.alignment&&r.alignment<=IMAGE_BLOCK&&
        !(r.alignment&(r.alignment-1))&&r.memoryTypeBits;
}
static inline int gap_accept(const ImageSpace *b,uint32_t type,VkDeviceSize bytes){
    return b&&b->type==type&&b->used&&b->memory&&b->filled<=IMAGE_BLOCK&&
        bytes<=IMAGE_BLOCK-b->filled;
}
static Slice *gap_space(VkMemoryRequirements r,uint32_t type){
    ImageSpace *b=blanks.held;
    if(!b){
        for(ImageSpace *p=images.head;p;p=p->next)
            if(gap_accept(p,type,r.size)&&(!b||p->filled<b->filled))b=p;
    }
    if(!gap_accept(b,type,r.size))return NULL;
    Slice *s=malloc(sizeof(*s));
    if(!s)return NULL;
    if(!image_place(b,s,r.size,r.alignment)){free(s);return NULL;}
    return s;
}
static void gap_account(Image *i){
    ASSERT(i->img&&i->view&&i->mem&&i->storage&&i->storage->block->memory==i->mem);
    ASSERT(!blanks.held||blanks.held==i->storage->block);
    blanks.held=i->storage->block;
    if(blanks.refill)images.later=blanks.held;
    blanks.bytes+=(unsigned)i->storage->size;blanks.prepared++;
    if(i->levels>1){ASSERT(blanks.mip);blanks.mip_bound++;blanks.mip_live++;}
    ASSERT(blanks.bytes<=IMAGE_BLOCK);
    if(blanks.high<blanks.bytes)blanks.high=blanks.bytes;
}
static inline int gap_result(VkResult rc){
    if(rc==VK_SUCCESS)return 1;
    if(rc==VK_ERROR_OUT_OF_DEVICE_MEMORY||rc==VK_ERROR_OUT_OF_HOST_MEMORY||
       rc==VK_ERROR_TOO_MANY_OBJECTS)return 0;
    OK(rc);
    return 0;
}
static int gap_prepare(Template *t){
    if(!gap_candidate(t)||images.enabled!=2)return 1;
    VkMemoryRequirements r=t->requirements;
    Slice *s=gap_space(r,memory_type(r.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT));
    if(!s){blanks.full++;return 1;}
    image_account(s);
    Image *i=&t->image;
    i->storage=s;i->mem=s->block->memory;
    if(!gap_result(vkBindImageMemory(vk.dev,i->img,i->mem,s->offset)))goto skip;
    VkImageViewCreateInfo vi={INFO(IMAGE_VIEW_CREATE_INFO),.image=i->img,.viewType=VK_IMAGE_VIEW_TYPE_2D,.format=i->fmt,
        .subresourceRange=gap_view(i)};
    VkImageView view=VK_NULL_HANDLE;
    if(!gap_result(vkCreateImageView(vk.dev,&vi,NULL,&view)))goto skip;
    i->view=view;gap_account(i);
    return 1;
skip:
    drop_image(i);
    return 0;
}
static inline int blank_band(int w,int h,int levels){
    if(w!=h||levels<1||levels>BLANK_LEVELS||w<32||w>256||(w&(w-1)))return -1;
    unsigned order=(unsigned)__builtin_ctz((unsigned)w);
    if((unsigned)levels>order+1)return -1;
    return (int)order-5;
}
static inline void blank_note(int w,int h,int levels){
    int i=blank_band(w,h,levels);
    if(i<0)return;
    BlankShape *s=&blanks.shape[i][levels-1];
    if(s->demand<8192)s->demand++;
}
static VkImageUsageFlags blank_usage(int levels){
    return VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|
           (levels==1?VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT:0);
}
static Template blank_remove(unsigned idx){
    ASSERT(idx<blanks.count);
    Template slot=blanks.slot[idx];
    Image im=slot.image;
    int lane=blank_band(im.width,im.height,im.levels);
    ASSERT(lane>=0&&im.img);
    if(im.storage){
        ASSERT(im.mem&&im.view&&im.storage->block==blanks.held&&im.storage->size<=blanks.bytes);
        if(im.levels>1){ASSERT(blanks.mip_live);blanks.mip_live--;}
        blanks.bytes-=(unsigned)im.storage->size;
        if(!blanks.bytes){blanks.held=NULL;images.later=NULL;}
    }else ASSERT(!im.mem&&!im.view);
    BlankShape *s=&blanks.shape[lane][im.levels-1];
    ASSERT(s->ready);s->ready--;
    blanks.slot[idx]=blanks.slot[--blanks.count];
    blanks.slot[blanks.count]=(Template){0};
    return slot;
}
static void blank_insert(Template slot){
    Image im=slot.image;
    int lane=blank_band(im.width,im.height,im.levels);
    ASSERT(lane>=0&&im.fmt==VK_FORMAT_R8G8B8A8_UNORM&&im.img&&
           slot.requirements.size&&slot.requirements.alignment&&blanks.count<BLANK_SLOTS);
    if(im.storage)ASSERT(im.view&&im.mem&&im.storage->block==blanks.held&&blanks.bytes);
    else ASSERT(!im.mem&&!im.view);
    blanks.shape[lane][im.levels-1].ready++;
    blanks.slot[blanks.count++]=slot;
    if(blanks.count>blanks.peak)blanks.peak=blanks.count;
}
static void blank_add(Template slot){
    blank_insert(slot);blanks.made++;
}
static int blank_take(int w,int h,int levels,Template *out){
    if(!blanks.enabled)return 0;
    int lane=blank_band(w,h,levels);
    if(lane<0)return 0;
    BlankShape *s=&blanks.shape[lane][levels-1];
    if(!s->ready){s->miss++;blanks.missing++;return 0;}
    unsigned best=BLANK_SLOTS;
    for(unsigned i=blanks.count;i;){
        Image *im=&blanks.slot[--i].image;
        if(im->width!=w||im->height!=h||im->levels!=levels)continue;
        best=i;
        if(im->storage||!blanks.bytes||(levels!=1&&!blanks.mip_live)||w>128)break;
    }
    ASSERT(best<blanks.count&&!out->image.img);
    *out=blank_remove(best);
    s->hit++;blanks.served++;blanks.recent++;
    blanks.served_bound+=!!out->image.storage;
    if(levels>1&&out->image.storage)blanks.mip_hits++;
    return 1;
}
static int blank_pick(int *width,int *levels){
    const unsigned limit[BLANK_BANDS]={42,80,44,74};
    unsigned best=0;
    if(blanks.count==BLANK_SLOTS)return 0;
    for(int lane=0;lane<BLANK_BANDS;lane++){
        unsigned used=0;
        for(int m=0;m<BLANK_LEVELS;m++)used+=blanks.shape[lane][m].ready;
        if(used>=limit[lane])continue;
        unsigned w=32u<<lane;
        for(int m=0;m<BLANK_LEVELS;m++){
            BlankShape s=blanks.shape[lane][m];
            if(s.demand<=s.ready||s.demand<2)continue;
            unsigned priority=32*s.demand/(s.ready+1);
            if(lane==1)priority*=2;
            if(priority>best){best=priority;*width=(int)w;*levels=m+1;}
        }
    }
    return best!=0;
}
static inline int blank_pressure(int prior,uint64_t free_bytes){
    if(free_bytes<24ull*1024*1024)return 1;
    if(free_bytes>=40ull*1024*1024)return 0;
    return prior;
}
static inline unsigned blank_quota(uint64_t ns){
    if(ns>=14000000ull)return 0;
    if(ns<9000000ull)return 3;
    if(ns<11200000ull)return 2;
    return 1;
}
/* Try to finish one existing unbound object after a hole becomes
 * available. Keep its original queue entry unless the driver rejects
 * the allocation. Do no work when memory pressure is elevated. */
static unsigned revisit_gap(void){
    if(!blanks.refill||!blanks.count||blanks.pressure)return BLANK_SLOTS;
    for(unsigned i=0;i<16&&i<blanks.count;i++){
        if(blanks.next>=blanks.count)blanks.next=0;
        unsigned n=blanks.next++;
        Template *t=blanks.slot+n;
        if(!gap_candidate(t))continue;
        if(blanks.held&&t->requirements.size>IMAGE_BLOCK-blanks.held->filled)continue;
        return n;
    }
    return BLANK_SLOTS;
}
static void blank_upgrade(void){
    unsigned n=revisit_gap();
    if(n>=BLANK_SLOTS)return;
    Template candidate=blank_remove(n);
    ASSERT(!candidate.image.storage);
    blanks.trials++;
    if(!gap_prepare(&candidate)){
        blanks.failed++;blanks.dropped++;blanks.cooldown=24;
        return;
    }
    blanks.finished+=!!candidate.image.storage;
    blank_insert(candidate);
}
static void blank_fill(const RenderFrame *f){
    if(!blanks.enabled)return;
    if(blanks.recent>=8){
        blanks.bursts++;blanks.burst_hits+=blanks.recent;
        if(blanks.recent>blanks.burst_peak)blanks.burst_peak=blanks.recent;
        if(gpu.diagnostic)fprintf(stderr,"VK ready images frame=%u hit=%u\n",gpu.index,blanks.recent);
    }
    blanks.recent=0;
    if(!(blanks.ticks++%6)){
        struct sysinfo mem;
        if(sysinfo(&mem)||!mem.mem_unit)blanks.pressure=1;
        else blanks.pressure=blank_pressure(blanks.pressure,(uint64_t)mem.freeram*mem.mem_unit);
    }
    if(blanks.pressure){
        for(int i=0;i<4&&blanks.count;i++){
            Image im=blank_remove(blanks.count-1).image;blanks.trimmed+=!!im.storage;drop_image(&im);blanks.dropped++;
        }
        blanks.low++;return;
    }
    if(blanks.cooldown){blanks.cooldown--;return;}
    if(f->uploads||f->compiled||f->transfers>1){blanks.paused++;return;}
    uint64_t cost=thread_time()-f->cpu;
    unsigned count=blank_quota(cost);
    if(!count){blanks.paused++;return;}
    for(unsigned j=0;j<count;j++){
        if(j&&thread_time()-f->cpu>=11500000ull)break;
        int w=0,n=0;
        if(!blank_pick(&w,&n)){
            if(!j&&cost<11500000&&!(blanks.ticks%3))blank_upgrade();
            break;
        }
        Template slot=new_template(w,w,n,VK_FORMAT_R8G8B8A8_UNORM,blank_usage(n),1);
        if(!slot.image.img||!gap_prepare(&slot)){blanks.failed++;blanks.cooldown=24;return;}
        blank_add(slot);
    }
}
static void blank_close(void){
    unsigned total=0,unused=0;
    while(blanks.count){
        Image im=blank_remove(blanks.count-1).image;unused+=!!im.storage;drop_image(&im);total++;
    }
    ASSERT(!blanks.held&&!blanks.bytes&&blanks.prepared==blanks.served_bound+blanks.trimmed+unused);
    ASSERT(!images.later&&blanks.finished<=blanks.trials&&blanks.finished<=blanks.prepared);
    if(blanks.refill&&gpu.diagnostic)
        fprintf(stderr,"VK revisit tried=%u ready=%u\n",blanks.trials,blanks.finished);
    if(blanks.enabled&&gpu.diagnostic)
        fprintf(stderr,"VK prebound made=%u hits=%u unused=%u trimmed=%u full=%u bytes=%u\n",
            blanks.prepared,blanks.served_bound,unused,blanks.trimmed,blanks.full,blanks.high);
    ASSERT(blanks.made==blanks.served+blanks.dropped+total);
    ASSERT(!blanks.mip_live&&blanks.mip_hits<=blanks.mip_bound&&blanks.mip_bound<=blanks.prepared);
    if(blanks.mip&&gpu.diagnostic)
        fprintf(stderr,"VK miptools made=%u served=%u\n",blanks.mip_bound,blanks.mip_hits);
    if(blanks.ages)ASSERT(fclose(blanks.ages)==0);
    for(unsigned i=0;i<BLANK_BANDS;i++)for(unsigned m=0;m<BLANK_LEVELS;m++){
        BlankShape s=blanks.shape[i][m];
        ASSERT(!s.ready);
        if(gpu.diagnostic&&blanks.enabled&&(s.demand||s.hit||s.miss))
            fprintf(stderr,"VK provision size=%u levels=%u seen=%u hit=%u miss=%u\n",32u<<i,m+1,s.demand,s.hit,s.miss);
    }
    if(blanks.enabled&&gpu.diagnostic)
        fprintf(stderr,"VK handles made=%u hits=%u missed=%u dropped=%u unused=%u peak=%u groups=%u bulk=%u high=%u low=%u busy=%u failed=%u\n",
            blanks.made,blanks.served,blanks.missing,blanks.dropped,total,blanks.peak,blanks.bursts,blanks.burst_hits,blanks.burst_peak,
            blanks.low,blanks.paused,blanks.failed);
    memset(&blanks,0,sizeof(blanks));
}
