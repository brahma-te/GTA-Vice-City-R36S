#pragma once
/* The fixed test slice always owns part of its block. Any device-level
 * release while removing speculative slices is a test failure. */
VKAPI_ATTR void VKAPI_CALL vkFreeMemory(VkDevice device,VkDeviceMemory mem,const VkAllocationCallbacks *callbacks){
    (void)device;(void)mem;(void)callbacks;
    abort();
}
static void gap_test(void){
    ASSERT(!blanks.count&&!blanks.held&&!blanks.bytes&&!images.head);
    __typeof__(images) original=images;
    ImageSpace a={.memory=(VkDeviceMemory)(uintptr_t)55,.type=3};
    ImageSpace b={.memory=(VkDeviceMemory)(uintptr_t)81,.type=3,.next=&a};
    ImageSpace c={.memory=(VkDeviceMemory)(uintptr_t)82,.type=1,.next=&b};
    Slice aa,bb,cc;
    ASSERT(image_place(&a,&aa,65536,4096)&&image_place(&b,&bb,262144,4096)&&image_place(&c,&cc,4096,4096));
    images.head=&c;
    blanks.enabled=1;
    unsigned serial=0,kept=0;
    ASSERT(gap_result(VK_SUCCESS)&&!gap_result(VK_ERROR_TOO_MANY_OBJECTS)&&
        !gap_result(VK_ERROR_OUT_OF_DEVICE_MEMORY)&&!gap_result(VK_ERROR_OUT_OF_HOST_MEMORY));
    Template t={.image={.img=(VkImage)(uintptr_t)5,.fmt=VK_FORMAT_R8G8B8A8_UNORM,
        .width=64,.height=64,.levels=1},.requirements={16384,4096,8}};
    ASSERT(gap_candidate(&t));
    t.required=1;ASSERT(!gap_candidate(&t));t.required=0;
    t.image.levels=2;ASSERT(!gap_candidate(&t));t.image.levels=1;
    t.requirements.size=65537;ASSERT(!gap_candidate(&t));t.requirements.size=16384;
    t.requirements.alignment=4930;ASSERT(!gap_candidate(&t));t.requirements.alignment=4096;
    t.requirements.memoryTypeBits=0;ASSERT(!gap_candidate(&t));t.requirements.memoryTypeBits=8;
    for(unsigned round=0;round<120;round++){
        for(int i=0;i<124;i++){
            Template x=t;x.image.img=(VkImage)(uintptr_t)(++serial);
            Slice *s=gap_space(x.requirements,3);ASSERT(s&&s->block==&a);
            ASSERT(s->offset==65536u+(unsigned)i*16384u);
            image_account(s);
            x.image.storage=s;x.image.mem=a.memory;x.image.view=(VkImageView)(uintptr_t)(100000+serial);
            gap_account(&x.image);blank_add(x);kept++;
            ASSERT(blanks.held==&a&&!gap_space(x.requirements,1));
        }
        ASSERT(blanks.bytes==IMAGE_BLOCK-65536&&a.filled==IMAGE_BLOCK&&!gap_space(t.requirements,3));
        ASSERT(b.filled==262144&&c.filled==4096);
        blank_add(t);
        for(int i=0;i<124;i++){
            Template hit={0};ASSERT(blank_take(64,64,1,&hit));
            ASSERT(hit.image.storage&&hit.image.mem==a.memory);
            image_release(hit.image.storage);
            ASSERT(!!blanks.held==(i!=123));
        }
        Template last={0};ASSERT(blank_take(64,64,1,&last)&&!last.image.storage);
        ASSERT(!blanks.held&&!blanks.bytes&&!blanks.count&&a.filled==65536&&a.used==&aa);
        ASSERT(images.count==original.count&&images.size==original.size&&images.blocks==original.blocks);
    }
    ASSERT(kept==14880&&blanks.prepared==kept&&blanks.served_bound==kept);
    blanks.mip=1;
    for(unsigned size=0;size<=256;size++)for(unsigned m=0;m<=11;m++){
        Template z=t;z.image.width=z.image.height=size;z.image.levels=m;
        unsigned limit=size==32?6:size==64?7:size==128?1:0;
        ASSERT(gap_candidate(&z)==(m>0&&m<=limit));
        if(!gap_candidate(&z))continue;
        VkImageSubresourceRange sub=gap_view(&z.image);
        ASSERT(sub.aspectMask==VK_IMAGE_ASPECT_COLOR_BIT&&!sub.baseMipLevel&&
               sub.levelCount==m&&!sub.baseArrayLayer&&sub.layerCount==1);
    }
    ASSERT(!gap_chain(64,UINT32_MAX,1)&&!gap_chain(32,2,0)&&!gap_chain(128,2,1));
    for(unsigned round=0;round<100;round++){
        for(unsigned size=32;size<=64;size*=2)for(unsigned m=2;m<=(size==32?6:7);m++){
            Template x=t;x.image.width=x.image.height=size;x.image.levels=m;
            x.requirements.size=size==32?8192:24576;
            ASSERT(gap_candidate(&x));
            Slice *s=gap_space(x.requirements,3);ASSERT(s&&s->block==&a);
            image_account(s);
            Template empty=x;
            x.image.img=(VkImage)(uintptr_t)(++serial);
            x.image.storage=s;x.image.mem=a.memory;x.image.view=(VkImageView)(uintptr_t)(100000+serial);
            gap_account(&x.image);blank_add(x);blank_add(empty);
            ASSERT(blanks.mip_live==1);
            Template hit={0},other={0};
            ASSERT(!blank_take(size,size,1,&other));
            ASSERT(blank_take(size,size,m,&hit)&&hit.image.storage==s&&hit.image.levels==(int)m);
            ASSERT(!blanks.mip_live&&!blanks.held&&!blanks.bytes);
            ASSERT(blank_take(size,size,m,&other)&&!other.image.storage);
            image_release(hit.image.storage);
            ASSERT(a.filled==65536&&a.used==&aa&&images.size==original.size&&!blanks.count);
        }
    }
    ASSERT(blanks.mip_bound==1100&&blanks.mip_hits==1100&&blanks.prepared==kept+1100);
    ASSERT(blanks.served_bound==blanks.prepared&&blanks.made==blanks.served);
    puts("Mipmap views: 3084 exact shape guards and 1100 independent allocations and reuses");
    image_unlink(&aa);image_unlink(&bb);image_unlink(&cc);
    ASSERT(!a.filled&&!b.filled&&!c.filled);
    images=original;memset(&blanks,0,sizeof(blanks));
    puts("Existing block: 14880 disjoint ranges, no growth, final release, limits and memory type");
}
static void spare_gap_test(void){
    ASSERT(!images.head&&!images.later&&!blanks.enabled&&!blanks.held&&!blanks.count);
    ImageSpace a={.type=3,.memory=(VkDeviceMemory)(uintptr_t)55};
    ImageSpace b={.type=3,.memory=(VkDeviceMemory)(uintptr_t)56,.next=&a};
    ImageSpace c={.type=5,.memory=(VkDeviceMemory)(uintptr_t)57,.next=&b};
    unsigned serial=0;
    for(unsigned n=1;n<128;n++){
        Slice keep,x;
        ASSERT(image_place(&a,&keep,n*16384,4096));
        for(unsigned u=1;u<130;u++){
            VkDeviceSize z=u*16384;
            ImageSpace *expected=u>128?NULL:u+n<=128?&a:&b;
            ImageSpace *used=image_existing(&c,&b,&x,3,z,4096);
            ASSERT(used==expected);
            if(used){ASSERT(x.size==z&&x.block==used&&x.offset==(used==&a?keep.size:0));image_unlink(&x);}
            ASSERT(!b.used&&!b.filled&&!c.used&&!c.filled&&a.used==&keep&&a.filled==keep.size);
            ASSERT(!image_existing(&c,&b,&x,1,z,4096));
            if(u<=128){
                ASSERT(image_existing(&c,NULL,&x,3,z,4096)==&b);image_unlink(&x);
                ASSERT(image_existing(&a,&b,&x,3,z,4096)==(u+n<=128?&a:NULL));
                if(u+n<=128)image_unlink(&x);
            }
            serial++;
        }
        image_unlink(&keep);
    }
    ASSERT(!a.used&&!a.filled);
    Template t={.image={.img=(VkImage)(uintptr_t)7,.fmt=VK_FORMAT_R8G8B8A8_UNORM,
        .width=64,.height=64,.levels=1},.requirements={16384,4096,8}};
    blanks.enabled=blanks.refill=blanks.mip=1;
    for(unsigned i=1;i<=49;i++){
        t.image.img=(VkImage)(uintptr_t)i;blank_add(t);
    }
    for(unsigned i=0;i<1100;i++){
        blanks.pressure=1;ASSERT(revisit_gap()==BLANK_SLOTS);blanks.pressure=0;
        unsigned id=revisit_gap();ASSERT(id<blanks.count);
        Template z=blank_remove(id);
        Slice s={.size=16384,.block=&a};
        z.image.view=(VkImageView)(uintptr_t)(i+1);z.image.mem=a.memory;z.image.storage=&s;
        gap_account(&z.image);
        ASSERT(images.later==&a&&blanks.held==&a&&blanks.bytes==16384);
        blank_insert(z);
        ASSERT(blanks.count==49&&blanks.made==49&&blanks.shape[1][0].ready==49);
        z=blank_remove(48);ASSERT(z.image.storage==&s&&!images.later&&!blanks.held&&!blanks.bytes);
        z.image.view=VK_NULL_HANDLE;z.image.mem=VK_NULL_HANDLE;z.image.storage=NULL;
        blank_insert(z);
    }
    while(blanks.count)blank_remove(0);
    ASSERT(!blanks.shape[1][0].ready&&!blanks.held&&!images.later);
    memset(&blanks,0,sizeof(blanks));
    printf("Prefer existing memory: %u pairs, 1100 reserved image promotions checked\n",serial);
}
static void blank_test(void){
    gap_test();spare_gap_test();
    ASSERT(!blank_pressure(0,24ull*1024*1024)&&blank_pressure(1,24ull*1024*1024));
    ASSERT(!blank_pressure(1,40ull*1024*1024)&&blank_pressure(0,24ull*1024*1024-1));
    ASSERT(blank_pressure(1,40ull*1024*1024-1)&&!blank_pressure(0,40ull*1024*1024-1));
    for(int w=-5;w<=520;w++)for(int h=w-1;h<=w+1;h++)for(int m=0;m<=12;m++){
        int cap=w==32?6:w==64?7:w==128?8:w==256?9:0;
        int result=blank_band(w,h,m);
        ASSERT((result>=0)==(w==h&&m>=1&&m<=cap));
        if(result>=0)ASSERT(result<4&&(32<<result)==w);
    }
    ASSERT(blank_usage(1)==(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|
        VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT));
    ASSERT(blank_usage(2)==(VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|
        VK_IMAGE_USAGE_SAMPLED_BIT));
    unsigned char taken[BLANK_SLOTS]={0};
    int w=0,n=0;
    ASSERT(!blank_pick(&w,&n));
    ASSERT(blank_quota(0)==3&&blank_quota(8999999)==3&&blank_quota(9000000)==2);
    ASSERT(blank_quota(11199999)==2&&blank_quota(11200000)==1&&blank_quota(13999999)==1);
    ASSERT(!blank_quota(14000000)&&!blank_quota(UINT64_MAX));
    for(unsigned lane=0;lane<BLANK_BANDS;lane++)blanks.shape[lane][0].demand=700;
    while(blank_pick(&w,&n)){
        int band=blank_band(w,w,n);ASSERT(band>=0&&n==1&&blanks.count<BLANK_SLOTS);
        blanks.shape[band][0].ready++;blanks.count++;
    }
    ASSERT(blanks.count==BLANK_SLOTS&&blanks.shape[0][0].ready==42&&blanks.shape[1][0].ready==80&&
           blanks.shape[2][0].ready==44&&blanks.shape[3][0].ready==74);
    memset(blanks.shape,0,sizeof(blanks.shape));blanks.count=0;
    blanks.enabled=1;
    unsigned seed=5631;
    for(unsigned k=0;k<120000;k++){
        seed=seed*1664525u+1013904223u;
        int lane=(seed>>25)%4,dim=32<<lane,m=(seed>>3)%3==1?lane+6:1;
        blank_note(dim,dim,m);
        if(k<300||seed%10<5){
            if(blank_pick(&w,&n)){
                unsigned i=0;
                while(i<BLANK_SLOTS&&taken[i])i++;
                ASSERT(i<BLANK_SLOTS&&!taken[i]);taken[i]=1;
                Template slot={.image={.img=(VkImage)(uintptr_t)(i+1),.fmt=VK_FORMAT_R8G8B8A8_UNORM,
                    .width=w,.height=w,.levels=n},.requirements={(i+1)*4096,4096,1u<<(i%32)},
                    .required=i%2,.preferred=(i>>1)%2};
                blank_add(slot);
            }
        }else if(blanks.count){
            Template hit={0};
            if(seed%10==6){hit=blank_remove(seed%blanks.count);blanks.dropped++;}
            else if(!blank_take(dim,dim,m,&hit)){
                for(unsigned i=0;i<blanks.count;i++)
                    ASSERT(blanks.slot[i].image.width!=dim||blanks.slot[i].image.levels!=m);
                continue;
            }else ASSERT(hit.image.width==dim&&hit.image.height==dim&&hit.image.levels==m);
            unsigned id=(unsigned)(uintptr_t)hit.image.img-1;
            ASSERT(id<BLANK_SLOTS&&taken[id]&&!hit.image.mem&&!hit.image.view&&!hit.image.storage);
            ASSERT(hit.requirements.size==(id+1)*4096&&hit.requirements.alignment==4096&&
                hit.requirements.memoryTypeBits==(1u<<(id%32))&&hit.required==id%2&&hit.preferred==(id>>1)%2);
            taken[id]=0;
        }
        ASSERT(blanks.count<=BLANK_SLOTS);
        ASSERT(blanks.made==blanks.count+blanks.served+blanks.dropped);
    }
    while(blanks.count){
        Template hit=blank_remove(0);
        unsigned id=(unsigned)(uintptr_t)hit.image.img-1;
        ASSERT(id<BLANK_SLOTS&&taken[id]);taken[id]=0;blanks.dropped++;
    }
    ASSERT(blanks.made==blanks.served+blanks.dropped&&blanks.served>10000);
    for(unsigned i=0;i<BLANK_SLOTS;i++)ASSERT(!taken[i]);
    for(unsigned i=0;i<BLANK_BANDS;i++)for(unsigned m=0;m<BLANK_LEVELS;m++)ASSERT(!blanks.shape[i][m].ready);
    printf("Unbound images: 120000 requests, %u hits, %u trims, %u fallbacks, peak %u\n",
        blanks.served,blanks.dropped,blanks.missing,blanks.peak);
    memset(&blanks,0,sizeof(blanks));
}
