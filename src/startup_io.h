#pragma once
/* Checked archive identities, common to GLES and Vulkan. */
#include <time.h>
#include <sys/stat.h>
#include <stdint.h>
#include <string.h>
#define MODEL_BUSY (UINT32_MAX-1u)
typedef int (*ModelAdvice)(int,off_t,off_t,int);
static uint32_t model_clock(void){
    struct timespec ts;
    if(clock_gettime(CLOCK_MONOTONIC,&ts)||ts.tv_sec<0||ts.tv_sec>=(time_t)MODEL_BUSY-1)return 0;
    return (uint32_t)ts.tv_sec+1;
}
static int model_file_equal(const struct stat *a,const struct stat *b){
    return S_ISREG(a->st_mode)&&a->st_dev==b->st_dev&&a->st_ino==b->st_ino&&
        a->st_size==b->st_size&&a->st_mtim.tv_sec==b->st_mtim.tv_sec&&a->st_mtim.tv_nsec==b->st_mtim.tv_nsec;
}
static int model_version(const char *game,off_t bytes){
    return game&&((!strcmp(game,"re3")&&bytes==170891264)||(!strcmp(game,"reVC")&&bytes==327487488));
}
