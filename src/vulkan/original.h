#pragma once
/* The upload thread owns the original BC blocks. If the texture is cold
 * for a long time we may retire its RGBA allocation on the ordinary
 * fence. The next use rebuilds it from the exact same complete payload.
 * One demotion per definition bounds decoding even on a repeated route. */
enum { KEEP_SLOTS=2048, KEEP_BUDGET=20*1024*1024, KEEP_AGE=360,
       KEEP_PRESSURE=54*1024*1024, KEEP_STEPS=20, KEEP_LIMIT=524288 };
typedef struct {
    Texture *owner;
    Level *levels;
    unsigned bytes,raw;
} Original;
static struct {
    Original slots[KEEP_SLOTS];
    unsigned enabled,count,cursor,used,peak,saved,slept,reloaded,repeated;
    uint64_t retired,rebuilt;
} originals;

static unsigned keep_cost(const Texture *t){
    if(!originals.enabled||originals.count>=KEEP_SLOTS||t->original||
       t->rgb||!t->pending||t->levels<1||t->levels>MAX_MIP||
       t->width*t->height<16384||t->content||t->image.img)return 0;
    unsigned size=0;
    for(int i=0;i<t->levels;i++){
        const Level *p=t->pending+i;
        if(p->owner||p->buffer||!p->cold.data||!p->cold.size||!p->cold.code)return 0;
        if(p->cold.size>KEEP_BUDGET-originals.used-size)return 0;
        size+=p->cold.size;
    }
    return size;
}
static void keep_original(Texture *t,unsigned size){
    ASSERT(!t->original&&originals.count<KEEP_SLOTS&&size&&size<=KEEP_BUDGET-originals.used);
    Original *s=originals.slots+originals.count++;
    *s=(Original){.owner=t,.levels=t->pending,.bytes=size};
    for(int i=0;i<t->levels;i++){
        Level *p=s->levels+i;
        ASSERT(!p->owner&&p->cold.data&&p->cold.code);
        p->buffer=VK_NULL_HANDLE;p->offset=0;
        s->raw+=p->cold.raw;
    }
    t->pending=NULL;
    t->original=originals.count;
    originals.saved++;
    originals.used+=size;
    if(originals.peak<originals.used)originals.peak=originals.used;
}
static void forget_original(Texture *t,int reload){
    if(!t->original)return;
    ASSERT(t->original<=originals.count);
    Original *s=originals.slots+t->original-1;
    ASSERT(s->owner==t&&s->levels&&!t->pending&&s->bytes<=originals.used);
    originals.used-=s->bytes;
    if(reload){
        ASSERT(!t->sample&&!t->image.img&&!t->serial);
        t->pending=s->levels;
        originals.reloaded++;originals.rebuilt+=s->raw;
        originals.repeated+=t->levels;
    }else{
        for(int i=0;i<t->levels;i++)cold_release(&s->levels[i].cold,1);
        free(s->levels);
    }
    t->original=0;
    Original *last=&originals.slots[--originals.count];
    if(last!=s){
        *s=*last;
        s->owner->original=1+(unsigned)(s-originals.slots);
    }
    *last=(Original){0};
}
static inline int can_recycle(const Texture *t,unsigned now){
    return t->original&&!t->content&&!t->pending&&t->sampled_in&&
        now-t->sampled_in>=KEEP_AGE&&t->sample&&t->sample==t->image.view&&
        t->image.img&&t->serial&&t->layout==TEX_LAYOUT;
}
static void recycle_images(void){
    if(!originals.count||images.size<KEEP_PRESSURE)return;
    unsigned released=0;
    unsigned steps=originals.count<KEEP_STEPS?originals.count:KEEP_STEPS;
    for(unsigned i=0;i<steps&&released<KEEP_LIMIT;i++){
        if(originals.cursor>=originals.count)originals.cursor=0;
        Original *s=&originals.slots[originals.cursor++];
        Texture *t=s->owner;
        if(!can_recycle(t,gpu.index+1))continue;
        retire_image(t->image);
        t->image=(Image){0};t->sample=VK_NULL_HANDLE;t->serial=0;
        t->layout=VK_IMAGE_LAYOUT_UNDEFINED;
        released+=s->raw;originals.slept++;originals.retired+=s->raw;
    }
}
static void original_close(void){
    ASSERT(!originals.used&&!originals.count&&originals.reloaded<=originals.slept&&
           originals.slept<=originals.saved&&originals.rebuilt<=originals.retired);
    if(originals.enabled&&gpu.diagnostic)
        fprintf(stderr,"VK originals stored=%u retired=%u reloaded=%u levels=%u peak=%u retired_bytes=%llu replay_bytes=%llu\n",
            originals.saved,originals.slept,originals.reloaded,originals.repeated,originals.peak,
            (unsigned long long)originals.retired,(unsigned long long)originals.rebuilt);
    memset(&originals,0,sizeof(originals));
}
