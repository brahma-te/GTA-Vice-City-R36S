#pragma once
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <drm_fourcc.h>
static GLuint import_screen(const Shared *s){
    EGLDisplay d=eglGetCurrentDisplay(); ASSERT(d);
    const char *ext=eglQueryString(d,EGL_EXTENSIONS);
    ASSERT(ext&&strstr(ext,"EGL_EXT_image_dma_buf_import"));
    const EGLint attributes[]={
        EGL_WIDTH,s->im.width,EGL_HEIGHT,s->im.height,
        EGL_LINUX_DRM_FOURCC_EXT,s->im.fmt==VK_FORMAT_R8G8B8A8_UNORM?DRM_FORMAT_ABGR8888:DRM_FORMAT_ARGB8888,
        EGL_DMA_BUF_PLANE0_FD_EXT,s->fd,EGL_DMA_BUF_PLANE0_OFFSET_EXT,0,EGL_DMA_BUF_PLANE0_PITCH_EXT,(int)s->pitch,
        EGL_NONE
    };
    PFNEGLCREATEIMAGEKHRPROC create=(PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
    PFNEGLDESTROYIMAGEKHRPROC destroy=(PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
    void (*attach)(GLenum,void*)=(void*)eglGetProcAddress("glEGLImageTargetTexture2DOES");
    ASSERT(create&&destroy&&attach);
    EGLImageKHR image=create(d,EGL_NO_CONTEXT,EGL_LINUX_DMA_BUF_EXT,NULL,attributes);
    if(!image)fail("EGL buffer import %x",eglGetError());
    GLint binding=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
    GLuint tex; glGenTextures(1,&tex);glBindTexture(GL_TEXTURE_2D,tex);
    attach(GL_TEXTURE_2D,image);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D,(GLuint)binding); ASSERT(destroy(d,image));
    GLenum e=glGetError();
    if(e!=GL_NO_ERROR)fail("EGL DMA texture %x",e);
    return tex;
}
