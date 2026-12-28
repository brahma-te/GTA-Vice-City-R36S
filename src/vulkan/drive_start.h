#pragma once
#include <sys/sysinfo.h>
#include "drive_state.h"
_Static_assert(MAX_PROGRAM>=256,"drive profile ID bounds");
static struct {
    unsigned profile,matched,made,hit,unavailable,limited;
    uint64_t spent;
} driving;
static void prepare_drive(void){
    const char *on=getenv("VKT_DRIVE_KEYS"),*name=getenv("VKT_DRIVE_PROFILE");
    if(!on||strcmp(on,"1")||!name||!gpu.fast||!gpu.kms||!variants.enabled)return;
    driving.profile=!strcmp(name,"1")?1:!strcmp(name,"2")?2:0;
    if(!driving.profile)return;
    struct sysinfo m;
    if(sysinfo(&m)||!m.mem_unit||(uint64_t)m.freeram*m.mem_unit<72u*1024*1024){
        driving.limited=1;
        return;
    }
    uint64_t start=ticks();
    Program *before=state.program;
    int shifted=driving.profile==2&&drive_vc_order(programs,MAX_PROGRAM);
    if(gpu.diagnostic)fprintf(stderr,"VK drive alternate_order=%d\n",shifted);
    for(unsigned i=0;i<sizeof(drive_states)/sizeof(drive_states[0]);i++){
        DriveState row=drive_request(drive_states[i],shifted);
        const DriveState *d=&row;
        if(d->profile!=driving.profile)continue;
        Program *p=programs+d->id;
        PipelineKey k;
        if(!drive_key(&k,d,p,gpu.kms,vk.tile,vk.depth)){driving.unavailable++;continue;}
        if(driving.made>=36||ticks()-start>=180000000ull){driving.limited=1;break;}
        state.program=p;
        unsigned old=pipes.count;
        find_pipeline(&k);
        driving.matched++;
        if(pipes.count!=old){
            ASSERT(pipes.last&&pipes.count==old+1);
            if(gpu.diagnostic)pipes.last->anticipate=1;
            driving.made++;
        }
    }
    state.program=before;
    driving.spent=ticks()-start;
}
static void drive_stop(void){
    ASSERT(driving.hit<=driving.made&&driving.made<=driving.matched);
    if(driving.profile&&gpu.diagnostic)
        fprintf(stderr,"VK drive profile=%u selected=%u ready=%u hits=%u unavailable=%u limited=%u time_us=%llu\n",
            driving.profile,driving.matched,driving.made,driving.hit,driving.unavailable,
            driving.limited,(unsigned long long)(driving.spent/1000));
    memset(&driving,0,sizeof(driving));
}
