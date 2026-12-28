#include <stdio.h>
#include <assert.h>
#include "thermal_input.h"
#include "thermal.h"
#include "startup_memory.h"

int main(void) {
    char buf[24];
    uint64_t mib=1024u*1024;
    assert(startup_memory(32*mib,"MemAvailable:   393216 kB\n")==384*mib);
    assert(startup_memory(32*mib-1,"MemAvailable:  999999 kB\n")==32*mib-1);
    assert(startup_memory(96*mib,"MemAvailable: 393215 kB\n")==96*mib);
    assert(startup_memory(128*mib,"MemAvailable:  786432 kB\n")==128*mib);
    const char *bad[]={NULL,"","MemFree: 786432 kB\n","MemAvailable: 1 MB\n",
        "MemAvailable: 999999999999999999999999 kB\n","MemAvailable: -9999999 kB\n",
        "MemAvailable: 9999999 kB\n1","MemAvailable: 99999999 kB"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++)assert(startup_memory(64*mib,bad[i])==64*mib);
    puts("Startup memory budget OK");
    Thermal direct={0}, parsed={0};
    for(int v=1;v<130000;v++){
        assert(snprintf(buf,sizeof buf,"%d\n",v)>0);
        assert(read_millidegrees(buf)==v);
        if(v>=65000 && v<=84000 && v%10==0){
            assert(thermal_step(&direct,v)==thermal_step(&parsed,read_millidegrees(buf)));
            assert(direct.average==parsed.average && direct.sustained_us==parsed.sustained_us &&
                   direct.transient_us==parsed.transient_us);
        }
    }
    assert(read_millidegrees("075000")==75000);
    assert(read_millidegrees("0")==0 && read_millidegrees(NULL)==0);
    assert(read_millidegrees("130000\n")==0 && read_millidegrees("9999999999999999999999")==0);
    assert(read_millidegrees("7x")==0 && read_millidegrees("78\n1")==0 && read_millidegrees("-42")==0);
    assert(read_millidegrees("")==0);
    puts("Thermal parser and controller OK");
}
