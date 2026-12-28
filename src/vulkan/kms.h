#pragma once
#include "latest.h"
/* Optional page flips on the already-owned SDL KMSDRM window. Only the
 * private Vulkan dma-bufs are added. Never close SDL's descriptor or change
 * connectors, clock, mode, properties, master ownership or device settings. */
#ifndef SDL_VIDEO_DRIVER_KMSDRM
#define SDL_VIDEO_DRIVER_KMSDRM 1
#endif
#include <SDL2/SDL_syswm.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <poll.h>
#include <errno.h>
static struct {
    int fd;
    uint32_t crtc,original,fb[RING_SIZE],handle[RING_SIZE];
    unsigned ready,flips,sequence,visible;
    int waiting;
    uint64_t last_vblank;
    uint64_t requested,replied;
} scanout;
static void kms_done(int fd,unsigned frame,unsigned sec,unsigned usec,void *data){
    scanout.last_vblank=((uint64_t)sec*1000000+usec)*1000;
    ASSERT(fd==scanout.fd && data==&scanout && scanout.waiting);
    scanout.sequence=frame;scanout.waiting=0;
}
static void kms_wait(void){
    if(!scanout.waiting)return;
    drmEventContext ev={.version=2,.page_flip_handler=kms_done};
    struct pollfd pfd={.fd=scanout.fd,.events=POLLIN};
    while(scanout.waiting){
        int r=poll(&pfd,1,1200);
        if(r<0&&errno==EINTR)continue;
        if(r!=1 || !(pfd.revents&POLLIN))fail("KMS wait %d errno %d",r,errno);
        ASSERT(drmHandleEvent(scanout.fd,&ev)==0);
    }
}
static int kms_enqueue(uint32_t id){
    ASSERT(!scanout.waiting);
    if(clocks_trace.active)scanout.requested=ticks();
    int res=drmModePageFlip(scanout.fd,scanout.crtc,id,DRM_MODE_PAGE_FLIP_EVENT,&scanout);
    if(res){
        fprintf(stderr,"VK KMS flip failed errno=%d\n",errno);
        return 0;
    }
    if(clocks_trace.active)scanout.replied=ticks();
    scanout.waiting=1;
    return 1;
}
static void kms_close(void){
    if(!scanout.ready && !scanout.fb[0]&&!scanout.handle[0])return;
    kms_wait();
    if(scanout.flips){
        if(!kms_enqueue(scanout.original))fail("KMS cannot return the original framebuffer");
        kms_wait();
    }
    for(unsigned i=0;i<RING_SIZE;i++){
        if(scanout.fb[i])ASSERT(!drmModeRmFB(scanout.fd,scanout.fb[i]));
        if(scanout.handle[i])ASSERT(!drmCloseBufferHandle(scanout.fd,scanout.handle[i]));
    }
    fprintf(stderr,"VK KMS closed after %u frames, previous framebuffer restored\n",scanout.flips);
    scanout=(typeof(scanout)){0};
}
static int kms_start(SDL_Window *window){
    SDL_SysWMinfo info={0};
    SDL_VERSION(&info.version);
    if(SDL_GetWindowWMInfo(window,&info)!=SDL_TRUE||info.subsystem!=SDL_SYSWM_KMSDRM ||
       info.info.kmsdrm.dev_index!=0||info.info.kmsdrm.drm_fd<0)return 0;
    scanout.fd=info.info.kmsdrm.drm_fd;
    if(!drmIsMaster(scanout.fd))return 0;
    drmModeRes *res=drmModeGetResources(scanout.fd);if(!res)return 0;
    unsigned count=0;
    for(int i=0;i<res->count_crtcs;i++){
        drmModeCrtc *crtc=drmModeGetCrtc(scanout.fd,res->crtcs[i]);
        if(!crtc)continue;
        if(crtc->mode_valid&&crtc->buffer_id && crtc->width==W && crtc->height==H &&
           crtc->x==0&&crtc->y==0){
            count++;scanout.crtc=crtc->crtc_id;scanout.original=crtc->buffer_id;
        }
        drmModeFreeCrtc(crtc);
    }
    drmModeFreeResources(res);
    if(count!=1)return 0;
    for(unsigned i=0;i<RING_SIZE;i++){
        Shared *s=&gpu.frames[i].target;
        ASSERT(s->im.fmt==VK_FORMAT_B8G8R8A8_UNORM);
        if(drmPrimeFDToHandle(scanout.fd,s->fd,&scanout.handle[i])){kms_close();return 0;}
        uint32_t handles[4]={scanout.handle[i]},pitches[4]={s->pitch},offsets[4]={0};
        if(drmModeAddFB2(scanout.fd,W,H,DRM_FORMAT_XRGB8888,handles,pitches,offsets,&scanout.fb[i],0)){
            fprintf(stderr,"VK KMS AddFB2 failed %d\n",errno);kms_close();return 0;
        }
    }
    scanout.ready=1;
    fprintf(stderr,"VK KMS active crtc=%u XR24 640x480\n",scanout.crtc);
    return 1;
}
static int kms_show(RenderFrame *f){
    if(!scanout.ready)return 0;
    kms_wait();
    unsigned slot=f-gpu.frames;
    ASSERT(slot<RING_SIZE);
    if(!kms_enqueue(scanout.fb[slot])){kms_close();return 0;}
    scanout.flips++;
    kms_wait();scanout.visible=scanout.fb[slot];return 1;
}
