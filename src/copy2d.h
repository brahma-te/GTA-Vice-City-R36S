/* Both games copy their intermediate color to 1024x512 RGB8 textures.
 * Blit only a verified, fully covered rectangle from our color attachment.
 * Any unknown layout goes through the original command. */
#ifdef SCENE_REUSE
#include "same_image.h"
#endif
static struct {
    unsigned total,copied;
#ifdef SCENE_REUSE
    unsigned avoided;
#endif
    FILE *audit;
    int measured;
    GLuint blit_fb;
} transfers;
static void transfer_verify(GLuint src,GLuint tex,int x,int y,int dx,int dy,int w,int h) {
    size_t count=(size_t)w*h;
    uint32_t *data=malloc(2*count*sizeof(*data));
    int changed=-1;
    if(data) {
        GLuint fb=0;
        glGenFramebuffers(1,&fb);
#ifdef BLIT_TRANSFER
        /* Copy the same portion of the source with the original driver
         * command, including conversion of its alpha channel to RGB8. */
        GLuint baseline=0;
        glGenTextures(1,&baseline);
        glBindTexture(GL_TEXTURE_2D,baseline);
        glTexStorage2D(GL_TEXTURE_2D,1,GL_RGB8,w,h);
        glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,x,y,w,h);
        glBindTexture(GL_TEXTURE_2D,tex);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,fb);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,baseline,0);
        glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,data);
        glDeleteTextures(1,&baseline);
#else
        glReadPixels(x,y,w,h,GL_RGBA,GL_UNSIGNED_BYTE,data);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,fb);
#endif
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
        if(glCheckFramebufferStatus(GL_READ_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE) {
            glReadPixels(dx,dy,w,h,GL_RGBA,GL_UNSIGNED_BYTE,data+count);
            changed=0;
            for(size_t i=0;i<count;++i)changed+=data[i]!=data[count+i];
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER,src);
        glDeleteFramebuffers(1,&fb);
        free(data);
    }
    fprintf(transfers.audit,"%u,%zu,%d,%u\n",sent,count,changed,glGetError());
}
static void transfer_start(void) {
#ifdef SCENE_REUSE
    scene_forget();
#endif
#ifdef SCENE_TRIAL
    scene_open();
#endif
    transfers.measured=getenv("GTA_MEASURE")!=NULL;
    if(transfers.measured && getenv("GTA_TRANSFER_VERIFY")) {
        transfers.audit=fopen("copy-rgba.csv","wx");
        if(transfers.audit)fprintf(transfers.audit,"frame,pixels,changed,error\n");
        else perror("GTA copy audit");
    }
}
static int direct_transfer(GLenum target,int level,int dx,int dy,int x,int y,int w,int h) {
    ++transfers.total;
#ifdef SCENE_REUSE
    SceneCopy prior=scene_take();
    int identical=0;
#endif
    if(target!=GL_TEXTURE_2D || level || w<=0 || h<=0 || w>640 || h>480 ||
       x<0 || y<0 || x>640-w || y>480-h || dx<0 || dy<0 || samples)return 0;
    GLint dst=0,fb=0,rd=0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&fb);
    glGetIntegerv(GL_READ_BUFFER,&rd);
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&dst);
    const Frame *frame=&slots[sent%2];
    if(transfers.total<=5 && transfers.measured)
        fprintf(stderr,"GTA copy source %d expected %d destination %d %dx%d at %d,%d\n",
                fb,frame->game_fb,dst,w,h,dx,dy);
    if(!dst || (GLuint)dst==frame->output || (GLuint)fb!=frame->game_fb || rd!=GL_COLOR_ATTACHMENT0)return 0;
    GLint format=0,base=0,maxlevel=0,filter=0,tw=0,th=0;
    glGetTexLevelParameteriv(target,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
    glGetTexLevelParameteriv(target,0,GL_TEXTURE_WIDTH,&tw);
    glGetTexLevelParameteriv(target,0,GL_TEXTURE_HEIGHT,&th);
    glGetTexParameteriv(target,GL_TEXTURE_BASE_LEVEL,&base);
    glGetTexParameteriv(target,GL_TEXTURE_MAX_LEVEL,&maxlevel);
    glGetTexParameteriv(target,GL_TEXTURE_MIN_FILTER,&filter);
    if(transfers.total<=5 && transfers.measured)
        fprintf(stderr,"GTA copy dest %dx%d fmt %x base %d max %d filter %x\n",tw,th,format,base,maxlevel,filter);
#ifdef BLIT_TRANSFER
    if(format!=GL_RGB8 || base || tw!=1024 || th!=512 || dx!=0 || dy!=32 ||
       x!=0 || y!=0 || w!=640 || h!=480 || dx>tw-w || dy>th-h)return 0;
#ifdef SCENE_REUSE
    identical=scene_same(prior,sent,fb,dst);
#ifdef SCENE_TRIAL
    scene_trial.duplicates+=identical;
    identical=identical && scene_test_on(sent);
    scene_trial.repeated+=identical;
#endif
    if(identical){++transfers.avoided;goto accepted;}
#endif
    GLint previous=0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&previous);
    if(!transfers.blit_fb)glGenFramebuffers(1,&transfers.blit_fb);
    if(!transfers.blit_fb)return 0;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,transfers.blit_fb);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,dst,0);
    int good=glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    if(good){
        GLboolean scissor=glIsEnabled(GL_SCISSOR_TEST);
        if(scissor)glDisable(GL_SCISSOR_TEST);
        glBlitFramebuffer(x,y,x+w,y+h,dx,dy,dx+w,dy+h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
        if(scissor)glEnable(GL_SCISSOR_TEST);
    }
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,0,0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,previous);
    if(!good)return 0;
#ifdef SCENE_REUSE
    scene_record(sent,fb,dst);
#ifdef SCENE_TRIAL
    ++scene_trial.direct;
#endif
accepted:
    (void)0;
#endif
#else
    if(format!=GL_RGBA8 || dx>tw-w || dy>th-h || base ||
       (maxlevel && filter!=GL_LINEAR && filter!=GL_NEAREST))return 0;
    glCopyImageSubData(frame->output,GL_TEXTURE_2D,0,x,y,0,dst,target,0,dx,dy,0,w,h,1);
#endif
    ++transfers.copied;
#ifdef SCENE_TRIAL
    if(transfers.audit && transfers.copied%43==5){
        ++scene_trial.checked;
        scene_trial.check_skip+=identical;
    }
#endif
    if(transfers.audit && transfers.copied%43==5)transfer_verify(fb,dst,x,y,dx,dy,w,h);
    return 1;
}
static void transfer_finish(void) {
#ifdef SCENE_REUSE
    scene_forget();
#endif
#ifdef SCENE_TRIAL
    scene_stop();
#endif
    if(transfers.measured)fprintf(stderr,"GTA direct transfers %u of %u\n",transfers.copied,transfers.total);
#ifdef SCENE_REUSE
    if(transfers.measured)fprintf(stderr,"GTA scene transfers GPU %u saved %u\n",
        transfers.copied-transfers.avoided,transfers.avoided);
#endif
    if(transfers.audit)fclose(transfers.audit);
    if(transfers.blit_fb)glDeleteFramebuffers(1,&transfers.blit_fb);
    memset(&transfers,0,sizeof(transfers));
}
