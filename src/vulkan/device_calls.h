#pragma once
/* The renderer owns one Vulkan 1.3 device. Resolve hot commands through
 * that device's own dispatch chain before any workers start. The pointers
 * are valid only for its command buffers, until all workers have joined. */
typedef struct {
    PFN_vkCmdBindPipeline BindPipeline;
    PFN_vkCmdBindDescriptorSets BindDescriptorSets;
    PFN_vkCmdBindVertexBuffers BindVertexBuffers;
    PFN_vkCmdBindIndexBuffer BindIndexBuffer;
    PFN_vkCmdPushConstants PushConstants;
    PFN_vkCmdDraw Draw;
    PFN_vkCmdDrawIndexed DrawIndexed;
    PFN_vkCmdSetViewport SetViewport;
    PFN_vkCmdSetScissor SetScissor;
    PFN_vkCmdPipelineBarrier PipelineBarrier;
    PFN_vkCmdBeginRendering BeginRendering;
    PFN_vkCmdEndRendering EndRendering;
} DeviceCalls;
static DeviceCalls device_calls;
static void init_device_calls(VkDevice device,PFN_vkGetDeviceProcAddr get){
    DeviceCalls next={0};
    next.BindPipeline=(PFN_vkCmdBindPipeline)get(device,"vkCmdBindPipeline");
    ASSERT(next.BindPipeline);
    next.BindDescriptorSets=(PFN_vkCmdBindDescriptorSets)get(device,"vkCmdBindDescriptorSets");
    ASSERT(next.BindDescriptorSets);
    next.BindVertexBuffers=(PFN_vkCmdBindVertexBuffers)get(device,"vkCmdBindVertexBuffers");
    ASSERT(next.BindVertexBuffers);
    next.BindIndexBuffer=(PFN_vkCmdBindIndexBuffer)get(device,"vkCmdBindIndexBuffer");
    ASSERT(next.BindIndexBuffer);
    next.PushConstants=(PFN_vkCmdPushConstants)get(device,"vkCmdPushConstants");
    ASSERT(next.PushConstants);
    next.Draw=(PFN_vkCmdDraw)get(device,"vkCmdDraw");
    ASSERT(next.Draw);
    next.DrawIndexed=(PFN_vkCmdDrawIndexed)get(device,"vkCmdDrawIndexed");
    ASSERT(next.DrawIndexed);
    next.SetViewport=(PFN_vkCmdSetViewport)get(device,"vkCmdSetViewport");
    ASSERT(next.SetViewport);
    next.SetScissor=(PFN_vkCmdSetScissor)get(device,"vkCmdSetScissor");
    ASSERT(next.SetScissor);
    next.PipelineBarrier=(PFN_vkCmdPipelineBarrier)get(device,"vkCmdPipelineBarrier");
    ASSERT(next.PipelineBarrier);
    next.BeginRendering=(PFN_vkCmdBeginRendering)get(device,"vkCmdBeginRendering");
    ASSERT(next.BeginRendering);
    next.EndRendering=(PFN_vkCmdEndRendering)get(device,"vkCmdEndRendering");
    ASSERT(next.EndRendering);
    device_calls=next;
}
#define vkCmdBindPipeline(...) device_calls.BindPipeline(__VA_ARGS__)
#define vkCmdBindDescriptorSets(...) device_calls.BindDescriptorSets(__VA_ARGS__)
#define vkCmdBindVertexBuffers(...) device_calls.BindVertexBuffers(__VA_ARGS__)
#define vkCmdBindIndexBuffer(...) device_calls.BindIndexBuffer(__VA_ARGS__)
#define vkCmdPushConstants(...) device_calls.PushConstants(__VA_ARGS__)
#define vkCmdDraw(...) device_calls.Draw(__VA_ARGS__)
#define vkCmdDrawIndexed(...) device_calls.DrawIndexed(__VA_ARGS__)
#define vkCmdSetViewport(...) device_calls.SetViewport(__VA_ARGS__)
#define vkCmdSetScissor(...) device_calls.SetScissor(__VA_ARGS__)
#define vkCmdPipelineBarrier(...) device_calls.PipelineBarrier(__VA_ARGS__)
#define vkCmdBeginRendering(...) device_calls.BeginRendering(__VA_ARGS__)
#define vkCmdEndRendering(...) device_calls.EndRendering(__VA_ARGS__)
