#pragma once
/* For portability the last operation on a KMSDRM window samples the shared
 * Vulkan color image. The compositor does no scene work or CPU copying. */
static struct {
    SDL_Window *window;
    SDL_GLContext game,display;
    void (*swap)(SDL_Window *);
    void (*drop)(SDL_GLContext);
    GLuint shader;
    unsigned presented,threaded;
    EGLDisplay egl;
    EGLContext original;
    uint64_t started;
    FILE *verify;
    uint8_t *control,*actual;
    unsigned interval,checked,saved,latest,replaced;
    FILE *completions;
    unsigned window_us,waits,later,steady,warm;
    ScanHistory scan;
} output;
static GLuint output_shader(void){
    const char *src[]={"#version 300 es\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.-1.,0.,1.);}",
        "#version 300 es\nprecision highp float;\nuniform highp sampler2D img;out vec4 out0;void main(){out0=texelFetch(img,ivec2(gl_FragCoord.xy),0);}"};
    if(gpu.kms)src[1]="#version 300 es\nprecision highp float;\nuniform highp sampler2D img;out vec4 out0;void main(){out0=texelFetch(img,ivec2(gl_FragCoord.x,480.-gl_FragCoord.y),0);}";
    GLuint pr=glCreateProgram();
    for(int i=0;i<2;i++){
        GLuint s=glCreateShader(i?GL_FRAGMENT_SHADER:GL_VERTEX_SHADER);
        glShaderSource(s,1,src+i,NULL);glCompileShader(s);
        glAttachShader(pr,s);glDeleteShader(s);
    }
    glLinkProgram(pr);
    GLint ok=0;glGetProgramiv(pr,GL_LINK_STATUS,&ok);ASSERT(ok);
    return pr;
}
static void display_init(SDL_Window *w){
    output.window=w;output.game=SDL_GL_GetCurrentContext();
    output.egl=eglGetCurrentDisplay();output.original=eglGetCurrentContext();
    ASSERT(output.game);
    int width=0,height=0;
    SDL_GL_GetDrawableSize(w,&width,&height);
    ASSERT(width==W&&height==H);
    GLint samples=-1;glGetIntegerv(GL_SAMPLES,&samples);
    ASSERT(samples==0);
    output.swap=dlsym(RTLD_NEXT,"SDL_GL_SwapWindow");
    output.drop=dlsym(RTLD_NEXT,"SDL_GL_DeleteContext");
    ASSERT(output.swap&&output.drop);
    output.display=SDL_GL_CreateContext(w);
    ASSERT(output.display);
    output.shader=output_shader();
    glUseProgram(output.shader);glViewport(0,0,W,H);glDisable(GL_DITHER);
    glUniform1i(glGetUniformLocation(output.shader,"img"),0);
    for(unsigned i=0;i<RING_SIZE;i++)gpu.frames[i].screen=import_screen(&gpu.frames[i].target);
    if(SDL_GL_GetSwapInterval()!=1)ASSERT(!SDL_GL_SetSwapInterval(1));
    ASSERT(SDL_GL_MakeCurrent(w,output.game)==0);
    if(gpu.verify){
        output.verify=fopen("compare.csv","wx");ASSERT(output.verify);
        fprintf(output.verify,"frame,elapsed_ms,draws,different,above2,above12,absolute,max,reference,output\n");
        output.actual=malloc(W*H*4);output.control=malloc(W*H*4);
        ASSERT(output.actual&&output.control);
        output.interval=getenv("VKT_PERIOD")?atoi(getenv("VKT_PERIOD")):47;
        ASSERT(output.interval>0);
    }
    output.latest=gpu.kms&&!gpu.verify&&getenv("VKT_LATEST");
    if(output.latest&&getenv("VKT_WINDOW"))output.window_us=atoi(getenv("VKT_WINDOW"));
    ASSERT(output.window_us<=12600);
    output.steady=output.window_us&&getenv("VKT_STEADY");
    if(output.latest&&gpu.diagnostic){
        output.completions=fopen("completed.csv","wx");ASSERT(output.completions);
        fprintf(output.completions,"frame,done_us,gpu_tick,submitted,sequence,active,rate_ps,timestamp_bits\n");
    }
    output.started=ticks();
    fprintf(stderr,"VK output ready 640x480, samples=%d, verify=%d\n",samples,gpu.verify);
}
static void write_frame(unsigned index,const char *name,const void *data){
    char filename[80];
    snprintf(filename,sizeof(filename),"vk-%04u-%s.rgba",index,name);
    FILE *fp=fopen(filename,"wx");ASSERT(fp);
    ASSERT(fwrite(data,1,W*H*4,fp)==W*H*4);fclose(fp);
}
static void verify_output(unsigned index,unsigned draws){
    glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,output.actual);
    unsigned diff=0,over2=0,over12=0,peak=0;
    uint64_t absdiff=0,sum1=0,sum2=0;
    for(int j=0;j<W*H;j++){
        unsigned max=0;
        for(unsigned c=0;c<3;c++){
            unsigned a=output.control[j*4+c],b=output.actual[j*4+c],delta=a>b?a-b:b-a;
            sum1+=a;sum2+=b;
            if(delta>max)max=delta;
            absdiff+=delta;
        }
        diff+=max>0;over2+=max>2;over12+=max>12;
        if(peak<max)peak=max;
    }
    unsigned elapsed=(ticks()-output.started)/1000000;
    fprintf(output.verify,"%u,%u,%u,%u,%u,%u,%llu,%u,%llu,%llu\n",index,elapsed,draws,diff,over2,over12,
        (unsigned long long)absdiff,peak,(unsigned long long)sum1,(unsigned long long)sum2);
    fflush(output.verify);
    if(getenv("VKT_SAVE")&&output.saved<5&&sum1>5000000 && ((draws>60 && output.saved<2)||
        (draws>160 && output.saved<3)||(over12>10000&&output.saved<4)||(draws>400&&output.saved<5))){
        write_frame(index,"reference",output.control);
        write_frame(index,"output",output.actual);output.saved++;
    }
    output.checked++;
}
static void present_now(RenderFrame *f,unsigned serial,RenderFrame *next){
    int check=gpu.verify&&(serial<3||serial%output.interval==0);
    uint64_t begin=ticks();
    if(check){
        GLint binding;glGetIntegerv(GL_FRAMEBUFFER_BINDING,&binding);
        ASSERT(!binding);
        glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,output.control);
    }
    OK(vkWaitForFences(vk.dev,1,&f->fence,VK_TRUE,5000000000ull));
    uint64_t done=ticks();
    if(!output.threaded)ASSERT(!SDL_GL_MakeCurrent(output.window,output.display));
    int replaced=0;
    unsigned allowance=output.window_us;
    if(next&&output.steady){
        unsigned warm=__atomic_load_n(&output.warm,__ATOMIC_RELAXED);
        allowance=opportunity(&output.scan,f,allowance,warm,done,scanout.last_vblank);
        if(!allowance){next=NULL;output.scan.throttled++;}
    }
    if(next){
        VkResult rc=vkGetFenceStatus(vk.dev,next->fence);
        if(rc==VK_NOT_READY){
            uint64_t budget=spare_time(ticks(),scanout.last_vblank,allowance);
            if(budget){
                output.waits++;
                rc=vkWaitForFences(vk.dev,1,&next->fence,VK_TRUE,budget);
                output.later+=rc==VK_SUCCESS;
            }
        }
        if(rc!=VK_SUCCESS&&rc!=VK_TIMEOUT&&rc!=VK_NOT_READY)fail("KMS readiness %d",rc);
        replaced=rc==VK_SUCCESS;
    }
    if(clocks_trace.active)scanout.requested=scanout.replied=0;
    if(replaced){
        ASSERT(output.latest&&output.threaded&&scanout.ready&&!scanout.waiting);
        keep_front(f-gpu.frames,scanout.fb,scanout.handle,scanout.visible);
        output.replaced++;
    }else if(!scanout.ready || !kms_show(f)){
        glBindTexture(GL_TEXTURE_2D,f->screen);
        glDrawArrays(GL_TRIANGLES,0,3);
        if(check)verify_output(serial,f->draws);
        output.swap(output.window);
        glFinish();
        fps_presented(0);
        if(!serial && gpu.kms&&!gpu.verify&&!kms_start(output.window))
            fprintf(stderr,"VK KMS unavailable, shared compositor active\n");
    }else fps_presented(scanout.last_vblank);
    if(clocks_trace.active)
        clock_row(serial,f->send_time,f->ended,begin,done,scanout.requested,scanout.replied,ticks());
    if(gpu.diagnostic){GLenum err=glGetError();if(err)fail("swap %u GL %x",serial,err);}
    if(!output.threaded)ASSERT(!SDL_GL_MakeCurrent(output.window,output.game));
    if(output.steady&&!replaced&&scanout.ready)track_scan(&output.scan,scanout.sequence,gameplay(f));
    output.presented++;
    if(gpu.stats){
        uint64_t time[4]={0};
        if(f->timestamps)OK(vkGetQueryPoolResults(vk.dev,f->timestamps,0,f->timed?4:2,sizeof(time),time,8,VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT));
        if(output.completions){
            fprintf(output.completions,"%u,%lu,%lu,%d,%u,%d,%u,%u\n",serial,(unsigned long)(done/1000),(unsigned long)time[1],
                serial>0&&!replaced&&scanout.ready,scanout.sequence,gameplay(f),
                (unsigned)(vk.props.limits.timestampPeriod*1000.+.5),vk.timestamp_bits);
        }
        if(f->timed){
            double rate=vk.props.limits.timestampPeriod/1000.;
            fprintf(gpu.parts,"%u,%ld,%ld,%ld,%u,%u,%u\n",serial,(long)((int64_t)(time[2]-time[0])*rate),
                    (long)((int64_t)(time[3]-time[2])*rate),(long)((int64_t)(time[1]-time[3])*rate),f->draws,f->indices,f->pass_id);
        }
        fprintf(gpu.stats,"%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
            serial,f->draws,f->indices,f->pipes,f->sets,f->bindings,f->writes,f->offset-f->start,f->transfers,f->uploads,f->copies,f->no_copy,f->total_pipes,
            (unsigned long)(f->compiled/1000),(unsigned long)(f->cpu/1000),(unsigned long)((f->ended-f->acquired)/1000),
            (unsigned long)((time[1]-time[0])*vk.props.limits.timestampPeriod/1000),(unsigned long)((done-begin)/1000),
            (unsigned long)((ticks()-done)/1000),(unsigned long)(ticks()/1000),f->solid,f->groups,f->saved,f->pass_id,f->fused,f->vbind,f->ibind,f->feedback,f->extended,f->ahead);
        if(serial%61==0)fflush(gpu.stats);
    }
}
static pthread_mutex_t ready_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready_event=PTHREAD_COND_INITIALIZER;
static struct {
    pthread_t worker;
    unsigned produced,shown;
    FrameBudget limit;
    int running,exit;
} pending;
static void *display_loop(void *unused){
    (void)unused;
    pthread_setname_np(pthread_self(),"gta-vk-screen");
    ASSERT(SDL_GL_MakeCurrent(output.window,output.display)==0);
    pthread_mutex_lock(&ready_lock);
    pending.running=1;
    pthread_cond_broadcast(&ready_event);
    while(1){
        while(!pending.exit&&pending.produced==pending.shown)pthread_cond_wait(&ready_event,&ready_lock);
        if(pending.exit&&pending.produced==pending.shown)break;
        unsigned index=pending.shown;
        RenderFrame *frame=&gpu.frames[index%RING_SIZE];
        RenderFrame *candidate=NULL;
        /* A published fence belongs to the presenter until shown moves.
         * Never drop an unfinished frame or speculate about the next one. */
        if(output.latest&&scanout.ready&&scanout.visible&&pending.produced-index>=2&&gameplay(frame)){
            RenderFrame *next=&gpu.frames[(index+1)%RING_SIZE];
            if(gameplay(next))candidate=next;
        }
        pthread_mutex_unlock(&ready_lock);
        present_now(frame,index,candidate);
        pthread_mutex_lock(&ready_lock);
        pending.shown++;
        pthread_cond_broadcast(&ready_event);
    }
    pthread_mutex_unlock(&ready_lock);
    kms_close();
    ASSERT(!SDL_GL_MakeCurrent(output.window,NULL));
    return NULL;
}
static void start_display(void){
    ASSERT(eglMakeCurrent(output.egl,EGL_NO_SURFACE,EGL_NO_SURFACE,output.original));
    output.threaded=1;
    pending.limit.max_pending=2;
    if(getenv("VKT_AHEAD"))pending.limit.max_pending=atoi(getenv("VKT_AHEAD"));
    ASSERT(pending.limit.max_pending>=1&&pending.limit.max_pending<=(gpu.kms?RING_SIZE-1:RING_SIZE));
    pending.limit.adaptive=!!getenv("VKT_AUTO")&&pending.limit.max_pending==3;
    pending.limit.active=pending.limit.adaptive?2:pending.limit.max_pending;
    ASSERT(!pthread_create(&pending.worker,NULL,display_loop,NULL));
    pthread_mutex_lock(&ready_lock);
    while(!pending.running)pthread_cond_wait(&ready_event,&ready_lock);
    pthread_mutex_unlock(&ready_lock);
}
static void handoff(RenderFrame *f){
    f->total_pipes=pipes.count;
    if(!output.threaded){present_now(f,gpu.index,0);return;}
    f->ahead=select_ahead(&pending.limit,f);
    if(output.latest&&gameplay(f))f->ahead=pending.limit.max_pending;
    pthread_mutex_lock(&ready_lock);
    pending.produced++;
    pthread_cond_broadcast(&ready_event);
    while(pending.produced-pending.shown>=f->ahead)pthread_cond_wait(&ready_event,&ready_lock);
    pthread_mutex_unlock(&ready_lock);
}
static void stop_display(void){
    if(!output.threaded)return;
    pthread_mutex_lock(&ready_lock);
    pending.exit=1;pthread_cond_broadcast(&ready_event);
    pthread_mutex_unlock(&ready_lock);
    pthread_join(pending.worker,NULL);
    pending=(typeof(pending)){0};
}
static void display_close(void){
    if(output.display){
        ASSERT(SDL_GL_MakeCurrent(output.window,output.display)==0);
        for(unsigned i=0;i<RING_SIZE;i++)glDeleteTextures(1,&gpu.frames[i].screen);
        glDeleteProgram(output.shader);
        glFinish();
        ASSERT(!SDL_GL_MakeCurrent(output.window,output.game));
        output.drop(output.display);
    }
    if(output.verify)fclose(output.verify);
    if(output.completions)fclose(output.completions);
    if(output.steady&&gpu.diagnostic)
        fprintf(stderr,"VK pacing late=%u kept_order=%u\n",output.scan.slow,output.scan.throttled);
    if(output.window_us&&gpu.diagnostic)
        fprintf(stderr,"VK window waits=%u hits=%u\n",output.waits,output.later);
    if(output.latest)fprintf(stderr,"VK ready rendered=%u superseded=%u\n",output.presented,output.replaced);
    free(output.actual);free(output.control);
    fprintf(stderr,"VK end programs=%u pipelines=%u frames=%u checked=%u textures=%u static=%u\n",
        program_count,pipes.count,output.presented,output.checked,tex.serial,geom.alloc);
    memset(&output,0,sizeof(output));
}
