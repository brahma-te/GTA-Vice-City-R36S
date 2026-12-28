#pragma once
/* A newly created image has no outstanding user. The transfer command
 * buffer runs before both graphics buffers. Record independent images
 * together with one pair of barriers, retaining exactly the original
 * per-image transitions and the same individual copy commands. No GL
 * pointers or shared CPU ownership survive a call to append_copy(). */
enum { COPY_IMAGES=64, COPY_SPANS=192 };
static struct {
    VkCommandBuffer command;
    unsigned enabled,images,regions;
    VkImageMemoryBarrier before[COPY_IMAGES],after[COPY_IMAGES];
    VkBuffer sources[COPY_IMAGES];
    VkBufferImageCopy spans[COPY_SPANS];
    uint64_t count,batches,levels,rest;
    unsigned peak;
} copy_set;

static void flush_copy_set(VkCommandBuffer command){
    if(!copy_set.images)return;
    ASSERT(command&&command==copy_set.command&&copy_set.images<=COPY_IMAGES);
    vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,STAGE_T,0,
        0,NULL,0,NULL,copy_set.images,copy_set.before);
    unsigned start=0;
    for(unsigned i=0;i<copy_set.images;i++){
        VkImageMemoryBarrier *b=copy_set.before+i;
        unsigned n=b->subresourceRange.levelCount;
        ASSERT(n&&n<=copy_set.regions-start);
        vkCmdCopyBufferToImage(command,copy_set.sources[i],b->image,DST_LAYOUT,n,copy_set.spans+start);
        start+=n;
    }
    ASSERT(start==copy_set.regions);
    vkCmdPipelineBarrier(command,STAGE_T,STAGE_FS,0,0,NULL,0,NULL,copy_set.images,copy_set.after);
    copy_set.count+=copy_set.images;copy_set.levels+=copy_set.regions;
    if(copy_set.images>copy_set.peak)copy_set.peak=copy_set.images;
    copy_set.batches++;
    copy_set.images=copy_set.regions=0;
    copy_set.command=VK_NULL_HANDLE;
}
static void append_copy(VkCommandBuffer cmd,VkImage image,VkBuffer source,unsigned n,
                        const VkBufferImageCopy *spans){
    ASSERT(cmd&&image&&source&&spans&&n&&n<=COPY_SPANS&&copy_set.enabled);
    if(copy_set.images==COPY_IMAGES||n>COPY_SPANS-copy_set.regions)flush_copy_set(cmd);
    if(!copy_set.images)copy_set.command=cmd;
    ASSERT(cmd==copy_set.command);
    unsigned i=copy_set.images++;
    VkImageMemoryBarrier barrier={INFO(IMAGE_MEMORY_BARRIER),
        .oldLayout=VK_IMAGE_LAYOUT_UNDEFINED,.newLayout=DST_LAYOUT,
        .srcAccessMask=0,.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
        .image=image,.subresourceRange={ASPECT_C,0,n,0,1}};
    copy_set.before[i]=barrier;
    barrier.oldLayout=DST_LAYOUT;barrier.newLayout=TEX_LAYOUT;
    barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    copy_set.after[i]=barrier;
    copy_set.sources[i]=source;
    memcpy(copy_set.spans+copy_set.regions,spans,(size_t)n*sizeof(*spans));
    copy_set.regions+=n;
}
static void copy_set_close(void){
    /* Commands in a partially recorded final frame are abandoned with
     * that frame. This queue only holds copies of non-owning handles. */
    if(copy_set.enabled&&gpu.diagnostic)
        fprintf(stderr,"VK copy sets images=%llu groups=%llu levels=%llu peak=%u fallback=%llu abandoned=%u\n",
            (unsigned long long)copy_set.count,(unsigned long long)copy_set.batches,
            (unsigned long long)copy_set.levels,copy_set.peak,
            (unsigned long long)copy_set.rest,copy_set.images);
    memset(&copy_set,0,sizeof(copy_set));
}
