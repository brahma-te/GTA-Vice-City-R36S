#pragma once
static unsigned cal_domains,cal_count;
static uint64_t cal_time;
static uint64_t fake_cal_clock(void){
    return cal_time+=137;
}
static VKAPI_ATTR VkResult VKAPI_CALL fake_cal_domains(VkPhysicalDevice p,uint32_t *n,VkTimeDomainEXT *out){
    ASSERT((uintptr_t)p==296&&*n==8&&out);
    if(cal_domains==256)return VK_INCOMPLETE;
    *n=0;
    for(unsigned k=0;k<8;k++)if(cal_domains&(1u<<k)){
        VkTimeDomainEXT choices[]={VK_TIME_DOMAIN_DEVICE_EXT,VK_TIME_DOMAIN_CLOCK_MONOTONIC_EXT,
            VK_TIME_DOMAIN_CLOCK_MONOTONIC_RAW_EXT,VK_TIME_DOMAIN_QUERY_PERFORMANCE_COUNTER_EXT};
        out[(*n)++]=choices[k%4];
    }
    return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL fake_cal_read(VkDevice d,uint32_t n,
        const VkCalibratedTimestampInfoEXT *spec,uint64_t *values,uint64_t *deviation){
    ASSERT((uintptr_t)d==297&&n==2&&values&&deviation);
    for(unsigned i=0;i<n;i++)ASSERT(spec[i].sType==VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_EXT&&!spec[i].pNext);
    ASSERT(spec[0].timeDomain==VK_TIME_DOMAIN_DEVICE_EXT&&spec[1].timeDomain==VK_TIME_DOMAIN_CLOCK_MONOTONIC_EXT);
    values[0]=UINT64_C(4022961941400)+cal_count;
    values[1]=cal_time+30;
    *deviation=37+cal_count++;
    return VK_SUCCESS;
}
static void milestones_test(void){
    VkPhysicalDevice gpu_id=(VkPhysicalDevice)(uintptr_t)296;
    VkDevice device=(VkDevice)(uintptr_t)297;
    ASSERT(!clock_domains(gpu_id,NULL));
    for(cal_domains=0;cal_domains<256;cal_domains++)
        ASSERT(clock_domains(gpu_id,fake_cal_domains)==(!!(cal_domains&0x11)&&!!(cal_domains&0x22)));
    ASSERT(!clock_domains(gpu_id,fake_cal_domains));
    ClockTrace state={0};
    ClockPair x=clock_measure(&state,device,fake_cal_clock);
    ASSERT(!x.error&&!x.tick&&!x.host&&!cal_time&&!state.readings);
    state.read=fake_cal_read;
    cal_time=UINT64_C(4300000000000);
    for(unsigned i=0;i<2000;i++){
        uint64_t last=cal_time;
        x=clock_measure(&state,device,fake_cal_clock);
        ASSERT(x.from==last+137&&x.until==last+274&&x.error==37+i);
        ASSERT(x.tick==UINT64_C(4022961941400)+i&&x.host==x.from+30);
        ASSERT(x.from<x.host&&x.host<x.until&&state.following==x.until+750000000ull);
        ASSERT(state.observed==137&&state.resolution==37+i&&state.readings==i+1);
    }
}
