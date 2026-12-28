#pragma once
/* Read only the fully covered colour of this pixel. Preserve the source
 * in attachment one during the draw so later, unrelated GL accesses can
 * always reconstruct the original copy, including its alpha and padding.
 * No copy is deferred past an unsupported intervening command. */
static inline int tile_arm(RenderFrame *f,Texture *dst,int whole){
    if(!tile_post.slot||tile_post.wrote||tile_post.pending||!f->pass||f->held||
       f->tail.primary||!whole||state.framebuffer||!snapshot_target(dst)||
       snapshot.active||snapshot.pending||(snapshot.owner&&snapshot.owner!=dst))return 0;
    if(snapshot.owner){snapshot.owner=NULL;snapshot.discarded++;}
    tile_post.pending=dst;tile_post.requests++;
    return 1;
}
static inline int tile_matches(Program *p,const Geometry *v,GLenum mode,GLint first,
                               GLsizei count,GLenum type,uintptr_t index){
    const RenderFrame *f=gpu.current;
    const Texture *dst=tile_post.pending;
    if(!f->pass||f->held||!tile_post.slot||tile_post.wrote||snapshot.owner||
       !p->tile_fragment||!p->snapshot_lookup||!snapshot_target(dst)||
       dst->filter.min!=GL_NEAREST||dst->filter.mag!=GL_NEAREST||
       p->unit[0]>=MAX_UNITS||tex.table+state.texture[p->unit[0]]!=dst||
       cover_reason(p,v,mode,first,count,type,index)!=COVER_ALL)return 0;
    uint8_t check[112];
    return snapshot_flip(check,geom.va.attrs,v,geom.vbo+geom.va.index,type,index);
}
static inline void tile_commit(void){
    ASSERT(tile_post.slot&&tile_post.pending&&!tile_post.wrote&&!snapshot.owner);
    snapshot.saved=tile_post.slot;snapshot.owner=tile_post.pending;
    tile_post.pending=NULL;tile_post.wrote=1;tile_post.completed++;
    snapshot.post++;snapshot.recorded++;
}
static void tile_finish(RenderFrame *f){
    ASSERT(!f->pass&&tile_post.slot&&tile_post.slot<=2&&!snapshot.active&&!snapshot.pending);
    Texture *t=snapshot.bank+tile_post.slot-1;
    ASSERT(t->layout==COLOR_LAYOUT);
    VkCommandBuffer cmd=f->cmd;
    layout(cmd,&t->image,ASPECT_C,COLOR_LAYOUT,TEX_LAYOUT,STAGE_CLR,ACCESS_CLR,
           STAGE_FS|STAGE_T,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_READ_BIT);
    t->layout=TEX_LAYOUT;
    if(tile_post.pending){
        /* The next command was not an exact match. The screen is still
         * untouched since the request. Complete the ordinary copy now. */
        Texture *dst=tile_post.pending;
        ASSERT(snapshot_target(dst)&&gpu.kms&&!tile_post.wrote&&!snapshot.owner);
        Image *src=&f->target.im;
        layout(cmd,src,ASPECT_C,COLOR_LAYOUT,SRC_LAYOUT,STAGE_CLR,ACCESS_CLR,STAGE_T,VK_ACCESS_TRANSFER_READ_BIT);
        layout(cmd,&dst->image,ASPECT_C,TEX_LAYOUT,DST_LAYOUT,STAGE_FS|STAGE_T|STAGE_CLR,
            VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_TRANSFER_READ_BIT|ACCESS_CLR,
            STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT);
        VkImageBlit blit={.srcSubresource={ASPECT_C,0,0,1},.dstSubresource={ASPECT_C,0,0,1},
            .srcOffsets={{0,H,0},{W,0,1}},.dstOffsets={{0,32,0},{W,H+32,1}}};
        vkCmdBlitImage(cmd,src->img,SRC_LAYOUT,dst->image.img,DST_LAYOUT,1,&blit,VK_FILTER_NEAREST);
        layout(cmd,&dst->image,ASPECT_C,DST_LAYOUT,TEX_LAYOUT,STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT,
               STAGE_FS,VK_ACCESS_SHADER_READ_BIT);
        layout(cmd,src,ASPECT_C,SRC_LAYOUT,COLOR_LAYOUT,STAGE_T,VK_ACCESS_TRANSFER_READ_BIT,STAGE_CLR,ACCESS_CLR);
        tile_post.pending=NULL;tile_post.restored++;
    }else if(!tile_post.wrote)tile_post.idle++;
    tile_post.slot=tile_post.wrote=0;
}
