#pragma once
/* Only the first draw can make LOAD unnecessary. Preserve the full ordered
 * screen copy and every post-processing draw, including the depth pass. */
static struct {
    unsigned seen,changed,shader,state,viewport,mapping,geometry;
} overwrite;
static inline const uint8_t *cover_host(const Geometry *g){
    if(!g->fixed)return g->shadow;
    if(g->fixed<1||(unsigned)g->fixed>geom.fixed_slots)return NULL;
    const Buffer *b=geom.fixed+g->fixed-1;
    if(!b->map||g->buf!=b->buf||g->offset>b->size||g->filled>b->size-g->offset)return NULL;
    return (const uint8_t*)b->map+g->offset;
}
static int cover_rectangle(const Attr *a,const Geometry *v,const Geometry *g,
                           unsigned type,uintptr_t index){
    if(!a->enabled||a->n!=4||a->type!=GL_FLOAT||a->stride!=28||a->offset||a->norm||
       (type!=GL_UNSIGNED_SHORT&&type!=GL_UNSIGNED_INT))return 0;
    unsigned size=type==GL_UNSIGNED_SHORT?2:4;
    if(index%size||index>g->filled||6u*size>g->filled-index||
       v->filled>v->size||g->filled>g->size)return 0;
    const uint8_t *vertices=cover_host(v),*indices=cover_host(g);
    if(!vertices||!indices)return 0;
    unsigned mask[2]={0,0};
    float last_z=0,last_w=0;
    for(unsigned i=0;i<6;i++){
        uint32_t id=0;
        memcpy(&id,indices+index+i*size,size);
        if(id>=v->filled/a->stride)return 0;
        float q[4];memcpy(q,vertices+id*a->stride,sizeof(q));
        /* Identical positive homogeneous scale and depth make both
         * triangles meet along a single diagonal, even after clipping. */
        if(!(q[0]==0||q[0]==1024)||!(q[1]==0||q[1]==512)||
           /* The other observed quad is at the near plane and uses
            * the same positive 1/20 scale at every corner. */
           !(q[2]>=-1&&q[2]<=1&&((q[3]>=0.25f&&q[3]<=4)||
             (q[2]==-1.f&&q[3]==0.05f)))||
           (i&&(q[2]!=last_z||q[3]!=last_w)))return 0;
        last_z=q[2];last_w=q[3];
        mask[i/3]|=1u<<((q[0]!=0)+2*(q[1]!=0));
    }
    unsigned joint=mask[0]&mask[1];
    return (mask[0]|mask[1])==15&&(joint==6||joint==9)&&
        __builtin_popcount(mask[0])==3&&__builtin_popcount(mask[1])==3;
}
enum {COVER_ALL,COVER_SHADER,COVER_STATE,COVER_VIEWPORT,COVER_MAPPING,COVER_GEOMETRY};
static inline int cover_reason(const Program *p,const Geometry *v,
                               GLenum mode,GLint first,GLsizei count,GLenum type,uintptr_t index){
    if(p->cover_xform<0||!p->pos4||p->attributes!=0x21||p->samplers!=1||
       group.active||p->translated||p->solid_fragment||p->base_frag){
        return COVER_SHADER;
    }
    const FixedState *s=&state.fixed;
    if(state.framebuffer||
       s->blend||s->cull||s->stencil||s->mask!=15||s->offset||
       (s->depth_test&&s->depth_func!=GL_ALWAYS)){
        return COVER_STATE;
    }
    if(state.view.x||state.view.y||state.view.width!=W||state.view.height!=H||
       (s->scissor&&(state.rect.offset.x||state.rect.offset.y||
          state.rect.extent.width!=W||state.rect.extent.height!=H))){
        return COVER_VIEWPORT;
    }
    const float *u=(const float*)(p->data+p->slots[p->cover_xform].offset);
    if(u[0]!=2.f/W||u[1]!=-2.f/H||u[2]!=-1||u[3]!=1){
        return COVER_MAPPING;
    }
    if(mode!=GL_TRIANGLES||first||count!=6||!geom.va.index||geom.va.index>=MAX_OBJECT||
       !cover_rectangle(geom.va.attrs,v,geom.vbo+geom.va.index,type,index)){
        return COVER_GEOMETRY;
    }
    return COVER_ALL;
}
static inline void cover_draw(RenderFrame *f,Program *p,const Geometry *v,
                              GLenum mode,GLint first,GLsizei count,GLenum type,uintptr_t index){
    if(!f->tail.primary||f->tail.checked)return;
    f->tail.checked=1;overwrite.seen++;
    if(f->tail.color.loadOp!=VK_ATTACHMENT_LOAD_OP_LOAD){overwrite.state++;return;}
    switch(cover_reason(p,v,mode,first,count,type,index)){
        case COVER_SHADER:overwrite.shader++;return;
        case COVER_STATE:overwrite.state++;return;
        case COVER_VIEWPORT:overwrite.viewport++;return;
        case COVER_MAPPING:overwrite.mapping++;return;
        case COVER_GEOMETRY:overwrite.geometry++;return;
    }
    overwrite.changed++;
    f->tail.color.loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
}
static void cover_close(void){
    ASSERT(overwrite.seen==overwrite.changed+overwrite.shader+overwrite.state+
        overwrite.viewport+overwrite.mapping+overwrite.geometry);
    if(gpu.diagnostic&&overwrite.seen)
        fprintf(stderr,"VK overwrite seen=%u full=%u shader=%u state=%u viewport=%u mapping=%u geometry=%u\n",
           overwrite.seen,overwrite.changed,overwrite.shader,overwrite.state,
           overwrite.viewport,overwrite.mapping,overwrite.geometry);
    memset(&overwrite,0,sizeof(overwrite));
}
