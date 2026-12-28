/* Native CPU-only tests. No driver, game, or device data required. */
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <pthread.h>
#include <math.h>
#include "core.h"
#include "translate.h"
#include "shared.h"
#include "screen.h"
#include "frames.h"
#include "latest.h"
#include "budget.h"
#include "input_cache.h"
#include "buffers.h"
#include "state.h"
#include "textures.h"
#include "passes.h"
#include "late_test.h"
#include "overwrite_test.h"
#include "snapshot_test.h"
#include "pipeline_state_test.h"
#include "drive_state_test.h"
#include "milestones_test.h"
GLint GL_APIENTRY glGetUniformLocation(GLuint id,const GLchar *key){
    ASSERT(id==34);
    if(!strcmp(key,"u_proj"))return 1;
    if(!strcmp(key,"u_view"))return 2;
    return -1;
}
static unsigned seed=6237;
static float random_float(void){
    seed=1664525u*seed+1013904223u;
    return (int)(seed>>8)/8388608.f-1.f;
}
static void camera_test(Program *p){
    const char *snippets[]={"q = u_proj * u_view * vec4(pos, 1);","q=(u_proj*u_view)*p;",
        "q=u_view*u_proj;","q=M*u_proj*u_view;","q=u_proj*u_view + u_proj*p;","q=u_proj*u_viewVar;"};
    for(unsigned i=0;i<sizeof(snippets)/sizeof(*snippets);i++){
        Source b[2]={{.data=strdup(snippets[i])},{.data=""}};
        p->camera=p->camera_dirty=0;
        fold_camera(p,b);
        ASSERT(p->camera==(i<2));
        if(i<2)ASSERT(!strstr(b[0].data,"u_view")&&strstr(b[0].data,"u_proj"));
        if(i>=2)ASSERT(!strcmp(snippets[i],b[0].data));
        free(b[0].data);
    }
    p->camera=1;p->projection=1;p->view=2;
    for(int repeat=0;repeat<1000;repeat++){
        float a[16],b[16];
        for(int j=0;j<16;j++){a[j]=random_float();b[j]=random_float();}
        update_value(1,1,a,64);update_value(2,1,b,64);
        ASSERT(p->camera_dirty);
        camera_product(p);
        ASSERT(!p->camera_dirty);
        for(int j=0;j<4;j++)for(int k=0;k<4;k++){
            double r=0;for(int l=0;l<4;l++)r+=(double)a[4*l+k]*b[4*j+l];
            ASSERT(fabs(r-p->view_projection[4*j+k])<1.e-6);
        }
        ASSERT(!memcmp(a,p->data,64)&&!memcmp(b,p->data+64,64));
    }
}
static void binding_test(void){
    gpu.align_mesh=1;
    for(unsigned n=1;n<=STATIC_CAP;n+=13){
        unsigned span=mesh_bytes(n);
        ASSERT(span>=n&&span<=STATIC_CAP&&span%16==0&&span-n<288);
        if(n<=STATIC_CAP-288)ASSERT(span%24==0&&span%32==0&&span%36==0);
    }
    ASSERT(mesh_bytes(STATIC_CAP)==STATIC_CAP);
    unsigned split[]={7,281,4099,65536};
    unsigned tested=0;
    for(unsigned stride=12;stride<145;stride+=4)for(unsigned off=0;off<STATIC_CAP;off+=3117){
        unsigned base=off/stride,begin=off-base*stride,starts[4];
        split_offsets(starts,split,base);
        for(unsigned j=0;j<4;j++)for(int k=-1;k<=1;k++){
            unsigned index=split[j]+k;
            if(index>=65536)continue;
            ASSERT((base+index)*stride+begin==off+index*stride);
            for(int z=0;z<4;z++)ASSERT((base+index>=starts[z])==(index>=split[z]));
            tested++;
        }
    }
    gpu.align_mesh=0;
    ASSERT(mesh_bytes(113)==128);
    printf("Vertex offsets and texture ranges checked %u times\n",tested);
}
static void storage_test(void){
    ImageSpace b={0};
    Slice s[128]={0};
    unsigned seed=906513,trials=0;
    for(unsigned i=0;i<90000;i++){
        seed=1664525u*seed+1013904223u;
        unsigned k=(seed>>12)%128;
        if(s[k].block){
            image_unlink(&s[k]);s[k]=(Slice){0};
        }else{
            unsigned size=((seed>>7)&65535)+1,align=1u<<((seed>>18)%17);
            if(image_place(&b,&s[k],size,align)){
                ASSERT(s[k].offset%align==0&&s[k].size==size);
                trials++;
            }
        }
        VkDeviceSize used=0,end=0;
        Slice *last=NULL;
        for(Slice *a=b.used;a;a=a->next){
            ASSERT(a->block==&b&&last==a->prev&&a->offset>=end);
            end=a->offset+a->size;used+=a->size;
            ASSERT(end<=IMAGE_BLOCK);
            last=a;
        }
        ASSERT(used==b.filled);
    }
    while(b.used)image_unlink(b.used);
    ASSERT(!b.filled&&trials>30000);
    ASSERT(image_place(&b,s,IMAGE_BLOCK,4096));
    ASSERT(!image_place(&b,s+1,1,1));
    image_unlink(s);
    printf("Image storage checked %u allocations without overlap\n",trials);
}
static void uniform_test(void){
    static unsigned char area[4096];
    static Program a={.nbytes=192,.valid=1},b={.nbytes=192,.valid=1};
    a.slots[7]=b.slots[7]=(Slot){0,16,3};
    a.slots[8]=b.slots[8]=(Slot){48,64,1};
    gpu.current=gpu.frames;gpu.ring.map=area;gpu.reuse=1;
    state.program=&a;
    float v[16]={.2f,.3f,1,1};
    ASSERT(!same_input(7,1,v,16));
    update_value(7,1,v,16);
    unsigned first=constants();
    ASSERT(first==0&&!state.dirty&&same_input(7,1,v,16)&&same_input(7,1,v,12));
    ASSERT(!same_input(7,2,v,16)&&!same_input(8,1,v,16)&&!same_input(-1,1,v,16));
    ASSERT(!same_input(MAX_UNIFORM,1,v,16)&&!same_input(7,1,NULL,16));
    state.program=&b;state.dirty=1;
    update_value(7,1,v,16);unsigned other=constants();
    ASSERT(other!=first);
    state.program=&a;state.dirty=1;
    ASSERT(constants()==first);
    v[3]=0;
    ASSERT(!same_input(7,1,v,16)&&same_input(7,1,v,12));
    update_value(7,1,v,16);
    unsigned next=constants();
    ASSERT(next!=first&&next!=other&&memcmp(area+first,area+next,16));
    v[3]=-0.f;ASSERT(!same_input(7,1,v,16));
    gpu.index++;state.dirty=1;
    unsigned fresh=constants();ASSERT(fresh!=next&&!memcmp(area+fresh,area+next,192));
    gpu.reuse=0;state.dirty=1;ASSERT(constants()!=fresh);
    memset(&state,0,sizeof(state));memset(&gpu,0,sizeof(gpu));
    puts("Uniform values, cross-program state and new frame checked");
}
static void opportunity_test(void){
    uint64_t t=1839193000000ull;
    for(unsigned n=0;n<20000000;n+=113){
        uint64_t k=spare_time(t+n,t,12600);
        ASSERT(!spare_time(t,t+n+1,12600)&&!spare_time(t+n,t,0)&&!spare_time(t+n,t,12601));
        ASSERT(!spare_time(t+n,0,12600));
        ASSERT((n<12600000&&k+n==12600000)||(n>=12600000&&!k));
    }
    puts("Vblank timestamp and spare time bounds checked");
}
static void ownership_test(void){
    uint32_t fb[RING_SIZE],handle[RING_SIZE],front=100;
    for(unsigned i=0;i<RING_SIZE;i++){
        gpu.frames[i].target.fd=i;
        gpu.frames[i].screen=300+i;
        gpu.frames[i].start=i*FRAME_CAP;
        fb[i]=100+i;handle[i]=200+i;
    }
    unsigned seed=193761;
    for(unsigned serial=1;serial<130000;serial++){
        seed=1664525u*seed+1013904223u;
        unsigned slot=serial%RING_SIZE;
        ASSERT(fb[slot]!=front);
        if(seed&(1u<<23))keep_front(slot,fb,handle,front);
        else front=fb[slot];
        ASSERT(front==fb[slot]);
        unsigned used=0;
        for(unsigned j=0;j<RING_SIZE;j++){
            unsigned i=gpu.frames[j].target.fd;
            ASSERT(i<RING_SIZE&&fb[j]==100+i&&handle[j]==200+i&&gpu.frames[j].screen==300+i);
            ASSERT(gpu.frames[j].start==j*FRAME_CAP);
            used|=1u<<i;
        }
        ASSERT(used==(1u<<RING_SIZE)-1);
        for(unsigned k=1;k<RING_SIZE;k++)ASSERT(fb[(slot+k)%RING_SIZE]!=front);
    }
    RenderFrame sample={.indices=10000,.draws=100};
    ASSERT(!gameplay(&sample));sample.copies=1;
    ASSERT(gameplay(&sample));sample.draws=10;ASSERT(!gameplay(&sample));
    memset(&gpu,0,sizeof(gpu));
    printf("Display ownership verified over 129999 transitions, %d slots\n",RING_SIZE);
}
static void input_test(void){
    static unsigned char shadow[31][64][64];
    unsigned seed=271821;
    for(unsigned i=0;i<900000;i++){
        if(i==600000)ASSERT(input_state.removed>32000);
        seed=1664525u*seed+1013904223u;
        unsigned id=1+((seed>>9)%30),index=(seed>>17)%64;
        unsigned n=index%3==0?64:index%3==1?12:16;
        input_state.program=id;
        float value[16]={0};memcpy(value,shadow[id][index],n);
        if(seed&4)memcpy(value,&seed,4);
        if(seed%87==0){
            invalidate_input(id);memset(shadow[id],0,sizeof(shadow[id]));
            ASSERT(!known_input(index,1,value,n));
        }else if(seed%31==0){
            ASSERT(!known_input(index,2,value,n));memset(shadow[id],1,sizeof(shadow[id]));
        }else if(known_input(index,1,value,n)){
            ASSERT(!memcmp(shadow[id][index],value,n));
        }
        memcpy(shadow[id][index],value,n);
        if(i<600000)continue;
        if(seed%31!=0||seed%87==0){
            ASSERT(known_input(index,1,value,n));
            ASSERT(!memcmp(shadow[id][index],value,n));
        }else{
            ASSERT(!known_input(index,1,value,n));
            ASSERT(known_input(index,1,value,n));
        }
    }
    ASSERT(input_state.removed>32000);
    ASSERT(input_state.removed>=300000);
    input_state.program=12;float m[16]={0};
    invalidate_input(12);
    ASSERT(!known_input(3,1,m,64)&&known_input(3,1,m,64));
    input_state.epoch[12]=0xffffffffu;
    invalidate_input(12);ASSERT(!known_input(3,1,m,64));
    ASSERT(!known_input(-1,1,m,64)&&!known_input(3,1,NULL,64));
    printf("Uniform producer cache: 900000 operations, %lu verified hits\n",input_state.removed);
    input_finish();
}
static void transfer_test(void){
    for(unsigned j=0;j<4;j++)for(unsigned i=0;i<MAX_OBJECT;i++)enqueue_texture((i*3u)&(MAX_OBJECT-1));
    ASSERT(tex.npending==MAX_OBJECT);
    for(unsigned i=0;i<MAX_OBJECT;i++){
        unsigned id=tex.pending[i];ASSERT(tex.listed[id]);tex.listed[id]=0;
    }
    tex.npending=0;
    enqueue_texture(23);enqueue_texture(23);ASSERT(tex.npending==1&&tex.pending[0]==23);
    tex.listed[23]=0;tex.npending=0;
    RenderFrame *f=gpu.current=gpu.frames;
    TransferBlock *b=calloc(1,sizeof(*b));
    ASSERT(b&&(void*)b==(void*)&b->spill);
    transfer.enabled=1;transfer.playing=1;
    transfer.open=b;transfer.blocks=1;
    Texture tex1={.width=256,.height=256,.levels=2},tex2=tex1;
    tex1.pending=calloc(2,sizeof(Level));tex2.pending=calloc(2,sizeof(Level));
    ASSERT(tex1.pending&&tex2.pending);
    f->uploads=1;ASSERT(!can_defer(&tex1,262144,b));
    f->uploads=BURST_TARGET;ASSERT(can_defer(&tex1,262144,b));
    ASSERT(!can_defer(&tex1,262144,NULL));
    b->refs=3;
    tex1.pending[0]=(Level){.w=256,.h=256,.owner=b,.born=700};
    tex1.pending[1]=(Level){.w=128,.h=128,.owner=b};
    tex2.pending[0]=(Level){.w=256,.h=256,.owner=b,.born=701};
    transfer.in_flight=2*262144+65536;
    ASSERT(!postpone(&tex1,10,700));
    ASSERT(postpone(&tex1,BURST_TARGET,706));
    ASSERT(!postpone(&tex1,BURST_TARGET,707));
    clear_levels(&tex1);ASSERT(b->refs==1&&!f->spills&&transfer.in_flight==262144);
    clear_levels(&tex2);ASSERT(!transfer.open&&transfer.blocks==0&&f->spills==&b->spill&&b->spill.offset==BURST_CHUNK);
    free(b);f->spills=NULL;
    transfer_stop();memset(&gpu,0,sizeof(gpu));
    puts("Level ownership and same-frame upload policy verified");
}
static void selection_test(void){
    for(unsigned k=1;k<=4;k++)for(unsigned n=1;n<=65536;n++){
        ASSERT(group_path(k,n,2,0));
        ASSERT(group_path(k,n,1,0)==(k>1));
        ASSERT(group_path(k,n,2,96)==(k>1||n<96));
        ASSERT(group_path(k,n,2,1)==(k>1));
    }
    puts("All multi-surface runs and singleton variants checked");
}
static void scratch_test(void){
    Scratch s={.active=1};
    Buffer buffers[64]={0};unsigned in[64]={0};unsigned seed=883;
    for(unsigned i=1;i<64;i++)buffers[i]=(Buffer){.buf=(VkBuffer)(uintptr_t)i,
        .mem=(VkDeviceMemory)(uintptr_t)i,.map=(void*)(uintptr_t)i,.size=MB};
    for(unsigned i=1;i<=TRANSFER_SLOTS;i++)ASSERT(scratch_park(&s,buffers+i));
    ASSERT(!scratch_park(&s,buffers+TRANSFER_SLOTS+1));
    ASSERT(buffers[TRANSFER_SLOTS+1].buf&&s.n==TRANSFER_SLOTS);
    for(unsigned i=TRANSFER_SLOTS;i>0;i--){
        ASSERT(scratch_take(&s,buffers+i,MB));
        ASSERT((uintptr_t)buffers[i].buf==i);
    }
    ASSERT(!s.n);
    for(unsigned n=1;n<=200000;n++){
        seed=seed*1664525u+1013904223u;
        unsigned j=1+((seed>>5)%63);
        if(!in[j]&&(seed&0x80000000u)){
            int held=scratch_park(&s,buffers+j);
            if(held){in[j]=1;ASSERT(!buffers[j].buf&&!buffers[j].mem&&!buffers[j].map);}
            else ASSERT(s.n==TRANSFER_SLOTS);
        }else{
            Buffer b={0};ASSERT(!scratch_take(&s,&b,2*MB));
            if(scratch_take(&s,&b,MB)){
                unsigned k=(uintptr_t)b.buf;ASSERT(k>0&&k<64&&in[k]&&b.size==MB&&b.map==(void*)(uintptr_t)k);
                ASSERT(!buffers[k].buf);buffers[k]=b;in[k]=0;
            }else ASSERT(!s.n);
        }
        unsigned sum=0;
        for(unsigned i=1;i<64;i++)sum+=in[i];
        ASSERT(sum==s.n&&s.reused+s.n==s.parked&&s.n<=TRANSFER_SLOTS);
    }
    ASSERT(s.reused>50000&&s.peak==TRANSFER_SLOTS);
    s.active=0;Buffer tmp={0};ASSERT(!scratch_take(&s,&tmp,MB));
    printf("Fenced upload buffer lifetimes checked, %u reuses\n",s.reused);
}
static void basis_test(void){
    Program p={.world=4,.nbytes=128};p.slots[4]=(Slot){32,64,1};
    float m[16]={1,0,0,0,0,1,0,0,0,0,1,0,102.25f,144,217,1};
    memcpy(p.data+32,m,64);ASSERT(unit_basis(&p));
    for(unsigned i=0;i<64;i++)for(unsigned bit=0;bit<8;bit++){
        p.data[32+i]^=(1u<<bit);ASSERT(unit_basis(&p)==(i>=48));p.data[32+i]^=(1u<<bit);
    }
    p.nbytes=95;ASSERT(!unit_basis(&p));p.nbytes=96;
    ASSERT(unit_basis(&p));p.slots[4].step=16;ASSERT(!unit_basis(&p));
    p.slots[4].step=64;p.slots[4].count=2;ASSERT(!unit_basis(&p));
    p.world=-1;ASSERT(!unit_basis(&p));p.world=MAX_UNIFORM;ASSERT(!unit_basis(&p));
    char example[]="void main(){gl_Position=u_world*vec4(1.0);}";
    Source code=fixed_basis((Source){.data=example,.len=strlen(example)});
    ASSERT(strstr(code.data,example)&&strstr(code.data,"u_world[3]")&&strstr(code.data,"#undef u_world"));
    free(code.data);
    puts("Bit-exact basis test and shader scope verified");
}
static void scan_test(void){
    ScanHistory s={0};
    RenderFrame f={.cpu=4000000,.draws=148,.indices=64000};
    for(unsigned i=1;i<=10;i++){
        track_scan(&s,i,1);ASSERT(!opportunity(&s,&f,11700,0,5000000,4000000));
    }
    track_scan(&s,11,1);
    ASSERT(opportunity(&s,&f,12000,0,5000000,4000000)==9000);
    for(unsigned i=12;i<41;i++)track_scan(&s,i,1);
    ASSERT(opportunity(&s,&f,12000,0,5000000,4000000)==12000);
    ASSERT(!opportunity(&s,&f,12000,1,5000000,4000000));
    ASSERT(!opportunity(&s,&f,12000,0,5000000,6000000));
    ASSERT(!opportunity(&s,&f,12000,0,14000000,6000000));
    f.cpu=8000000;
    ASSERT(opportunity(&s,&f,11500,0,5000000,4000000)==5300);
    for(unsigned cap=1;cap<=12600;cap++)ASSERT(opportunity(&s,&f,cap,0,5000000,4000000)<=cap);
    track_scan(&s,42,1);ASSERT(!s.consecutive&&s.slow==1);
    ASSERT(!opportunity(&s,&f,11500,0,5000000,4000000));
    track_scan(&s,43,0);ASSERT(!s.consecutive&&s.slow==1);
    ASSERT(warm_state(0,0,74000)&&warm_state(0,76700,74000)&&warm_state(0,74300,78000));
    ASSERT(warm_state(1,75800,74000)&&!warm_state(0,75800,74000)&&!warm_state(1,74000,74500));
    puts("Vblank recovery, thermal margin and latency budgets checked");
}
static void budget_test(void){
    for(int avg=65000;avg<=83000;avg+=17){
        for(int raw=65000;raw<=83000;raw+=19)for(unsigned prior=0;prior<2;prior++){
            int r=reserve_heat(prior,avg,raw);
            ASSERT(r>=spare_heat(prior,avg,raw));
            if(avg>=70800||raw>=72900)ASSERT(r);
            if(avg<=69200&&raw<71100)ASSERT(!r);
        }
    }
    ASSERT(reserve_heat(0,0,70000)&&reserve_heat(0,66300,0));
    long previous=0;unsigned long n=0;
    for(int temp=73200;temp<=82500;temp++){
        long t=bridge_period(temp);
        ASSERT(t>=previous&&t<=46500);
        if(previous)ASSERT(t-previous<=20);
        previous=t;
    }
    const int rapid[]={0,3000,10500,17000,25000};
    const int hot[]={0,76300,78200,78750,80700};
    const long tick[]={-1,0,6500,12990,16003,16684,18764,24538,36400,55111,60000};
    for(int avg=74500;avg<=81100;avg+=13)for(unsigned s=0;s<5;s++)
    for(unsigned r=0;r<5;r++)for(unsigned j=0;j<sizeof(tick)/sizeof(*tick);j++){
        Thermal t={avg,4500,rapid[s]};
        int req=rapid[s]>4500?rapid[s]:4500;
        long dt=tick[j];
        for(long busy=-1;busy<=dt+3001;busy+=3001){
            int base=service_idle(&t,req,dt,busy);
            int now=frame_idle(&t,req,dt,busy,hot[r]);
            ASSERT(now>=0&&now<=34000&&now>=base-4050);
            if(!hot[r]||hot[r]>=78750||avg>=78200||rapid[s]>10500||dt<=0||dt>=60000||busy<0||busy>dt)
                ASSERT(now==base);
            else{
                ASSERT(now+dt-busy>=rapid[s]);
                if(bridge_period(avg)<=34000)ASSERT(now+dt>=bridge_period(avg));
            }
            n++;
        }
    }
    ASSERT(spare_heat(0,74100,74100)&&spare_heat(0,72000,75700));
    ASSERT(!spare_heat(1,72800,73300)&&spare_heat(1,73200,73300));
    ASSERT(!spare_heat(0,73200,73300)&&spare_heat(0,73200,0));
    printf("Heat transitions checked %lu, spike protection intact\n",n);
}
static void level_test(void){
    const unsigned mode[]={GL_NEAREST,GL_LINEAR,GL_NEAREST_MIPMAP_NEAREST,GL_LINEAR_MIPMAP_NEAREST,
        GL_NEAREST_MIPMAP_LINEAR,GL_LINEAR_MIPMAP_LINEAR,0};
    for(unsigned i=0;i<7;i++)for(int j=0;j<3;j++)for(int n=0;n<14;n++)for(int cap=0;cap<16;cap++){
        Filter k={.min=mode[i],.mag=j==2?0:mode[j],.max=cap};
        int valid=n>0&&i<6&&j==(int)(i&1)&&(i<2||!cap||n==1);
        ASSERT(one_level(k,n)==valid);
    }
    group.active=1;
    for(int j=0;j<4;j++){
        group.ids[j]=j+1;
        tex.table[j+1].filter=(Filter){.min=GL_LINEAR,.mag=GL_LINEAR,.max=1000};
        tex.table[j+1].levels=4;
    }
    for(int i=0;i<4;i++){
        group.slots=i+1;ASSERT(fixed_level());
        tex.table[i+1].filter.min=GL_LINEAR_MIPMAP_LINEAR;ASSERT(!fixed_level());
        tex.table[i+1].filter.min=GL_LINEAR;
    }
    memset(&tex,0,sizeof(tex));memset(&group,0,sizeof(group));
    puts("Level-zero proof checked for filters, mip bounds and surface groups");
}
static unsigned simulated_waits;
static RenderFrame *expected_prior;
VKAPI_ATTR VkResult VKAPI_CALL vkWaitForFences(VkDevice device,uint32_t count,
        const VkFence *fences,VkBool32 all,uint64_t timeout){
    ASSERT(expected_prior&&expected_prior->submitted&&count==1&&all==VK_TRUE);
    ASSERT(device==vk.dev&&fences==&expected_prior->fence&&timeout==5000000000ull);
    simulated_waits++;
    return VK_SUCCESS;
}
static void region_test(void){
    unsigned seed=6237;
    ASSERT(region_bytes()==RING_SIZE*FRAME_CAP);
    regions.enabled=1;ASSERT(region_bytes()==REGION_SIZE);
    RenderFrame *owner=NULL;
    unsigned hit=0,checks=0;
    for(unsigned i=0;i<7648;i++){
        unsigned slot=i%RING_SIZE;
        RenderFrame *now=gpu.frames+slot;
        if(owner==now)owner=NULL;
        if(regions.owner==now)regions.owner=NULL;
        gpu.current=now;
        now->offset=now->start=slot*FRAME_CAP;
        now->submitted=0;
        unsigned used=0,end=slot*REGION_STEP;
        const unsigned steps[]={0,16,MAX_CONSTANT,LOCAL_FRAME-16,LOCAL_FRAME,LOCAL_FRAME+16,FRAME_CAP};
        unsigned limit=steps[i%7];
        while(used<limit){
            seed=1664525u*seed+1013904223u;
            unsigned len=16u*(1u+seed%6144u);
            if(len>limit-used)len=limit-used;
            expected_prior=owner;
            unsigned off=ring_space(len);
            ASSERT(off==physical_offset(slot,used,len,1)&&now->offset==now->start+used+len);
            ASSERT(off>=end&&off+len<=REGION_SIZE&&off+MAX_CONSTANT<=REGION_SIZE+MAX_CONSTANT);
            ASSERT(physical_offset(slot,used,len,0)==slot*FRAME_CAP+used);
            ASSERT((off&15)==0);
            if(used+len>LOCAL_FRAME){
                ASSERT(off>=EXTENSION&&off==EXTENSION+used);
                if(other_owner(owner,now))hit++;
                owner=now;
            }else{
                ASSERT(off>=slot*REGION_STEP&&off+len<=slot*REGION_STEP+LOCAL_FRAME);
                ASSERT(off+MAX_CONSTANT<=(slot+1)*REGION_STEP);
            }
            ASSERT(owner==regions.owner&&hit==regions.waits&&hit==simulated_waits);
            end=off+len;used+=len;checks++;
        }
        ASSERT(physical_offset(slot,0,FRAME_CAP,1)==EXTENSION);
        now->submitted=1;
    }
    ASSERT(hit>900&&checks>100000&&regions.peak==FRAME_CAP);
    region_stop();memset(&gpu,0,sizeof(gpu));
    printf("Bounded streaming regions: %u allocations, %u fence conflicts, %u bytes saved\n",
            checks,hit,RING_SIZE*FRAME_CAP-REGION_SIZE);
}
static void mesh_capacity_test(void){
    unsigned seed=6237;
    unsigned checks=0;
    for(unsigned n=1;n<=STATIC_CAP;n+=61){
        unsigned bytes=mesh_bytes(n);
        ASSERT(mesh_capacity(bytes,0)==STATIC_CAP);
        for(unsigned lean=0;lean<2;lean++){
            unsigned cap=mesh_capacity(bytes,lean);
            ASSERT(bytes<=cap&&cap<=STATIC_CAP);
            ASSERT(fits_mesh(cap,cap-bytes,bytes)&&!fits_mesh(cap,cap-bytes+1,bytes));
            ASSERT(!fits_mesh(cap,cap+1,bytes)&&!fits_mesh(cap,~0u,bytes));
            checks++;
        }
    }
    for(unsigned n=0;n<600;n++){
        unsigned total=0,slots=0,cap=0,used=0;
        while(total<8*STATIC_CAP){
            seed=seed*1664525u+1013904223u;
            unsigned bytes=mesh_bytes(1u+seed%(n<100?STATIC_CAP:2097152));
            if(bytes>8*STATIC_CAP-total)break;
            if(!fits_mesh(cap,used,bytes)){
                cap=mesh_capacity(bytes,1);used=0;slots++;
            }
            ASSERT(slots<=MAX_STATIC&&fits_mesh(cap,used,bytes));
            total+=bytes;used+=bytes;
        }
    }
    Scratch s={.active=1,.lean=1};
    ASSERT(local_staging(&s)==MB/2&&scratch_limit(&s)==4);
    for(unsigned i=0;i<TRANSFER_SLOTS;i++){
        Buffer b={.size=MB,.buf=(VkBuffer)(uintptr_t)1,.mem=(VkDeviceMemory)(uintptr_t)1,.map=&s};
        ASSERT(scratch_park(&s,&b)==(i<4));
        ASSERT(!!b.map==(i>=4));
    }
    ASSERT(s.n==4&&s.peak==4);
    s.active=0;ASSERT(local_staging(&s)==STAGING_CAP);
    printf("Geometry block boundaries: %u checks, 600 mixed streams, reduced staging pool\n",checks);
}
static void strip_test(void){
    unsigned seed=61247,checks=0;
    uint16_t src[2048],dst[6464];
    for(unsigned i=0;i<2048;i++)src[i]=(uint16_t)i;
    for(unsigned a=0;a<2;a++){
        gpu.align_mesh=a;
        for(unsigned k=1;k<=STATIC_CAP;k+=109){
            unsigned orig=mesh_bytes(k),n=reserve_strips(k,STRIP_EXTRA,1);
            ASSERT(n>=orig&&n<=STATIC_CAP&&n%16==0);
            ASSERT(reserve_strips(k,0,1)==orig&&reserve_strips(k,STRIP_EXTRA,0)==orig);
            if(n>orig){
                ASSERT(k<=32768&&k>=12&&!(k&1)&&n>=2*k+64);
                ASSERT(reserve_strips(k,n-orig-1,1)==orig);
            }
        }
    }
    geom.strips=1;geom.fixed_slots=1;geom.fixed[0]=(Buffer){.buf=(VkBuffer)(uintptr_t)3,.size=sizeof(dst),.map=dst};
    for(unsigned k=0;k<8000;k++){
        memset(dst,0x45,sizeof(dst));
        Geometry g={.fixed=1,.shadow=(uint8_t*)src,.size=sizeof(src),.offset=288,
            .filled=sizeof(src),.buf=geom.fixed[0].buf,.span=reserve_strips(sizeof(src),STRIP_EXTRA,1)};
        memcpy((uint8_t*)dst+g.offset,src,sizeof(src));
        unsigned tail=g.size;
        for(unsigned j=0;j<29;j++){
            unsigned length[4]={0},slots=2+(k+j)%3,n=0;
            for(unsigned l=0;l<slots;l++){
                seed=seed*1664525u+1013904223u;length[l]=3+seed%42;n+=length[l];
            }
            unsigned off=2*((j*53+k*7)%1500),want=n+slots-1;
            unsigned at=strip_offset(&g,off,want,slots,length);
            if(!at){ASSERT(tail+2*want>g.span);continue;}
            ASSERT(at==tail&&at+2*want<=g.span);
            ASSERT(strip_offset(&g,off,want,slots,length)==at);
            tail=at+2*want;
            unsigned idx=(g.offset+at)/2,i=off/2;
            for(unsigned l=0;l<slots;l++){
                if(l)ASSERT(dst[idx++]==UINT16_MAX);
                for(unsigned h=0;h<length[l];h++)ASSERT(dst[idx++]==src[i++]);
            }
            ASSERT(!memcmp((uint8_t*)dst+g.offset,src,sizeof(src)));
            ASSERT(dst[(g.offset+g.span)/2]==0x4545);checks++;
        }
        unsigned old=g.span;
        geom.extra=g.span-mesh_bytes(g.size);
        gpu.index=k*RING_SIZE;release_fixed(&g);
        ASSERT(!g.strips&&!g.span&&!g.fixed&&!geom.extra&&geom.pending[0]->size==old);
        gpu.index+=RING_SIZE-1;recycle_ranges();ASSERT(!geom.available[0]);
        gpu.index++;recycle_ranges();
        ASSERT(geom.available[0]&&geom.available[0]->size==old);
        free_ranges(geom.available[0]);geom.available[0]=NULL;
    }
    ASSERT(checks>125000&&geom.hits==checks&&geom.built==checks&&geom.misses>1000);
    printf("Static strip runs: %u hits, %u fallback paths, 8000 fenced retirements\n",checks,geom.misses);
    memset(&geom,0,sizeof(geom));memset(&gpu,0,sizeof(gpu));
}
static unsigned dispatch_count,dispatch_hit;
static VKAPI_ATTR void VKAPI_CALL fake_record(VkCommandBuffer buf,uint32_t n,uint32_t inst,uint32_t start,uint32_t base){
    ASSERT(buf==(VkCommandBuffer)(uintptr_t)8&&n==921&&inst==1&&start==313&&base==0);
    dispatch_hit++;
}
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL fake_get(VkDevice d,const char *name){
    static const char *const required[]={
        "vkCmdBindPipeline",
        "vkCmdBindDescriptorSets",
        "vkCmdBindVertexBuffers",
        "vkCmdBindIndexBuffer",
        "vkCmdPushConstants",
        "vkCmdDraw",
        "vkCmdDrawIndexed",
        "vkCmdSetViewport",
        "vkCmdSetScissor",
        "vkCmdPipelineBarrier",
        "vkCmdBeginRendering",
        "vkCmdEndRendering",
    };
    ASSERT(d==(VkDevice)(uintptr_t)17);
    ASSERT(dispatch_count<sizeof(required)/sizeof(required[0])&&!strcmp(required[dispatch_count++],name));
    return (PFN_vkVoidFunction)fake_record;
}
static void dispatch_test(void){
    init_device_calls((VkDevice)(uintptr_t)17,fake_get);
    ASSERT(dispatch_count==12);
    vkCmdDraw((VkCommandBuffer)(uintptr_t)8,921,1,313,0);
    ASSERT(dispatch_hit==1);
    device_calls=(DeviceCalls){0};
}
static void original_test(void){
    cold_open(1);ASSERT(cold.mode);
    Texture t[31]={0};
    unsigned char src[8192];memset(src,0x5b,sizeof(src));
    originals.enabled=1;
    for(unsigned k=0;k<31;k++){
        Texture *p=t+k;
        p->width=p->height=128;p->levels=3;
        p->pending=calloc(MAX_MIP,sizeof(Level));ASSERT(p->pending);
        for(int j=0;j<3;j++){
            unsigned n=8192>>(j*2),w=128>>j;
            Level *v=p->pending+j;
            v->w=v->h=w;
            ASSERT(!keep_cost(p)&&cold_blocks(&v->cold,src,BC_RGB,w,w,n));
        }
        unsigned cost=keep_cost(p);ASSERT(cost==10752);
        p->pending[2].buffer=(VkBuffer)(uintptr_t)1;ASSERT(!keep_cost(p));p->pending[2].buffer=VK_NULL_HANDLE;
        p->rgb=1;ASSERT(!keep_cost(p));p->rgb=0;
        unsigned save=originals.used;
        originals.used=KEEP_BUDGET-cost+1;ASSERT(!keep_cost(p));
        originals.used=KEEP_BUDGET-cost;ASSERT(keep_cost(p)==cost);
        originals.used=save;
        p->image.img=(VkImage)(uintptr_t)(k+1);p->sample=p->image.view=(VkImageView)(uintptr_t)(k+2);
        p->serial=k+1;p->layout=TEX_LAYOUT;p->sampled_in=12;
        keep_original(p,cost);
        ASSERT(!p->pending&&p->original==k+1);
        ASSERT(!can_recycle(p,11+KEEP_AGE)&&can_recycle(p,12+KEEP_AGE));
        p->content=1;ASSERT(!can_recycle(p,12+KEEP_AGE));p->content=0;
        p->layout=DST_LAYOUT;ASSERT(!can_recycle(p,12+KEEP_AGE));p->layout=TEX_LAYOUT;
    }
    RenderFrame mock={0};
    RenderFrame *prior=gpu.current;unsigned frame=gpu.index;
    gpu.current=&mock;gpu.index=11+KEEP_AGE;
    ASSERT(!images.size);images.size=KEEP_PRESSURE-1;
    recycle_images();ASSERT(!originals.slept&&!mock.retired);
    images.size++;
    recycle_images();ASSERT(originals.slept==7);
    t[22].content=1;t[23].sampled_in=0;
    for(unsigned i=0;i<30;i++)recycle_images();
    ASSERT(originals.slept==29);
    unsigned frees=0,replay=0;
    while(mock.retired){
        Retire *p=mock.retired;
        ASSERT(p->old.img);mock.retired=p->next;
        free(p);frees++;
    }
    ASSERT(frees==29);
    for(unsigned i=0;i<31;i++){
        Texture *p=t+((i*11)%31);
        ASSERT(p->original&&originals.slots[p->original-1].owner==p);
        if(!p->sample&&i%2){
            forget_original(p,1);replay++;
            ASSERT(!p->original&&p->pending);
            for(int j=0;j<3;j++){
                Level *v=p->pending+j;
                ASSERT(!memcmp(v->cold.data,src,8192>>(j*2)));
                cold_release(&v->cold,1);
            }
            clear_levels(p);
        }else forget_original(p,0);
        forget_original(p,0);ASSERT(!p->original&&!p->pending);
    }
    ASSERT(!cold.used&&!cold.total&&!originals.count&&!originals.used&&cold.restored==93);
    ASSERT(replay>10&&originals.reloaded==replay&&originals.repeated==3*replay);
    gpu.current=prior;gpu.index=frame;images.size=0;
    original_close();cold_close();
    puts("Immutable textures: 93 levels, 29 fenced releases, ages, pressure, budgets, replacement and reload");
}
static void linear_write_test(void){
    cold_open(1);ASSERT(cold.mode);
    unsigned char *payload=malloc(COLD_LEVEL);
    uint32_t *expected=malloc(COLD_LEVEL),*out=malloc(COLD_LEVEL+64);
    ASSERT(payload&&expected&&out);
    unsigned seed=1843;
    for(unsigned i=0;i<COLD_LEVEL;i++){
        seed=seed*1664525u+1013904223u;
        payload[i]=seed>>19;
    }
    unsigned totals=0;
    uint64_t copied=0;
    for(unsigned code=BC_RGB;code<=BC_INTERPOLATED;code++)for(unsigned x=1;x<=25;x++){
        unsigned w=x<=9?(1u<<x):x*11-2,h=x<=9?w:319-3*x;
        unsigned raw=w*h*4,n=block_size(code,w,h);
        ColdLevel level={0};
        ASSERT(cold_blocks(&level,payload,code,w,h,n));
        ASSERT(unpack_blocks(code,w,h,payload,n,expected,w*h));
        for(unsigned j=0;j<4;j++){
            gpu.verify=j&1;cold.direct=j>>1;
            unsigned offset=1+j*4;
            out[offset-1]=0x71aa1101;out[offset+w*h]=0x18883adc;
            write_level(&level,raw,out+offset);
            ASSERT(!memcmp(expected,out+offset,raw));
            ASSERT(out[offset-1]==0x71aa1101&&out[offset+w*h]==0x18883adc);
            totals++;if(cold.direct)copied+=raw;
        }
        cold_release(&level,1);
    }
    ColdLevel level={0};
    memset(payload,42,COLD_LEVEL);
    ASSERT(cold_store(&level,payload,COLD_LEVEL,1));
    write_level(&level,COLD_LEVEL,out);
    ASSERT(!memcmp(payload,out,COLD_LEVEL));
    cold_release(&level,1);
    ASSERT(cold.expanded==totals&&cold.uploaded==copied);
    ASSERT(totals==400&&cold.transfers==200&&cold.compared==100);
    free(payload);free(expected);free(out);gpu.verify=0;cold_close();
    puts("400 direct and buffered texture writes, mapped bounds and LZ4 fallback");
}
static void cold_test(void){
    unsigned state0=1942,checks=0;
    ASSERT(!cold_start(COLD_MIN,0,0));
    cold_open(1);
    ASSERT(cold.mode==1&&cold_start(COLD_MIN,0,0)&&!cold_start(COLD_MIN-1,0,0));
    ASSERT(!cold_start(COLD_MIN,0,1)&&!cold_start(COLD_MIN,1,0));
    ASSERT(!cold_start(COLD_LEVEL+1,0,0)&&cold_start(COLD_LEVEL,0,0));
    unsigned char *a=malloc(COLD_LEVEL),*b=malloc(COLD_LEVEL);
    ASSERT(a&&b);gpu.verify=1;
    for(unsigned i=0;i<COLD_LEVEL;i++){
        state0=state0*1664525u+1013904223u;
        a[i]=(unsigned char)(state0>>24);
        b[i]=(unsigned char)((i>>9)^(i&7));
    }
    ColdLevel c={0};
    ASSERT(!cold_store(&c,a,COLD_LEVEL,1)&&!c.data&&!cold.used);
    ASSERT(!cold_store(&c,b,COLD_LEVEL+1,0)&&!cold_store(&c,b,0,0));
    for(unsigned i=0;i<542;i++){
        unsigned shift=2u*(i%11);
        unsigned size=COLD_LEVEL>>shift;
        unsigned char *src=i%3?b:a;
        int first=(i%2)==0,ok=cold_store(&c,src,size,first);
        if(!ok){ASSERT(first&&(!c.data&&!cold.used&&!cold.total));continue;}
        ASSERT(c.raw==size&&cold.total==size&&cold.used==c.size&&c.data!=(char*)src);
        if(first)ASSERT(c.size*8<=size*7);
        src[size-1]^=0xee;
        const unsigned char *out=cold_bytes(&c,size);
        ASSERT(out[size-1]!=(unsigned char)src[size-1]);
        src[size-1]^=0xee;ASSERT(!memcmp(out,src,size));
        cold_release(&c,i&1);cold_release(&c,0);
        ASSERT(!cold.total&&!cold.used&&!c.data);
        checks++;
    }
    cold.mode=2;ASSERT(cold_start(COLD_LEVEL,0,1));
    cold.used=COLD_LIMIT;cold.total=COLD_LIMIT;
    ASSERT(!cold_start(COLD_MIN,0,1)&&!cold_store(&c,a,128,0)&&!cold_store(&c,b,COLD_MIN,1));
    cold.total=256u*COLD_LEVEL;cold.used=0;
    ASSERT(!cold_start(COLD_MIN,0,0)&&!cold_store(&c,b,COLD_MIN,0));cold.total=0;
    Texture tx={.pending=calloc(14,sizeof(Level)),.levels=14};ASSERT(tx.pending);
    for(int i=0;i<14;i++)ASSERT(cold_store(&tx.pending[i].cold,b,COLD_LEVEL>>(i<10?i:10),!i));
    ASSERT(cold.used&&cold.total>cold.used&&cold.valid==checks+14);
    clear_levels(&tx);
    ASSERT(cold.stored==cold.valid&&cold.abandoned+cold.restored==cold.stored&&checks>340);
    printf("Lossless texture checks: %u, restore, cancellation and storage limits\n",cold.valid);
    free(a);free(b);cold_close();gpu.verify=0;
    ASSERT(!cold.mode&&!cold.temp&&!cold.lib&&!cold.used&&!cold.total);
}
#include "overlay.h"
static void sprite_test(void){
    Program p={.alpha=0,.world=-1,.pos4=1,.attributes=0x25,.samplers=1};
    p.slots[0]=(Slot){0,16,1};
    for(unsigned j=0;j<512;j++){
        p.pos4=(j&1)==0;p.alpha=j&2?-1:0;p.world=j&4?2:-1;
        p.samplers=j&8?3:1;p.attributes=j&16?0x65:0x25;
        p.batch_vert=(VkShaderModule)(uintptr_t)(j&32);
        p.solid_fragment=(VkShaderModule)(uintptr_t)(j&64);
        p.slots[0].count=j&128?2:1;p.slots[0].step=j&256?64:16;
        ASSERT(simple_sprite(&p)==(j==0));
    }
    p.alpha=0;p.slots[0]=(Slot){0,16,1};
    for(int i=0;i<=400;i++)for(int j=0;j<=400;j++){
        float ref[4]={-1002.f+0.01f*i,998.f+0.01f*j,0.f,1.f};
        memcpy(p.data,ref,sizeof(ref));
        ASSERT(opaque_material(&p)==(i==200&&j==200));
    }
    puts("Sprite variant eligibility and 160801 threshold combinations checked");
}
static void variants_test(void){
    Program p={0};
    for(unsigned mask=0;mask<256;mask++){
        p.valid=mask&1;p.pos4=!!(mask&2);p.extended=!!(mask&4);
        p.solid_fragment=(VkShaderModule)(uintptr_t)(mask&8);
        p.batch_vert=(VkShaderModule)(uintptr_t)(mask&16);
        p.base_frag=(VkShaderModule)(uintptr_t)(mask&32);
        p.base_solid=(VkShaderModule)(uintptr_t)(mask&64);
        p.translated_batch=(VkShaderModule)(uintptr_t)(mask&128);
        for(unsigned solid=0;solid<=1;solid++){
            unsigned flags=warm_selection(&p,solid);
            int ok=(mask&3)==1;
            int opaque=ok&&!solid&&(mask&12)==12;
            unsigned needed=solid?80u:48u;
            int level=ok&&(mask&needed)==needed;
            ASSERT(flags==(unsigned)(opaque+2*level+4*(level&&mask>=128)));
        }
    }
    puts("Prewarmed program eligibility: 512 combinations checked");
}
static void overlay_test(void){
    unsigned checks=0,valid=0;
    for(unsigned pos=0;pos<2;pos++){
        for(unsigned mask=0;mask<(1u<<MAX_ATTR);mask++){
            for(unsigned samplers=0;samplers<4;samplers++){
                OverlayLayout l={0};
                int accepts=overlay_layout(&l,pos,mask,samplers);
                int one=pos&&(mask==33||mask==37)&&samplers==1;
                int two=pos&&mask==101&&samplers==3;
                ASSERT(accepts==(one||two));checks++;
                if(!accepts){
                    ASSERT(!l.stride&&!l.colour&&!l.dual&&!l.blend);
                    continue;
                }
                ASSERT(l.stride==(two?36u:28u)&&l.dual==(unsigned)two);
                ASSERT(l.colour==(mask!=33)&&l.blend==(mask!=33));
                valid++;
            }
        }
    }
    ASSERT(valid==3);
    printf("Overlay layouts: %u eligible of %u\n",valid,checks);
}
#include "s3tc.h"
static int physical_s3,storage_seen;
static const GLubyte *stub_item(GLenum e,GLuint i){
    ASSERT(e==GL_EXTENSIONS);
    if(i==2&&physical_s3)return (const GLubyte*)s3_name;
    return i<3?(const GLubyte*)"GL_EXT_a":NULL;
}
static const GLubyte *stub_list(GLenum e){
    if(e!=GL_EXTENSIONS)return NULL;
    if(physical_s3)return (const GLubyte*)"GL_ABC GL_EXT_texture_compression_s3tc GL_EXT_test";
    return (const GLubyte*)"GL_ABC GL_EXT_texture_compression_s3tc_srgb";
}
static void stub_limit(GLenum e,GLint *result){*result=e==GL_NUM_EXTENSIONS?3:21;}
static void stub_storage(GLenum t,GLint level,GLint fmt,GLsizei w,GLsizei h,GLint b,GLenum mode,GLenum type,const void *p){
    ASSERT(t==GL_TEXTURE_2D&&!level&&!b&&w==16&&h==8&&mode==GL_RGBA&&fmt==GL_RGBA);
    ASSERT(type==GL_UNSIGNED_BYTE&&!p);storage_seen++;
}
static void s3_test(void){
    GLint n;
    unsetenv("VKT_S3TC");ASSERT(s3_proc("glTexImage2D",stub_storage)==stub_storage);
    setenv("VKT_S3TC","2",1);
    ASSERT(s3_proc("glTexImage2D",stub_storage)==s3_storage);
    ASSERT(s3_proc("glGetString",stub_list)==s3_list);
    ASSERT(s3_proc("glGetStringi",stub_item)==s3_item);
    ASSERT(s3_proc("glGetIntegerv",stub_limit)==s3_count);
    ASSERT(!s3_proc("glGetString",NULL));
    s3_count(GL_UNPACK_ALIGNMENT,&n);ASSERT(n==21);
    s3_count(GL_NUM_EXTENSIONS,&n);ASSERT(n==4);
    ASSERT(s3_item(GL_EXTENSIONS,0)==stub_item(GL_EXTENSIONS,0));
    ASSERT(!strcmp((const char*)s3_item(GL_EXTENSIONS,3),s3_name));
    ASSERT(!s3_item(GL_EXTENSIONS,4));
    ASSERT(!s3_contains((const char*)stub_list(GL_EXTENSIONS)));
    ASSERT(!strcmp((const char*)s3_list(GL_EXTENSIONS),"GL_ABC GL_EXT_texture_compression_s3tc_srgb GL_EXT_texture_compression_s3tc"));
    physical_s3=1;
    s3_count(GL_NUM_EXTENSIONS,&n);ASSERT(n==3);
    ASSERT(!s3_item(GL_EXTENSIONS,3)&&s3_list(GL_EXTENSIONS)==stub_list(GL_EXTENSIONS));
    for(int code=BC_RGB;code<=BC_INTERPOLATED;code++)
        s3_storage(GL_TEXTURE_2D,0,code,16,8,0,GL_RGB,GL_UNSIGNED_BYTE,NULL);
    ASSERT(storage_seen==4);
    s3_reset();unsetenv("VKT_S3TC");
    cold_open(1);ASSERT(cold.mode);gpu.verify=1;
    uint8_t *a=malloc(COLD_LEVEL);uint32_t *b=malloc(COLD_LEVEL);
    ASSERT(a&&b);
    unsigned total=0;
    for(unsigned code=BC_RGB;code<=BC_INTERPOLATED;code++)
        for(unsigned w=1;w<=512;w*=2)
            for(unsigned h=1;h<=512;h*=2){
                ColdLevel level={0};unsigned n=block_size(code,w,h),raw=w*h*4;
                for(unsigned i=0;i<n;i++)a[i]=(i*11+code+i/7+w+h)&255;
                ASSERT(!cold_blocks(&level,a,code,w,h,n-1));
                ASSERT(unpack_blocks(code,w,h,a,n,b,raw/4));
                ASSERT(cold_blocks(&level,a,code,w,h,n));
                ASSERT(cold.used==n&&cold.total==raw&&cold.saved<=COLD_LEVEL);
                memset(a,0,n);
                ASSERT(!memcmp(cold_bytes(&level,raw),b,raw));
                cold_release(&level,total++%2);
                ASSERT(!cold.used&&!cold.total&&!level.data);
            }
    ColdLevel level={0};
    cold.used=COLD_LIMIT-7;
    ASSERT(!cold_blocks(&level,a,BC_RGB,4,4,8));cold.used=0;
    cold.total=256u*COLD_LEVEL-15;
    ASSERT(!cold_blocks(&level,a,BC_RGB,2,2,8));cold.total=0;
    ASSERT(cold.block_levels==400&&cold.valid==400&&cold.expanded==400&&cold.abandoned==200&&cold.restored==200);
    free(a);free(b);cold_close();gpu.verify=0;
    puts("400 compressed texture storage and expansion checks, extension queries and limits");
}
#include "copy_sets_test.h"
#include "templates_test.h"
int main(void){
    s3_test();
    sprite_test();variants_test();overlay_test();
    linear_write_test();cold_test();original_test();sets_test();
    dispatch_test();
    late_trace_test();blank_test();cover_test();snapshot_test();
    shared_state_test();drive_shapes_test();milestones_test();
    strip_test();
    mesh_capacity_test();
    region_test();
    level_test();
    budget_test();
    scan_test();
    {
        unsigned hits=0;
        for(unsigned mask=0;mask<512;mask++){
            RenderFrame f={0};
            if(mask&1)f.tail.secondary=(VkCommandBuffer)(uintptr_t)1;
            if(mask&2)f.tail.used=1;
            if(mask&4)f.tail.primary=(VkCommandBuffer)(uintptr_t)2;
            if(mask&8)f.pass=1;
            if(mask&16)f.held=(VkCommandBuffer)(uintptr_t)3;
            f.copies=!!(mask&32);
            int ok=late_pass_allowed(&f,mask&64,mask&128,mask&256);
            ASSERT(ok==(mask==(1+32+128)));
            hits+=ok;
        }
        ASSERT(hits==1);
        for(unsigned mask=0;mask<256;mask++){
            RenderFrame f={0};
            f.tail.primary=(VkCommandBuffer)(uintptr_t)1;
            FixedState s={.depth_test=!!(mask&1),.depth_write=!!(mask&2),.stencil=!!(mask&4),
                .depth_func=GL_NEVER+((mask>>3)&7)};
            late_mark(&f,&s);
            int needs=(mask&1)&&s.depth_func>GL_NEVER&&s.depth_func<GL_ALWAYS;
            ASSERT(f.tail.read_depth==(unsigned)needs&&f.tail.read_stencil==!!(mask&4));
            s.depth_test=s.stencil=0;late_mark(&f,&s);
            ASSERT(f.tail.read_depth==(unsigned)needs&&f.tail.read_stencil==!!(mask&4));
            VkRenderingAttachmentInfo t={.loadOp=(mask&128)?VK_ATTACHMENT_LOAD_OP_CLEAR:VK_ATTACHMENT_LOAD_OP_LOAD,
                .storeOp=VK_ATTACHMENT_STORE_OP_STORE},old=t;
            late_ops(&t,needs,mask&64);
            if(!(mask&64))ASSERT(!memcmp(&t,&old,sizeof(t)));
            else{
                ASSERT(t.storeOp==VK_ATTACHMENT_STORE_OP_DONT_CARE);
                ASSERT(t.loadOp==(needs||(mask&128)?old.loadOp:VK_ATTACHMENT_LOAD_OP_DONT_CARE));
            }
        }
        puts("Last-pass checks: 512 target combinations, 256 read and store combinations");
    }
    basis_test();
    scratch_test();
    selection_test();opportunity_test();transfer_test();input_test();ownership_test();uniform_test();
    static Program p={.id=34};
    p.slots[1]=(Slot){0,64,1};p.slots[2]=(Slot){64,64,1};p.slots[3]=(Slot){128,64,1};
    state.program=&p;gpu.current=&gpu.frames[0];
    ASSERT(simple_cutout("if(a<u_alphaRef.x||a>=u_alphaRef.y)discard;"));
    ASSERT(simple_cutout("if(v.w<u_alphaRef.x||v.w>=u_alphaRef.y)discard;"));
    ASSERT(!simple_cutout("if(a<u_alphaRef.x||b>=u_alphaRef.y)discard;"));
    ASSERT(!simple_cutout("if(a<u_alphaRef.x||a>=u_alphaRef.y)discard;if(a>1)discard;"));
    ASSERT(!simple_cutout("if(a<=u_alphaRef.x||a>=u_alphaRef.y)discard;"));
    FrameBudget budget={.adaptive=1,.max_pending=3,.active=2};
    RenderFrame sample={.copies=2,.indices=105000};
    ASSERT(select_ahead(&budget,&sample)==2&&select_ahead(&budget,&sample)==3);
    sample.indices=77500;
    for(unsigned i=0;i<90;i++)ASSERT(select_ahead(&budget,&sample)==3);
    sample.indices=35000;
    for(unsigned i=0;i<23;i++)ASSERT(select_ahead(&budget,&sample)==3);
    ASSERT(select_ahead(&budget,&sample)==2);
    sample.draws=670;
    ASSERT(select_ahead(&budget,&sample)==2&&select_ahead(&budget,&sample)==3);
    budget.adaptive=0;budget.max_pending=2;
    ASSERT(select_ahead(&budget,&sample)==2);
    binding_test();
    storage_test();
    camera_test(&p);
    puts("Camera, shader guards and adaptive frame limits checked");
    return 0;
}
