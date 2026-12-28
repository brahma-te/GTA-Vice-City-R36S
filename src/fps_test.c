/* Test the production producer, button filter and compositor geometry.
 * No device nodes, input events on the host or game data are needed. */
#define _GNU_SOURCE
#include <assert.h>
#include "fps.c"
#define GTA_FPS_CONTROLS 1
#include "center.c"

static int controller, joystick, buttons[16], mapped=2;
static SDL_GameController *pad=(SDL_GameController *)&controller;
static SDL_Joystick *stick=(SDL_Joystick *)&joystick;
static const char *pname="GO-Super Gamepad";
static SDL_JoystickGUID guid={{0x19,0,0,0,0x4b,0x48,0,0,0,0x11,0,0,0,1,0,0}};
SDL_Joystick *SDLCALL SDL_GameControllerGetJoystick(SDL_GameController *c){
    assert(c==pad);return stick;
}
const char *SDLCALL SDL_JoystickName(SDL_Joystick *s){assert(s==stick);return pname;}
SDL_JoystickGUID SDLCALL SDL_JoystickGetGUID(SDL_Joystick *s){assert(s==stick);return guid;}
Uint8 SDLCALL SDL_JoystickGetButton(SDL_Joystick *s,int key){
    assert(s==stick&&(key==12||key==13));return buttons[key];
}
SDL_GameControllerButtonBind SDLCALL SDL_GameControllerGetBindForButton(
        SDL_GameController *p,SDL_GameControllerButton b){
    assert(p==pad);
    return (SDL_GameControllerButtonBind){.bindType=SDL_CONTROLLER_BINDTYPE_BUTTON,
        .value.button=b==SDL_CONTROLLER_BUTTON_X?mapped:(int)b};
}
static Uint8 SDLCALL next_mock(SDL_GameController *p,SDL_GameControllerButton b){
    assert(p==pad&&b>=0&&b<16);
    return buttons[b];
}
static void fake_button(void){next_button=next_mock;}
static void mask(void){
    pthread_once(&button_once,fake_button);
    SDL_GameControllerButton x=SDL_CONTROLLER_BUTTON_X;
    buttons[x]=1;
    assert(SDL_GameControllerGetButton(pad,x)==1);
    buttons[12]=1;
    pname="USB pad";assert(SDL_GameControllerGetButton(pad,x)==1);
    pname="GO-Super Gamepad";mapped=3;assert(SDL_GameControllerGetButton(pad,x)==1);
    mapped=2;buttons[13]=1;assert(SDL_GameControllerGetButton(pad,x)==1);
    buttons[13]=0;assert(!SDL_GameControllerGetButton(pad,x));
    buttons[12]=0;assert(!SDL_GameControllerGetButton(pad,x));
    buttons[x]=0;assert(!SDL_GameControllerGetButton(pad,x));
    buttons[x]=1;assert(SDL_GameControllerGetButton(pad,x)==1);
    buttons[12]=1;
    for(int i=0;i<16;i++){
        buttons[i]=1;
        if(i!=2)assert(SDL_GameControllerGetButton(pad,(SDL_GameControllerButton)i)==1);
    }
}
static void clock_test(int mode){
    Limiter p={.mode=mode};
    int64_t t=SECOND_NS;
    assert(!plan(&p,t));
    for(int i=1;i<=60000;i++){
        t=plan(&p,t+5000000);
        assert(t==SECOND_NS+SECOND_NS*i/mode);
    }
    t+=500000000;
    assert(!plan(&p,t));
    assert(plan(&p,t+5000000)==t+SECOND_NS/mode);
    p.mode=0;assert(!plan(&p,t)&&!p.deadline&&!p.fraction);
    p.mode=mode;assert(!plan(&p,t)&&!plan(&p,t-SECOND_NS));
}
static void send_key(int fd,int button,int down,int kind){
    struct js_event e={.type=kind,.value=down,.number=button};
    assert(write(fd,&e,sizeof(e))==sizeof(e));
}
static void lock_file(int root){
    assert(unlinkat(root,"fps.mode",0)==0);
    int f=openat(root,"fps.mode",O_WRONLY|O_EXCL|O_CREAT,0600);
    assert(f>=0&&write(f,"999",3)==3&&close(f)==0);
    int valid;
    assert(load_mode(root,&valid)==60&&!valid&&!save_mode(root,30));
    assert(!unlinkat(root,"fps.mode",0)&&!symlinkat("missing",root,"fps.mode"));
    assert(!save_mode(root,0)&&load_mode(root,&valid)==60&&!valid);
    assert(!unlinkat(root,"fps.mode",0));
}
static void draw_test(int mode){
    FpsBadge b;
    make_badge(&b,mode);
    assert(b.n>=30&&b.n<=FPS_SPANS);
    unsigned char check[FPS_H][FPS_W]={{0}};
    for(unsigned i=0;i<b.n;i++){
        FpsSpan v=b.pixels[i];
        assert(v.w>=3&&v.h==3&&v.x>FPS_X&&v.y>FPS_Y);
        assert(v.x+v.w<FPS_X+FPS_W&&v.y+v.h<FPS_Y+FPS_H);
        for(int x=v.x;x<v.x+v.w;x++)for(int y=v.y;y<v.y+v.h;y++)
            assert(!check[y-FPS_Y][x-FPS_X]++);
    }
}
int main(void){
    clock_test(60);clock_test(30);
    mask();draw_test(0);draw_test(30);draw_test(60);
    char dir[]="/tmp/r36s-fps-XXXXXX";
    assert(mkdtemp(dir));
    int root=open(dir,O_RDONLY|O_DIRECTORY|O_CLOEXEC),valid,fd[2];
    assert(root>=0&&!pipe2(fd,O_NONBLOCK|O_CLOEXEC));
    limit=(Limiter){.mode=load_mode(root,&valid),.root=root,.pad=fd[0],.ready=1};
    assert(valid&&limit.mode==60);
    FpsBadge b;
    assert(!fps_badge(&b));
    send_key(fd[1],12,1,129);send_key(fd[1],2,1,1);send_key(fd[1],2,0,1);
    send_key(fd[1],12,1,1);send_key(fd[1],13,1,1);send_key(fd[1],2,1,1);
    send_key(fd[1],13,0,1);send_key(fd[1],2,0,1);send_key(fd[1],2,1,2);
    fps_after_frame();assert(limit.mode==60&&!fps_badge(&b));
    int modes[]={0,30,60};
    for(unsigned i=0;i<3;i++){
        send_key(fd[1],2,1,1);send_key(fd[1],2,1,1);
        fps_after_frame();assert(limit.mode==modes[i]&&fps_badge(&b));
        assert(load_mode(root,&valid)==modes[i]&&valid);
        send_key(fd[1],2,0,1);
        if(!limit.mode)assert(!limit.deadline);
    }
    send_key(fd[1],12,0,1);send_key(fd[1],2,1,1);send_key(fd[1],12,1,1);
    fps_after_frame();assert(limit.mode==60);
    atomic_store(&notice,60);assert(!fps_badge(&b)&&!atomic_load(&notice));
    lock_file(root);
    close(fd[1]);input();assert(limit.pad==-1);
    assert(close(root)==0&&rmdir(dir)==0);limit.root=-1;
    puts("FPS: Select + X, exit exclusion, 120000 deadlines, 3 badges, controller, persistence and file guards passed");
    return 0;
}
