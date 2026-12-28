/* CPU-only trace for both the final pass and an interrupted pass. The
 * test executable does not link to a Vulkan loader or submit any work. */
#pragma once
static struct {
    VkCommandBuffer primary,secondary;
    VkRenderingAttachmentInfo color,depth,stencil;
    unsigned step;
} late_trace;
VKAPI_ATTR VkResult VKAPI_CALL vkBeginCommandBuffer(VkCommandBuffer cmd,const VkCommandBufferBeginInfo *b){
    ASSERT(late_trace.step++==0&&cmd==late_trace.secondary&&b);
    ASSERT(b->sType==VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    ASSERT(b->flags==(VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT|VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT));
    const VkCommandBufferInheritanceInfo *i=b->pInheritanceInfo;
    ASSERT(i&&i->sType==VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO&&!i->renderPass&&!i->framebuffer);
    const VkCommandBufferInheritanceRenderingInfo *r=i->pNext;
    ASSERT(r&&r->sType==VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_RENDERING_INFO);
    ASSERT(!r->viewMask&&!r->flags&&r->colorAttachmentCount==1&&r->pColorAttachmentFormats);
    ASSERT(r->pColorAttachmentFormats[0]==VK_FORMAT_B8G8R8A8_UNORM);
    ASSERT(r->depthAttachmentFormat==vk.depth&&r->stencilAttachmentFormat==vk.depth);
    ASSERT(r->rasterizationSamples==VK_SAMPLE_COUNT_1_BIT);
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL vkEndCommandBuffer(VkCommandBuffer cmd){
    ASSERT(late_trace.step++==1&&cmd==late_trace.secondary);
    return VK_SUCCESS;
}
static void check_attachment(const VkRenderingAttachmentInfo *actual,const VkRenderingAttachmentInfo *expected){
    ASSERT(actual&&actual->sType==VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
    ASSERT(actual->imageView==expected->imageView&&actual->imageLayout==expected->imageLayout);
    ASSERT(actual->loadOp==expected->loadOp&&actual->storeOp==expected->storeOp);
    ASSERT(!actual->resolveImageView&&!actual->resolveMode);
}
static VKAPI_ATTR void VKAPI_CALL trace_render_begin(VkCommandBuffer cmd,const VkRenderingInfo *r){
    ASSERT(late_trace.step++==2&&cmd==late_trace.primary);
    ASSERT(r&&r->sType==VK_STRUCTURE_TYPE_RENDERING_INFO);
    ASSERT(r->flags==VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT);
    ASSERT(r->layerCount==1&&!r->viewMask&&r->colorAttachmentCount==1);
    ASSERT(!r->renderArea.offset.x&&!r->renderArea.offset.y);
    ASSERT(r->renderArea.extent.width==W&&r->renderArea.extent.height==H);
    check_attachment(r->pColorAttachments,&late_trace.color);
    check_attachment(r->pDepthAttachment,&late_trace.depth);
    check_attachment(r->pStencilAttachment,&late_trace.stencil);
}
VKAPI_ATTR void VKAPI_CALL vkCmdExecuteCommands(VkCommandBuffer primary,uint32_t count,const VkCommandBuffer *cmd){
    ASSERT(late_trace.step++==3&&primary==late_trace.primary&&count==1&&cmd&&*cmd==late_trace.secondary);
}
static VKAPI_ATTR void VKAPI_CALL trace_render_end(VkCommandBuffer cmd){
    ASSERT(late_trace.step++==4&&cmd==late_trace.primary);
}
static void mark_bindings_for_test(void){
    state.pipe=(VkPipeline)(uintptr_t)17;state.set=(VkDescriptorSet)(uintptr_t)18;
    state.bound=(VkBuffer)(uintptr_t)19;state.ibuf=(VkBuffer)(uintptr_t)20;
    state.zeros_bound=1;state.changed=state.viewport=state.dirty=0;
}
static void expect_binding_reset(void){
    ASSERT(!state.pipe&&!state.set&&!state.bound&&!state.ibuf&&!state.zeros_bound);
    ASSERT(state.changed&&state.viewport&&state.dirty);
}
static void late_trace_test(void){
    const DeviceCalls prior=device_calls;
    const VkFormat old_depth=vk.depth;
    __typeof__(state) old_state=state;
    device_calls.BeginRendering=trace_render_begin;
    device_calls.EndRendering=trace_render_end;
    vk.depth=VK_FORMAT_D24_UNORM_S8_UINT;
    state.framebuffer=0;
    ASSERT(!tail_stats.started&&!tail_stats.final);
    for(unsigned mask=0;mask<8;mask++){
        int last=!!(mask&1),depth=!!(mask&2),stencil=!!(mask&4);
        RenderFrame f={0};
        late_trace.step=0;
        late_trace.primary=f.cmd=(VkCommandBuffer)(uintptr_t)1;
        late_trace.secondary=f.tail.secondary=(VkCommandBuffer)(uintptr_t)2;
        f.target.im.fmt=VK_FORMAT_B8G8R8A8_UNORM;f.copies=1;
        VkRenderingAttachmentInfo c={INFO(RENDERING_ATTACHMENT_INFO),.imageView=(VkImageView)(uintptr_t)3,
            .imageLayout=COLOR_LAYOUT,.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD,.storeOp=VK_ATTACHMENT_STORE_OP_STORE};
        VkRenderingAttachmentInfo ds=c;ds.imageView=(VkImageView)(uintptr_t)4;ds.imageLayout=DEPTH_LAYOUT;
        VkRenderingInfo r={INFO(RENDERING_INFO),.renderArea={{0,0},{W,H}},.layerCount=1,
            .colorAttachmentCount=1,.pColorAttachments=&c,.pDepthAttachment=&ds,.pStencilAttachment=&ds};
        late_trace.color=c;late_trace.depth=late_trace.stencil=ds;
        if(last){
            late_trace.depth.storeOp=late_trace.stencil.storeOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
            if(!depth)late_trace.depth.loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            if(!stencil)late_trace.stencil.loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        }
        ASSERT(late_pass_allowed(&f,0,1,0));
        mark_bindings_for_test();
        late_begin(&f,&r);
        expect_binding_reset();
        ASSERT(f.cmd==late_trace.secondary&&f.tail.primary==late_trace.primary&&f.tail.used);
        /* The caller's stack descriptors expire before the pass closes. */
        memset(&c,0,sizeof(c));memset(&ds,0,sizeof(ds));
        f.pass=1;
        late_mark(&f,&(FixedState){.depth_test=depth,.depth_func=GL_LEQUAL,.stencil=stencil});
        late_mark(&f,&(FixedState){0});
        mark_bindings_for_test();
        late_end(&f,last);
        expect_binding_reset();
        ASSERT(late_trace.step==5&&f.cmd==late_trace.primary&&!f.tail.primary&&!f.pass);
        ASSERT(!late_pass_allowed(&f,0,1,0));
    }
    ASSERT(tail_stats.started==8&&tail_stats.final==4&&tail_stats.depth_reads==2&&tail_stats.stencil_reads==2);
    late_close();
    ASSERT(!tail_stats.started&&!tail_stats.final&&!tail_stats.depth_reads&&!tail_stats.stencil_reads);
    device_calls=prior;vk.depth=old_depth;state=old_state;
    puts("Last pass: 8 command traces, final and interrupted, depth, stencil and state recovery");
}
