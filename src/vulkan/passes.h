#pragma once
#include "late.h"
static inline Texture *offscreen(void){
    if(!state.framebuffer)return NULL;
    GLuint name=tex.fbo[state.framebuffer].color;
    if(!name||name>=MAX_OBJECT)fail("missing color on framebuffer %u",state.framebuffer);
    Texture *t=tex.table+name;
    if(t->pending||(!t->sample&&t->original))realize(t);
    forget_original(t,0);
    ASSERT(t->image.img&&t->levels==1);
    return t;
}
static inline Image *active_color(void){
    Texture *t=offscreen();return t?&t->image:&gpu.current->target.im;
}
static inline Image *active_depth(void){
    if(!state.framebuffer)return &gpu.current->depth;
    GLuint name=tex.fbo[state.framebuffer].depth;
    if(!name)return NULL;
    ASSERT(name<MAX_FBO&&tex.depth[name].img);
    return tex.depth+name;
}
static void tile_finish(RenderFrame *f);
static void close_pass(void){
    RenderFrame *f=gpu.current;
    tex.alias=NULL;
    if(!f->pass)return;
    if(f->tail.primary){late_end(f,0);return;}
    end_pass();
    Texture *t=offscreen();
    if(!t&&tile_post.slot)tile_finish(f);
    if(t){
        layout(f->cmd,&t->image,ASPECT_C,COLOR_LAYOUT,TEX_LAYOUT,STAGE_CLR,ACCESS_CLR,STAGE_FS,VK_ACCESS_SHADER_READ_BIT);
        t->layout=TEX_LAYOUT;t->content++;
    }
}
/* An isolated render-to-texture job can run before the first screen
 * rendering instance. Keep recording the screen in the same command buffer.
 * If its texture was sampled by an earlier draw or CPU readback intervenes,
 * end the held instance and use the ordinary ordered path. */
