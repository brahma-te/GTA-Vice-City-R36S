/* Upload all supplied mip levels. Only RGB render textures use an alpha-one
 * view for sampling. The attachment view is left unswizzled. */
#pragma once
#include "cold_cache.h"
enum { MAX_MIP=14, DESC_SIZE=4096, SAMPLER_LIMIT=256 };
typedef struct {
    VkBuffer buffer;
    VkDeviceSize offset;
    int w,h;
    struct TransferBlock *owner;
    unsigned born;
    ColdLevel cold;
} Level;
typedef struct { uint16_t min,mag,s,t,max; } Filter;
typedef struct Texture {
    Image image;
    VkImageView sample;
    uint32_t serial,content;
    Filter filter;
    uint16_t sampler,flags,original;
    int width,height,levels,rgb;
    VkImageLayout layout;
    Level *pending;
    unsigned last_copy,last_src,last_frame,sampled_in;
} Texture;
/* At most one GL texture can be represented by a deferred screen
 * snapshot. The other image is available for the next scene. Render and
 * consume on the same queue. Neither the presentation target nor any
 * texture owned by the game is used as scratch space. */
static struct {
    Texture bank[2],*owner,*sample;
    unsigned active,pending,saved,last,primed;
    unsigned scenes,post,restored,discarded,materialized,deleted,recorded;
    unsigned misses[6],no_texture,no_lookup,no_coords,view;
} snapshot;
static struct {
    Texture *pending;
    unsigned slot,wrote,scenes,requests,completed,restored,cancelled,idle;
} tile_post;
static inline void snapshot_reset(Texture *t){
    if(t==tile_post.pending){tile_post.pending=NULL;tile_post.cancelled++;}
    if(t==snapshot.owner){
        ASSERT(!snapshot.sample);
        snapshot.owner=NULL;snapshot.deleted++;
    }
}
#include "transfer.h"
#include "original.h"
#include "templates.h"
typedef struct { unsigned color,depth; } Target;
typedef struct { uint64_t a,b,c,d; unsigned used; VkDescriptorSet set; } Descriptor;
typedef struct { unsigned rev,offset,count;uint16_t lowest,highest; } SetBounds;
static struct {
    unsigned slots,count,offset,last,active,mode;
    unsigned lengths[4];
    unsigned ids[4],split[4];
    SetBounds bounds[8192];
} group;
/* The multi-texture shader chooses a sampler per primitive and needs
 * explicit gradients. Large single-material draws can use the original
 * simpler shader. Avoid another pipeline switch for tiny singletons. */
