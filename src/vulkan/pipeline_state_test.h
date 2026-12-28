#pragma once
#include "pipeline_state.h"
static void shared_state_test(void){
    unsigned changed=0;
    for(unsigned i=0;i<16384;i++){
        PipelineKey k={.depth=(i&1)?129:0,.translation=!!(i&2),.dual=!!(i&4),.serial=i};
        k.fixed=(FixedState){.depth_test=!!(i&8),.depth_write=!!(i&16),
            .blend=!!(i&32),.cull=!!(i&64),.stencil=!!(i&128),.mask=i%16,.scissor=!!(i&256),
            .depth_func=GL_NEVER+((i>>9)&7),.front=(i&4096)?GL_CCW:GL_CW,
            .culled=(i&8192)?GL_FRONT:GL_BACK,.src=GL_SRC_ALPHA,.dst=GL_ZERO,
            .face={GL_NOTEQUAL,GL_KEEP,GL_INCR,GL_ZERO,13,12,11}};
        PipelineKey orig=k;
        unsigned z=share_fixed(&k);
        ASSERT(!share_fixed(&k)&&!k.fixed.scissor);
        changed+=!!z;
        ASSERT(!memcmp(&k,&orig,sizeof(k))==!z);
        FixedState *a=&orig.fixed,*b=&k.fixed;
        ASSERT((a->depth_test&&orig.depth)==(b->depth_test&&k.depth));
        ASSERT((a->depth_test&&orig.depth&&a->depth_write)==(b->depth_test&&k.depth&&b->depth_write));
        if(a->depth_test&&orig.depth)ASSERT(a->depth_func==b->depth_func);
        else ASSERT(!b->depth_test&&!b->depth_write&&b->depth_func==GL_ALWAYS);
        if(a->cull)ASSERT(a->culled==b->culled);else ASSERT(b->culled==GL_BACK);
        b->depth_test=a->depth_test;b->depth_write=a->depth_write;b->depth_func=a->depth_func;
        b->culled=a->culled;b->scissor=a->scissor;
        ASSERT(!memcmp(&orig,&k,sizeof(k)));
    }
    ASSERT(changed>10000);
    unsigned accepted=0;
    for(unsigned i=0;i<512;i++){
        PipelineKey u={.depth=(i&1)?129:0,.stride=(i&2)?52:24,.missing=(i&4)?4:0,
            .base=!!(i&8),.solid=!!(i&16),.grouped=!!(i&32),.translation=!!(i&64),.local=!!(i&128)};
        int valid=skin_shape(&u,(i&256)?0x3f:0x27);
        ASSERT(valid==(i==263));
        if(!valid)continue;
        accepted++;
        for(int p=0;p<4;p++){
            PipelineKey k=u;
            skin_style(&k,p&1,p&2);
            ASSERT(k.dual==(unsigned)(p&1)&&k.fixed.depth_write==!!(p&2));
            ASSERT(k.fixed.blend&&k.fixed.cull&&k.fixed.culled==GL_BACK&&k.fixed.depth_func==GL_LEQUAL);
            ASSERT(!share_fixed(&k)&&k.topology==VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
            ASSERT(skin_shape(&k,0x3f));
        }
    }
    ASSERT(accepted==1);
    puts("16384 disabled state comparisons, 512 layout guards and four warm variants passed");
}