static void resume_main(int keep){
    RenderFrame *f=gpu.current;
    ASSERT(f->held&&!f->pass&&f->cmd==f->prepass);
    f->cmd=f->held;f->held=VK_NULL_HANDLE;f->pass=1;
    if(keep)f->fused++;
    else{end_pass();if(tile_post.slot)tile_finish(f);}
    begin_recording();
}
static void switch_target(GLuint id){
    ASSERT(id<MAX_FBO);
    if(id==state.framebuffer)return;
    RenderFrame *f=gpu.current;
    if(gpu.fuse && f->pass && !state.framebuffer && f->pass_id==1 && !f->copies && !f->held && !f->fused){
        f->held=f->cmd;f->cmd=f->prepass;f->pass=0;
        begin_recording();
    }else{
        close_pass();
        if(f->held)resume_main(!id);
    }
    state.framebuffer=id;state.changed=state.viewport=1;
}
static void render_storage(GLenum format,GLsizei w,GLsizei h){
    ASSERT(format==GL_DEPTH24_STENCIL8 && tex.rb>0 && tex.rb<MAX_FBO && w>0 && h>0);
    Image *im=&tex.depth[tex.rb];
    if(im->img)retire_image(*im);
    *im=make_image(w,h,1,vk.depth,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,ASPECT_DS);
    layout(gpu.current->upload,im,ASPECT_DS,VK_IMAGE_LAYOUT_UNDEFINED,DEPTH_LAYOUT,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,0,DEPTH_TESTS,DEPTH_RW);
    gpu.current->transfers++;
}
static void clear_colors(VkClearAttachment *a,unsigned mask){
    if(mask&GL_COLOR_BUFFER_BIT){
        *a++=(VkClearAttachment){.aspectMask=ASPECT_C,.colorAttachment=0,.clearValue.color=state.clear};
    }
    unsigned ds=(mask&GL_DEPTH_BUFFER_BIT?VK_IMAGE_ASPECT_DEPTH_BIT:0)|(mask&GL_STENCIL_BUFFER_BIT?VK_IMAGE_ASPECT_STENCIL_BIT:0);
    if(ds)*a=(VkClearAttachment){.aspectMask=ds,.clearValue.depthStencil={state.clear_depth,state.clear_stencil}};
}
#include "snapshot.h"
#include "tile_post.h"
static void open_pass(GLbitfield clear){
    if(tile_post.pending)close_pass();
    RenderFrame *f=gpu.current;
    if(snapshot.owner&&state.framebuffer&&tex.table+tex.fbo[state.framebuffer].color==snapshot.owner)
        snapshot_materialize();
    if(snapshot.pending&&!state.framebuffer)snapshot_screen(f);
    Texture *t=offscreen();
    if(f->held && !f->pass && t && t->sampled_in==gpu.index+1)resume_main(0);
    Image *c=t?&t->image:&f->target.im;
    Image *d=active_depth();
    if(!(d&&state.fixed.depth_write))clear&=~GL_DEPTH_BUFFER_BIT;
    if(!(d&&state.fixed.face.write_mask))clear&=~GL_STENCIL_BUFFER_BIT;
    if(clear){
        if(t&&(clear&GL_COLOR_BUFFER_BIT))tex.alias=NULL;
        if(t)t->content++;
        else f->write_id++;
    }
    if(f->pass){
        if(!clear)return;
        VkClearAttachment a[2];
        unsigned n=!!(clear&GL_COLOR_BUFFER_BIT)+!!(clear&(GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT));
        clear_colors(a,clear);
        VkClearRect r={.rect={{0,0},{c->width,c->height}},.layerCount=1};
        if(state.fixed.scissor)r.rect=state.rect;
        if(n)vkCmdClearAttachments(f->cmd,n,a,1,&r);
        return;
    }
    int resume=t||f->begun;
    if(t){
        ASSERT(t->layout==TEX_LAYOUT);
        layout(f->cmd,c,ASPECT_C,TEX_LAYOUT,COLOR_LAYOUT,STAGE_FS|STAGE_T|STAGE_CLR,
            VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,STAGE_CLR,ACCESS_CLR);
        t->layout=COLOR_LAYOUT;
    }
    if(resume){
        VkMemoryBarrier m={INFO(MEMORY_BARRIER),.srcAccessMask=ACCESS_CLR|DEPTH_RW,.dstAccessMask=ACCESS_CLR|DEPTH_RW};
        vkCmdPipelineBarrier(f->cmd,STAGE_CLR|DEPTH_TESTS,STAGE_CLR|DEPTH_TESTS,VK_DEPENDENCY_BY_REGION_BIT,1,&m,0,NULL,0,NULL);
    }
    if(d)ASSERT(d->width==c->width&&d->height==c->height);
    if(!t)f->begun=1;
    VkAttachmentLoadOp previous=resume?VK_ATTACHMENT_LOAD_OP_LOAD:VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    VkImageView selected=!t&&snapshot_enabled?snapshot_view(f,resume):c->view;
    if(!t&&!resume&&snapshot.active&&vk.tile&&vk.tile_programs){
        ASSERT(!tile_post.slot&&!tile_post.pending);
        tile_post.slot=snapshot.active;snapshot.active=0;tile_post.scenes++;selected=c->view;
    }
    int dual=!t&&tile_post.slot;
    VkRenderingAttachmentInfo color={INFO(RENDERING_ATTACHMENT_INFO),.imageView=selected,.imageLayout=COLOR_LAYOUT,
        .loadOp=(clear&GL_COLOR_BUFFER_BIT)?VK_ATTACHMENT_LOAD_OP_CLEAR:previous,.storeOp=VK_ATTACHMENT_STORE_OP_STORE,.clearValue.color=state.clear};
    VkRenderingAttachmentInfo depth={INFO(RENDERING_ATTACHMENT_INFO),.imageView=d?d->view:VK_NULL_HANDLE,.imageLayout=DEPTH_LAYOUT,
        .loadOp=(clear&GL_DEPTH_BUFFER_BIT)?VK_ATTACHMENT_LOAD_OP_CLEAR:previous,.storeOp=VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue.depthStencil={state.clear_depth,state.clear_stencil}};
    VkRenderingAttachmentInfo stencil=depth;
    stencil.loadOp=(clear&GL_STENCIL_BUFFER_BIT)?VK_ATTACHMENT_LOAD_OP_CLEAR:previous;
    VkRenderingAttachmentInfo pair[2]={color,{INFO(RENDERING_ATTACHMENT_INFO),.imageLayout=COLOR_LAYOUT,
        .loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE,.storeOp=VK_ATTACHMENT_STORE_OP_STORE}};
    if(dual)pair[1].imageView=snapshot.bank[tile_post.slot-1].image.view;
    VkRenderingInfo ri={INFO(RENDERING_INFO),.renderArea={{0,0},{c->width,c->height}},.layerCount=1,
        .colorAttachmentCount=dual?2u:1u,.pColorAttachments=pair,.pDepthAttachment=d?&depth:NULL,.pStencilAttachment=d?&stencil:NULL};
    if(!dual&&late_pass_allowed(f,t!=NULL,resume,clear))late_begin(f,&ri);
    else vkCmdBeginRendering(f->cmd,&ri);
    f->pass=1;f->pass_id++;
}
/* A reflective object can be visible while its own reflection map is being
 * updated. Vulkan cannot sample a writable attachment as a normal texture.
 * Preserve the complete image immediately before the first such draw, and
 * keep that view stable for the rest of this rendering instance. */
