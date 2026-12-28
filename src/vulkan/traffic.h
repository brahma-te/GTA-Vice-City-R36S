#pragma once
/* The numerical bands cover vehicle texture pages only (aligned out
 * to 64 KiB). A request is just a cache hint on the worker's existing
 * read-only descriptor. No changes to the game's descriptor or assets. */
static const EffectBand traffic_3[]={{1606,1668}},traffic_vc[]={{606,690}};
static int traffic_start(EffectPlan *p,int fd,const char *engine,const struct stat *file,
                         uid_t owner,const char *enable,uint32_t since){
    *p=(EffectPlan){.fd=-1};
    if(!enable||strcmp(enable,"1")||!file||file->st_uid!=owner||!S_ISREG(file->st_mode)||
       !model_version(engine,file->st_size)||!since||since>=MODEL_BUSY||fd<0)return 0;
    const EffectBand *band=!strcmp(engine,"re3")?traffic_3:traffic_vc;
    unsigned units=(unsigned)band->end-band->first;
    if(!units||units>84||(off_t)band->end*EFFECT_UNIT>file->st_size)return 0;
    EffectPlan checked={.fd=fd,.file=*file,.bands=band,.total=units*EFFECT_PAGES,.count=1,.since=since};
    if(!effects_current(&checked))return 0;
    *p=checked;
    return 1;
}
static inline int traffic_pending(const EffectPlan *p){
    return p->fd>=0&&!p->limited&&!p->failed&&p->index<p->count;
}
/* Share the existing startup budget with the audio warmup. Traffic gets
 * the first four (III) or six (VC) batches, then audio takes its turn. */
static void traffic_tick(EffectPlan *p,EffectPlan *fx,uint64_t free_bytes,uint32_t now,ModelAdvice hint){
    EffectPlan *next=traffic_pending(p)?p:traffic_pending(fx)?fx:NULL;
    if(next)effects_batch(next,free_bytes,now,hint);
}
static void traffic_report(const EffectPlan *p,unsigned step){
    if(p->fd>=0&&getenv("GTA_MEASURE")){
        if(step)fprintf(stderr,"VK traffic_step n=%u ready=%d pages=%u issued=%u\n",
            step,effects_resident(p),p->total,p->issued);
        else fprintf(stderr,"VK traffic pages=%u issued=%u limited=%u errors=%u final=%d\n",
            p->total,p->issued,p->limited,p->failed,effects_resident(p));
    }
}
