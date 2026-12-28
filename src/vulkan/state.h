#pragma once
typedef struct {
    GLenum func,sfail,depth_fail,pass;
    unsigned read_mask,write_mask;
    int reference;
} StencilGL;
typedef struct {
    unsigned char depth_test,depth_write,blend,cull,stencil,mask,scissor,offset;
    GLenum depth_func,src,dst,src_alpha,dst_alpha,front,culled;
    StencilGL face;
} FixedState;
static struct {
    Program *program;
    FixedState fixed;
    VkViewport view;
    VkRect2D rect;
    VkClearColorValue clear;
    float clear_depth;
    unsigned clear_stencil;
    unsigned framebuffer;
    int texture_unit,alignment;
    unsigned texture[MAX_UNITS];
    int dirty,zeros_bound;
    uint32_t constant,epoch;
    VkPipeline pipe;
    VkDescriptorSet set;
    VkBuffer bound,ibuf;
    VkDeviceSize delta,ioffset;
    VkIndexType itype;
    int changed,viewport;
} state;
static void state_init(void){
    state.fixed=(FixedState){.depth_write=1,.depth_func=GL_LESS,.src=GL_ONE,.dst=GL_ZERO,.src_alpha=GL_ONE,.dst_alpha=GL_ZERO,
        .front=GL_CCW,.culled=GL_BACK,.mask=15,.face={GL_ALWAYS,GL_KEEP,GL_KEEP,GL_KEEP,~0u,~0u,0}};
    state.view=(VkViewport){0,0,W,H,0,1};
    state.rect=(VkRect2D){{0,0},{W,H}};
    state.clear_depth=1;
    state.alignment=4;
    state.changed=state.viewport=state.dirty=1;
}
static void begin_recording(void){
    state.pipe=VK_NULL_HANDLE;state.set=VK_NULL_HANDLE;state.zeros_bound=0;
    state.bound=VK_NULL_HANDLE;state.ibuf=VK_NULL_HANDLE;
    state.changed=state.viewport=state.dirty=1;
}
static void set_cap(GLenum cap,GLboolean toggle){
    switch(cap){
        case GL_BLEND:state.fixed.blend=toggle;break;
        case GL_DEPTH_TEST:state.fixed.depth_test=toggle;break;
        case GL_CULL_FACE:state.fixed.cull=toggle;break;
        case GL_STENCIL_TEST:state.fixed.stencil=toggle;break;
        case GL_SCISSOR_TEST:state.fixed.scissor=toggle;state.viewport=1;break;
        case GL_POLYGON_OFFSET_FILL:state.fixed.offset=toggle;break;
        case GL_DITHER:break;
        default:fail("cap %x %u",cap,toggle);
    }
    state.changed=1;
}
static void select_program(GLuint id){
    ASSERT(id<MAX_PROGRAM&&(!id||programs[id].valid));
    state.program=id?programs+id:NULL;
    state.changed=state.dirty=1;
}
static inline Slot location(int loc){
    ASSERT(loc>=0 && loc<MAX_UNIFORM && state.program);
    Slot slot=state.program->slots[loc];
    if(!slot.count)fail("no uniform slot %d in %u",loc,state.program->id);
    return slot;
}
static void sampler_unit(GLint loc,GLint unit){
    if(loc<0)return;
    Slot slot=location(loc);
    ASSERT(slot.offset<0&&slot.offset>=-2&&unit>=0&&unit<MAX_UNITS);
    state.program->unit[-1-slot.offset]=unit;
}
/* A deferred group may remain open only on a byte-exact no-op.
 * Do not suppress an unrecognized shape, array, transpose or location. */
static inline int same_input(GLint loc,GLsizei count,const void *v,unsigned bytes){
    Program *p=state.program;
    if(!p||!v||loc<0||loc>=MAX_UNIFORM||count!=1)return 0;
    Slot slot=p->slots[loc];
    if(!slot.count||slot.offset<0||(unsigned)slot.offset+bytes>p->nbytes)return 0;
    if(slot.step!=bytes&&!(bytes==12&&slot.step==16))return 0;
    return memcmp(p->data+slot.offset,v,bytes)==0;
}
static inline void update_value(GLint loc,GLsizei count,const void *v,unsigned bytes){
    if(loc<0||!count)return;
    Slot slot=location(loc);
    ASSERT(v && slot.offset>=0 && count>0 && count<=slot.count && (slot.step==bytes||(bytes==12&&slot.step==16)));
    Program *p=state.program;
    p->written_at=0;
    if(p->camera&&(loc==p->view||loc==p->projection))p->camera_dirty=1;
    uint8_t *dst=p->data+slot.offset;
    if(slot.step==bytes||count==1)memcpy(dst,v,bytes*count);
    else for(int i=0;i<count;i++)memcpy(dst+i*slot.step,(const uint8_t*)v+bytes*i,bytes);
    state.dirty=1;
}
static inline void camera_product(Program *p){
    typedef float Column __attribute__((vector_size(16)));
    Column a[4],b[4];
    memcpy(a,p->data+p->slots[p->projection].offset,64);
    memcpy(b,p->data+p->slots[p->view].offset,64);
    for(int j=0;j<4;j++){
        Column r=a[0]*b[j][0]+a[1]*b[j][1]+a[2]*b[j][2]+a[3]*b[j][3];
        memcpy(p->view_projection+4*j,&r,16);
    }
    p->camera_dirty=0;
}
static inline uint32_t constants(void){
    if(state.dirty){
        Program *p=state.program;
        /* Offsets belong to one slot and one frame. A program switch
         * does not change the immutable block recorded earlier. */
        if(gpu.reuse&&p->written_at&&p->written_at==gpu.index+1){
            state.constant=p->block_offset;state.dirty=0;gpu.constant_hits++;
            return state.constant;
        }
        unsigned off=ring_space(p->nbytes);
        uint8_t *dst=(uint8_t*)gpu.ring.map+off;
        memcpy(dst,p->data,p->nbytes);
        if(p->camera){
            if(p->camera_dirty)camera_product(p);
            memcpy(dst+p->slots[p->projection].offset,p->view_projection,64);
        }
        p->block_offset=off;p->written_at=gpu.index+1;
        state.constant=off; state.dirty=0;gpu.current->writes++;
    }
    return state.constant;
}