static inline void prepare_feedback(Program *program){
    unsigned id=tex.fbo[state.framebuffer].color;
    if(tex.alias||!id)return;
    unsigned mask=group.active?((1u<<group.slots)-1):program->samplers;
    int found=0;
    while(mask){
        unsigned i=__builtin_ctz(mask);mask&=mask-1;
        ASSERT(i<(group.active?4u:2u));
        unsigned source=group.active?group.ids[i]:state.texture[program->unit[i]];
        if(source==id){found=1;break;}
    }
    if(!found)return;
    close_pass();
    RenderFrame *f=gpu.current;
    Texture *t=offscreen();
    if(f->held&&t->sampled_in==gpu.index+1)resume_main(0);
    ASSERT(t->layout==TEX_LAYOUT);
    VkCommandBuffer cmd=f->cmd;
    Texture *s=tex.feedback+gpu.index%RING_SIZE;
    if(!s->image.img||s->width!=t->width||s->height!=t->height||s->rgb!=t->rgb||s->image.fmt!=t->image.fmt){
        texture_reset(s);
        s->image=make_image(t->width,t->height,1,t->image.fmt,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,ASPECT_C);
        s->levels=1;s->width=t->width;s->height=t->height;s->rgb=t->rgb;s->sample=s->image.view;s->serial=++tex.serial;
        if(s->rgb){
            VkImageViewCreateInfo vi={INFO(IMAGE_VIEW_CREATE_INFO),.image=s->image.img,.viewType=VK_IMAGE_VIEW_TYPE_2D,
                .format=s->image.fmt,.components={.a=VK_COMPONENT_SWIZZLE_ONE},.subresourceRange={ASPECT_C,0,1,0,1}};
            OK(vkCreateImageView(vk.dev,&vi,NULL,&s->sample));
        }
    }
    layout(cmd,&t->image,ASPECT_C,TEX_LAYOUT,SRC_LAYOUT,STAGE_FS|STAGE_CLR|STAGE_T,
        ACCESS_CLR|VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT,STAGE_T,VK_ACCESS_TRANSFER_READ_BIT);
    layout(cmd,&s->image,ASPECT_C,s->layout,DST_LAYOUT,STAGE_FS|STAGE_T,
        VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT,STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageCopy region={.srcSubresource={ASPECT_C,0,0,1},.dstSubresource={ASPECT_C,0,0,1},.extent={t->width,t->height,1}};
    vkCmdCopyImage(cmd,t->image.img,SRC_LAYOUT,s->image.img,DST_LAYOUT,1,&region);
    layout(cmd,&s->image,ASPECT_C,DST_LAYOUT,TEX_LAYOUT,STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT,STAGE_FS,VK_ACCESS_SHADER_READ_BIT);
    layout(cmd,&t->image,ASPECT_C,SRC_LAYOUT,TEX_LAYOUT,STAGE_T,VK_ACCESS_TRANSFER_READ_BIT,STAGE_FS|STAGE_CLR,VK_ACCESS_SHADER_READ_BIT|ACCESS_CLR);
    s->layout=TEX_LAYOUT;
    tex.alias=t;
    if(gpu.diagnostic&&gpu.feedback_total<4)
        fprintf(stderr,"VK stable sample frame=%u target=%u texture=%u size=%dx%d program=%u unit0=%u unit1=%u\n",
            gpu.index,state.framebuffer,id,t->width,t->height,program->id,state.texture[0],state.texture[1]);
    f->feedback++;gpu.feedback_total++;
}
static void copy_screen(GLenum target,GLint level,GLint dx,GLint dy,GLint x,GLint y,GLsizei w,GLsizei h){
    ASSERT(target==GL_TEXTURE_2D && !level && !state.framebuffer);
    RenderFrame *f=gpu.current;
    Texture *dst=get_texture();realize(dst);
    forget_original(dst,0);
    ASSERT(dst->image.img && dst->levels==1);
    if(x<0||y<0||w<=0||h<=0||x+w>W||y+h>H||dx<0||dy<0||dx+w>dst->width||dy+h>dst->height)
        fail("screen region %d,%d %dx%d dst=%d,%d/%dx%d",x,y,w,h,dx,dy,dst->width,dst->height);
    f->copies++;
    int whole=x==0&&y==0&&w==W&&h==H&&dx==0&&dy==32;
    if(whole&&dst->last_frame==gpu.index+1&&dst->last_src==f->write_id&&dst->last_copy==dst->content){
        f->no_copy++;return;
    }
    if(tile_arm(f,dst,whole)){
        dst->content++;dst->last_src=f->write_id;dst->last_copy=dst->content;
        dst->last_frame=gpu.index+1;return;
    }
    close_pass();
    if(snapshot_enabled&&snapshot_capture(f,dst,whole)){
        dst->content++;dst->last_src=f->write_id;dst->last_copy=dst->content;
        dst->last_frame=gpu.index+1;return;
    }
    Image *src=&f->target.im;
    VkCommandBuffer cmd=f->cmd;
    int timed=gpu.parts && f->timestamps && gpu.index%41==9 && !f->timed;
    if(timed)vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,f->timestamps,2);
    layout(cmd,src,ASPECT_C,COLOR_LAYOUT,SRC_LAYOUT,STAGE_CLR,ACCESS_CLR,STAGE_T,VK_ACCESS_TRANSFER_READ_BIT);
    layout(cmd,&dst->image,ASPECT_C,TEX_LAYOUT,DST_LAYOUT,STAGE_FS|STAGE_T,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT,
        STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageCopy copy={.srcSubresource={1,0,0,1},.dstSubresource={1,0,0,1},
        .srcOffset={x,y,0},.dstOffset={dx,dy,0},.extent={w,h,1}};
    if(gpu.kms){
        VkImageBlit blit={.srcSubresource={ASPECT_C,0,0,1},.dstSubresource={ASPECT_C,0,0,1},
            .srcOffsets={{x,H-y,0},{x+w,H-y-h,1}},.dstOffsets={{dx,dy,0},{dx+w,dy+h,1}}};
        vkCmdBlitImage(cmd,src->img,SRC_LAYOUT,dst->image.img,DST_LAYOUT,1,&blit,VK_FILTER_NEAREST);
    }else vkCmdCopyImage(cmd,src->img,SRC_LAYOUT,dst->image.img,DST_LAYOUT,1,&copy);
    layout(cmd,&dst->image,ASPECT_C,DST_LAYOUT,TEX_LAYOUT,STAGE_T,VK_ACCESS_TRANSFER_WRITE_BIT,STAGE_FS,VK_ACCESS_SHADER_READ_BIT);
    layout(cmd,src,ASPECT_C,SRC_LAYOUT,COLOR_LAYOUT,STAGE_T,VK_ACCESS_TRANSFER_READ_BIT,STAGE_CLR,ACCESS_CLR);
    if(timed){
        vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,f->timestamps,3);
        f->timed=1;
    }
    dst->content++;
    if(whole){dst->last_src=f->write_id;dst->last_copy=dst->content;dst->last_frame=gpu.index+1;}
}
static void read_region(GLint x,GLint y,GLsizei w,GLsizei h,GLenum format,GLenum type,void *pixels){
    RenderFrame *f=gpu.current;
    if(gpu.diagnostic)fprintf(stderr,"VKR %u fb %u [%d,%d,%d,%d] %x %x\n",gpu.index,state.framebuffer,x,y,w,h,format,type);
    ASSERT((format==GL_RGBA||format==GL_RGB)&&type==GL_UNSIGNED_BYTE&&pixels);
    close_pass();if(f->held)resume_main(0);realize_all();
    if(!state.framebuffer)snapshot_screen(f);
    else if(snapshot.owner==tex.table+tex.fbo[state.framebuffer].color)snapshot_materialize();
    Image *im=active_color();VkImageLayout old=state.framebuffer?TEX_LAYOUT:COLOR_LAYOUT;
    ASSERT(x>=0&&y>=0&&w>0&&h>0&&x+w<=im->width&&y+h<=im->height);
    Buffer b=make_buffer((size_t)w*h*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT,HOST_FLAGS);
    layout(f->cmd,im,ASPECT_C,old,SRC_LAYOUT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_ACCESS_MEMORY_WRITE_BIT|VK_ACCESS_MEMORY_READ_BIT,
        STAGE_T,VK_ACCESS_TRANSFER_READ_BIT);
    VkBufferImageCopy c={.imageSubresource={1,0,0,1},.imageOffset={x,y,0},.imageExtent={w,h,1}};
    int flipped=gpu.kms&&!state.framebuffer;
    if(flipped)c.imageOffset.y=H-y-h;
    vkCmdCopyImageToBuffer(f->cmd,im->img,SRC_LAYOUT,b.buf,1,&c);
    layout(f->cmd,im,ASPECT_C,SRC_LAYOUT,old,STAGE_T,VK_ACCESS_TRANSFER_READ_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
        VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT);
    VkMemoryBarrier bar={INFO(MEMORY_BARRIER),.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(f->cmd,STAGE_T,VK_PIPELINE_STAGE_HOST_BIT,0,1,&bar,0,NULL,0,NULL);
    submit_batches(f);
    OK(vkWaitForFences(vk.dev,1,&f->fence,VK_TRUE,5000000000ull));
    OK(vkResetFences(vk.dev,1,&f->fence));
    if(flipped){
        unsigned bytes=format==GL_RGBA?4:3;
        for(int j=0;j<h;j++)for(int i=0;i<w;i++){
            uint8_t *dst=(uint8_t*)pixels+(j*w+i)*bytes;
            const uint8_t *src=(const uint8_t*)b.map+((h-1-j)*w+i)*4;
            dst[0]=src[2];dst[1]=src[1];dst[2]=src[0];
            if(bytes==4)dst[3]=src[3];
        }
    }else if(format==GL_RGBA)memcpy(pixels,b.map,(size_t)w*h*4);
    else for(int j=0;j<w*h;j++)memcpy((uint8_t*)pixels+j*3,(uint8_t*)b.map+j*4,3);
    drop_buffer(&b);
    OK(vkResetCommandPool(vk.dev,f->pool,0));
    VkCommandBufferBeginInfo bi={INFO(COMMAND_BUFFER_BEGIN_INFO),.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    OK(vkBeginCommandBuffer(f->upload,&bi));OK(vkBeginCommandBuffer(f->cmd,&bi));
    if(gpu.fuse)OK(vkBeginCommandBuffer(f->prepass,&bi));
    begin_recording();
}
