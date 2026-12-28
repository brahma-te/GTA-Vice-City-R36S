#pragma once
/* Only normal graphics state is represented here. Each program, format
 * and device capability is checked again on this launch. There is no
 * cached shader code, pipeline binary or mutable state on the card. */
typedef struct {
    unsigned char profile,id,attributes,samplers,pos4,layout,style,topology;
    unsigned char depth,inverted,solid,grouped,translation,base,dual,local;
} DriveState;
typedef struct {
    unsigned short stride,missing;
    struct {uint16_t offset,format;} attr[7];
} DriveLayout;
static inline int drive_usable(const DriveState *r,const Program *p,int kms,int tile,int depth){
    if(!kms||!r->id||!p||!p->valid||!p->serial||p->id!=r->id||p->attributes!=r->attributes||
       p->samplers!=r->samplers||p->pos4!=r->pos4)return 0;
    if((r->depth&&depth!=VK_FORMAT_D24_UNORM_S8_UINT)||(r->dual&&(!tile||!r->inverted))||
       (r->local&&!r->dual))return 0;
    if(r->translation){
        if(r->grouped?!p->translated_batch:!p->translated)return 0;
    }else if(r->grouped?!p->batch_vert:!p->vert)return 0;
    if(r->local)return !!p->tile_fragment;
    if(r->base)return r->solid?!!p->base_solid:!!p->base_frag;
    if(r->grouped)return r->solid?!!p->batch_solid:!!p->batch_frag;
    return r->solid?!!p->solid_fragment:!!p->frag;
}
#include "drive_data.h"
static inline int drive_key(PipelineKey *k,const DriveState *r,const Program *p,
                            int kms,int tile,int depth){
    if(!drive_usable(r,p,kms,tile,depth))return 0;
    if(r->layout>=sizeof(drive_layouts)/sizeof(drive_layouts[0])||
       r->style>=sizeof(drive_styles)/sizeof(drive_styles[0]))return 0;
    const DriveLayout *l=drive_layouts+r->layout;
    const FixedState *s=drive_styles+r->style;
    if((r->local&&(s->blend||s->mask!=15))||s->offset||!l->stride||(l->missing&~(unsigned)r->attributes))return 0;
    *k=(PipelineKey){.fixed=*s,.serial=p->serial,.translation=r->translation,.topology=r->topology,
        .depth=r->depth?depth:0,.stride=l->stride,.missing=l->missing,.inverted=r->inverted,
        .solid=r->solid,.grouped=r->grouped,.base=r->base,.dual=r->dual,.local=r->local};
    for(unsigned j=0;j<7;j++){
        if(!!(p->attributes&(1u<<j))!=!!l->attr[j].format)return 0;
        k->format[j].offset=l->attr[j].offset;k->format[j].format=l->attr[j].format;
    }
    return 1;
}

/* In a clean Vice City install the two optional overlay programs link
 * later. Only remap preparation requests, never real program names. Match
 * the complete observed sequence first. drive_key still checks the actual
 * vertex and fragment handles, formats, device features and pipeline state. */
static inline int drive_vc_order(const Program *table,unsigned count){
    static const struct {unsigned id,attrs,samplers,pos4,bytes;} order[]={
        {45,39,3,0,864},{48,101,3,0,304},{51,33,1,0,384},
        {54,63,1,0,4832},{57,39,1,0,736},{60,101,3,1,16}
    };
    if(!table||count<=60)return 0;
    for(unsigned i=0;i<sizeof(order)/sizeof(*order);i++){
        const Program *p=table+order[i].id;
        if(!p->valid||!p->serial||p->id!=order[i].id||p->attributes!=order[i].attrs||
           p->samplers!=order[i].samplers||p->pos4!=order[i].pos4||p->nbytes!=order[i].bytes)return 0;
    }
    return 1;
}
static inline DriveState drive_request(DriveState d,int vc_order){
    if(vc_order&&d.profile==2&&(d.id==51||d.id==54))d.id-=6;
    return d;
}
