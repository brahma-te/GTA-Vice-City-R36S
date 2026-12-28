#pragma once
/* Synthetic sparse files only. No SFX or other game files required. */
static unsigned effect_seen[5200],effect_calls;
static int effect_hint(int fd,off_t start,off_t length,int how){
    assert(how==POSIX_FADV_WILLNEED&&fd>=0&&start>=0&&0==start%EFFECT_SLICE);
    assert(length==EFFECT_SLICE&&start/length<5200&&++effect_seen[start/length]==1);
    struct stat st;
    assert(fstat(fd,&st)==0&&start+length<=st.st_size);
    effect_calls++;return 0;
}
static void effect_files_test(void){
    assert(!effects_path(NULL,0)&&!effects_path("revc",1)&&!effects_path("unknown",0));
    assert(!strcmp(effects_path("re3",0),"audio/sfx.RAW"));
    assert(!strcmp(effects_path("reVC",0),"Audio/sfx.RAW"));
    assert(!strcmp(effects_path("re3",1),"/roms/ports/gta3/audio/sfx.RAW"));
    assert(!strcmp(effects_path("reVC",1),"/roms/ports/gtavc/Audio/sfx.RAW"));
    assert(strcmp(effects_path("reVC",0),"audio/sfx.RAW"));
    assert(strcmp(effects_path("re3",1),"/roms/ports/gta3/Audio/sfx.RAW"));
    EffectPlan off;
    effects_open(&off);
    assert(off.fd==-1);effects_finish(&off);
    for(unsigned g=0;g<2;g++){
        int fd=memfd_create("synthetic-sparse",MFD_CLOEXEC);
        off_t bytes=g?340245502:80849468;
        const char *engine=g?"reVC":"re3";
        assert(fd>=0&&ftruncate(fd,bytes)==0&&lseek(fd,423,SEEK_SET)==423);
        EffectPlan p={.fd=fd,.since=7};
        struct stat f;
        assert(fstat(fd,&f)==0);
        assert(!effects_version(&p,NULL,&f,geteuid()));
        assert(!effects_version(&p,"not-a-game",&f,geteuid()));
        assert(!effects_version(&p,g?"re3":"reVC",&f,geteuid()));
        assert(!effects_version(&p,engine,&f,geteuid()+1));
        f.st_size++;assert(!effects_version(&p,engine,&f,geteuid()));
        f.st_size--;f.st_mode=S_IFIFO;assert(!effects_version(&p,engine,&f,geteuid()));
        assert(fstat(fd,&f)==0&&effects_version(&p,engine,&f,geteuid()));
        assert(effects_current(&p)&&p.count==(g?42:14)&&p.total==(g?7328:3696));
        assert(effects_resident(&p)==0);
        unsigned char marker=67;
        off_t selected=(off_t)p.bands->first*EFFECT_UNIT;
        assert(pwrite(fd,&marker,1,selected)==1&&pwrite(fd,&marker,1,0)==1);
        assert(fstat(fd,&p.file)==0&&effects_resident(&p)==1);
        int prev=dup(fd);
        assert(prev>=0&&lseek(prev,0,SEEK_CUR)==423);
        const uint64_t low=EFFECT_MIN_FREE-1,high=EFFECT_MIN_FREE;
        effect_calls=0;memset(effect_seen,0,sizeof(effect_seen));
        for(int i=0;i<4;i++){
            EffectPlan bad=p;
            if(i==3)bad.since=0;
            effects_batch(&bad,i?high:low,i==1?6:i==2?7+EFFECT_SECONDS:7,effect_hint);
            effects_batch(&bad,high,8,effect_hint);
            assert(!effect_calls&&bad.limited&&bad.index==0&&!bad.failed&&!bad.issued);
        }
        EffectPlan failed=p;
        effects_batch(&failed,high,7,refused_advice);
        effects_batch(&failed,high,7,effect_hint);
        assert(!effect_calls&&failed.failed==1&&!failed.issued);
        for(unsigned i=0;i<45;i++){
            unsigned n=effect_calls;
            effects_batch(&p,high,7+i/5,effect_hint);
            assert(effect_calls-n<=EFFECT_BATCH&&p.issued==effect_calls);
        }
        assert(p.index==p.count&&p.part==0&&!p.failed&&!p.limited);
        assert(effect_calls*EFFECT_SLICE==p.total*4096&&effect_calls==(g?458:231));
        for(unsigned i=0;i<p.count;i++)
            for(unsigned j=p.bands[i].first;j<p.bands[i].end;j++)assert(effect_seen[j]==1);
        assert(lseek(prev,0,SEEK_CUR)==423&&effects_resident(&p)==1);
        unsigned char result=0;assert(pread(fd,&result,1,selected)==1&&result==marker);
        assert(ftruncate(fd,bytes-1)==0&&effects_resident(&p)<0);
        p.index=0;effects_batch(&p,high,8,effect_hint);
        assert(p.failed==1&&effect_calls==(g?458:231));
        effects_finish(&p);
        assert(p.fd<0&&fcntl(fd,F_GETFD)==-1&&errno==EBADF&&close(prev)==0);
        effects_finish(&p);
    }
    puts("Effects: 689 unique hints, 2 sparse files, 11024 pages, mincore, read parity, budget, deadline, replacement and errors");
}
