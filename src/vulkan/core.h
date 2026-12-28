/* Narrow Vulkan 1.3 renderer for the RK3326. No global driver changes. */
#pragma once
#include <vulkan/vulkan.h>
#include <shaderc/shaderc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stdarg.h>

static struct {
    VkInstance instance;
    VkPhysicalDevice gpu;
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceMemoryProperties mem;
    VkDevice dev;
    VkQueue queue;
    uint32_t family,timestamp_bits;
    VkFormat depth;
    shaderc_compiler_t compiler;
    int external,display;
    int bresenham;
    unsigned tile,tile_programs;
} vk;
static inline uint64_t ticks(void){
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}
__attribute__((noreturn, format(printf,1,2)))
static void fail(const char *fmt,...){
    fputs("VKERR ",stderr);
    va_list ap;
    va_start(ap,fmt);
    vfprintf(stderr,fmt,ap);
    va_end(ap);
    fputc('\n',stderr); fflush(stderr);
    _Exit(86);
}
#define OK(e) do { VkResult vk_status_=(e); if(vk_status_!=VK_SUCCESS) fail("%s:%d %s returned %d",__FILE__,__LINE__,#e,vk_status_); } while(0)
#define ASSERT(cond) do { if(!(cond)) fail("%s:%d %s",__FILE__,__LINE__,#cond); } while(0)
#define INFO(s) .sType=VK_STRUCTURE_TYPE_##s
static int has_ext(VkExtensionProperties *ext,uint32_t n,const char *name){
    for(uint32_t i=0;i<n;i++) if(!strcmp(ext[i].extensionName,name))return 1;
    return 0;
}
#include "milestones.h"
#include "device_calls.h"
static void vk_open(int probe){
    VkApplicationInfo app={INFO(APPLICATION_INFO),.pApplicationName="DavOS graphics",.apiVersion=VK_API_VERSION_1_3};
    VkExtensionProperties ext[512];
    uint32_t n=512;
    OK(vkEnumerateInstanceExtensionProperties(NULL,&n,ext));
    const char *instance_exts[]={VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_DISPLAY_EXTENSION_NAME};
    vk.display=probe && has_ext(ext,n,instance_exts[0])&&has_ext(ext,n,instance_exts[1]);
    VkInstanceCreateInfo ci={INFO(INSTANCE_CREATE_INFO),.pApplicationInfo=&app,
        .enabledExtensionCount=vk.display?2:0,.ppEnabledExtensionNames=instance_exts};
    OK(vkCreateInstance(&ci,NULL,&vk.instance));
    VkPhysicalDevice gpus[8]; n=8;
    OK(vkEnumeratePhysicalDevices(vk.instance,&n,gpus));
    for(uint32_t i=0;i<n;i++){
        vkGetPhysicalDeviceProperties(gpus[i],&vk.props);
        if(vk.props.vendorID==0x13b5 && strstr(vk.props.deviceName,"Mali-G31") &&
           vk.props.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) {vk.gpu=gpus[i];break;}
    }
    ASSERT(vk.gpu && vk.props.apiVersion>=VK_API_VERSION_1_3);
    vkGetPhysicalDeviceMemoryProperties(vk.gpu,&vk.mem);
    VkQueueFamilyProperties qs[16]; n=16;
    vkGetPhysicalDeviceQueueFamilyProperties(vk.gpu,&n,qs);
    for(vk.family=0;vk.family<n;vk.family++)if(qs[vk.family].queueFlags&VK_QUEUE_GRAPHICS_BIT)break;
    ASSERT(vk.family<n);
    vk.timestamp_bits=qs[vk.family].timestampValidBits;
    float priority=1;
    VkDeviceQueueCreateInfo qi={INFO(DEVICE_QUEUE_CREATE_INFO),.queueFamilyIndex=vk.family,.queueCount=1,.pQueuePriorities=&priority};
    VkPhysicalDeviceVulkan13Features f13={INFO(PHYSICAL_DEVICE_VULKAN_1_3_FEATURES)};
    VkPhysicalDeviceFeatures2 f={INFO(PHYSICAL_DEVICE_FEATURES_2),.pNext=&f13};
    vkGetPhysicalDeviceFeatures2(vk.gpu,&f);
    ASSERT(f13.dynamicRendering);
    f13=(VkPhysicalDeviceVulkan13Features){INFO(PHYSICAL_DEVICE_VULKAN_1_3_FEATURES),.dynamicRendering=VK_TRUE};
    VkPhysicalDeviceFeatures feats={.samplerAnisotropy=f.features.samplerAnisotropy,.robustBufferAccess=f.features.robustBufferAccess};
    n=512; OK(vkEnumerateDeviceExtensionProperties(vk.gpu,NULL,&n,ext));
    const char *device_exts[7]={VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME,
        VK_EXT_IMAGE_DRM_FORMAT_MODIFIER_EXTENSION_NAME,VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME};
    vk.external=has_ext(ext,n,device_exts[0])&&has_ext(ext,n,device_exts[1])&&has_ext(ext,n,device_exts[2])&&has_ext(ext,n,device_exts[3]);
    uint32_t enabled=vk.external?4u:0;
    VkPhysicalDeviceLineRasterizationFeaturesEXT line={INFO(PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES_EXT)};
    if(getenv("VKT_LINES")&&has_ext(ext,n,VK_EXT_LINE_RASTERIZATION_EXTENSION_NAME)){
        VkPhysicalDeviceFeatures2 query={INFO(PHYSICAL_DEVICE_FEATURES_2),.pNext=&line};
        vkGetPhysicalDeviceFeatures2(vk.gpu,&query);
        fprintf(stderr,"VK lines strict=%u exact=%u rect=%u subpixel=%u\n",
            vk.props.limits.strictLines,line.bresenhamLines,line.rectangularLines,vk.props.limits.subPixelPrecisionBits);
        if(line.bresenhamLines){
            vk.bresenham=1;
            device_exts[enabled++]=VK_EXT_LINE_RASTERIZATION_EXTENSION_NAME;
            line=(VkPhysicalDeviceLineRasterizationFeaturesEXT){INFO(PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES_EXT),
                .pNext=f13.pNext,.bresenhamLines=VK_TRUE};
            f13.pNext=&line;
        }
    }
    VkPhysicalDeviceShaderTileImageFeaturesEXT tile={INFO(PHYSICAL_DEVICE_SHADER_TILE_IMAGE_FEATURES_EXT)};
    if(getenv("VKT_TILE_POST")&&getenv("VKT_SNAPSHOT")&&f.features.independentBlend&&
       vk.props.limits.maxColorAttachments>=2&&has_ext(ext,n,VK_EXT_SHADER_TILE_IMAGE_EXTENSION_NAME)){
        VkPhysicalDeviceFeatures2 q={INFO(PHYSICAL_DEVICE_FEATURES_2),.pNext=&tile};
        vkGetPhysicalDeviceFeatures2(vk.gpu,&q);
        VkPhysicalDeviceShaderTileImagePropertiesEXT t={INFO(PHYSICAL_DEVICE_SHADER_TILE_IMAGE_PROPERTIES_EXT)};
        VkPhysicalDeviceProperties2 p={INFO(PHYSICAL_DEVICE_PROPERTIES_2),.pNext=&t};
        vkGetPhysicalDeviceProperties2(vk.gpu,&p);
        if(tile.shaderTileImageColorReadAccess&&t.shaderTileImageCoherentReadAccelerated){
            vk.tile=1;feats.independentBlend=VK_TRUE;
            ASSERT(enabled<sizeof(device_exts)/sizeof(device_exts[0]));
            device_exts[enabled++]=VK_EXT_SHADER_TILE_IMAGE_EXTENSION_NAME;
            tile=(VkPhysicalDeviceShaderTileImageFeaturesEXT){INFO(PHYSICAL_DEVICE_SHADER_TILE_IMAGE_FEATURES_EXT),
                .pNext=f13.pNext,.shaderTileImageColorReadAccess=VK_TRUE};
            f13.pNext=&tile;
        }
    }
    clocks_trace.active=!probe&&getenv("GTA_MEASURE")&&getenv("VKT_DEADLINES");
    if(clocks_trace.active&&vk.timestamp_bits==64&&has_ext(ext,n,VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME)){
        PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT domains=
            (PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT)vkGetInstanceProcAddr(vk.instance,"vkGetPhysicalDeviceCalibrateableTimeDomainsEXT");
        if(clock_domains(vk.gpu,domains)){
            ASSERT(enabled<sizeof(device_exts)/sizeof(device_exts[0]));
            device_exts[enabled++]=VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME;
            clocks_trace.available=1;
        }
    }
    VkDeviceCreateInfo di={INFO(DEVICE_CREATE_INFO),.queueCreateInfoCount=1,.pQueueCreateInfos=&qi,
        .pNext=&f13,.pEnabledFeatures=&feats,.enabledExtensionCount=enabled,.ppEnabledExtensionNames=device_exts};
    OK(vkCreateDevice(vk.gpu,&di,NULL,&vk.dev));
    clock_start(vk.dev);
    init_device_calls(vk.dev,vkGetDeviceProcAddr);
    vkGetDeviceQueue(vk.dev,vk.family,0,&vk.queue);
    VkFormatProperties props;
    vk.depth=VK_FORMAT_D24_UNORM_S8_UINT;
    vkGetPhysicalDeviceFormatProperties(vk.gpu,vk.depth,&props);
    if(!(props.optimalTilingFeatures&VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))vk.depth=VK_FORMAT_D32_SFLOAT_S8_UINT;
    fprintf(stderr,"VK GPU %s api %u.%u.%u ext %d depth %u mem %u align %zu\n",vk.props.deviceName,
        VK_API_VERSION_MAJOR(vk.props.apiVersion),VK_API_VERSION_MINOR(vk.props.apiVersion),VK_API_VERSION_PATCH(vk.props.apiVersion),
        vk.external,vk.depth,vk.props.limits.maxMemoryAllocationCount,(size_t)vk.props.limits.minUniformBufferOffsetAlignment);
}
static void vk_close(void){
    if(vk.compiler)shaderc_compiler_release(vk.compiler);
    clock_stop();
    device_calls=(DeviceCalls){0};
    vkDestroyDevice(vk.dev,NULL); vkDestroyInstance(vk.instance,NULL);
    memset(&vk,0,sizeof(vk));
}
static unsigned memory_type(uint32_t mask,VkMemoryPropertyFlags flags){
    for(unsigned i=0;i<vk.mem.memoryTypeCount;i++)
        if((mask&(1u<<i))&&(vk.mem.memoryTypes[i].propertyFlags&flags)==flags)return i;
    fail("memory type bits %x flags %x",mask,flags);
}
static VkDeviceMemory alloc_mem(VkMemoryRequirements r,VkMemoryPropertyFlags flags,const void *next){
    VkMemoryAllocateInfo ai={INFO(MEMORY_ALLOCATE_INFO),.allocationSize=r.size,.memoryTypeIndex=memory_type(r.memoryTypeBits,flags),.pNext=next};
    VkDeviceMemory mem;
    OK(vkAllocateMemory(vk.dev,&ai,NULL,&mem));
    return mem;
}
typedef struct { VkBuffer buf; VkDeviceMemory mem; void *map; VkDeviceSize size; } Buffer;
#define HOST_FLAGS (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
static Buffer make_buffer(VkDeviceSize size,VkBufferUsageFlags usage,VkMemoryPropertyFlags flags){
    Buffer b={.size=size};
    VkBufferCreateInfo ci={INFO(BUFFER_CREATE_INFO),.size=size,.usage=usage,.sharingMode=VK_SHARING_MODE_EXCLUSIVE};
    OK(vkCreateBuffer(vk.dev,&ci,NULL,&b.buf));
    VkMemoryRequirements r; vkGetBufferMemoryRequirements(vk.dev,b.buf,&r);
    b.mem=alloc_mem(r,flags,NULL);
    OK(vkBindBufferMemory(vk.dev,b.buf,b.mem,0));
    if(flags&VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)OK(vkMapMemory(vk.dev,b.mem,0,VK_WHOLE_SIZE,0,&b.map));
    return b;
}
static void drop_buffer(Buffer *b){
    if(b->map)vkUnmapMemory(vk.dev,b->mem);
    vkDestroyBuffer(vk.dev,b->buf,NULL);
    vkFreeMemory(vk.dev,b->mem,NULL);
    *b=(Buffer){0};
}
#include "storage.h"
typedef struct {
    Slice *storage;
    VkImage img;
    VkDeviceMemory mem;
    VkImageView view;
    int width,height,levels;
    VkFormat fmt;
} Image;
static VkImageView make_view(Image *im,VkImageAspectFlags aspect){
    VkImageViewCreateInfo vi={INFO(IMAGE_VIEW_CREATE_INFO),.image=im->img,.viewType=VK_IMAGE_VIEW_TYPE_2D,.format=im->fmt,
        .subresourceRange={aspect,0,im->levels,0,1}};
    VkImageView view;
    OK(vkCreateImageView(vk.dev,&vi,NULL,&view));
    return view;
}
/* The template has a driver handle and its immutable requirements.
 * No memory, view or descriptor is reserved. Only bind on real demand. */
