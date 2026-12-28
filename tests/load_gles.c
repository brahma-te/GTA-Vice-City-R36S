#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
static void *need(const char *s,int flags){
    void *p=dlopen(s,flags);
    if(!p){fprintf(stderr,"%s: %s\n",s,dlerror());exit(11);}
    return p;
}
static void *sym(void *p,const char *s){
    void *f=dlsym(p,s);
    if(!f){fprintf(stderr,"Symbol %s: %s\n",s,dlerror());exit(12);}
    return f;
}
int main(int argc,char **argv){
    if(argc!=2)return 2;
    void *sdl=need("libSDL2-2.0.so.0",RTLD_NOW|RTLD_GLOBAL);
    void *mali=need("libMali.so",RTLD_NOW|RTLD_GLOBAL);
    void *p=need(argv[1],RTLD_NOW|RTLD_LOCAL);
    const char *a[]={"SDL_GL_SwapWindow","SDL_GameControllerGetAxis","SDL_GameControllerGetButton","SDL_GL_GetProcAddress","sem_wait","opendir","readdir","closedir"};
    for(unsigned i=0;i<sizeof(a)/sizeof(*a);i++)sym(p,a[i]);
    sym(mali,"glDrawElements");sym(mali,"glBindVertexArray");sym(mali,"glInvalidateFramebuffer");
    unsigned char version[3]={0};
    void (*getver)(unsigned char *)=sym(sdl,"SDL_GetVersion");
    getver(version);
    void *v=dlopen("libvulkan.so.1",RTLD_NOW|RTLD_NOLOAD);
    if(v){fprintf(stderr,"Unexpected Vulkan dependency\n");return 13;}
    printf("ARM64 GLES module ready, SDL %u.%u.%u, no Vulkan loaded\n",version[0],version[1],version[2]);
    dlclose(p);dlclose(mali);dlclose(sdl);
    return 0;
}
