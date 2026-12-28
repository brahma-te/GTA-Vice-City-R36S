/* Process-local correction for the R36S pad. Preserve other controllers,
 * all buttons, right stick, horizontal input and all larger values as-is. */
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

static __typeof__(&SDL_GameControllerGetAxis) next_axis;
static pthread_once_t initialize=PTHREAD_ONCE_INIT;
static int use_center;
static int filter_enabled(const char *setting){
    return !setting || !strcmp(setting,"1");
}
static void resolve_axis(void){
    next_axis=dlsym(RTLD_NEXT,"SDL_GameControllerGetAxis");
    if(!next_axis)abort();
    use_center=filter_enabled(getenv("GTA_DAVOS_STICK_FILTER"));
}
static int handheld_pad(const char *name,SDL_JoystickGUID id){
    /* SDL can include a name CRC in bytes 2 and 3. Match the physical bus,
     * vendor and product together with the kernel joystick name. */
    return name && !strcmp(name,"GO-Super Gamepad") &&
        id.data[0]==0x19 && !id.data[1] && id.data[4]==0x4b && id.data[5]==0x48 &&
        id.data[8]==0x00 && id.data[9]==0x11;
}
static Sint16 center_axis(SDL_GameController *pad,SDL_GameControllerAxis axis,Sint16 v){
    if(!pad || axis!=SDL_CONTROLLER_AXIS_LEFTY || !v || v < -3072 || v > 3072)return v;
    SDL_Joystick *stick=SDL_GameControllerGetJoystick(pad);
    if(!stick)return v;
    return handheld_pad(SDL_JoystickName(stick),SDL_JoystickGetGUID(stick)) ? 0 : v;
}
Sint16 SDLCALL SDL_GameControllerGetAxis(SDL_GameController *pad,SDL_GameControllerAxis axis){
    pthread_once(&initialize,resolve_axis);
    Sint16 v=next_axis(pad,axis);
    return use_center ? center_axis(pad,axis,v) : v;
}

#ifdef GTA_FPS_CONTROLS
/* A chord must not also trigger the game action assigned to physical X.
 * Preserve a normal button press and leave other controllers untouched. */
static __typeof__(&SDL_GameControllerGetButton) next_button;
static pthread_once_t button_once=PTHREAD_ONCE_INIT;
static void find_button(void){
    next_button=dlsym(RTLD_NEXT,"SDL_GameControllerGetButton");
    if(!next_button)abort();
}
static _Thread_local SDL_GameController *muted_pad;
static _Thread_local SDL_GameControllerButton muted_button;
Uint8 SDLCALL SDL_GameControllerGetButton(SDL_GameController *pad,SDL_GameControllerButton b){
    pthread_once(&button_once,find_button);
    Uint8 value=next_button(pad,b);
    if(!pad)return value;
    if(pad==muted_pad&&b==muted_button){
        if(!value)muted_pad=NULL;
        return 0;
    }
    if(!value||b<SDL_CONTROLLER_BUTTON_A||b>SDL_CONTROLLER_BUTTON_Y)return value;
    SDL_GameControllerButtonBind bind=SDL_GameControllerGetBindForButton(pad,b);
    if(bind.bindType!=SDL_CONTROLLER_BINDTYPE_BUTTON||bind.value.button!=2)return value;
    SDL_Joystick *stick=SDL_GameControllerGetJoystick(pad);
    if(!stick||!handheld_pad(SDL_JoystickName(stick),SDL_JoystickGetGUID(stick)))return value;
    if(SDL_JoystickGetButton(stick,12)&&!SDL_JoystickGetButton(stick,13)){
        muted_pad=pad;muted_button=b;
        return 0;
    }
    return value;
}
#endif