typedef struct {
    Image image;
    VkMemoryRequirements requirements;
    VkBool32 required,preferred;
} Template;
static Template new_template(int w,int h,int levels,VkFormat fmt,VkImageUsageFlags usage,int optional){
    Image im={.width=w,.height=h,.levels=levels,.fmt=fmt};
    VkImageCreateInfo ci={INFO(IMAGE_CREATE_INFO),.imageType=VK_IMAGE_TYPE_2D,.format=fmt,.extent={w,h,1},
        .arrayLayers=1,.mipLevels=levels,.samples=VK_SAMPLE_COUNT_1_BIT,.tiling=VK_IMAGE_TILING_OPTIMAL,
        .usage=usage,.sharingMode=VK_SHARING_MODE_EXCLUSIVE,.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED};
    VkResult rc=vkCreateImage(vk.dev,&ci,NULL,&im.img);
    if(optional&&(rc==VK_ERROR_OUT_OF_DEVICE_MEMORY||rc==VK_ERROR_OUT_OF_HOST_MEMORY||
                  rc==VK_ERROR_TOO_MANY_OBJECTS))return (Template){0};
    OK(rc);
    VkMemoryDedicatedRequirements dedicated={INFO(MEMORY_DEDICATED_REQUIREMENTS)};
    VkMemoryRequirements2 result={INFO(MEMORY_REQUIREMENTS_2),.pNext=&dedicated};
    VkImageMemoryRequirementsInfo2 request={INFO(IMAGE_MEMORY_REQUIREMENTS_INFO_2),.image=im.img};
    vkGetImageMemoryRequirements2(vk.dev,&request,&result);
    return (Template){im,result.memoryRequirements,dedicated.requiresDedicatedAllocation,dedicated.prefersDedicatedAllocation};
}
static Image bind_template(Template blank,VkImageAspectFlags aspect){
    Image im=blank.image;
    ASSERT(im.img&&!im.mem&&!im.storage&&!im.view);
    VkMemoryRequirements r=blank.requirements;
    /* A preferred dedicated allocation is optional. Required allocations
     * and all externally shared framebuffer images stay separate. */
    if(aspect==VK_IMAGE_ASPECT_COLOR_BIT&&!blank.required&&
       (!blank.preferred||images.enabled==2))im.storage=image_find(r);
    if(im.storage)im.mem=im.storage->block->memory;
    else{
        VkMemoryDedicatedAllocateInfo owner={INFO(MEMORY_DEDICATED_ALLOCATE_INFO),.image=im.img};
        im.mem=alloc_mem(r,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,blank.required?&owner:NULL);
    }
    OK(vkBindImageMemory(vk.dev,im.img,im.mem,im.storage?im.storage->offset:0));
    im.view=make_view(&im,aspect);
    return im;
}
static Image make_image(int w,int h,int levels,VkFormat fmt,VkImageUsageFlags usage,VkImageAspectFlags aspect){
    return bind_template(new_template(w,h,levels,fmt,usage,0),aspect);
}
static void drop_image(Image *im){
    if(im->view)vkDestroyImageView(vk.dev,im->view,NULL);
    if(im->img)vkDestroyImage(vk.dev,im->img,NULL);
    if(im->storage)image_release(im->storage);
    else if(im->mem)vkFreeMemory(vk.dev,im->mem,NULL);
    *im=(Image){0};
}
static inline void layout(VkCommandBuffer cmd,Image *im,VkImageAspectFlags aspect,
                          VkImageLayout from,VkImageLayout to,VkPipelineStageFlags sa,VkAccessFlags a,
                          VkPipelineStageFlags sb,VkAccessFlags b){
    VkImageMemoryBarrier bar={INFO(IMAGE_MEMORY_BARRIER),.image=im->img,.oldLayout=from,.newLayout=to,
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
        .srcAccessMask=a,.dstAccessMask=b,.subresourceRange={aspect,0,im->levels,0,1}};
    vkCmdPipelineBarrier(cmd,sa,sb,0,0,NULL,0,NULL,1,&bar);
}
static VkShaderModule shader(const char *source,shaderc_shader_kind kind,int optimize){
    if(!vk.compiler)vk.compiler=shaderc_compiler_initialize();
    ASSERT(vk.compiler);
    shaderc_compile_options_t opt=shaderc_compile_options_initialize(); ASSERT(opt);
    shaderc_compile_options_set_target_env(opt,shaderc_target_env_vulkan,shaderc_env_version_vulkan_1_2);
    if(optimize)shaderc_compile_options_set_optimization_level(opt,shaderc_optimization_level_performance);
    shaderc_compilation_result_t result=shaderc_compile_into_spv(vk.compiler,source,strlen(source),kind,"vk_runtime","main",opt);
    ASSERT(result);
    if(shaderc_result_get_compilation_status(result)!=shaderc_compilation_status_success)
        fail("shaderc %s",shaderc_result_get_error_message(result));
    VkShaderModuleCreateInfo ci={INFO(SHADER_MODULE_CREATE_INFO),.codeSize=shaderc_result_get_length(result),
        .pCode=(const uint32_t*)shaderc_result_get_bytes(result)};
    VkShaderModule module;
    OK(vkCreateShaderModule(vk.dev,&ci,NULL,&module));
    shaderc_result_release(result);
    shaderc_compile_options_release(opt);
    return module;
}
