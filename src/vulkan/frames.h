/* Command and host-visible data rings. A submitted slot is not written to
 * again until rendering and presentation have both relinquished it. */
#pragma once
#ifndef VK_RING
#define VK_RING 3
#endif
_Static_assert(VK_RING>=3 && VK_RING<=4,"supported DMA rings");
enum { W=640,H=480,RING_SIZE=VK_RING, MB=1024*1024, FRAME_CAP=4*MB, STAGING_CAP=2*MB, STATIC_CAP=16*MB };
#include "scratch.h"
#define ASPECT_DS (VK_IMAGE_ASPECT_DEPTH_BIT|VK_IMAGE_ASPECT_STENCIL_BIT)
#define ASPECT_C VK_IMAGE_ASPECT_COLOR_BIT
#define STAGE_T VK_PIPELINE_STAGE_TRANSFER_BIT
#define STAGE_FS VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
#define STAGE_CLR VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
#define ACCESS_CLR (VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_COLOR_ATTACHMENT_READ_BIT)
#define DEPTH_TESTS (VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT)
#define DEPTH_RW (VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT)
#define COLOR_LAYOUT VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
#define DEPTH_LAYOUT VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
#define SRC_LAYOUT VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
#define DST_LAYOUT VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
#define TEX_LAYOUT VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
typedef struct Spill {
    struct Spill *next;
    Buffer buffer;
    unsigned offset;
} Spill;
typedef struct Retire {
    struct Retire *next;
    Image old;
} Retire;
typedef struct {
    VkCommandPool pool;
    VkCommandBuffer upload,cmd,prepass,held;
    struct {
        VkCommandBuffer secondary,primary;
        unsigned used,read_depth,read_stencil,checked;
        VkRenderingAttachmentInfo color,depth,stencil;
    } tail;
    unsigned extended,ahead;
    VkFence fence;
    VkQueryPool timestamps;
    Shared target;
    Image depth;
    Buffer staging;
    unsigned submitted,begun,pass,transfers,write_id,pass_id,fused;
    unsigned start,offset,staged,total_pipes,solid,groups,saved,vbind,ibind,feedback,timed;
    unsigned indices,draws,pipes,sets,uploads,copies,no_copy,barriers,bindings,writes;
    uint64_t acquired,cpu,compiled,ended;
    uint64_t send_time;
    Spill *spills;
    Retire *retired;
    GLuint screen;
} RenderFrame;
typedef struct { unsigned max_pending,adaptive,heavy,light,active; } FrameBudget;
/* Keep a shorter queue in menus and light scenes. A busy scene can
 * use the third in-flight slot. Only the producer changes the limit.
 * Use different entry and exit conditions to avoid oscillations. */