static inline int group_path(unsigned n,unsigned count,unsigned mode,unsigned threshold){
    if(n>1)return 1;
    return mode==2&&(!threshold||count<threshold);
}
static struct {
    Texture table[MAX_OBJECT],white,feedback[RING_SIZE],*alias;
    uint32_t *decoded;
    unsigned capacity,keep_blocks,bc_levels;
    unsigned pending[MAX_OBJECT],npending,serial;
    unsigned char listed[MAX_OBJECT];
    struct { Filter key; VkSampler handle; } samplers[SAMPLER_LIMIT];
    unsigned n_samplers;
    Target fbo[MAX_FBO];
    Image depth[MAX_FBO];
    unsigned rb;
    struct {
        VkDescriptorPool pool;
        Descriptor entries[DESC_SIZE];
    } descriptors[RING_SIZE];
} tex;
static inline Texture *get_texture(void){
    GLuint id=state.texture[state.texture_unit];
    ASSERT(id<MAX_OBJECT);
    return tex.table+id;
}
static inline void filter_init(Texture *t){
    if(!t->filter.mag)t->filter=(Filter){GL_NEAREST_MIPMAP_LINEAR,GL_LINEAR,GL_REPEAT,GL_REPEAT,1000};
}
static void texture_reset(Texture *t){
    if(snapshot.owner==t||tile_post.pending==t)snapshot_reset(t);
    forget_original(t,0);
    retire_image(t->image);
    if(t->sample && t->sample!=t->image.view){
        Image tmp={.view=t->sample};
        Retire *r=malloc(sizeof(*r));ASSERT(r);
        *r=(Retire){gpu.current->retired,tmp};gpu.current->retired=r;
    }
    clear_levels(t);
    Filter f=t->filter;
    *t=(Texture){.filter=f};
}
static void texture_bind(GLenum target,GLuint id){
    ASSERT(id<MAX_OBJECT && target==GL_TEXTURE_2D);
    state.texture[state.texture_unit]=id;
    filter_init(&tex.table[id]);
}
static void texture_delete(GLsizei n,const GLuint *ids){
    for(int i=0;i<n;i++){
        unsigned id=ids[i];ASSERT(id<MAX_OBJECT);if(!id)continue;
        for(int j=0;j<MAX_UNITS;j++)if(state.texture[j]==id)state.texture[j]=0;
        texture_reset(tex.table+id);
        tex.table[id].filter=(Filter){0};
    }
}
static void texture_param(GLenum target,GLenum name,GLint value){
    ASSERT(target==GL_TEXTURE_2D);
    Texture *t=get_texture();filter_init(t);
    switch(name){
        case GL_TEXTURE_MIN_FILTER:t->filter.min=value;break;
        case GL_TEXTURE_MAG_FILTER:t->filter.mag=value;break;
        case GL_TEXTURE_WRAP_S:t->filter.s=value;break;
        case GL_TEXTURE_WRAP_T:t->filter.t=value;break;
        case GL_TEXTURE_MAX_LEVEL:t->filter.max=value;break;
        case GL_TEXTURE_BASE_LEVEL:ASSERT(!value);break;
        default:fail("texture param %x=%x",name,value);
    }
    t->sampler=0;
}
/* A port may allocate an empty base, then replace it with actual
 * bytes before a draw. The active list contains IDs, never pointers,
 * so only one entry per ID is needed even when it is redefined. */
static inline void enqueue_texture(unsigned id){
    ASSERT(id<MAX_OBJECT);
    if(tex.listed[id])return;
    ASSERT(tex.npending<MAX_OBJECT);
    tex.listed[id]=1;
    tex.pending[tex.npending++]=id;
}
static void restore_mips(Texture *t,unsigned keep){
    uint64_t start=gpu.diagnostic?ticks():0;
    for(int i=0;i<t->levels;i++){
        Level *p=t->pending+i;
        if(!p->cold.data)continue;
        ASSERT(!p->buffer&&!p->owner&&p->w>0&&p->h>0);
        unsigned n=(unsigned)p->w*p->h*4u;
        void *dst=stage_data(n,&p->buffer,&p->offset);
        write_level(&p->cold,n,dst);
        if(!keep)cold_release(&p->cold,1);
    }
    if(gpu.diagnostic)cold.reading+=ticks()-start;
}
static Level *prepare_level(Texture *t,int level,int w,int h,int rgb){
    ASSERT(level>=0&&level<MAX_MIP&&w>0&&h>0&&w<=4096&&h<=4096);
    if(level==0){
        texture_reset(t);
        filter_init(t);
        t->width=w;t->height=h;t->rgb=rgb;
        t->pending=calloc(MAX_MIP,sizeof(Level));ASSERT(t->pending);
        if(t!=&tex.white)enqueue_texture((unsigned)(t-tex.table));
    }
    ASSERT(t->pending&&t->rgb==rgb);
    if(level+1>t->levels)t->levels=level+1;
    Level *p=&t->pending[level];
    remove_level(p);
    *p=(Level){.w=w,.h=h,.born=gpu.index};
    return p;
}
static void define_level(Texture *t,int level,int w,int h,int rgb,const void *pixels){
    Level *p=prepare_level(t,level,w,h,rgb);
    if(!pixels)return;
    unsigned bytes=w*h*4;
    if(level==0){
        if(cold_start(bytes,rgb,transfer.playing)&&cold_store(&p->cold,pixels,bytes,1))return;
    }else if(t->pending[0].cold.data){
        if(cold_store(&p->cold,pixels,bytes,0))return;
        /* Falling back must move all earlier mips to this frame. No
         * ordinary staging buffer may outlive the frame that owns it. */
        restore_mips(t,0);
        enqueue_texture((unsigned)(t-tex.table));
    }
    int defer=level?t->pending->owner!=NULL:can_defer(t,bytes,pixels);
    uint8_t *dest=defer?reserve_level(bytes,p):stage_data(bytes,&p->buffer,&p->offset);
    if(!rgb)memcpy(dest,pixels,w*h*4);
    else{
        unsigned stride=(w*3u+state.alignment-1u)&~(state.alignment-1u);
        for(int y=0;y<h;y++){
            const uint8_t *src=(const uint8_t*)pixels+y*stride;
            for(int x=0;x<w;x++){
                dest[0]=src[0];dest[1]=src[1];dest[2]=src[2];dest[3]=255;
                dest+=4;src+=3;
            }
        }
    }
}
static void texture_data(GLenum target,GLint level,GLint internal,GLsizei w,GLsizei h,GLint border,GLenum format,GLenum type,const void *pixels){
    ASSERT(target==GL_TEXTURE_2D&&!border&&type==GL_UNSIGNED_BYTE);
    ASSERT((format==GL_RGB||format==GL_RGBA)&&(internal==GL_RGB||internal==GL_RGBA||internal==GL_RGBA8||internal==GL_RGB8));
    define_level(get_texture(),level,w,h,format==GL_RGB,pixels);
}
/* The queue passes owned blocks to the renderer. Keep original blocks
 * through first use if possible. A capacity miss is an immediate RGBA
 * conversion, just like a direct upload, including the remaining mips. */
