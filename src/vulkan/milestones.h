#pragma once
/* Optional measurement. No callbacks, metadata files or extra device
 * extensions are enabled on an ordinary launch. The fence is always
 * authoritative. Calibration is collected after presenting the frame. */
typedef struct {
    PFN_vkGetCalibratedTimestampsEXT read;
    FILE *events;
    uint64_t following,observed,resolution;
    unsigned active,available,readings,rows;
} ClockTrace;
static ClockTrace clocks_trace;
typedef struct {
    uint64_t from,until,tick,host,error;
} ClockPair;

static int clock_domains(VkPhysicalDevice device,PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT list){
    if(!list)return 0;
    uint32_t n=8;
    VkTimeDomainEXT domains[8];
    VkResult status=list(device,&n,domains);
    if(status==VK_INCOMPLETE)return 0;
    OK(status);
    ASSERT(n<=8);
    unsigned seen=0;
    for(uint32_t i=0;i<n;i++){
        if(domains[i]==VK_TIME_DOMAIN_CLOCK_MONOTONIC_EXT)seen|=1;
        if(domains[i]==VK_TIME_DOMAIN_DEVICE_EXT)seen|=2;
    }
    return seen==3;
}
static inline ClockPair clock_measure(ClockTrace *q,VkDevice dev,uint64_t (*now)(void)){
    ClockPair sample={0};
    if(!q->read)return sample;
    const VkCalibratedTimestampInfoEXT spec[2]={
        {INFO(CALIBRATED_TIMESTAMP_INFO_EXT),.timeDomain=VK_TIME_DOMAIN_DEVICE_EXT},
        {INFO(CALIBRATED_TIMESTAMP_INFO_EXT),.timeDomain=VK_TIME_DOMAIN_CLOCK_MONOTONIC_EXT}};
    uint64_t pair[2]={0,0};
    sample.from=now();
    OK(q->read(dev,2,spec,pair,&sample.error));
    sample.until=now();
    sample.tick=pair[0];sample.host=pair[1];
    ASSERT(sample.until>=sample.from&&sample.error>0);
    uint64_t cost=sample.until-sample.from;
    if(cost>q->observed)q->observed=cost;
    if(sample.error>q->resolution)q->resolution=sample.error;
    q->readings++;q->following=sample.until+750000000ull;
    return sample;
}
static void clock_start(VkDevice dev){
    if(!clocks_trace.active)return;
    if(clocks_trace.available){
        clocks_trace.read=(PFN_vkGetCalibratedTimestampsEXT)vkGetDeviceProcAddr(dev,"vkGetCalibratedTimestampsEXT");
        ASSERT(clocks_trace.read);
    }
    FILE *f=clocks_trace.events=fopen("milestones.csv","wx");
    ASSERT(f);
    ASSERT(fprintf(f,"frame,queue_ns,submitted_ns,entry_ns,fence_ns,kms_ns,ioctl_ns,observed_ns,since_ns,until_ns,tick,host_ns,error_ns\n")>0);
}
static void clock_row(unsigned serial,uint64_t queue,uint64_t submitted,uint64_t entry,uint64_t fence,
        uint64_t flip,uint64_t handoff,uint64_t observed){
    ClockTrace *q=&clocks_trace;
    if(!q->events)return;
    ASSERT(serial==q->rows&&queue&&queue<=submitted&&submitted<=entry&&entry<=fence&&fence<=observed);
    ASSERT((!flip&&!handoff)||(flip>=fence&&flip<=handoff&&handoff<=observed));
    ClockPair s={0};
    if(observed>=q->following)s=clock_measure(q,vk.dev,ticks);
    ASSERT(fprintf(q->events,"%u,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu\n",serial,
        (unsigned long)queue,(unsigned long)submitted,(unsigned long)entry,(unsigned long)fence,
        (unsigned long)flip,(unsigned long)handoff,(unsigned long)observed,(unsigned long)s.from,
        (unsigned long)s.until,(unsigned long)s.tick,(unsigned long)s.host,(unsigned long)s.error)>0);
    q->rows++;
}
static void clock_stop(void){
    ClockTrace *q=&clocks_trace;
    if(q->events){
        ASSERT(!fclose(q->events));
        fprintf(stderr,"VK clocks active=%u rows=%u samples=%u max_work_ns=%lu max_error_ns=%lu\n",
            q->available,q->rows,q->readings,(unsigned long)q->observed,(unsigned long)q->resolution);
    }
    *q=(ClockTrace){0};
}
