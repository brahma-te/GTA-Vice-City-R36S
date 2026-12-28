#pragma once
typedef struct {
    FixedState fixed;
    unsigned serial,translation;
    uint16_t topology,depth,stride,missing;
    uint32_t inverted,solid,grouped,base,dual,local;
    struct { uint16_t offset,format; } format[MAX_ATTR];
} PipelineKey;

/* Canonicalize only states that are not consumed by the pipeline.
 * The actual dynamic scissor is always read from the GL state. Keep
 * winding, bias, stencil operations and all active comparisons intact. */
static inline unsigned share_fixed(PipelineKey *k){
    FixedState *f=&k->fixed;
    unsigned changed=!!f->scissor;
    f->scissor=0;
    if(!f->cull&&f->culled!=GL_BACK){f->culled=GL_BACK;changed|=2;}
    if(!f->depth_test||!k->depth){
        if(f->depth_func!=GL_ALWAYS||f->depth_write||f->depth_test)changed|=4;
        f->depth_func=GL_ALWAYS;f->depth_test=f->depth_write=0;
    }
    return changed;
}
static inline int skin_shape(const PipelineKey *k,unsigned attrs){
    return attrs==0x3f&&k->stride==52&&k->missing==4&&k->depth&&
           !k->base&&!k->solid&&!k->grouped&&!k->translation&&!k->local;
}
static inline void skin_style(PipelineKey *k,int dual,int write){
    k->dual=!!dual;k->topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    k->fixed=(FixedState){.depth_test=1,.depth_write=!!write,.depth_func=GL_LEQUAL,
        .blend=1,.cull=1,.mask=15,.front=GL_CCW,.culled=GL_BACK,
        .src=GL_SRC_ALPHA,.src_alpha=GL_SRC_ALPHA,
        .dst=GL_ONE_MINUS_SRC_ALPHA,.dst_alpha=GL_ONE_MINUS_SRC_ALPHA,
        .face={GL_ALWAYS,GL_KEEP,GL_KEEP,GL_KEEP,0,0,0}};
}
