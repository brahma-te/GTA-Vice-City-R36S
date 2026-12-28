/* Diagnostic-only independent copy of one 640x480 draw surface. */
static struct { GLuint mirror,depth,color; } shadow;
static int mirror_copy(GLint *restore) {
    GLint rd=0,vp[4],tex=0,rb=0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,restore);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&rd);
    glGetIntegerv(GL_VIEWPORT,vp);
    if(!*restore || *restore!=rd || vp[0] || vp[1] || vp[2]!=640 || vp[3]!=480 ||
       glIsEnabled(GL_SCISSOR_TEST))return 0;
    if(!shadow.mirror) {
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&tex);
        glGetIntegerv(GL_RENDERBUFFER_BINDING,&rb);
        glGenFramebuffers(1,&shadow.mirror);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,shadow.mirror);
        glGenTextures(1,&shadow.color);
        glBindTexture(GL_TEXTURE_2D,shadow.color);
        glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA8,640,480);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,shadow.color,0);
        glGenRenderbuffers(1,&shadow.depth);
        glBindRenderbuffer(GL_RENDERBUFFER,shadow.depth);
        glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH24_STENCIL8,640,480);
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER,GL_DEPTH_STENCIL_ATTACHMENT,GL_RENDERBUFFER,shadow.depth);
        glBindRenderbuffer(GL_RENDERBUFFER,rb);
        glBindTexture(GL_TEXTURE_2D,tex);
    } else glBindFramebuffer(GL_DRAW_FRAMEBUFFER,shadow.mirror);
    int ok=glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    if(ok)glBlitFramebuffer(0,0,640,480,0,0,640,480,GL_COLOR_BUFFER_BIT|
                           GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT,GL_NEAREST);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,*restore);
    return ok;
}
static void mirror_stop(void) {
    if(!shadow.mirror)return;
    glDeleteTextures(1,&shadow.color);
    glDeleteRenderbuffers(1,&shadow.depth);
    glDeleteFramebuffers(1,&shadow.mirror);
    memset(&shadow,0,sizeof(shadow));
}
