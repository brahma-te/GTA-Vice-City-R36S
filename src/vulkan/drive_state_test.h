#pragma once
#include "drive_state.h"
static void drive_order_test(void){
    static Program items[61];
    unsigned attrs[]={39,101,33,63,39,101},bytes[]={864,304,384,4832,736,16};
    for(unsigned j=0;j<6;j++){
        unsigned id=45+j*3;
        items[id]=(Program){.valid=1,.serial=100+id,.id=id,.attributes=attrs[j],
            .pos4=j==5,.samplers=(j<2||j==5)?3:1,.nbytes=bytes[j]};
    }
    ASSERT(drive_vc_order(items,61)&&!drive_vc_order(items,60)&&!drive_vc_order(NULL,61));
    for(unsigned id=45;id<=60;id+=3){
        Program *p=items+id;
        #define INCORRECT(field) do {p->field^=1;ASSERT(!drive_vc_order(items,61));p->field^=1;}while(0)
        INCORRECT(id);INCORRECT(attributes);INCORRECT(samplers);INCORRECT(nbytes);
        INCORRECT(pos4);INCORRECT(valid);
        #undef INCORRECT
        unsigned long old=p->serial;p->serial=0;
        ASSERT(!drive_vc_order(items,61));p->serial=old;
    }
    unsigned alternate=0;
    for(unsigned i=0;i<sizeof(drive_states)/sizeof(*drive_states);i++){
        DriveState d=drive_states[i],same=drive_request(d,0),other=drive_request(d,1);
        ASSERT(!memcmp(&d,&same,sizeof(d)));
        if(d.profile==2&&(d.id==51||d.id==54)){
            ASSERT(other.id==d.id-6&&items[other.id].attributes==d.attributes&&
                   items[other.id].samplers==d.samplers&&items[other.id].pos4==d.pos4);
            other.id=d.id;
            alternate++;
        }
        ASSERT(!memcmp(&d,&other,sizeof(d)));
    }
    ASSERT(alternate==8);
    puts("Steam Vice City drive order: 8 optional states, 42 changed descriptors rejected");
}
static void drive_shapes_test(void){
    drive_order_test();
    unsigned hits[3]={0},checks=0;
    for(unsigned i=0;i<sizeof(drive_states)/sizeof(*drive_states);i++){
        DriveState d=drive_states[i];
        ASSERT(d.profile>=1&&d.profile<=2&&d.id&&d.attributes>0&&d.attributes<=127);
        ASSERT(d.topology<=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN);
        ASSERT(d.layout<sizeof(drive_layouts)/sizeof(*drive_layouts));
        ASSERT(d.style<sizeof(drive_styles)/sizeof(*drive_styles));
        Program p={.id=d.id,.valid=1,.serial=7400+i,.pos4=d.pos4,.attributes=d.attributes,.samplers=d.samplers};
        PipelineKey k;
        VkShaderModule *vertex=d.translation?(d.grouped?&p.translated_batch:&p.translated):
                                 (d.grouped?&p.batch_vert:&p.vert);
        VkShaderModule *fragment=d.local?&p.tile_fragment:d.base?(d.solid?&p.base_solid:&p.base_frag):
                                    d.grouped?(d.solid?&p.batch_solid:&p.batch_frag):(d.solid?&p.solid_fragment:&p.frag);
        *vertex=(VkShaderModule)(uintptr_t)(i+1);
        *fragment=(VkShaderModule)(uintptr_t)(i+999);
        ASSERT(drive_key(&k,&d,&p,1,1,129)&&!share_fixed(&k)&&k.serial==p.serial);
        ASSERT(!memcmp(&k.fixed,drive_styles+d.style,sizeof(k.fixed)));
        ASSERT(k.depth==(d.depth?129:0)&&k.stride==drive_layouts[d.layout].stride);
        ASSERT(!drive_key(&k,&d,&p,0,1,129)&&!drive_key(&k,&d,NULL,1,1,129));
        ASSERT(drive_key(&k,&d,&p,1,0,129)==!d.dual);
        ASSERT(drive_key(&k,&d,&p,1,1,130)==!d.depth);
        p.serial=0;ASSERT(!drive_key(&k,&d,&p,1,1,129));p.serial=1;
        p.valid=0;ASSERT(!drive_key(&k,&d,&p,1,1,129));p.valid=1;
        p.id++;ASSERT(!drive_key(&k,&d,&p,1,1,129));p.id--;
        p.samplers++;ASSERT(!drive_key(&k,&d,&p,1,1,129));p.samplers--;
        p.pos4^=1u;ASSERT(!drive_key(&k,&d,&p,1,1,129));p.pos4^=1u;
        for(int j=0;j<16;j++){
            p.attributes^=1u<<j;ASSERT(!drive_key(&k,&d,&p,1,1,129));p.attributes^=1u<<j;checks++;
        }
        DriveState wrong=d;wrong.style=255;
        ASSERT(!drive_key(&k,&wrong,&p,1,1,129));wrong=d;wrong.layout=255;
        ASSERT(!drive_key(&k,&wrong,&p,1,1,129));
        *fragment=VK_NULL_HANDLE;ASSERT(!drive_key(&k,&d,&p,1,1,129));
        *fragment=(VkShaderModule)(uintptr_t)871;*vertex=VK_NULL_HANDLE;
        ASSERT(!drive_key(&k,&d,&p,1,1,129));
        for(unsigned j=0;j<i;j++)ASSERT(memcmp(drive_states+j,&d,sizeof(d)));
        hits[d.profile]++;
    }
    ASSERT(hits[1]&&hits[2]&&hits[1]<=36&&hits[2]<=36);
    printf("Drive prewarm: %u and %u states checked, %u incorrect layouts rejected\n",
        hits[1],hits[2],checks);
}
