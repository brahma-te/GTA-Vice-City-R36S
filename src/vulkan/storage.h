#pragma once
/* Only optimal-tiled, non-external images use these blocks. Image ranges
 * never overlap and their lifetime extends to drop_image(), after the slot
 * fence. The application still owns all texture bytes and mip levels. */
enum { IMAGE_BLOCK=2*1024*1024, POOLED_LIMIT=IMAGE_BLOCK/4 };
typedef struct ImageSpace ImageSpace;
typedef struct Slice {
    struct Slice *prev,*next;
    ImageSpace *block;
    VkDeviceSize offset,size;
} Slice;
struct ImageSpace {
    ImageSpace *next;
    Slice *used;
    VkDeviceMemory memory;
    VkDeviceSize filled;
    unsigned type;
};
static struct {
    ImageSpace *head,*later;
    unsigned enabled,allocations,blocks,requests,peak_blocks,peak_count,count,fallback;
    VkDeviceSize size,peak;
} images;
static inline void image_pool_begin(void){
    images.enabled=getenv("VKT_POOL")?(unsigned)atoi(getenv("VKT_POOL")):0;
    ASSERT(images.enabled<=2);
}
/* Keep ranges sorted. A gap automatically becomes reusable as soon as
 * the owner is retired. Align even on a completely fragmented block. */
static int image_place(ImageSpace *b,Slice *s,VkDeviceSize size,VkDeviceSize alignment){
    if(size>IMAGE_BLOCK-b->filled)return 0;
    ASSERT(size>0&&alignment&&!(alignment&(alignment-1)));
    VkDeviceSize off=0;
    Slice *at=b->used,*prev=NULL;
    while(at){
        if(off<=at->offset&&size<=at->offset-off)break;
        off=(at->offset+at->size+alignment-1)&~(alignment-1);
        if(off>IMAGE_BLOCK||size>IMAGE_BLOCK-off)return 0;
        prev=at;at=at->next;
    }
    *s=(Slice){prev,at,b,off,size};
    if(at)at->prev=s;
    if(prev)prev->next=s;
    else b->used=s;
    b->filled+=size;
    return 1;
}
static void image_unlink(Slice *s){
    ImageSpace *b=s->block;
    ASSERT(b&&b->filled>=s->size);
    if(s->prev)s->prev->next=s->next;
    else{ASSERT(b->used==s);b->used=s->next;}
    if(s->next)s->next->prev=s->prev;
    b->filled-=s->size;
}
static void image_account(Slice *s){
    ASSERT(s&&s->block&&s->size);
    images.size+=s->size;images.requests++;images.count++;
    if(images.peak<images.size)images.peak=images.size;
    if(images.peak_count<images.count)images.peak_count=images.count;
}
/* Let ordinary images consume other existing holes first. A block
 * with prepared views remains available before allocating any new
 * memory. Never keep or dereference a pointer to a released block. */
static ImageSpace *image_existing(ImageSpace *first,ImageSpace *later,Slice *s,
                                  uint32_t type,VkDeviceSize bytes,VkDeviceSize align){
    ImageSpace *deferred=NULL;
    for(ImageSpace *b=first;b;b=b->next){
        if(b->type!=type)continue;
        if(b==later){deferred=b;continue;}
        if(image_place(b,s,bytes,align))return b;
    }
    if(deferred&&image_place(deferred,s,bytes,align))return deferred;
    return NULL;
}
static Slice *image_find(VkMemoryRequirements r){
    if(!images.enabled||r.size>POOLED_LIMIT||r.alignment>IMAGE_BLOCK)return NULL;
    uint32_t type=memory_type(r.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    Slice *s=malloc(sizeof(*s));ASSERT(s);
    ImageSpace *b=image_existing(images.head,images.later,s,type,r.size,r.alignment);
    if(!b){
        b=calloc(1,sizeof(*b));ASSERT(b);
        VkMemoryAllocateInfo ai={INFO(MEMORY_ALLOCATE_INFO),.allocationSize=IMAGE_BLOCK,.memoryTypeIndex=type};
        VkResult ret=vkAllocateMemory(vk.dev,&ai,NULL,&b->memory);
        if(ret==VK_ERROR_OUT_OF_DEVICE_MEMORY||ret==VK_ERROR_OUT_OF_HOST_MEMORY){
            images.fallback++;free(b);free(s);return NULL;
        }
        OK(ret);
        b->type=type;b->next=images.head;images.head=b;
        images.allocations++;images.blocks++;
        if(images.peak_blocks<images.blocks)images.peak_blocks=images.blocks;
        ASSERT(image_place(b,s,r.size,r.alignment));
    }
    image_account(s);
    return s;
}
static void image_release(Slice *s){
    ImageSpace *b=s->block;
    ASSERT(images.count&&images.size>=s->size);
    images.size-=s->size;images.count--;
    image_unlink(s);free(s);
    if(b->used)return;
    ASSERT(!b->filled&&images.blocks&&b!=images.later);
    ImageSpace **at=&images.head;
    while(*at!=b){ASSERT(*at);at=&(*at)->next;}
    *at=b->next;images.blocks--;
    vkFreeMemory(vk.dev,b->memory,NULL);free(b);
}
static inline void image_pool_end(void){
    ASSERT(!images.head&&!images.later&&!images.blocks&&!images.count&&!images.size);
    if(images.enabled)fprintf(stderr,"VK image pools requests=%u allocations=%u live_peak=%u blocks_peak=%u bytes_peak=%llu fallback=%u\n",
        images.requests,images.allocations,images.peak_count,images.peak_blocks,(unsigned long long)images.peak,images.fallback);
    memset(&images,0,sizeof(images));
}
