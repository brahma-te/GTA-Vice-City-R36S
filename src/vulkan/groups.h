#pragma once
/* Queue a consecutive run only if every triangle belongs to exactly one
 * non-overlapping index range. The buffers, matrices, order and depth state
 * remain unchanged. No geometry is removed. */
static inline SetBounds *bounds_for(Geometry *g,unsigned start,unsigned count){
    unsigned h=((g->rev*0x9e3779b1u)^(start*0x729fc257u)^(count*0x632be59bu))>>19;
    SetBounds *r=group.bounds+h;
    if(r->rev==g->rev&&r->offset==start&&r->count==count)return r;
    ASSERT((start&1)==0 && start+2u*count<=g->size);
    const uint16_t *src=(uint16_t*)(g->shadow+start);
    uint16_t high=0,low=65535;
    for(unsigned i=0;i<count;i++){if(src[i]<low)low=src[i];if(src[i]>high)high=src[i];}
    *r=(SetBounds){g->rev,start,count,low,high};
    return r;
}
static inline void flush_group(void){
    if(!group.slots)return;
    unsigned restore=state.texture[0];
    state.texture[0]=group.ids[0];
    group.active=group_path(group.slots,group.count,gpu.grouped,gpu.single);
    if(group.slots>1){
        gpu.current->groups++;
        gpu.current->saved+=group.slots-1;
    }
    for(unsigned i=group.slots-1;i<4;i++)group.split[i]=65536;
    render(group.mode,0,group.count,GL_UNSIGNED_SHORT,(const void*)(uintptr_t)group.offset);
    state.texture[0]=restore;
    group.count=group.slots=group.active=0;
}
static inline void draw_indexed(GLenum mode,GLsizei n,GLenum type,const void *indices){
    if(gpu.grouped){
        Geometry *g=geom.vbo+geom.va.index;
        Program *p=state.program;
        unsigned offset=(unsigned)(uintptr_t)indices;
        if(((mode==GL_TRIANGLES&&n>0&&n%3==0)||(mode==GL_TRIANGLE_STRIP&&n>=3))&&
           type==GL_UNSIGNED_SHORT&&g->fixed&&g->shadow&&
           p&&p->batch_vert&&!p->unit[0]&&!state.texture_unit&&state.texture[0]&&
           (!opaque_material(p)||p->batch_solid)&&(uintptr_t)indices<=UINT32_MAX){
            SetBounds *b=bounds_for(g,offset,n);
            if(mode==GL_TRIANGLE_STRIP && b->highest==UINT16_MAX){
                flush_group();
                render(mode,0,n,type,indices);return;
            }
            if(group.slots&&(group.mode!=mode||group.slots==4||offset!=group.offset+group.count*2||b->lowest<=group.last))flush_group();
            if(!group.slots){group.offset=offset;group.mode=mode;}
            else group.split[group.slots-1]=b->lowest;
            group.lengths[group.slots]=n;
            group.ids[group.slots++]=state.texture[0];group.count+=n;group.last=b->highest;
            return;
        }
        flush_group();
    }
    render(mode,0,n,type,indices);
}
