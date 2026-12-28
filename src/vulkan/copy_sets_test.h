#pragma once
static struct {
    unsigned done,open,pending,before,after,span;
    VkCommandBuffer cmd;
} tape;
static unsigned fixture_mips(unsigned i){return i<=140?1:1+(i*7u)%10u;}
static unsigned fixture_size(unsigned n,unsigned level){return (n>>level)?n>>level:1;}
static VKAPI_ATTR void VKAPI_CALL watch_barrier(VkCommandBuffer cmd,VkPipelineStageFlags src,VkPipelineStageFlags dst,
    VkDependencyFlags flags,uint32_t nm,const VkMemoryBarrier *mb,uint32_t nb,const VkBufferMemoryBarrier *bb,
    uint32_t count,const VkImageMemoryBarrier *images){
    int first=src==VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    ASSERT(cmd==tape.cmd&&!flags&&!nm&&!nb&&!mb&&!bb&&images&&count&&count<=COPY_IMAGES);
    if(first){
        ASSERT(dst==STAGE_T&&!tape.open&&!tape.pending);
        tape.before++;tape.pending=count;tape.open=count;
    }else{
        ASSERT(src==STAGE_T&&dst==STAGE_FS&&tape.open==count&&!tape.pending);
        tape.after++;tape.open=0;
    }
    unsigned base=tape.done-(first?0:count);
    for(unsigned i=0;i<count;i++){
        const VkImageMemoryBarrier *a=images+i;
        ASSERT(a->sType==VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER&&!a->pNext);
        ASSERT(a->image==(VkImage)(uintptr_t)(base+i+1));
        ASSERT(a->srcQueueFamilyIndex==VK_QUEUE_FAMILY_IGNORED&&a->dstQueueFamilyIndex==VK_QUEUE_FAMILY_IGNORED);
        ASSERT(a->oldLayout==(first?VK_IMAGE_LAYOUT_UNDEFINED:DST_LAYOUT)&&a->newLayout==(first?DST_LAYOUT:TEX_LAYOUT));
        ASSERT(a->srcAccessMask==(first?0:VK_ACCESS_TRANSFER_WRITE_BIT));
        ASSERT(a->dstAccessMask==(first?VK_ACCESS_TRANSFER_WRITE_BIT:VK_ACCESS_SHADER_READ_BIT));
        const VkImageSubresourceRange *r=&a->subresourceRange;
        ASSERT(r->aspectMask==ASPECT_C&&!r->baseMipLevel&&!r->baseArrayLayer&&r->layerCount==1);
        ASSERT(r->levelCount==fixture_mips(base+i+1));
    }
}
VKAPI_ATTR void VKAPI_CALL vkCmdCopyBufferToImage(VkCommandBuffer cmd,VkBuffer src,VkImage dst,
    VkImageLayout layout,uint32_t count,const VkBufferImageCopy *items){
    ASSERT(cmd==tape.cmd&&tape.open&&tape.pending&&items&&layout==DST_LAYOUT);
    unsigned id=++tape.done;
    ASSERT(src==(VkBuffer)(uintptr_t)(id+6000)&&dst==(VkImage)(uintptr_t)id&&count==fixture_mips(id));
    tape.pending--;tape.span+=count;
    for(unsigned i=0;i<count;i++){
        const VkBufferImageCopy *q=items+i;
        ASSERT(q->bufferOffset==((VkDeviceSize)id<<32)+i*256&&!q->bufferImageHeight&&!q->bufferRowLength);
        ASSERT(q->imageSubresource.aspectMask==ASPECT_C&&q->imageSubresource.mipLevel==i);
        ASSERT(!q->imageSubresource.baseArrayLayer&&q->imageSubresource.layerCount==1);
        ASSERT(!q->imageOffset.x&&!q->imageOffset.y&&!q->imageOffset.z);
        ASSERT(q->imageExtent.width==fixture_size(512,i)&&q->imageExtent.height==fixture_size(32,i)&&q->imageExtent.depth==1);
    }
}
static void sets_test(void){
    DeviceCalls old=device_calls;
    device_calls.PipelineBarrier=watch_barrier;
    ASSERT(!copy_set.enabled&&!copy_set.images);
    tape.cmd=(VkCommandBuffer)(uintptr_t)907;
    Texture t={.width=512,.height=32};
    Level items[MAX_MIP];t.pending=items;
    ASSERT(!queue_texture_copy(tape.cmd,&t));
    copy_set.enabled=1;
    unsigned levels=0,skipped=0;
    for(unsigned id=1;id<=5000;id++){
        t.image.img=(VkImage)(uintptr_t)id;
        t.image.levels=t.levels=fixture_mips(id);
        for(int i=0;i<t.levels;i++)items[i]=(Level){.w=fixture_size(512,i),.h=fixture_size(32,i),
            .buffer=(VkBuffer)(uintptr_t)(6000+id),.offset=((VkDeviceSize)id<<32)+i*256};
        if(!(id%103)){
            Level *last=items+t.levels-1,good=*last;
            last->buffer=VK_NULL_HANDLE;
            ASSERT(!queue_texture_copy(tape.cmd,&t)&&!copy_set.images&&tape.done==id-1);skipped++;
            *last=good;last->w++;ASSERT(!queue_texture_copy(tape.cmd,&t));skipped++;
            if(t.levels>1){
                *last=good;last->buffer=(VkBuffer)(uintptr_t)1;
                ASSERT(!queue_texture_copy(tape.cmd,&t));skipped++;
            }
            *last=good;
        }
        ASSERT(queue_texture_copy(tape.cmd,&t));
        levels+=t.levels;
        memset(items,0,sizeof(items));
        if(!(id%257)){
            flush_copy_set(tape.cmd);flush_copy_set(tape.cmd);
            ASSERT(tape.done==id&&!tape.open&&!copy_set.command);
            tape.cmd=(VkCommandBuffer)(uintptr_t)(908+id);
        }
    }
    flush_copy_set(tape.cmd);
    ASSERT(tape.done==5000&&copy_set.count==5000&&copy_set.peak==COPY_IMAGES&&copy_set.rest==skipped);
    ASSERT(tape.before==tape.after&&tape.before==copy_set.batches&&tape.before<500);
    ASSERT(!tape.open&&!tape.pending&&tape.span==levels&&copy_set.levels==levels);
    printf("Independent transfers: %u images, %u levels, %u groups, %u fallbacks\n",tape.done,levels,tape.before,skipped);
    copy_set_close();device_calls=old;
}