static uint32_t *expand_level(unsigned code,unsigned w,unsigned h,const void *p,unsigned n){
    unsigned pixels=w*h;
    if(tex.capacity<pixels){
        uint32_t *a=realloc(tex.decoded,pixels*4u);ASSERT(a);
        tex.decoded=a;tex.capacity=pixels;
    }
    ASSERT(unpack_blocks(code,w,h,p,n,tex.decoded,tex.capacity));
    return tex.decoded;
}
static void texture_blocks(GLenum target,GLint level,GLenum code,GLsizei w,GLsizei h,GLint border,GLsizei n,const void *pixels){
    unsigned expected=block_size(code,w,h);
    ASSERT(expected&&target==GL_TEXTURE_2D&&!border&&n>=0&&(!pixels||(unsigned)n==expected));
    ASSERT(level>=0&&level<MAX_MIP);
    Texture *t=get_texture();
    tex.bc_levels++;
    int keep=tex.keep_blocks&&pixels&&(level==0||(t->pending&&t->pending[0].cold.data));
    const uint32_t *plain=NULL;
    if(gpu.verify&&pixels)plain=expand_level(code,w,h,pixels,n);
    if(keep){
        Level *p=prepare_level(t,level,w,h,0);
        if(cold_blocks(&p->cold,pixels,code,w,h,n)){
            if(gpu.verify)ASSERT(!memcmp(cold_bytes(&p->cold,w*h*4),plain,(size_t)w*h*4));
        }else keep=0;
    }
    if(!keep){
        if(pixels&&!plain)plain=expand_level(code,w,h,pixels,n);
        define_level(t,level,w,h,0,plain);
    }
    if(gpu.verify){
        ASSERT(state.alignment>0&&!(w*4%state.alignment));
        glTexImage2D(target,level,GL_RGBA,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,plain);
    }
}
/* Each accepted level is fully defined in a single staging buffer.
 * Uninitialized levels, mixed sources and unusual dimensions take the
 * original path, including its clears and validation. */
