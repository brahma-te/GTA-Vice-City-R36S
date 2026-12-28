/* Complete signed 16-bit sweep over all SDL axes and exact pad identity. */
#include "center.c"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
static SDL_JoystickGUID guid={{0x19,0,0,0,0x4b,0x48,0,0,0,0x11,0,0,0,1,0,0}};
static const char *model="GO-Super Gamepad";
static int fake_pad,fake_stick,unplugged;
static SDL_Joystick *stick=(SDL_Joystick *)&fake_stick;
static SDL_GameController *pad=(SDL_GameController *)&fake_pad;
static int calls,signal_value;
SDL_Joystick *SDLCALL SDL_GameControllerGetJoystick(SDL_GameController *p){
    assert(p==pad);
    return unplugged?NULL:stick;
}
const char *SDLCALL SDL_JoystickName(SDL_Joystick *p){
    assert(p==stick);return model;
}
SDL_JoystickGUID SDLCALL SDL_JoystickGetGUID(SDL_Joystick *p){
    assert(p==stick);return guid;
}
static Sint16 SDLCALL next_value(SDL_GameController *p,SDL_GameControllerAxis a){
    assert(p==pad && a>=SDL_CONTROLLER_AXIS_INVALID && a<=SDL_CONTROLLER_AXIS_MAX);
    calls++;
    return (Sint16)signal_value;
}
static void init_mock(void){next_axis=next_value;}
int main(void){
    pthread_once(&initialize,init_mock);
    assert(filter_enabled(NULL) && filter_enabled("1"));
    assert(!filter_enabled("0") && !filter_enabled("") && !filter_enabled("22"));
    SDL_GameControllerAxis y=SDL_CONTROLLER_AXIS_LEFTY;
    assert(center_axis(NULL,y,1024)==1024);
    unplugged=1;assert(center_axis(pad,y,-1450)==-1450);unplugged=0;
    for(int k=0;k<16;k++){
        guid.data[k]^=0x5a;
        int match=(k!=0 && k!=1 && k!=4 && k!=5 && k!=8 && k!=9);
        assert(handheld_pad(model,guid)==match);
        guid.data[k]^=0x5a;
    }
    assert(!handheld_pad(NULL,guid) && !handheld_pad("USB Joystick",guid));
    guid.data[2]=0xad;guid.data[3]=0x5b;
    unsigned checks=0;
    for(int which=0;which<3;which++){
        use_center=which!=0;
        model=which==2?"GO-Super Gamepad":"External Gamepad";
        for(int i=SDL_CONTROLLER_AXIS_INVALID;i<=SDL_CONTROLLER_AXIS_MAX;i++){
            for(int v=INT16_MIN;v<=INT16_MAX;v++){
                signal_value=v;
                int target=which==2 && i==y && abs(v)<=3072 ? 0 : v;
                assert(SDL_GameControllerGetAxis(pad,(SDL_GameControllerAxis)i)==target);
                checks++;
            }
        }
    }
    assert(checks==(unsigned)calls);
    printf("Controller: %u checks passed\n",checks);
    return 0;
}
