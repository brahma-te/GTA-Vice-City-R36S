#pragma once
#include "overwrite.h"
/* The normal pass stores both depth and stencil for later use. Record
 * just the first screen pass following a copy into a small secondary so
 * we know whether another pass actually needs these values before
 * selecting the store operations. Neither the color attachment nor
 * the order of commands changes. */
static struct {
    unsigned started,final,depth_reads,stencil_reads;
} tail_stats;
static inline int late_pass_allowed(const RenderFrame *f,unsigned offscreen_target,
                                    unsigned resume,GLbitfield clear){
    return f->tail.secondary&&!f->tail.used&&!f->tail.primary&&!f->pass&&!f->held&&
           !offscreen_target&&resume&&!clear&&f->copies;
}
static inline void late_mark(RenderFrame *f,const FixedState *s){
    if(!f->tail.primary)return;
    if(s->depth_test&&s->depth_func!=GL_ALWAYS&&s->depth_func!=GL_NEVER)f->tail.read_depth=1;
    if(s->stencil)f->tail.read_stencil=1;
}
static inline void late_ops(VkRenderingAttachmentInfo *ds,int reads,int final){
    if(!final)return;
    ds->storeOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
    if(!reads&&ds->loadOp==VK_ATTACHMENT_LOAD_OP_LOAD)
        ds->loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
}
static void late_begin(RenderFrame *f,const VkRenderingInfo *ri){
    ASSERT(!f->tail.primary&&f->cmd!=f->tail.secondary&&ri->pDepthAttachment&&ri->pStencilAttachment);
    ASSERT(ri->colorAttachmentCount==1&&ri->layerCount==1&&!ri->viewMask&&!ri->flags&&
           !ri->renderArea.offset.x&&!ri->renderArea.offset.y&&
           ri->renderArea.extent.width==W&&ri->renderArea.extent.height==H);
    f->tail.color=ri->pColorAttachments[0];
    f->tail.depth=*ri->pDepthAttachment;
    f->tail.stencil=*ri->pStencilAttachment;
    VkCommandBufferInheritanceRenderingInfo format={INFO(COMMAND_BUFFER_INHERITANCE_RENDERING_INFO),
        .colorAttachmentCount=1,.pColorAttachmentFormats=&f->target.im.fmt,.depthAttachmentFormat=vk.depth,
        .stencilAttachmentFormat=vk.depth,.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT};
    VkCommandBufferInheritanceInfo inheritance={INFO(COMMAND_BUFFER_INHERITANCE_INFO),.pNext=&format};
    VkCommandBufferBeginInfo bi={INFO(COMMAND_BUFFER_BEGIN_INFO),
        .flags=VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT|VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
        .pInheritanceInfo=&inheritance};
    OK(vkBeginCommandBuffer(f->tail.secondary,&bi));
    f->tail.primary=f->cmd;f->cmd=f->tail.secondary;f->tail.used=1;
    f->tail.read_depth=f->tail.read_stencil=f->tail.checked=0;
    begin_recording();
    tail_stats.started++;
}
static void late_end(RenderFrame *f,int final){
    ASSERT(f->pass&&f->cmd==f->tail.secondary&&f->tail.primary&&!f->held&&!state.framebuffer);
    OK(vkEndCommandBuffer(f->cmd));
    f->cmd=f->tail.primary;f->tail.primary=VK_NULL_HANDLE;
    if(final){
        tail_stats.final++;
        tail_stats.depth_reads+=f->tail.read_depth;
        tail_stats.stencil_reads+=f->tail.read_stencil;
    }
    late_ops(&f->tail.depth,f->tail.read_depth,final);
    late_ops(&f->tail.stencil,f->tail.read_stencil,final);
    VkRenderingInfo ri={INFO(RENDERING_INFO),.flags=VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT,
        .renderArea={{0,0},{W,H}},.layerCount=1,.colorAttachmentCount=1,.pColorAttachments=&f->tail.color,
        .pDepthAttachment=&f->tail.depth,.pStencilAttachment=&f->tail.stencil};
    vkCmdBeginRendering(f->cmd,&ri);
    vkCmdExecuteCommands(f->cmd,1,&f->tail.secondary);
    vkCmdEndRendering(f->cmd);
    f->pass=0;
    begin_recording(); /* Executing a secondary invalidates primary state. */
}
static void late_close(void){
    cover_close();
    if(gpu.diagnostic&&tail_stats.started)
        fprintf(stderr,"VK late passes=%u final=%u depth=%u stencil=%u\n",tail_stats.started,tail_stats.final,
                tail_stats.depth_reads,tail_stats.stencil_reads);
    memset(&tail_stats,0,sizeof(tail_stats));
}
