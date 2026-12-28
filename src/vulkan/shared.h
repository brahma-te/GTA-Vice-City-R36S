#pragma once
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <fcntl.h>

/* Give the GPU a linear dma-buf as the actual render target. */
typedef struct { Image im; int fd; unsigned pitch; size_t size; } Shared;
/* Rendering to an optimal image is optional. The presentation image
 * must also be a valid transfer destination for non-postprocess frames.
 * The ordinary direct rendering path retains its original requirements. */
static int snapshot_enabled;
static int snapshot_support(void){
    VkFormat fmt=VK_FORMAT_B8G8R8A8_UNORM;
    VkFormatProperties format;
    vkGetPhysicalDeviceFormatProperties(vk.gpu,fmt,&format);
    VkFormatFeatureFlags need=VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|
        VK_FORMAT_FEATURE_BLIT_SRC_BIT|VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
    if((format.optimalTilingFeatures&need)!=need)return 0;
    VkPhysicalDeviceImageDrmFormatModifierInfoEXT linear={
        INFO(PHYSICAL_DEVICE_IMAGE_DRM_FORMAT_MODIFIER_INFO_EXT),.drmFormatModifier=0,
        .sharingMode=VK_SHARING_MODE_EXCLUSIVE};
    VkPhysicalDeviceExternalImageFormatInfo handle={INFO(PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO),
        .pNext=&linear,.handleType=VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT};
    VkPhysicalDeviceImageFormatInfo2 info={INFO(PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2),.pNext=&handle,
        .type=VK_IMAGE_TYPE_2D,.format=fmt,.tiling=VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT,
        .usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    VkExternalImageFormatProperties ext={INFO(EXTERNAL_IMAGE_FORMAT_PROPERTIES)};
    VkImageFormatProperties2 result={INFO(IMAGE_FORMAT_PROPERTIES_2),.pNext=&ext};
    return vkGetPhysicalDeviceImageFormatProperties2(vk.gpu,&info,&result)==VK_SUCCESS&&
        (ext.externalMemoryProperties.externalMemoryFeatures&VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT)&&
        result.imageFormatProperties.maxExtent.width>=640&&result.imageFormatProperties.maxExtent.height>=480;
}
static Shared share_create(unsigned w,unsigned h,VkFormat format){
    ASSERT(vk.external);
    unsigned pitch=w*4; ASSERT(pitch%256==0 && h%16==0);
    Shared s={.im={.width=w,.height=h,.levels=1,.fmt=format},.fd=-1,.pitch=pitch};
    VkExternalMemoryHandleTypeFlagBits kind=VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
    VkSubresourceLayout plane={.rowPitch=pitch};
    VkImageDrmFormatModifierExplicitCreateInfoEXT explicit={INFO(IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT),
        .drmFormatModifier=0,.drmFormatModifierPlaneCount=1,.pPlaneLayouts=&plane};
    VkExternalMemoryImageCreateInfo ex={INFO(EXTERNAL_MEMORY_IMAGE_CREATE_INFO),.handleTypes=kind,.pNext=&explicit};
    VkImageCreateInfo ci={INFO(IMAGE_CREATE_INFO),.imageType=VK_IMAGE_TYPE_2D,.format=format,.extent={w,h,1},
        .arrayLayers=1,.mipLevels=1,.samples=VK_SAMPLE_COUNT_1_BIT,.tiling=VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT,
        .usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|
            (snapshot_enabled?VK_IMAGE_USAGE_TRANSFER_DST_BIT:0),
        .sharingMode=VK_SHARING_MODE_EXCLUSIVE,.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED,.pNext=&ex};
    OK(vkCreateImage(vk.dev,&ci,NULL,&s.im.img));
    VkMemoryRequirements r;
    vkGetImageMemoryRequirements(vk.dev,s.im.img,&r);
    int heap=open("/dev/dma_heap/system-uncached",O_RDWR|O_CLOEXEC); ASSERT(heap>=0);
    struct dma_heap_allocation_data a={.len=r.size,.fd_flags=O_CLOEXEC|O_RDWR};
    ASSERT(ioctl(heap,DMA_HEAP_IOCTL_ALLOC,&a)==0);
    close(heap);
    s.fd=a.fd;
    s.size=r.size;
    PFN_vkGetMemoryFdPropertiesKHR get=(PFN_vkGetMemoryFdPropertiesKHR)vkGetDeviceProcAddr(vk.dev,"vkGetMemoryFdPropertiesKHR");
    ASSERT(get);
    VkMemoryFdPropertiesKHR props={INFO(MEMORY_FD_PROPERTIES_KHR)};
    OK(get(vk.dev,kind,s.fd,&props));
    r.memoryTypeBits&=props.memoryTypeBits;
    VkMemoryDedicatedAllocateInfo dedicated={INFO(MEMORY_DEDICATED_ALLOCATE_INFO),.image=s.im.img};
    VkImportMemoryFdInfoKHR import={INFO(IMPORT_MEMORY_FD_INFO_KHR),.handleType=kind,.fd=fcntl(s.fd,F_DUPFD_CLOEXEC,3),.pNext=&dedicated};
    ASSERT(import.fd>=0);
    s.im.mem=alloc_mem(r,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,&import);
    OK(vkBindImageMemory(vk.dev,s.im.img,s.im.mem,0));
    s.im.view=make_view(&s.im,VK_IMAGE_ASPECT_COLOR_BIT);
    return s;
}
static void share_drop(Shared *s){
    drop_image(&s->im);
    close(s->fd);
    s->fd=-1;
}
static inline void share_acquire(VkCommandBuffer cmd,Image *im){
    VkImageMemoryBarrier bar={INFO(IMAGE_MEMORY_BARRIER),.image=im->img,.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,.srcQueueFamilyIndex=VK_QUEUE_FAMILY_FOREIGN_EXT,
        .dstQueueFamilyIndex=vk.family,.dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_COLOR_ATTACHMENT_READ_BIT,
        .subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,0,0,NULL,0,NULL,1,&bar);
}
static inline void share_release(VkCommandBuffer cmd,Image *im){
    VkImageMemoryBarrier bar={INFO(IMAGE_MEMORY_BARRIER),.image=im->img,.oldLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .newLayout=VK_IMAGE_LAYOUT_GENERAL,.srcQueueFamilyIndex=vk.family,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_FOREIGN_EXT,
        .srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|(snapshot_enabled?VK_ACCESS_TRANSFER_WRITE_BIT:0),.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|(snapshot_enabled?VK_PIPELINE_STAGE_TRANSFER_BIT:0),VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,NULL,0,NULL,1,&bar);
}
