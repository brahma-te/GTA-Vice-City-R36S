#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <pthread.h>
#include "../fps.h"
#include "core.h"
#include "translate.h"
#include "shared.h"
#include "screen.h"
#include "frames.h"
#include "buffers.h"
#include "state.h"
#include "latest.h"
#include "textures.h"
#include "passes.h"
#include "workload.h"
#include "pipes.h"
#include "groups.h"
#include "kms.h"
#include "present_vk.h"
#include "thermal.h"
#include "budget.h"
static struct {
    Thermal control;
    int balance,reserve,raw;
    long prior,cpu,next,requested;
    FILE *log;
    unsigned index;
} pacing;
static void throttle(void){
    if(!pacing.next&&!getenv("VKT_THERMAL"))return;
    long t=ticks()/1000,c=thread_time()/1000;
    if(t>=pacing.next){
        if(!pacing.next&&gpu.diagnostic){
            pacing.log=fopen("pace.csv","wx");ASSERT(pacing.log);
            fprintf(pacing.log,"frame,mono_us,avg,temp,idle_us,work_us\n");
        }
        char buf[24]={0};int fd=open("/sys/class/thermal/thermal_zone0/temp",O_RDONLY|O_CLOEXEC);
        int raw=0;
        if(fd>=0){if(read(fd,buf,sizeof(buf)-1)>0)raw=atoi(buf);close(fd);}
        pacing.raw=raw;
        pacing.requested=thermal_step(&pacing.control,raw);pacing.next=t+100000;
        if(output.steady){
            unsigned prior=__atomic_load_n(&output.warm,__ATOMIC_RELAXED);
            unsigned warm=pacing.reserve==2?reserve_heat(prior,pacing.control.average,raw):pacing.reserve?spare_heat(prior,pacing.control.average,raw):warm_state(prior,pacing.control.average,raw);
            __atomic_store_n(&output.warm,warm,__ATOMIC_RELAXED);
        }
        if(pacing.log)fprintf(pacing.log,"%u,%ld,%d,%d,%ld,%ld\n",pacing.index,t,pacing.control.average,raw,pacing.requested,c-pacing.cpu);
    }
    long pause=0;
    if(pacing.prior){
        long dt=t-pacing.prior,work=c-pacing.cpu;
        pause=pacing.balance?frame_idle(&pacing.control,pacing.requested,dt,work,pacing.raw):
            service_idle(&pacing.control,pacing.requested,dt,work);
    }
    if(pause>0){struct timespec n={0,pause*1000L};nanosleep(&n,NULL);}
    pacing.index++;pacing.prior=ticks()/1000;pacing.cpu=thread_time()/1000;
}

static GLuint vk_vao;
static void start_gpu(void){
    gpu.diagnostic=getenv("GTA_MEASURE")!=NULL;
    pacing.balance=getenv("VKT_BUDGET")!=NULL;
    const char *reserve=getenv("VKT_RESERVE");
    pacing.reserve=reserve?(!strcmp(reserve,"2")?2:1):0;
    gpu.verify=getenv("VKT_COMPARE")!=NULL&&gpu.diagnostic;
    gpu.kms=getenv("VKT_KMS")!=NULL;
    gpu.fuse=getenv("VKT_FUSE")!=NULL;
    gpu.fast=getenv("VKT_FAST")!=NULL;
    variants_begin();
    gpu.align_mesh=gpu.fast&&getenv("VKT_BIND");
    gpu.reuse=getenv("VKT_REUSE")!=NULL;
    gpu.single=getenv("VKT_SINGLE")?atoi(getenv("VKT_SINGLE")):0;
    gpu.grouped=getenv("VKT_JOIN")?atoi(getenv("VKT_JOIN")):0;
    ASSERT(gpu.grouped>=0&&gpu.grouped<=2);
    geom.strips=gpu.grouped&&gpu.fast&&getenv("VKT_STRIPS");
    vk_open(0);image_pool_begin();state_init();frame_setup();
    float zero[4]={0,0,0,1};
    memcpy((uint8_t*)gpu.ring.map+region_bytes(),zero,sizeof(zero));
    frame_begin(0);begin_recording();texture_init();workload_open();
    if(gpu.diagnostic){
        gpu.stats=fopen("vk.csv","wx");ASSERT(gpu.stats);
        if(getenv("VKT_PHASE")){
            gpu.parts=fopen("phases.csv","wx");ASSERT(gpu.parts);
            fprintf(gpu.parts,"frame,main_us,copy_us,post_us,draws,indices,passes\n");
        }
        fprintf(gpu.stats,"frame,draws,indices,pipelines,sets,bindings,constants,ring,textures,bytes,copies,omitted,total_pipelines,compile_us,cpu_us,record_us,gpu_us,wait_us,screen_us,mono_us,solid,groups,saved,passes,fused,vbind,ibind,feedback,extended,ahead\n");
    }
}
#ifdef PORT_QUEUE
enum { vk_filtered=1 };
#else
enum { vk_filtered=0 };
#endif
#include "calls.h"
#include "input_cache.h"
#include "s3tc.h"
#ifdef PORT_QUEUE
/* The original queue keeps its typed messages and ownership rules. Framebuffer
 * zero belongs to the Vulkan screen and stays zero when adapting the queue. */
