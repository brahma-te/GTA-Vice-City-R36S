#pragma once
/* On a 1 GiB device the reclaimable file cache can consume most of MemFree.
 * Keep a real free-page floor and a separate, larger available-RAM floor.
 * Any missing or unrecognised value keeps the original 128 MiB limit. */
#include <stdint.h>
#include <string.h>
static inline uint64_t startup_memory(uint64_t free_bytes,const char *row){
    if(!row||free_bytes<32u*1024*1024||free_bytes>=128u*1024*1024||
       strncmp(row,"MemAvailable:",13))return free_bytes;
    const char *p=row+13;
    while(*p==' '||*p=='\t')++p;
    uint64_t kb=0;
    if(*p<'0'||*p>'9')return free_bytes;
    do{
        kb=kb*10u+(*p++-'0');
        if(kb>4294967295u)return free_bytes;
    }while(*p>='0'&&*p<='9');
    if(strcmp(p," kB\n")||kb<384u*1024)return free_bytes;
    return kb*1024;
}
