#pragma once
/* Snapshot images have the dimensions and origin used by the two ports'
 * nearest-filtered colour pass. Only their top-left W by H is written by
 * the game. No fragment of the fast pass samples the unused area.
 * Ordinary accesses, including arbitrary reads of the original padding,
 * first restore the exact GL copy into its actual texture. */
static void snapshot_allocate(Texture *t){
    ASSERT(!t->image.img);
    t->width=1024;t->height=512;t->levels=1;t->rgb=1;
    t->image=make_image(t->width,t->height,1,VK_FORMAT_B8G8R8A8_UNORM,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT,ASPECT_C);
    VkImageViewCreateInfo vi={INFO(IMAGE_VIEW_CREATE_INFO),.image=t->image.img,.viewType=VK_IMAGE_VIEW_TYPE_2D,
        .format=t->image.fmt,.components={.a=VK_COMPONENT_SWIZZLE_ONE},.subresourceRange={ASPECT_C,0,1,0,1}};
    OK(vkCreateImageView(vk.dev,&vi,NULL,&t->sample));
    t->serial=++tex.serial;
}
static inline int snapshot_target(const Texture *t){
    return t&&t->image.img&&t->rgb&&t->width==1024&&t->height==512&&t->levels==1&&
           t->layout==TEX_LAYOUT&&t->image.fmt==VK_FORMAT_R8G8B8A8_UNORM;
}
static inline unsigned other_slot(unsigned last,unsigned held){
    ASSERT(last<=2&&held<=2);
    return (held?held:last)==1?2u:1u;
}
static inline int snapshot_redirect(unsigned primed,unsigned resume,unsigned copies,unsigned held){
    return primed&&!resume&&!copies&&!held;
}
static VkImageView snapshot_view(RenderFrame *f,int resume){
    if(snapshot_redirect(snapshot.primed,resume,f->copies,!!f->held)){
        ASSERT(!snapshot.pending&&!snapshot.active&&!f->tail.primary);
        unsigned n=other_slot(snapshot.last,snapshot.owner?snapshot.saved:0);
        Texture *t=snapshot.bank+n-1;
        if(!t->image.img)snapshot_allocate(t);
        /* Do not overwrite a scene still sampled by an older submission.
         * The new frame does not require its previous pixel values. */
        layout(f->cmd,&t->image,ASPECT_C,VK_IMAGE_LAYOUT_UNDEFINED,COLOR_LAYOUT,
            STAGE_FS|STAGE_T|STAGE_CLR,0,STAGE_CLR,ACCESS_CLR);
        t->layout=COLOR_LAYOUT;snapshot.active=snapshot.last=n;snapshot.scenes++;
    }
    return snapshot.active?snapshot.bank[snapshot.active-1].image.view:f->target.im.view;
}
/* Present a frame without a matching fullscreen draw, or resume ordinary
 * drawing after an unexpected clear, copy or readback. */
