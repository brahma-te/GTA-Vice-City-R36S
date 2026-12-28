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
    assert(s==stick&&(key==2||key==3||key==12||key==13));return buttons[key];
}
SDL_GameControllerButtonBind SDLCALL SDL_GameControllerGetBindForButton(
        SDL_GameController *p,SDL_GameControllerButton b){
    assert(p==pad);
    return (SDL_GameControllerButtonBind){.bindType=SDL_CONTROLLER_BINDTYPE_BUTTON,
        .value.button=b==SDL_CONTROLLER_BUTTON_X?mapped:b==SDL_CONTROLLER_BUTTON_BACK?12:(int)b};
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
    pname="GO-Super Gamepad";mapped=1;assert(SDL_GameControllerGetButton(pad,x)==1);
    mapped=3;assert(!SDL_GameControllerGetButton(pad,x));
    buttons[x]=0;assert(!SDL_GameControllerGetButton(pad,x));buttons[x]=1;
    mapped=2;buttons[13]=1;assert(SDL_GameControllerGetButton(pad,x)==1);
    buttons[13]=0;assert(!SDL_GameControllerGetButton(pad,x));
    buttons[12]=0;assert(!SDL_GameControllerGetButton(pad,x));
    buttons[x]=0;assert(!SDL_GameControllerGetButton(pad,x));
    buttons[x]=1;assert(SDL_GameControllerGetButton(pad,x)==1);
    buttons[12]=1;
    for(int i=0;i<16;i++){
        buttons[i]=1;
        assert(SDL_GameControllerGetButton(pad,(SDL_GameControllerButton)i)==
               (i!=2&&i!=3&&i!=SDL_CONTROLLER_BUTTON_BACK));
    }
    buttons[12]=0;
    for(int i=2;i<=3;i++){
        SDL_GameControllerButton k=(SDL_GameControllerButton)i;
        assert(!SDL_GameControllerGetButton(pad,k));
        buttons[i]=0;assert(!SDL_GameControllerGetButton(pad,k));
        buttons[i]=1;assert(SDL_GameControllerGetButton(pad,k));
    }
    SDL_GameControllerButton back=SDL_CONTROLLER_BUTTON_BACK;
    memset(buttons,0,sizeof(buttons));
    assert(!SDL_GameControllerGetButton(pad,back));
    buttons[back]=buttons[12]=1;
    pname="USB pad";assert(SDL_GameControllerGetButton(pad,back)==1);pname="GO-Super Gamepad";
    assert(!SDL_GameControllerGetButton(pad,back));
    buttons[back]=buttons[12]=0;
    assert(SDL_GameControllerGetButton(pad,back)==1);
    assert(!SDL_GameControllerGetButton(pad,back));
    const int chords[]={2,3,13};
    for(int i=0;i<3;i++){
        buttons[back]=buttons[12]=1;
        assert(!SDL_GameControllerGetButton(pad,back));
        buttons[chords[i]]=1;assert(!SDL_GameControllerGetButton(pad,back));
        buttons[chords[i]]=buttons[back]=buttons[12]=0;
        assert(!SDL_GameControllerGetButton(pad,back));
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
static void counter_test(void){
    assert(!fps_counter());
    fps_presented(100);
    assert(!window.epoch);
    for(unsigned rate=1;rate<=165;rate++){
        unsigned g=rate*2+1;
        atomic_store(&generation,g);
        assert(fps_counter()&&!fps_counter()->value);
        for(unsigned i=0;i<=rate*3;i++){
            uint64_t t=SECOND_NS+i*(uint64_t)SECOND_NS/rate;
            fps_presented(t);
            fps_presented(t); /* duplicate timestamps never increase the count */
        }
        assert(fps_counter()->value==rate+1);
        fps_presented(SECOND_NS); /* clock changed */
        assert(!fps_counter()->value);
        atomic_fetch_add(&generation,1);
        assert(!fps_counter());
    }
    atomic_store(&generation,501);
    for(int i=0;i<=60;i++)fps_presented(SECOND_NS+SECOND_NS*i/60);
    assert(fps_counter()->value==61);
    fps_presented(SECOND_NS*3);
    assert(fps_counter()->value==22); /* 30+1 presentations in 1.5 s */
    for(unsigned n=0;n<=1000;n++){
        atomic_store(&reading,((uint64_t)501<<32)|n);
        const FpsBadge *b=fps_counter();
        assert(b&&b->value==n&&b->n&&b->n<=FPS_SPANS);
        assert(b->box.x==LIVE_X&&b->box.y==LIVE_Y&&b->box.w<=LIVE_W&&b->box.h==LIVE_H);
        unsigned char pixels[LIVE_H][LIVE_W]={{0}};
        for(unsigned i=0;i<b->n;i++){
            FpsSpan r=b->pixels[i];
            assert(r.x>LIVE_X&&r.y>LIVE_Y&&r.w>=2&&r.h==2);
            assert(r.x+r.w<LIVE_X+b->box.w&&r.y+r.h<LIVE_Y+LIVE_H);
            for(int y=r.y;y<r.y+r.h;y++)for(int x=r.x;x<r.x+r.w;x++)
                assert(!pixels[y-LIVE_Y][x-LIVE_X]++);
        }
    }
    atomic_store(&generation,0);
}
static void toggle_test(int fd,int root){
    int valid;
    send_key(fd,12,0,1);send_key(fd,2,0,1);
    send_key(fd,3,1,1);send_key(fd,12,1,1);send_key(fd,3,0,1);
    send_key(fd,3,1,129);send_key(fd,3,0,1);send_key(fd,3,1,2);
    send_key(fd,13,1,1);send_key(fd,3,1,1);send_key(fd,13,0,1);send_key(fd,3,0,1);
    input();assert(!fps_counter());
    send_key(fd,3,1,1);send_key(fd,3,1,1);send_key(fd,2,1,1);
    input();assert(fps_counter()&&limit.mode==60&&load_mode(root,&valid)==60&&valid);
    send_key(fd,3,0,1);send_key(fd,2,0,1);
    send_key(fd,2,1,1);send_key(fd,3,1,1);
    input();assert(fps_counter()&&limit.mode==0&&load_mode(root,&valid)==0&&valid);
    send_key(fd,3,0,1);send_key(fd,2,0,1);
    send_key(fd,3,1,1);send_key(fd,3,0,1);
    input();assert(!fps_counter()&&limit.mode==0&&load_mode(root,&valid)==0&&valid);
    send_key(fd,12,0,1);input();
}
int main(void){
    clock_test(60);clock_test(30);
    counter_test();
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
    toggle_test(fd[1],root);
    lock_file(root);
    close(fd[1]);input();assert(limit.pad==-1);
    assert(close(root)==0&&rmdir(dir)==0);limit.root=-1;
    puts("FPS: Select + X/Y, exit exclusion, 120000 deadlines, 165 rates, 1001 counter labels, 3 caps, input and persistence passed");
    return 0;
}