static inline int queue_texture_copy(VkCommandBuffer cmd,const Texture *t){
    if(!copy_set.enabled)return 0;
    ASSERT(t->levels>0&&t->levels<=MAX_MIP&&t->image.levels==t->levels);
    const Level *p=t->pending;
    VkBuffer source=p->buffer;
    if(source){
        VkBufferImageCopy spans[MAX_MIP];
        int i=0;
        for(;i<t->levels;i++){
            int w=t->width>>i,h=t->height>>i;
            if(!w)w=1;
            if(!h)h=1;
            if(p[i].buffer!=source||p[i].w!=w||p[i].h!=h)break;
            spans[i]=(VkBufferImageCopy){.bufferOffset=p[i].offset,
                .imageSubresource={ASPECT_C,i,0,1},.imageExtent={w,h,1}};
        }
        if(i==t->levels){
            append_copy(cmd,t->image.img,source,(unsigned)i,spans);
            return 1;
        }
    }
    flush_copy_set(cmd);copy_set.rest++;
    return 0;
}
static void record_texture_copy(VkCommandBuffer cmd,Texture *t);
static void realize(Texture *t){
    int replay=t->original&&!t->sample;
    if(replay)forget_original(t,1);
    if(!t->pending)return;
    uint64_t before=blanks.ages?thread_time():0;
    unsigned born=t->pending->born,cold_input=!!t->pending->cold.data;
    unsigned save=replay?0:keep_cost(t);
    if(t->pending[0].cold.data)restore_mips(t,save);
    if(replay){
        ASSERT(cold.expanded>=(unsigned)t->levels);
        cold.expanded-=t->levels;
        cold.replayed+=t->levels;
    }
    RenderFrame *f=gpu.current; VkCommandBuffer cmd=f->upload;
    if(t->pending->owner){
        transfer.completed++;
        if(!transfer.planned)transfer.forced++;
        if(gpu.index-t->pending->born>=BURST_AGE)transfer.expired++;
        for(int i=0;i<t->levels;i++){
            Level *p=t->pending+i;
            if(p->owner)f->uploads+=p->w*p->h*4;
        }
    }
    uint64_t decoded=blanks.ages?thread_time():0;
    Template slot={0};
    if(!t->rgb&&blank_take(t->width,t->height,t->levels,&slot))
        t->image=slot.image.storage?slot.image:bind_template(slot,ASPECT_C);
    else t->image=make_image(t->width,t->height,t->levels,VK_FORMAT_R8G8B8A8_UNORM,blank_usage(t->levels),ASPECT_C);
    t->serial=++tex.serial;t->sample=t->image.view;
    if(t->rgb){
        VkImageViewCreateInfo vi={INFO(IMAGE_VIEW_CREATE_INFO),.image=t->image.img,.viewType=VK_IMAGE_VIEW_TYPE_2D,
            .format=t->image.fmt,.components={.a=VK_COMPONENT_SWIZZLE_ONE},.subresourceRange={ASPECT_C,0,t->levels,0,1}};
        OK(vkCreateImageView(vk.dev,&vi,NULL,&t->sample));
    }
    uint64_t bound=blanks.ages?thread_time():0;
    if(!queue_texture_copy(cmd,t))record_texture_copy(cmd,t);
    if(blanks.ages){
        uint64_t end=thread_time();
        ASSERT(before<=decoded&&decoded<=bound&&bound<=end);
        fprintf(blanks.ages,"%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
            gpu.index,born,(unsigned)t->width,(unsigned)t->height,(unsigned)t->levels,cold_input,
            (unsigned)replay,!!slot.image.img,!!slot.image.storage,(unsigned)((decoded-before)/1000),
            (unsigned)((bound-decoded)/1000),(unsigned)((end-bound)/1000),gpu.current->draws);
    }
    t->layout=TEX_LAYOUT; f->transfers++;
    if(save)keep_original(t,save);
    else clear_levels(t);
}
static void record_texture_copy(VkCommandBuffer cmd,Texture *t){
    layout(cmd,&t->image,ASPECT_C,VK_IMAGE_LAYOUT_UNDEFINED,DST_LAYOUT,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,0,
        STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT);
    VkBufferImageCopy spans[MAX_MIP];
    VkBuffer current=VK_NULL_HANDLE;
    int count=0;
    for(int i=0;i<t->levels;i++){
        Level *p=t->pending+i;
        int w=t->width>>i,h=t->height>>i;
        if(!w)w=1;
        if(!h)h=1;
        if(p->w && (p->w!=w||p->h!=h))fail("level %d %dx%d expected %dx%d",i,p->w,p->h,w,h);
        if(!p->buffer){
            VkImageSubresourceRange range={ASPECT_C,i,1,0,1};
            VkClearColorValue clear={{0,0,0,t->rgb?1.0f:0.0f}};
            vkCmdClearColorImage(cmd,t->image.img,DST_LAYOUT,&clear,1,&range);
            continue;
        }
        if(count&&current!=p->buffer){
            vkCmdCopyBufferToImage(cmd,current,t->image.img,DST_LAYOUT,count,spans);count=0;
        }
        current=p->buffer;
        spans[count++]=(VkBufferImageCopy){.bufferOffset=p->offset,.imageSubresource={ASPECT_C,i,0,1},.imageExtent={w,h,1}};
    }
    if(count)vkCmdCopyBufferToImage(cmd,current,t->image.img,DST_LAYOUT,count,spans);
    layout(cmd,&t->image,ASPECT_C,DST_LAYOUT,TEX_LAYOUT,STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT,
        STAGE_FS,VK_ACCESS_SHADER_READ_BIT);
}
static void finish_transfers(void){
    RenderFrame *f=gpu.current;
    transfer.playing=gameplay(f);
    unsigned retained=0;
    transfer.planned=1;
    for(unsigned i=0;i<tex.npending;i++){
        unsigned id=tex.pending[i];
        Texture *t=&tex.table[id];
        if(t->pending&&t->pending[0].cold.data){
            if(blanks.enabled&&!t->rgb)blank_note(t->width,t->height,t->levels);
            tex.listed[id]=0;
            continue;
        }
        if(postpone(t,f->uploads,gpu.index)&&tex.npending<MAX_OBJECT/2){
            tex.pending[retained++]=id;
            if(t->pending->born==gpu.index)transfer.retained++;
        }else{tex.listed[id]=0;realize(t);}
    }
    transfer.planned=0;
    tex.npending=retained;
    if(originals.enabled&&transfer.playing)recycle_images();
    blank_fill(f);
}
static void realize_all(void){
    for(unsigned i=0;i<tex.npending;i++){
        unsigned id=tex.pending[i];tex.listed[id]=0;realize(tex.table+id);
    }
    tex.npending=0;
}
static VkSamplerAddressMode sampler_mode(unsigned code){
    switch(code){
        case GL_REPEAT:return VK_SAMPLER_ADDRESS_MODE_REPEAT;
        case GL_CLAMP_TO_EDGE:return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        case GL_MIRRORED_REPEAT:return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        default:fail("wrap %x",code);
    }
}
/* An explicit zero level is equivalent only when minification and
 * magnification agree, and the sampler can never address any higher
 * level. All other surfaces retain their original gradient lookups. */
