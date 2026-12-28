#pragma once
/* Prewarm the extra opaque and level-zero fragments when the program
 * actually has them. No key or shader selected for drawing is changed. */
enum { WARM_OPAQUE=1u,WARM_LEVEL=2u,WARM_TRANSLATION=4u };
static inline unsigned warm_selection(const Program *p,unsigned solid){
    if(!p->valid||p->pos4)return 0;
    unsigned flags=!solid&&p->extended&&p->solid_fragment?WARM_OPAQUE:0;
    if(p->batch_vert && (solid?p->base_solid:p->base_frag)){
        flags|=WARM_LEVEL;
        if(p->translated_batch)flags|=WARM_TRANSLATION;
    }
    return flags;
}
/* Precompile the common screen-space layouts. A prediction only adds
 * an entry to the regular pipeline cache. A draw always uses its real
 * complete key, including blend, topology and attachment formats. */
typedef struct { unsigned stride,colour,dual,blend; } OverlayLayout;
static inline int overlay_layout(OverlayLayout *out,unsigned pos4,unsigned attrs,unsigned samplers){
    if(!pos4||(attrs!=0x21&&attrs!=0x25&&attrs!=0x65))return 0;
    if(samplers!=(attrs==0x65?3u:1u))return 0;
    *out=(OverlayLayout){attrs==0x65?36:28,!!(attrs&4),!!(attrs&64),attrs!=0x21};
    return 1;
}
