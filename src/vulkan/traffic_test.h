#pragma once
/* Sparse memfds exercise both real advice ranges and identity guards.
 * Never read from the card or embed any engine data. */
static void traffic_test(void){
    for(unsigned g=0;g<2;g++){
        const char *engine=g?"reVC":"re3";
        int fd=memfd_create("car-band",MFD_CLOEXEC);
        int sound=memfd_create("sound-band",MFD_CLOEXEC);
        assert(fd>=0&&sound>=0&&fd!=sound);
        off_t size=g?MODEL_VC:PAL_IMAGE,fxsize=g?340245502:80849468;
        assert(!ftruncate(fd,size)&&!ftruncate(sound,fxsize)&&lseek(fd,61,SEEK_SET)==61);
        struct stat file,sfx;
        assert(!fstat(fd,&file)&&!fstat(sound,&sfx));
        for(unsigned j=0;j<512;j++){
            EffectPlan a;
            struct stat sample=file;
            if(j&32)sample.st_mode=S_IFIFO;
            if(j&64)sample.st_size--;
            if(j&128)sample.st_ino++;
            assert(traffic_start(&a,j&1?sound:fd,j&2?"other":engine,&sample,geteuid()+!!(j&4),
                       j&8?"0":"1",j&16?0:j&256?MODEL_BUSY:1)==(j==0));
            assert(traffic_pending(&a)==(j==0));
        }
        EffectPlan p,fx={.fd=sound,.since=3};
        assert(!traffic_start(&p,fd,engine,&file,geteuid(),NULL,1));
        assert(!traffic_start(&p,fd,NULL,&file,geteuid(),"1",1));
        assert(traffic_start(&p,fd,engine,&file,geteuid(),"1",3)&&effects_version(&fx,engine,&sfx,geteuid()));
        unsigned cars=g?84:62,effects=g?458:231;
        assert(p.total==cars*EFFECT_PAGES&&p.count==1&&p.bands->first==(g?606:1606));
        assert(effects_resident(&p)==0&&effects_resident(&fx)==0);
        memset(effect_seen,0,sizeof(effect_seen));effect_calls=0;
        EffectPlan off={.fd=-1};
        for(unsigned j=0;j<3;j++){
            EffectPlan a=p;
            traffic_tick(&a,&off,EFFECT_MIN_FREE-(j==0),j==1?15:3,j==2?refused_advice:effect_hint);
            assert(!a.issued&&!effect_calls&&!traffic_pending(&a));
            assert(a.failed==(j==2)&&a.limited==(j!=2));
        }
        unsigned count=0;
        while(traffic_pending(&p)||traffic_pending(&fx)){
            assert(++count<48);
            unsigned before=effect_calls,priority=traffic_pending(&p);
            traffic_tick(&p,&fx,EFFECT_MIN_FREE,3+count/5,effect_hint);
            assert(effect_calls>before&&effect_calls<=before+EFFECT_BATCH);
            if(priority)assert(!fx.issued);
            else assert(p.issued==cars);
        }
        assert(!p.limited&&!p.failed&&p.issued==cars&&!fx.limited&&!fx.failed&&fx.issued==effects);
        assert(effect_calls==effects+cars);
        for(unsigned i=p.bands->first;i<p.bands->end;i++)assert(effect_seen[i]==1);
        assert(lseek(fd,0,SEEK_CUR)==61&&lseek(sound,0,SEEK_CUR)==0);
        assert(ftruncate(fd,size-1)==0);
        p.index=0;traffic_tick(&p,&fx,EFFECT_MIN_FREE,4,effect_hint);
        assert(p.failed==1&&effect_calls==effects+cars);
        assert(close(fd)==0&&close(sound)==0);
    }
    puts("Traffic: 1024 identity guards, 835 bounded cache hints, time and memory limits, descriptor and position parity");
}
