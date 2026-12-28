/* A separate process probes the same Vulkan path as the launcher. It never
 * touches the scanout or changes video mode. A loader error selects GLES. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include "vulkan/core.h"
#include "vulkan/shared.h"

int main(int argc,char **argv){
    if(argc!=2||!argv[1][0])return 2;
    void *sdl=dlopen("libSDL2-2.0.so.0",RTLD_NOW|RTLD_GLOBAL);
    void *mali=dlopen("libMali.so",RTLD_NOW|RTLD_GLOBAL);
    if(!sdl||!mali)return 3;
    void *renderer=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);
    if(!renderer){fprintf(stderr,"Vulkan module unavailable: %s\n",dlerror());return 4;}
    if(!dlsym(renderer,"SDL_GL_SwapWindow")||!dlsym(renderer,"SDL_GameControllerGetAxis"))return 5;
    vk_open(0);
    ASSERT(vk.dev&&vk.queue&&vk.external);
    vk.compiler=shaderc_compiler_initialize();
    ASSERT(vk.compiler);
    snapshot_enabled=snapshot_support();
    Shared image=share_create(640,480,VK_FORMAT_B8G8R8A8_UNORM);
    ASSERT(image.im.img&&image.im.view&&image.im.mem);
    OK(vkDeviceWaitIdle(vk.dev));
    share_drop(&image);
    vk_close();
    dlclose(renderer);
    dlclose(mali);
    dlclose(sdl);
    puts("R36S Vulkan 1.3 ready");
    return 0;
}