static inline int one_level(Filter k,int levels){
    if(levels<1)return 0;
    if(k.min==GL_NEAREST||k.min==GL_LINEAR)return k.min==k.mag;
    if(k.max&&levels>1)return 0;
    if(k.min==GL_NEAREST_MIPMAP_NEAREST||k.min==GL_NEAREST_MIPMAP_LINEAR)return k.mag==GL_NEAREST;
    if(k.min==GL_LINEAR_MIPMAP_NEAREST||k.min==GL_LINEAR_MIPMAP_LINEAR)return k.mag==GL_LINEAR;
    return 0;
}
static inline int fixed_level(void){
    if(!group.active||!group.slots)return 0;
    for(unsigned i=0;i<group.slots;i++){
        const Texture *t=tex.table+group.ids[i];
        if(!one_level(t->filter,t->levels))return 0;
    }
    return 1;
}
static inline unsigned sampler_for(Texture *t){
    if(t->sampler)return t->sampler;
    Filter k=t->filter;
    int mips=k.min>=GL_NEAREST_MIPMAP_NEAREST&&k.min<=GL_LINEAR_MIPMAP_LINEAR;
    if(!mips)k.max=0;
    else if(k.max>=t->levels)k.max=t->levels-1;
    for(unsigned i=1;i<=tex.n_samplers;i++){
        if(!memcmp(&tex.samplers[i].key,&k,sizeof(k))){t->sampler=i;return i;}
    }
    unsigned i=++tex.n_samplers;ASSERT(i<SAMPLER_LIMIT);
    VkSamplerCreateInfo ci={INFO(SAMPLER_CREATE_INFO),.magFilter=k.mag==GL_LINEAR?VK_FILTER_LINEAR:VK_FILTER_NEAREST,
        .minFilter=(k.min==GL_LINEAR||k.min==GL_LINEAR_MIPMAP_NEAREST||k.min==GL_LINEAR_MIPMAP_LINEAR)?VK_FILTER_LINEAR:VK_FILTER_NEAREST,
        .mipmapMode=(k.min==GL_LINEAR_MIPMAP_LINEAR||k.min==GL_NEAREST_MIPMAP_LINEAR)?VK_SAMPLER_MIPMAP_MODE_LINEAR:VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU=sampler_mode(k.s),.addressModeV=sampler_mode(k.t),.addressModeW=VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .minLod=0,.maxLod=k.max,.maxAnisotropy=1.0f};
    OK(vkCreateSampler(vk.dev,&ci,NULL,&tex.samplers[i].handle));
    tex.samplers[i].key=k;t->sampler=i;return i;
}
static inline Texture *sampled(unsigned i){
    Program *p=state.program;
    if(!group.active&&(i>=sizeof(p->unit)||!(p->samplers&(1u<<i))))return &tex.white;
    if(group.active&&i>=group.slots)return &tex.white;
    unsigned id=group.active?group.ids[i]:state.texture[p->unit[i]];
    Texture *t=tex.table+id;
    if(t->pending||(!t->sample&&t->original))realize(t);
    if(!t->sample){
        if(id)fail("unassigned texture %u on %u",id,p->id);
        return &tex.white;
    }
    if(t==tex.alias){
        Texture *stable=tex.feedback+gpu.index%RING_SIZE;
        ASSERT(state.framebuffer&&id==tex.fbo[state.framebuffer].color&&stable->layout==TEX_LAYOUT);
        stable->filter=t->filter;stable->sampler=t->sampler;
        return stable;
    }
    if(gpu.fuse)t->sampled_in=gpu.index+1;
    if(snapshot.sample&&t==snapshot.owner){
        Texture *source=snapshot.sample;
        ASSERT(source->layout==TEX_LAYOUT&&source->sample);
        source->filter=t->filter;source->sampler=t->sampler;
        return source;
    }
    ASSERT(t!=snapshot.owner);
    if(t->layout!=TEX_LAYOUT)fail("unexpected texture %u layout %d pass %u program %u attachment %u",id,t->layout,state.framebuffer,p->id,tex.fbo[state.framebuffer].color);
    return t;
}
static inline VkDescriptorSet lookup_set(void){
    RenderFrame *f=gpu.current;
    Texture *a=sampled(0),*b=sampled(1);
    uint64_t ka=((uint64_t)a->serial<<8)|sampler_for(a);
    uint64_t kb=((uint64_t)b->serial<<8)|sampler_for(b);
    Texture *c=&tex.white,*d4=&tex.white;
    uint64_t kc=0,kd=0;
    if(group.active){
        c=sampled(2);d4=sampled(3);
        kc=((uint64_t)c->serial<<8)|sampler_for(c);
        kd=((uint64_t)d4->serial<<8)|sampler_for(d4);
    }
    unsigned key=(unsigned)((ka*UINT64_C(0x9e3779b97f4a7c15))^(kb*UINT64_C(0xc2b2ae3d27d4eb4f)))>>20;
    if(group.active)key^=(uint32_t)((kc*1664525u+kd*22695477u)>>20)&(DESC_SIZE-1);
    unsigned current=gpu.index+1;
    unsigned slot=f-gpu.frames;
    Descriptor *table=tex.descriptors[slot].entries;
    Descriptor *d=NULL;
    for(unsigned i=0;i<DESC_SIZE;i++){
        Descriptor *test=table+((key+i)&(DESC_SIZE-1));
        if(test->a==ka&&test->b==kb&&test->c==kc&&test->d==kd){test->used=current;return test->set;}
        if(test->used!=current && (!d||d->used>test->used))d=test;
        if(!test->used || (i>=5 && d))break;
    }
    ASSERT(d);d->a=ka;d->b=kb;d->c=kc;d->d=kd;d->used=current;
    if(!d->set){
        VkDescriptorSetAllocateInfo ai={INFO(DESCRIPTOR_SET_ALLOCATE_INFO),.descriptorPool=tex.descriptors[slot].pool,
            .descriptorSetCount=1,.pSetLayouts=&gpu.descriptors};
        OK(vkAllocateDescriptorSets(vk.dev,&ai,&d->set));
    }
    VkDescriptorBufferInfo bi={gpu.ring.buf,0,MAX_CONSTANT};
    VkDescriptorImageInfo images[4]={{tex.samplers[a->sampler].handle,a->sample,TEX_LAYOUT},
                                      {tex.samplers[b->sampler].handle,b->sample,TEX_LAYOUT},
                                      {tex.samplers[c->sampler].handle,c->sample,TEX_LAYOUT},
                                      {tex.samplers[d4->sampler].handle,d4->sample,TEX_LAYOUT}};
    VkWriteDescriptorSet writes[2]={
        {INFO(WRITE_DESCRIPTOR_SET),.dstSet=d->set,.dstBinding=0,.descriptorCount=1,
            .descriptorType=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,.pBufferInfo=&bi},
        {INFO(WRITE_DESCRIPTOR_SET),.dstSet=d->set,.dstBinding=1,.descriptorCount=gpu.grouped?4:2,
            .descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,.pImageInfo=images}
    };
    vkUpdateDescriptorSets(vk.dev,2,writes,0,NULL);
    f->sets++;
    return d->set;
}
static void texture_init(void){
    const char *mode=getenv("VKT_COLD");
    if(mode&&(!strcmp(mode,"1")||!strcmp(mode,"2")))cold_open(mode[0]-'0');
    transfer.enabled=getenv("VKT_STREAM")!=NULL;
    const char *bc=getenv("VKT_S3TC");
    tex.keep_blocks=bc&&!strcmp(bc,"2")&&cold.mode;
    blanks.enabled=tex.keep_blocks&&images.enabled==2&&getenv("VKT_PREBOUND");
    blanks.mip=blanks.enabled&&getenv("VKT_PREFILL_MIPS");
    blanks.refill=blanks.mip&&getenv("VKT_REFILL")!=NULL;
    if(blanks.mip&&gpu.diagnostic&&!gpu.verify){
        blanks.ages=fopen("image-ages.csv","wx");ASSERT(blanks.ages);
        fprintf(blanks.ages,"frame,birth,w,h,levels,cold,reused,prepared,bound,restore_us,create_us,copy_us,draws\n");
    }
    originals.enabled=tex.keep_blocks&&gpu.fuse&&getenv("VKT_RECYCLE")!=NULL;
    for(int i=0;i<RING_SIZE;i++){
        VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,DESC_SIZE},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,(gpu.grouped?4:2)*DESC_SIZE}};
        VkDescriptorPoolCreateInfo ci={INFO(DESCRIPTOR_POOL_CREATE_INFO),.maxSets=DESC_SIZE,.poolSizeCount=2,.pPoolSizes=sizes};
        OK(vkCreateDescriptorPool(vk.dev,&ci,NULL,&tex.descriptors[i].pool));
    }
    uint32_t white=~0u;
    define_level(&tex.white,0,1,1,0,&white);
    realize(&tex.white);sampler_for(&tex.white);
}
static void texture_close(void){
    blank_close();
    for(unsigned i=0;i<RING_SIZE;i++)vkDestroyDescriptorPool(vk.dev,tex.descriptors[i].pool,NULL);
    for(unsigned i=0;i<MAX_OBJECT;i++){
        Texture *t=tex.table+i;
        if(t->sample&&t->sample!=t->image.view)vkDestroyImageView(vk.dev,t->sample,NULL);
        if(t->image.img)drop_image(&t->image);
        forget_original(t,0);
        clear_levels(t);
    }
    for(unsigned i=0;i<MAX_FBO;i++)if(tex.depth[i].img)drop_image(tex.depth+i);
    for(unsigned i=1;i<=tex.n_samplers;i++)vkDestroySampler(vk.dev,tex.samplers[i].handle,NULL);
    for(unsigned i=0;i<RING_SIZE;i++){
        Texture *t=tex.feedback+i;
        if(t->sample&&t->sample!=t->image.view)vkDestroyImageView(vk.dev,t->sample,NULL);
        if(t->image.img)drop_image(&t->image);
    }
    if(gpu.diagnostic&&tex.bc_levels)
        fprintf(stderr,"VK compressed levels=%u keep=%u\n",tex.bc_levels,tex.keep_blocks);
    free(tex.decoded);
    drop_image(&tex.white.image);transfer_stop();
    ASSERT(originals.repeated==cold.replayed);original_close();cold_close();
    memset(&tex,0,sizeof(tex));memset(&group,0,sizeof(group));
}
