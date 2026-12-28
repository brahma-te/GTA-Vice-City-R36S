/* Linux host tests use synthetic page indices and anonymous file descriptors. */
#pragma once
#include <sys/mman.h>
static unsigned advice_calls,advice_pages,advice_seen[MODEL_PAGES];
static int synthetic_advice(int fd,off_t at,off_t bytes,int tag){
    assert(fd==31&&tag==POSIX_FADV_DONTNEED&&bytes>0&&at>=0);
    assert(0==at%MODEL_PAGE&&0==bytes%MODEL_PAGE&&at+bytes<=MODEL_VC);
    advice_calls++;advice_pages+=bytes/MODEL_PAGE;
    for(unsigned i=at/MODEL_PAGE;i<(at+bytes)/MODEL_PAGE;i++)assert(++advice_seen[i]==1);
    return 0;
}
static int refused_advice(int fd,off_t a,off_t n,int mode){
    (void)fd;(void)a;(void)n;(void)mode;return EINVAL;
}
static void model_sweep_test(void){
    const uint64_t m=1024*1024;
    ModelSweep s={0};
    assert(!model_pressure(&s,56*m));
    assert(model_pressure(&s,56*m-1));
    assert(model_pressure(&s,68*m-1));
    assert(!model_pressure(&s,68*m));
    assert(!model_pressure(&s,400*m));
    assert(model_version("re3",PAL_IMAGE)&&model_version("reVC",MODEL_VC));
    assert(!model_version(NULL,MODEL_VC)&&!model_version("reVC",PAL_IMAGE)&&!model_version("re3",MODEL_VC));
    assert(!model_version("reVC_gl",MODEL_VC)&&!model_version("re3",PAL_IMAGE-1));
    static ModelHistory h;
    h.file.st_size=MODEL_VC;
    model_note(&h,-1,MODEL_PAGE,1);model_note(&h,0,0,2);
    model_note(&h,MODEL_VC-1,2,3);model_note(&h,MODEL_VC,1,4);
    model_note(&h,1,SIZE_MAX,9);model_note(&h,0,MODEL_PAGE,0);
    assert(!atomic_load(&h.reads));
    model_note(&h,MODEL_PAGE/2,MODEL_PAGE*4,100);
    model_note(&h,MODEL_PAGE*2,MODEL_PAGE,101);
    model_note(&h,MODEL_VC-MODEL_PAGE,MODEL_PAGE,100);
    model_sweep(&h,&s,31,150,synthetic_advice);
    assert(!advice_calls&&!s.advised);
    assert(model_pressure(&s,0));
    model_sweep(&h,&s,31,1,synthetic_advice);
    model_sweep(&h,&s,31,100+MODEL_AGE,synthetic_advice);
    assert(!advice_calls);
    model_sweep(&h,&s,31,101+MODEL_AGE,synthetic_advice);
    assert(advice_pages==3&&advice_calls==3&&advice_seen[1]&&advice_seen[3]&&advice_seen[MODEL_PAGES-1]);
    assert(!advice_seen[0]&&!advice_seen[2]&&!advice_seen[4]);
    model_note(&h,MODEL_PAGE,MODEL_PAGE,170);
    model_note(&h,MODEL_PAGE,MODEL_PAGE,180);
    assert(atomic_load(&h.again)==1);
    model_sweep(&h,&s,31,200,synthetic_advice);
    assert(advice_calls==3);
    model_note(&h,10*MODEL_PAGE,(MODEL_BATCH+7)*MODEL_PAGE,200);
    model_sweep(&h,&s,31,300,synthetic_advice);
    assert(s.advised==3+MODEL_BATCH&&advice_calls==4);
    model_sweep(&h,&s,31,301,synthetic_advice);
    assert(s.advised==3+MODEL_BATCH+7&&advice_calls==5);
    for(unsigned j=0;j<80;j++)model_note(&h,(1000+j*2)*MODEL_PAGE,MODEL_PAGE,310);
    model_sweep(&h,&s,31,500,synthetic_advice);
    assert(advice_calls==5+MODEL_GROUPS);
    model_sweep(&h,&s,31,500,synthetic_advice);
    model_sweep(&h,&s,31,500,synthetic_advice);
    assert(advice_calls==85&&s.advised==advice_pages&&s.ranges==advice_calls);
    model_note(&h,3000*MODEL_PAGE,2*MODEL_PAGE,550);
    model_sweep(&h,&s,31,600,refused_advice);
    assert(s.failures==1);
    model_note(&h,4000*MODEL_PAGE,MODEL_PAGE,700);
    model_sweep(&h,&s,31,800,synthetic_advice);
    assert(advice_calls==85&&!advice_seen[4000]);
}
static void model_read_test(void){
    assert(!model_history.configured&&!atomic_load(&model_history.active));
    unsigned char src[4*MODEL_PAGE],dst[sizeof(src)];
    for(unsigned i=0;i<sizeof(src);i++)src[i]=(uint8_t)(i*7+33);
    int fd=memfd_create("synthetic",MFD_CLOEXEC),other=memfd_create("unrelated",MFD_CLOEXEC);
    assert(fd>=0&&other>=0&&fd!=other);
    for(unsigned j=0;j<2;j++){
        int f=j?fd:other;
        assert(write(f,src,sizeof(src))==sizeof(src));
        assert(lseek(f,0,SEEK_SET)==0);
    }
    assert(!fstat(fd,&model_history.file)&&model_matches(fd)&&!model_matches(other));
    atomic_store(&model_history.active,1);
    assert(read(other,dst,MODEL_PAGE)==MODEL_PAGE&&!memcmp(src,dst,MODEL_PAGE));
    assert(!atomic_load(&model_history.reads));
    errno=EDOM;
    assert(read(fd,dst,sizeof(dst))==sizeof(dst)&&errno==EDOM&&lseek(fd,0,SEEK_CUR)==sizeof(dst));
    assert(!memcmp(src,dst,sizeof(src))&&atomic_load(&model_history.reads)==1);
    assert(read(fd,dst,sizeof(dst))==0&&atomic_load(&model_history.reads)==1);
    assert(read(-1,dst,MODEL_PAGE)==-1&&errno==EBADF);
    assert(lseek(fd,2*MODEL_PAGE,SEEK_SET)==2*MODEL_PAGE);
    assert(read(fd,dst,MODEL_PAGE)==MODEL_PAGE&&!memcmp(src+2*MODEL_PAGE,dst,MODEL_PAGE));
    assert(atomic_load(&model_history.page[2])==MODEL_BUSY);
    assert(!ftruncate(fd,sizeof(src)-1)&&!model_matches(fd));
    assert(lseek(fd,0,SEEK_SET)==0&&read(fd,dst,MODEL_PAGE)==MODEL_PAGE);
    assert(atomic_load(&model_history.reads)==2);
    atomic_store(&model_history.active,0);
    assert(!close(fd)&&!close(other));
    puts("Model cache: age, pressure, 85 aligned ranges, re-reads, advice failure, descriptor identity and read parity");
}