static void snapshot_screen(RenderFrame *f){
    if(!snapshot.active&&!snapshot.pending)return;
    ASSERT(!f->pass&&!f->held&&!f->tail.primary&&!(snapshot.active&&snapshot.pending));
    unsigned n=snapshot.active?snapshot.active:snapshot.pending;
    Texture *t=snapshot.bank+n-1;
    Image *src=&t->image,*dst=&f->target.im;
    ASSERT(src->fmt==dst->fmt&&t->layout==(snapshot.pending?TEX_LAYOUT:COLOR_LAYOUT));
    layout(f->cmd,src,ASPECT_C,t->layout,SRC_LAYOUT,STAGE_CLR|STAGE_FS|STAGE_T,
        ACCESS_CLR|VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_READ_BIT,STAGE_T,VK_ACCESS_TRANSFER_READ_BIT);
    layout(f->cmd,dst,ASPECT_C,COLOR_LAYOUT,DST_LAYOUT,STAGE_CLR,ACCESS_CLR,STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageCopy region={.srcSubresource={ASPECT_C,0,0,1},.dstSubresource={ASPECT_C,0,0,1},.extent={W,H,1}};
    vkCmdCopyImage(f->cmd,src->img,SRC_LAYOUT,dst->img,DST_LAYOUT,1,&region);
    layout(f->cmd,src,ASPECT_C,SRC_LAYOUT,TEX_LAYOUT,STAGE_T,VK_ACCESS_TRANSFER_READ_BIT,
           STAGE_FS,VK_ACCESS_SHADER_READ_BIT);
    layout(f->cmd,dst,ASPECT_C,DST_LAYOUT,COLOR_LAYOUT,STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT,
           STAGE_CLR|STAGE_T,ACCESS_CLR|VK_ACCESS_TRANSFER_READ_BIT);
    /* A menu, readback or unrecognized post pass needs normal drawing.
     * Stay on the display image until another full copy is observed. */
    snapshot.primed=0;
    t->layout=TEX_LAYOUT;snapshot.active=snapshot.pending=0;snapshot.restored++;
}
static void snapshot_materialize(void){
    RenderFrame *f=gpu.current;
    Texture *dst=snapshot.owner;
    if(!dst)return;
    if(f->pass)close_pass();
    Texture *src=snapshot.bank+snapshot.saved-1;
    ASSERT(snapshot.saved&&src->layout==TEX_LAYOUT&&snapshot_target(dst)&&!snapshot.sample&&!f->tail.primary);
    VkCommandBuffer cmd=f->cmd;
    layout(cmd,&src->image,ASPECT_C,TEX_LAYOUT,SRC_LAYOUT,STAGE_CLR|STAGE_FS|STAGE_T,
           ACCESS_CLR|VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_READ_BIT,STAGE_T,VK_ACCESS_TRANSFER_READ_BIT);
    layout(cmd,&dst->image,ASPECT_C,TEX_LAYOUT,DST_LAYOUT,STAGE_FS|STAGE_T|STAGE_CLR,
           VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT|ACCESS_CLR,STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageBlit blit={.srcSubresource={ASPECT_C,0,0,1},.dstSubresource={ASPECT_C,0,0,1},
        .srcOffsets={{0,H,0},{W,0,1}},.dstOffsets={{0,32,0},{W,32+H,1}}};
    vkCmdBlitImage(cmd,src->image.img,SRC_LAYOUT,dst->image.img,DST_LAYOUT,1,&blit,VK_FILTER_NEAREST);
    layout(cmd,&dst->image,ASPECT_C,DST_LAYOUT,TEX_LAYOUT,STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT,STAGE_FS,VK_ACCESS_SHADER_READ_BIT);
    layout(cmd,&src->image,ASPECT_C,SRC_LAYOUT,TEX_LAYOUT,STAGE_T,VK_ACCESS_TRANSFER_READ_BIT,STAGE_FS,VK_ACCESS_SHADER_READ_BIT);
    snapshot.materialized++;snapshot.owner=NULL;
}
static int snapshot_capture(RenderFrame *f,Texture *dst,int whole){
    ASSERT(!f->pass&&!f->held&&!f->tail.primary);
    int match=whole&&snapshot_target(dst);
    if(snapshot.pending)snapshot_screen(f);
    if(match)snapshot.primed=1;
    if(snapshot.owner==dst&&match){
        snapshot.owner=NULL;snapshot.discarded++;
    }
    if(snapshot.active&&match){
        if(snapshot.owner)snapshot_materialize();
        Texture *t=snapshot.bank+snapshot.active-1;
        layout(f->cmd,&t->image,ASPECT_C,COLOR_LAYOUT,TEX_LAYOUT,STAGE_CLR,ACCESS_CLR,
               STAGE_FS|STAGE_T,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_READ_BIT);
        t->layout=TEX_LAYOUT;
        snapshot.saved=snapshot.pending=snapshot.active;snapshot.active=0;
        snapshot.owner=dst;snapshot.recorded++;
        return 1;
    }
    if(snapshot.owner==dst)snapshot_materialize();
    if(snapshot.active)snapshot_screen(f);
    return 0;
}
/* Invert only the vertical UV of a private four-vertex copy. Original
 * positions, homogeneous depth, UV interpolation, shader and derivatives
 * other than the sign of the nearest lookup are left intact. */
static int snapshot_flip(uint8_t out[112],const Attr *a,const Geometry *v,
                         const Geometry *ix,unsigned type,uintptr_t index){
    const Attr *uv=a+5;
    if(!cover_rectangle(a,v,ix,type,index)||v->filled<112||!uv->enabled||uv->norm||
       uv->source!=a->source||uv->stride!=28||uv->offset!=20||uv->n!=2||uv->type!=GL_FLOAT)return 0;
    const uint8_t *elem=cover_host(ix);
    unsigned stride=type==GL_UNSIGNED_SHORT?2:4;
    for(unsigned i=0;i<6;i++){
        uint32_t n=0;memcpy(&n,elem+index+i*stride,stride);
        if(n>3)return 0;
    }
    memcpy(out,cover_host(v),112);
    for(unsigned i=0;i<4;i++){
        float xy[2],uvs[2];
        uint8_t *q=out+28*i;
        memcpy(xy,q,8);memcpy(uvs,q+20,8);
        if(uvs[0]*1024!=xy[0]||uvs[1]*512!=xy[1])return 0;
        uvs[1]=1.f-uvs[1];
        memcpy(q+24,&uvs[1],4);
    }
    return 1;
}
static inline int snapshot_uses(Program *p){
    if(!snapshot.owner)return 0;
    unsigned mask=group.active?((1u<<group.slots)-1):p->samplers;
    while(mask){
        unsigned i=__builtin_ctz(mask);mask&=mask-1;
        ASSERT(i<(group.active?4u:2u));
        unsigned id=group.active?group.ids[i]:state.texture[p->unit[i]];
        if(tex.table+id==snapshot.owner)return 1;
    }
    return 0;
}
static int snapshot_prepare(Geometry *out,uint8_t data[112],Program *p,const Geometry *v,
                           GLenum mode,GLint first,GLsizei count,GLenum type,uintptr_t index){
    RenderFrame *f=gpu.current;
    Texture *owner=snapshot.owner;
    if(!owner||!snapshot_target(owner)||!late_pass_allowed(f,0,f->begun,0)||
       owner->filter.min!=GL_NEAREST||owner->filter.mag!=GL_NEAREST||
       p->unit[0]>=MAX_UNITS||tex.table+state.texture[p->unit[0]]!=owner){
        snapshot.no_texture++;return 0;
    }
    if(!p->snapshot_lookup){snapshot.no_lookup++;return 0;}
    int code=cover_reason(p,v,mode,first,count,type,index);
    if(gpu.diagnostic&&snapshot.recorded&&snapshot.recorded<=6&&p->attributes==0x21&&count==6){
        const FixedState *st=&state.fixed;
        fprintf(stderr,"VK post state code=%d type=%x first=%d geom=%u,%u format=%d,%u,%u id=%d sample=%d blend=%d cull=%d depth=%d,%x stencil=%d offset=%d mask=%x scissor=%u viewport=%d,%d\n",
                code,type,first,(unsigned)v->filled,(unsigned)v->size,(int)v->fixed,(unsigned)geom.va.attrs[0].stride,
                (unsigned)geom.va.attrs[5].offset,p->cover_xform,p->snapshot_lookup,st->blend,st->cull,st->depth_test,st->depth_func,st->stencil,st->offset,st->mask,st->scissor,(int)state.view.width,(int)state.view.height);
        const uint8_t *verts=cover_host(v);
        if(verts&&v->size>=112&&v->filled>=112&&geom.va.attrs[0].stride==28&&
            geom.va.attrs[0].offset==0&&geom.va.attrs[5].offset==20&&geom.va.attrs[5].stride==28){
            float lo[6],hi[6];
            unsigned zeroz=1;
            for(int i=0;i<4;i++){
                float a[6];memcpy(a,verts+i*28,16);memcpy(a+4,verts+i*28+20,8);
                for(int j=0;j<6;j++){
                    if(!i||lo[j]>a[j])lo[j]=a[j];
                    if(!i||hi[j]<a[j])hi[j]=a[j];
                }
                zeroz&=a[2]==-1.0f;
            }
            fprintf(stderr,"VK post bounds near=%u lo=%.7g,%.7g,%.7g,%.7g,%.7g,%.7g hi=%.7g,%.7g,%.7g,%.7g,%.7g,%.7g\n",
                    zeroz,lo[0],lo[1],lo[2],lo[3],lo[4],lo[5],hi[0],hi[1],hi[2],hi[3],hi[4],hi[5]);
        }
    }
    if(code!=COVER_ALL){snapshot.misses[code]++;return 0;}
    if(!snapshot_flip(data,geom.va.attrs,v,geom.vbo+geom.va.index,type,index)){
        snapshot.no_coords++;return 0;
    }
    unsigned offset=ring_space(112);
    memcpy((uint8_t*)gpu.ring.map+offset,data,112);
    *out=(Geometry){.size=112,.filled=112,.shadow=data,.buf=gpu.ring.buf,.offset=offset};
    ASSERT(snapshot.pending==snapshot.saved&&!snapshot.active&&!snapshot.sample);
    snapshot.sample=snapshot.bank+snapshot.pending-1;
    snapshot.pending=0;snapshot.post++;
    return 1;
}
static void snapshot_close(void){
    ASSERT(!tile_post.pending&&!tile_post.slot&&!tile_post.wrote);
    ASSERT(tile_post.requests==tile_post.completed+tile_post.restored+tile_post.cancelled);
    if(gpu.diagnostic&&getenv("VKT_TILE_POST"))
        fprintf(stderr,"VK tile enabled=%u scenes=%u requests=%u completed=%u restored=%u cancelled=%u idle=%u\n",
            vk.tile,tile_post.scenes,tile_post.requests,tile_post.completed,
            tile_post.restored,tile_post.cancelled,tile_post.idle);
    memset(&tile_post,0,sizeof(tile_post));
    if(snapshot_enabled&&gpu.diagnostic)
        fprintf(stderr,"VK snapshots scenes=%u copies=%u post=%u restored=%u superseded=%u materialized=%u deleted=%u live=%u nosource=%u lookup=%u coords=%u misses=%u,%u,%u,%u,%u\n",
            snapshot.scenes,snapshot.recorded,snapshot.post,snapshot.restored,snapshot.discarded,
            snapshot.materialized,snapshot.deleted,!!snapshot.owner,snapshot.no_texture,snapshot.no_lookup,
            snapshot.no_coords,snapshot.misses[1],snapshot.misses[2],snapshot.misses[3],snapshot.misses[4],snapshot.misses[5]);
    ASSERT(!snapshot.sample&&snapshot.recorded==snapshot.discarded+snapshot.materialized+snapshot.deleted+!!snapshot.owner);
    for(unsigned i=0;i<2;i++){
        Texture *t=snapshot.bank+i;
        if(t->sample)vkDestroyImageView(vk.dev,t->sample,NULL);
        if(t->image.img)drop_image(&t->image);
    }
    memset(&snapshot,0,sizeof(snapshot));snapshot_enabled=0;
}