extern void *clip_proc(const char *,void *);
extern void clip_start(void),clip_stop(void),clip_frame(void);
static EGLDisplay display;
static EGLContext original;
static unsigned sent;
static __typeof__(&glDrawElements) filtered;
static void verify_elements(GLenum mode,GLsizei count,GLenum type,const void *indices){
    if(gpu.verify)glDrawElements(mode,count,type,indices);
    filtered(mode,count,type,indices);
}
static const struct { GLuint game_fb; } slots[2]={{0},{0}};
#include "submit.h"
#endif
int SDL_GL_SetAttribute(SDL_GLattr key,int value){
    static int (*next)(SDL_GLattr,int);
    if(!next)next=dlsym(RTLD_NEXT,"SDL_GL_SetAttribute");
    if(key==SDL_GL_MULTISAMPLESAMPLES&&value==1)value=0;
    return next(key,value);
}
void *SDL_GL_GetProcAddress(const char *name){
    static void *(*next)(const char *);
    if(!next)next=dlsym(RTLD_NEXT,"SDL_GL_GetProcAddress");
    void *p=vk_proc(name,next(name));
#ifdef PORT_QUEUE
    if(p){
        p=clip_proc(name,p);
        if(!strcmp(name,"glDrawElements")){filtered=p;p=verify_elements;}
        p=intercept(name,p);
    }
#endif
    return s3_proc(name,input_proc(name,p));
}
static VkClearRect badge_rect(FpsSpan r){
    return (VkClearRect){.rect={{r.x,gpu.kms?r.y:H-r.y-r.h},{(uint32_t)r.w,(uint32_t)r.h}},.layerCount=1};
}
/* Reuse attachment zero of a final, full-screen pass whenever possible.
 * If the scene still needs a copy, draw only after that copy has finished. */
