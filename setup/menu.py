"""640 x 480 setup and progress screen for the R36S built-in pad."""
from pathlib import Path
import ctypes as C
import os, select, struct, sys, time
from installer import SetupError
from i18n import language, switch, tr

P, I, U, S = C.c_void_p, C.c_int, C.c_uint32, C.c_char_p
Box = I * 4
BG=(15,21,28)
PANEL=(26,35,45)
LINE=(49,64,78)
WHITE=(243,246,249)
MUTED=(164,186,202)
ACCENT=(103,228,192)
DARK=(10,42,38)
WARN=(255,186,120)

def func(lib, name, ret, *args):
    value=getattr(lib, name)
    value.restype=ret
    value.argtypes=args
    return value

def press(selection, button):
    if button in (10,11):
        switch()
        return selection, None
    if button in (8,9):
        return 1-selection, None
    # Raw GO-Super joystick IDs. Printed A is b1 and printed B is b0.
    # The SDL controller profile used by the game has its own button names.
    if button in (1,13):
        return selection, ('auto','both')[selection]
    if button == 0:
        return selection, 'back'
    return selection, None

class Display:
    def __init__(self, title, enabled=True):
        self.title=title
        self.live=False
        self.enabled=enabled
        self.last=None
        self.last_time=0.0
        self.fonts={}
        self.renderer=None
        self.window=None
        self.has_ttf=False
        self.has_sdl=False
        self.pad=-1
        if not enabled:
            return
        try:
            self.open()
            self.live=True
        except (OSError,RuntimeError,AttributeError) as exc:
            print('setup screen:',exc,file=sys.stderr,flush=True)
            self.close()

    def open(self):
        s=C.CDLL('libSDL2-2.0.so.0')
        t=C.CDLL('libSDL2_ttf-2.0.so.0')
        self.s=s
        self.t=t
        self.quit=func(s,'SDL_Quit',None)
        self.error=func(s,'SDL_GetError',S)
        self.pump=func(s,'SDL_PumpEvents',None)
        if func(s,'SDL_Init',I,U)(32):
            raise RuntimeError(self.error())
        self.has_sdl=True
        if func(t,'TTF_Init',I)():
            raise RuntimeError('SDL_ttf')
        self.has_ttf=True
        self.window=func(s,'SDL_CreateWindow',P,S,I,I,I,I,U)(b'R36S',0,0,640,480,0x1005)
        if self.window:
            self.renderer=func(s,'SDL_CreateRenderer',P,P,I,U)(self.window,-1,0)
        if not self.renderer:
            raise RuntimeError(self.error())
        if func(s,'SDL_RenderSetLogicalSize',I,P,I,I)(self.renderer,640,480):
            raise RuntimeError('640 x 480')
        func(s,'SDL_ShowCursor',I,I)(0)
        self.color=func(s,'SDL_SetRenderDrawColor',I,P,I,I,I,I)
        self.clear=func(s,'SDL_RenderClear',I,P)
        self.fill=func(s,'SDL_RenderFillRect',I,P,P)
        self.present=func(s,'SDL_RenderPresent',None,P)
        self.texture=func(s,'SDL_CreateTextureFromSurface',P,P,P)
        self.free=func(s,'SDL_FreeSurface',None,P)
        self.destroy=func(s,'SDL_DestroyTexture',None,P)
        self.measure=func(s,'SDL_QueryTexture',I,P,P,P,P,P)
        self.copy=func(s,'SDL_RenderCopy',I,P,P,P,P)
        self.render=func(t,'TTF_RenderUTF8_Blended',P,P,S,U)
        choose=func(t,'TTF_OpenFont',P,S,I)
        paths=['/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',
               '/opt/system/Tools/PortMaster/resources/DejaVuSans.ttf',
               '/opt/tools/PortMaster/resources/DejaVuSans.ttf',
               '/roms/ports/PortMaster/resources/DejaVuSans.ttf']
        for size in (15,17,19,23,33):
            for path in paths:
                if Path(path).is_file():
                    font=choose(os.fsencode(path),size)
                    if font:
                        self.fonts[size]=font
                        break
            if not self.fonts.get(size):
                raise RuntimeError('DejaVu Sans')
        # Some KMS/DRM versions keep the first submitted buffer blank.
        # Prime it before drawing the first interactive screen or error.
        self.color(self.renderer,*BG,255)
        self.clear(self.renderer)
        self.present(self.renderer)
        try:
            self.pad=os.open('/dev/input/js0',os.O_RDONLY|os.O_NONBLOCK|os.O_CLOEXEC)
        except OSError:
            self.pad=-1

    def close(self):
        if self.pad>=0:
            os.close(self.pad)
            self.pad=-1
        if self.has_ttf:
            for f in self.fonts.values():
                func(self.t,'TTF_CloseFont',None,P)(f)
            self.fonts.clear()
            func(self.t,'TTF_Quit',None)()
            self.has_ttf=False
        if self.has_sdl:
            if self.renderer:
                func(self.s,'SDL_DestroyRenderer',None,P)(self.renderer)
            if self.window:
                func(self.s,'SDL_DestroyWindow',None,P)(self.window)
            self.quit()
            self.has_sdl=False
        self.live=False

    def rect(self,x,y,w,h,color):
        if w<=0 or h<=0:
            return
        self.color(self.renderer,*color,255)
        self.fill(self.renderer,Box(x,y,w,h))

    def text(self,txt,x,y,size=19,color=WHITE,limit=552):
        rgba=int.from_bytes(bytes((*color,255)),'little')
        surface=self.render(self.fonts[size],txt.encode('utf-8'),rgba)
        if not surface:
            return
        t=self.texture(self.renderer,surface)
        self.free(surface)
        if not t:
            return
        w,h=I(),I()
        if not self.measure(t,None,None,C.byref(w),C.byref(h)) and w.value>0:
            width=min(limit,w.value)
            height=round(h.value*width/w.value)
            self.copy(self.renderer,t,None,Box(x,y,width,height))
        self.destroy(t)

    def language_badge(self, interactive):
        # Text, contrast and a two-pixel outline all mark the active language.
        # Only offer direction arrows while the installer accepts input.
        self.text('LANGUAGE  /  МОВА',433,23,15,MUTED,172)
        if interactive:
            self.text('←',405,56,19,ACCENT)
            self.text('→',590,56,19,ACCENT)
        self.rect(432,48,150,38,PANEL)
        for code,label,x,offset in [('en','EN',432,23),('uk','УКР',508,17)]:
            active=language()==code
            if active:
                self.rect(x,48,74,38,ACCENT)
                self.rect(x+2,50,70,34,DARK)
            self.text(label,x+offset,55,19,ACCENT if active else MUTED,60)

    def head(self,caption,interactive=False):
        self.pump()
        self.color(self.renderer,*BG,255)
        self.clear(self.renderer)
        self.rect(32,30,5,60,ACCENT)
        self.text('R36S     /     STEAM CLASSIC',52,28,15,ACCENT)
        self.text(self.title,50,48,33,WHITE,342)
        self.language_badge(interactive)
        self.rect(32,111,576,1,LINE)
        self.text(caption,32,119,23)

    def fps_notice(self, y):
        self.text(tr('fps_hint'),32,y,17,ACCENT,576)
        self.text(tr('fps_off'),32,y+24,17,WHITE,576)

    def choice(self,selected,seconds):
        self.head(tr('question'),True)
        options=[(tr('one'),tr('one_hint')), (tr('two'),tr('two_hint'))]
        for i,(name,hint) in enumerate(options):
            y=157+i*84
            active=i==selected
            self.rect(32,y,576,75,DARK if active else PANEL)
            if active:
                self.rect(32,y,5,75,ACCENT)
            self.text('0'+str(i+1),51,y+11,17,ACCENT if active else MUTED)
            self.text(name,92,y+8,23,ACCENT if active else WHITE)
            self.text(hint,53,y+42,17,MUTED,532)
        self.fps_notice(323)
        self.text(tr('edition'),32,373,15,WARN)
        self.text(tr('timer',seconds),32,394,15,MUTED)
        self.rect(32,419,576,1,LINE)
        self.text(tr('controls'),32,435,17,WHITE,576)
        self.present(self.renderer)

    def choose(self):
        if not self.live:
            raise SetupError(tr('no_screen'))
        selected=0
        end=time.monotonic()+25
        shown=None
        while time.monotonic()<end:
            secs=max(1,int(end-time.monotonic()+0.999))
            if shown!=(selected,secs,language()):
                self.choice(selected,secs)
                shown=(selected,secs,language())
            if self.pad<0 or not select.select([self.pad],[],[],0.08)[0]:
                if self.pad<0:
                    time.sleep(0.08)
                continue
            try:
                row=os.read(self.pad,8)
            except BlockingIOError:
                continue
            except OSError as exc:
                raise SetupError(tr('input_error')) from exc
            if len(row)!=8:
                raise SetupError(tr('pad_lost'))
            _,value,kind,n=struct.unpack('<IhBB',row)
            if kind!=1 or value!=1:
                continue
            selected,mode=press(selected,n)
            if n in (8,9,10,11):
                end=time.monotonic()+25
            if mode:
                return mode
        return ('auto','both')[selected]

    def progress(self,percent,message):
        t=time.monotonic()
        if self.last==(percent,message) or (self.last and self.last[1]==message and t-self.last_time<0.22 and percent<100):
            return
        self.last_time=t
        self.last=(percent,message)
        print(str(percent)+'% '+message,flush=True)
        if self.live:
            self.head(tr('installing'))
            self.rect(32,193,576,143,PANEL)
            self.text(message,52,213,19,WHITE,472)
            self.text(str(percent)+'%',523,212,19,ACCENT,73)
            self.rect(52,267,536,10,LINE)
            self.rect(52,267,536*percent//100,10,ACCENT)
            self.text(tr('separate_files'),52,296,15,MUTED,526)
            self.fps_notice(351)
            self.text(tr('power'),32,418,17,MUTED)
            self.present(self.renderer)

    def issue(self,message):
        print(message,file=sys.stderr,flush=True)
        if self.live:
            import textwrap
            self.head(tr('problem'))
            for i,line in enumerate(textwrap.wrap(message,49)[:7]):
                self.text(line,32,190+i*29,19,WARN,575)
            self.text(tr('return'),32,424,17,MUTED)
            self.present(self.renderer)
            time.sleep(7)