static inline unsigned select_ahead(FrameBudget *limit,const RenderFrame *f){
    if(!limit->adaptive)return limit->max_pending;
    int high=f->copies&&(f->indices>=84000||f->draws>=410||f->cpu>=8000000);
    int low=!f->copies||(f->indices<76000&&f->draws<350&&f->cpu<6900000);
    limit->heavy=high?limit->heavy+1:0;
    limit->light=low?limit->light+1:0;
    if(limit->heavy>=2)limit->active=3;
    else if(limit->light>=24)limit->active=2;
    return limit->active;
}
static struct {
    unsigned index,serial,feedback_total;
    Buffer ring;
    RenderFrame frames[RING_SIZE],*current;
    VkDescriptorSetLayout descriptors;
    VkPipelineLayout layout;
    VkPipelineCache cache;
    FILE *stats,*parts;
    int verify,diagnostic,kms,grouped,fuse,fast,align_mesh;
    int reuse;
    unsigned single;
    unsigned long uniform_hits,state_hits,constant_hits;
    unsigned long translation_draws,translation_elements,base_draws,base_elements;
} gpu;
#include "regions.h"
#include "copy_sets.h"
static inline uint64_t thread_time(void){
    struct timespec tp;clock_gettime(CLOCK_THREAD_CPUTIME_ID,&tp);
    return (uint64_t)tp.tv_sec*1000000000+tp.tv_nsec;
}
static void frame_setup(void){
    scratch_start();
    snapshot_enabled=gpu.kms&&getenv("VKT_SNAPSHOT")&&getenv("VKT_LAST_PASS")&&
        getenv("VKT_OVERWRITE")&&snapshot_support();
    if(gpu.diagnostic&&getenv("VKT_SNAPSHOT"))fprintf(stderr,"VK snapshot enabled=%d\n",snapshot_enabled);
    copy_set.enabled=getenv("VKT_COPY_SETS")!=NULL;
    ASSERT(vk.props.limits.minUniformBufferOffsetAlignment<=16 && vk.props.limits.maxUniformBufferRange>=MAX_CONSTANT);
    regions.enabled=!!getenv("VKT_RANGES");
    gpu.ring=make_buffer(region_bytes()+MAX_CONSTANT,
        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_INDEX_BUFFER_BIT|VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,HOST_FLAGS);
    for(unsigned i=0;i<RING_SIZE;i++){
        RenderFrame *f=&gpu.frames[i];
        f->target=share_create(W,H,gpu.kms?VK_FORMAT_B8G8R8A8_UNORM:VK_FORMAT_R8G8B8A8_UNORM);
        f->depth=make_image(W,H,1,vk.depth,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,ASPECT_DS);
        f->staging=make_buffer(local_staging(&scratch),VK_BUFFER_USAGE_TRANSFER_SRC_BIT,HOST_FLAGS);
        f->start=i*FRAME_CAP;
        VkCommandPoolCreateInfo pool={INFO(COMMAND_POOL_CREATE_INFO),.queueFamilyIndex=vk.family,.flags=VK_COMMAND_POOL_CREATE_TRANSIENT_BIT};
        OK(vkCreateCommandPool(vk.dev,&pool,NULL,&f->pool));
        VkCommandBufferAllocateInfo ai={INFO(COMMAND_BUFFER_ALLOCATE_INFO),.commandPool=f->pool,.commandBufferCount=3};
        VkCommandBuffer bufs[3];OK(vkAllocateCommandBuffers(vk.dev,&ai,bufs));
        f->upload=bufs[0];f->cmd=bufs[1];f->prepass=bufs[2];
        if(getenv("VKT_LAST_PASS")){
            ai.level=VK_COMMAND_BUFFER_LEVEL_SECONDARY;ai.commandBufferCount=1;
            OK(vkAllocateCommandBuffers(vk.dev,&ai,&f->tail.secondary));
        }
        VkFenceCreateInfo fi={INFO(FENCE_CREATE_INFO)};
        OK(vkCreateFence(vk.dev,&fi,NULL,&f->fence));
        if(gpu.diagnostic && vk.timestamp_bits){
            VkQueryPoolCreateInfo qi={INFO(QUERY_POOL_CREATE_INFO),.queryType=VK_QUERY_TYPE_TIMESTAMP,.queryCount=4};
            OK(vkCreateQueryPool(vk.dev,&qi,NULL,&f->timestamps));
        }
    }
    VkDescriptorSetLayoutBinding bind[]={
        {0,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,1,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,NULL},
        {1,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,NULL},
        {2,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,NULL},
        {3,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,NULL},
        {4,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,NULL}
    };
    VkDescriptorSetLayoutCreateInfo di={INFO(DESCRIPTOR_SET_LAYOUT_CREATE_INFO),.bindingCount=gpu.grouped?5:3,.pBindings=bind};
    OK(vkCreateDescriptorSetLayout(vk.dev,&di,NULL,&gpu.descriptors));
    VkPushConstantRange segments={VK_SHADER_STAGE_VERTEX_BIT,0,16};
    VkPipelineLayoutCreateInfo li={INFO(PIPELINE_LAYOUT_CREATE_INFO),.setLayoutCount=1,.pSetLayouts=&gpu.descriptors,
        .pushConstantRangeCount=gpu.grouped?1:0,.pPushConstantRanges=&segments};
    OK(vkCreatePipelineLayout(vk.dev,&li,NULL,&gpu.layout));
    VkPipelineCacheCreateInfo pci={INFO(PIPELINE_CACHE_CREATE_INFO)};
    OK(vkCreatePipelineCache(vk.dev,&pci,NULL,&gpu.cache));
}
static inline void retire_image(Image old){
    if(!old.img)return;
    RenderFrame *f=gpu.current;
    Retire *r=malloc(sizeof(*r));ASSERT(r);
    *r=(Retire){f->retired,old};f->retired=r;
}
static void reap(RenderFrame *f){
    while(f->retired){
        Retire *p=f->retired;f->retired=p->next;
        drop_image(&p->old);free(p);
    }
    while(f->spills){
        Spill *p=f->spills;f->spills=p->next;
        if(!scratch_park(&scratch,&p->buffer))drop_buffer(&p->buffer);
        free(p);
    }
}
static void frame_destroy(void){
    for(unsigned i=0;i<RING_SIZE;i++){
        RenderFrame *f=&gpu.frames[i];
        reap(f);
        vkDestroyCommandPool(vk.dev,f->pool,NULL);
        vkDestroyFence(vk.dev,f->fence,NULL);
        if(f->timestamps)vkDestroyQueryPool(vk.dev,f->timestamps,NULL);
        drop_buffer(&f->staging);
        share_drop(&f->target); drop_image(&f->depth);
    }
    vkDestroyPipelineLayout(vk.dev,gpu.layout,NULL);
    vkDestroyDescriptorSetLayout(vk.dev,gpu.descriptors,NULL);
    vkDestroyPipelineCache(vk.dev,gpu.cache,NULL);
    region_stop();drop_buffer(&gpu.ring);scratch_close();copy_set_close();
}
static inline unsigned ring_space(unsigned bytes){
    RenderFrame *f=gpu.current;
    unsigned used=f->offset-f->start;
    if(used>FRAME_CAP||bytes>FRAME_CAP-used)fail("frame %u storage %u + %u",gpu.index,used,bytes);
    unsigned size=(bytes+15u)&~15u;
    f->offset+=size;
    if(!regions.enabled)return f->start+used;
    if(used+size>LOCAL_FRAME&&regions.owner!=f)enter_region(f);
    if(used+size>regions.peak)regions.peak=used+size;
    return physical_offset(f-gpu.frames,used,size,1);
}
static inline void *stage_data(unsigned bytes,VkBuffer *buf,VkDeviceSize *offset){
    RenderFrame *f=gpu.current; unsigned size=(bytes+15u)&~15u;
    f->uploads+=bytes;
    if(f->staged+size<=f->staging.size){
        *buf=f->staging.buf;*offset=f->staged;f->staged+=size;
        return (uint8_t*)f->staging.map+*offset;
    }
    Spill *p=f->spills;
    if(!p||p->offset+size>p->buffer.size){
        p=calloc(1,sizeof(*p)); ASSERT(p);
        p->next=f->spills;f->spills=p;
        unsigned block=scratch.active&&size<=MB&&f->uploads<=4*MB?MB:STAGING_CAP;
        p->buffer=transfer_buffer(size>block?size:block);
    }
    *buf=p->buffer.buf;*offset=p->offset;p->offset+=size;
    return (uint8_t*)p->buffer.map+*offset;
}
static void frame_begin(unsigned i){
    RenderFrame *f=&gpu.frames[i];gpu.current=f;
    f->acquired=ticks();f->cpu=thread_time();
    if(f->submitted){
        OK(vkWaitForFences(vk.dev,1,&f->fence,VK_TRUE,5000000000ull));
        OK(vkResetFences(vk.dev,1,&f->fence));
        OK(vkResetCommandPool(vk.dev,f->pool,0));
    }
    reap(f);
    /* The ordinary slot fence above has released this slot, too. */
    if(regions.owner==f)regions.owner=NULL;
    ASSERT(!f->tail.primary);
    f->tail.used=f->extended=f->ahead=0;
    f->offset=f->start;
    f->submitted=f->begun=f->pass=f->staged=f->transfers=f->write_id=f->pass_id=f->fused=0;
    ASSERT(!f->held);
    f->draws=f->indices=f->pipes=f->sets=f->uploads=f->copies=f->no_copy=f->barriers=f->bindings=f->writes=0;
    f->compiled=0;f->solid=f->groups=f->saved=f->vbind=f->ibind=f->feedback=f->timed=0;
    VkCommandBufferBeginInfo bi={INFO(COMMAND_BUFFER_BEGIN_INFO),.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    OK(vkBeginCommandBuffer(f->upload,&bi)); OK(vkBeginCommandBuffer(f->cmd,&bi));
    if(gpu.fuse)OK(vkBeginCommandBuffer(f->prepass,&bi));
    if(f->timestamps){
        VkCommandBuffer start=gpu.fuse?f->prepass:f->cmd;
        vkCmdResetQueryPool(start,f->timestamps,0,4);
        vkCmdWriteTimestamp(start,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,f->timestamps,0);
    }
    share_acquire(f->cmd,&f->target.im);
    layout(f->cmd,&f->depth,ASPECT_DS,VK_IMAGE_LAYOUT_UNDEFINED,DEPTH_LAYOUT,
           VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,0,DEPTH_TESTS,DEPTH_RW);
}
static void end_pass(void){
    RenderFrame *f=gpu.current;
    ASSERT(!f->tail.primary);
    if(f->pass){vkCmdEndRendering(f->cmd); f->pass=0;}
}
static void submit_batches(RenderFrame *f){
    ASSERT(!f->held);
    flush_copy_set(f->upload);
    OK(vkEndCommandBuffer(f->upload));
    if(gpu.fuse)OK(vkEndCommandBuffer(f->prepass));
    OK(vkEndCommandBuffer(f->cmd));
    VkCommandBuffer cmds[3];
    unsigned n=0;
    if(f->transfers)cmds[n++]=f->upload;
    if(gpu.fuse)cmds[n++]=f->prepass;
    cmds[n++]=f->cmd;
    VkSubmitInfo submit={INFO(SUBMIT_INFO),.commandBufferCount=n,.pCommandBuffers=cmds};
    if(clocks_trace.active)f->send_time=ticks();
    OK(vkQueueSubmit(vk.queue,1,&submit,f->fence));
}
static void frame_send(void){
    RenderFrame *f=gpu.current;
    end_pass();
    share_release(f->cmd,&f->target.im);
    if(f->timestamps)vkCmdWriteTimestamp(f->cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,f->timestamps,1);
    submit_batches(f);
    f->submitted=1;f->ended=ticks();
}