static void draw_label(RenderFrame *f,const FpsBadge *b,int in_pass){
    VkClearAttachment ink={.aspectMask=ASPECT_C,.colorAttachment=0,
        .clearValue.color.float32={0.04f,0.12f,0.16f,1.0f}};
    VkClearRect box=badge_rect(b->box);
    if(in_pass){
        vkCmdClearAttachments(f->cmd,1,&ink,1,&box);
    }else{
        VkMemoryBarrier barrier={INFO(MEMORY_BARRIER),
            .srcAccessMask=ACCESS_CLR|VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_TRANSFER_READ_BIT,
            .dstAccessMask=ACCESS_CLR};
        vkCmdPipelineBarrier(f->cmd,STAGE_CLR|STAGE_T,STAGE_CLR,0,1,&barrier,0,NULL,0,NULL);
        VkRenderingAttachmentInfo color={INFO(RENDERING_ATTACHMENT_INFO),
            .imageView=f->target.im.view,.imageLayout=COLOR_LAYOUT,
            .loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR,.storeOp=VK_ATTACHMENT_STORE_OP_STORE,
            .clearValue=ink.clearValue};
        VkRenderingInfo area={INFO(RENDERING_INFO),.renderArea=box.rect,.layerCount=1,
            .colorAttachmentCount=1,.pColorAttachments=&color};
        vkCmdBeginRendering(f->cmd,&area);
    }
    ink.clearValue.color=(VkClearColorValue){.float32={0.45f,1.0f,0.84f,1.0f}};
    VkClearRect batch[FPS_SPANS];
    for(unsigned i=0;i<b->n;i++)batch[i]=badge_rect(b->pixels[i]);
    vkCmdClearAttachments(f->cmd,1,&ink,b->n,batch);
    if(!in_pass)vkCmdEndRendering(f->cmd);
}
static void finish_frame(void){
    RenderFrame *f=gpu.current;
    flush_group();
    if(state.framebuffer)fail("present with framebuffer %u",state.framebuffer);
    const FpsBadge *live=fps_counter();
    if(live&&f->pass&&!f->held&&!snapshot.active&&!snapshot.pending&&!tile_post.pending){
        draw_label(f,live,1);
        live=NULL;
    }
    if(f->tail.primary){tex.alias=NULL;late_end(f,1);}
    else close_pass();
    if(snapshot.active||snapshot.pending)snapshot_screen(f);
    if(!gpu.index&&!driving.profile)prepare_drive();
    if(live)draw_label(f,live,0);
    FpsBadge cap;
    if(fps_badge(&cap))draw_label(f,&cap,0);
    finish_transfers(); frame_send();
    f->cpu=thread_time()-f->cpu;
    handoff(f);
    gpu.index++;frame_begin(gpu.index%RING_SIZE);begin_recording();
#ifdef PORT_QUEUE
    sent=gpu.index;
#endif
}
void SDL_GL_SwapWindow(SDL_Window *w){
    ASSERT(vk.dev);
#ifdef PORT_QUEUE
    if(queue_on){submit_frame();throttle();fps_after_frame();return;}
#endif
    if(!output.window){
        display_init(w);
        if(!gpu.verify)start_display();
    }
    ASSERT(w==output.window);
    finish_frame();
    throttle();
    fps_after_frame();
#ifdef PORT_QUEUE
    if(gpu.verify){
        if(sent==1)clip_start();
        else clip_frame();
    }
    if(!gpu.verify&&!queue_on){
        display=output.egl;original=output.original;
        clip_start();
        start_queue();
        ASSERT(queue_on);
        fprintf(stderr,"VK module queue + clip enabled\n");
    }
#endif
}
static void shutdown_gpu(void){
#ifdef PORT_QUEUE
    if(queue_on)stop_queue();
    clip_stop();sent=0;
#endif
    input_finish();s3_reset();
    if(gpu.diagnostic&&getenv("VKT_SPRITE"))
        fprintf(stderr,"VK sprites count=%lu valid=%lu hits=%lu indices=%lu low=%lu high=%lu disabled=%lu\n",
                particles.count,particles.valid,particles.hits,particles.indices,particles.low,particles.high,particles.disabled);
    memset(&particles,0,sizeof(particles));
    stop_display();
    if(gpu.diagnostic&&getenv("VKT_LEVEL0"))
        fprintf(stderr,"VK exact level draws=%lu elements=%lu\n",gpu.base_draws,gpu.base_elements);
    if(gpu.diagnostic&&gpu.translation_draws)fprintf(stderr,"VK basis draws=%lu elements=%lu\n",
        gpu.translation_draws,gpu.translation_elements);
    if(gpu.diagnostic&&gpu.reuse)fprintf(stderr,"VK reuses: uniforms=%lu states=%lu offsets=%lu\n",
        gpu.uniform_hits,gpu.state_hits,gpu.constant_hits);
    OK(vkDeviceWaitIdle(vk.dev));
    display_close();workload_close();late_close();drop_pipes();
    for(unsigned i=0;i<MAX_PROGRAM;i++)forget_shader(programs+i);
    snapshot_close();texture_close();geometry_close();frame_destroy();image_pool_end();
    if(gpu.stats)fclose(gpu.stats);
    if(gpu.parts)fclose(gpu.parts);
    if(pacing.log)fclose(pacing.log);
    memset(&pacing,0,sizeof(pacing));
    memset(&gpu,0,sizeof(gpu));memset(&state,0,sizeof(state));
    vk_vao=0;program_count=0;
    vk_close();
}
void SDL_GL_DeleteContext(SDL_GLContext ctx){
    static void (*next)(SDL_GLContext);
    if(!next)next=dlsym(RTLD_NEXT,"SDL_GL_DeleteContext");
    if(vk.dev&&(!output.game||ctx==output.game))shutdown_gpu();
    next(ctx);
}
