#pragma once
#include "../uniform_cache.h"
static __typeof__(&glUseProgram) input_use;
static __typeof__(&glLinkProgram) input_link;
static __typeof__(&glDeleteProgram) input_drop;
static __typeof__(&glUniform4fv) input_four;
static __typeof__(&glUniform3fv) input_three;
static __typeof__(&glUniformMatrix4fv) input_matrix;
static void before_use(GLuint id){
    input_state.program=id;
    input_use(id);
}
static void before_link(GLuint id){
    invalidate_input(id);input_link(id);
}
static void before_drop(GLuint id){
    if(id==input_state.program)input_state.program=0;
    invalidate_input(id);input_drop(id);
}
/* Even a known hit must reach the independent GL reference in the
 * validation path. Normal runs have no reference context or extra work. */
static void before_four(GLint location,GLsizei count,const GLfloat *value){
    if(!known_input(location,count,value,16))input_four(location,count,value);
    else if(gpu.verify)glUniform4fv(location,count,value);
}
static void before_three(GLint location,GLsizei count,const GLfloat *value){
    if(!known_input(location,count,value,12))input_three(location,count,value);
    else if(gpu.verify)glUniform3fv(location,count,value);
}
static void before_matrix(GLint location,GLsizei count,GLboolean transpose,const GLfloat *value){
    if(transpose)invalidate_input(input_state.program);
    else if(known_input(location,count,value,64)){
        if(gpu.verify)glUniformMatrix4fv(location,count,transpose,value);
        return;
    }
    input_matrix(location,count,transpose,value);
}
static void *input_proc(const char *name,void *original){
    if(!original||!getenv("VKT_INPUT"))return original;
    if(!strcmp(name,"glUseProgram")){input_use=original;return before_use;}
    if(!strcmp(name,"glLinkProgram")){input_link=original;return before_link;}
    if(!strcmp(name,"glDeleteProgram")){input_drop=original;return before_drop;}
    if(!strcmp(name,"glUniform3fv")){input_three=original;return before_three;}
    if(!strcmp(name,"glUniform4fv")){input_four=original;return before_four;}
    if(!strcmp(name,"glUniformMatrix4fv")){input_matrix=original;return before_matrix;}
    return original;
}
static void input_finish(void){
    if(getenv("GTA_MEASURE")&&input_state.observed)
        fprintf(stderr,"VK inputs observed=%lu removed=%lu bytes=%lu\n",input_state.observed,input_state.removed,input_state.bytes);
    memset(&input_state,0,sizeof(input_state));
}
