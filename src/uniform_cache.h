#pragma once
/* Cache only complete, single-value uniforms on the application thread.
 * A collision must be a miss. Arrays and program lifetime transitions
 * invalidate a generation before the next lookup. No values are delayed. */
enum { INPUT_BINS=1024 };
typedef struct {
    unsigned program,epoch;
    int location;
    unsigned size;
    unsigned char raw[64];
} InputValue;
static struct {
    InputValue table[INPUT_BINS];
    unsigned epoch[MAX_PROGRAM],program;
    unsigned long observed,removed,bytes;
} input_state;
static inline void invalidate_input(unsigned id){
    if(id>=MAX_PROGRAM)return;
    if(++input_state.epoch[id]==0)memset(input_state.table,0,sizeof(input_state.table));
}
static inline int known_input(GLint location,GLsizei count,const GLfloat *value,unsigned size){
    unsigned id=input_state.program;
    if(!id||id>=MAX_PROGRAM||location<0||location>=MAX_UNIFORM)return 0;
    if(count!=1||!value||size>64||!size){invalidate_input(id);return 0;}
    ++input_state.observed;
    InputValue *e=&input_state.table[(71u*id+(unsigned)location)&(INPUT_BINS-1)];
    unsigned epoch=input_state.epoch[id];
    if(e->program==id&&e->epoch==epoch&&e->location==location&&e->size==size&&
       !memcmp(e->raw,value,size)){
        input_state.removed++;input_state.bytes+=size;
        return 1;
    }
    e->program=id;e->epoch=epoch;e->location=location;e->size=size;
    memcpy(e->raw,value,size);
    return 0;
}
