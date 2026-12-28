/* Synthetic CPU queue checks. No GPU or game code. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <GLES3/gl32.h>
#include <EGL/egl.h>

#ifndef GLES_PACKED_QUEUE
#define PORT_QUEUE
#else
#define ENABLE_JOIN
#define SCENE_REUSE
static unsigned flushes,forgets,flushed,forgotten;
void join_flush(void){flushes++;}
void join_unit(GLenum unit){(void)unit;}
static void scene_forget(void){forgets++;}
static void scene_sampler(GLenum target,GLenum name){(void)target;(void)name;}
#endif
#define STATE_QUEUE
#define STREAM_QUEUE
#define WIDE_QUEUE
static EGLDisplay display;
static EGLContext original;
static unsigned sent;
static const struct { GLuint game_fb; } slots[2]={{0},{0}};
EGLBoolean EGLAPIENTRY eglMakeCurrent(EGLDisplay d,EGLSurface a,EGLSurface b,EGLContext c){
    (void)d;(void)a;(void)b;(void)c;return EGL_TRUE;
}
void GL_APIENTRY glGetIntegerv(GLenum k,GLint *v){*v=k==GL_UNPACK_ALIGNMENT?4:0;}
/* Separate namespaces, demand bursts, outstanding spare batches and
 * repeated teardown. Each generated name must reach exactly one owner. */
static unsigned created[2];
static unsigned char lifetime[2][131072];
static int checking;
static void dropped(int type,GLsizei n,const GLuint *names){
    assert(n>0&&names);
    if(!checking)return;
    for(int j=0;j<n;j++){
        unsigned k=names[j];
        assert(k&&k<sizeof(lifetime[0])&&!lifetime[type][k]);
        lifetime[type][k]=2;
    }
}
void GL_APIENTRY glDeleteBuffers(GLsizei n,const GLuint *v){dropped(0,n,v);}
void GL_APIENTRY glDeleteTextures(GLsizei n,const GLuint *v){dropped(1,n,v);}
#include "blocks.h"
#include "submit.h"

static unsigned received,phase,complete,total;
static void stage(unsigned wanted){assert(phase==wanted);phase++;}
static void finish_frame(void){assert(phase==0);sent++;}
static void check_value(int loc,int count,const float *v,unsigned dim){
    assert(loc==5&&v&&count>0);
#ifdef GLES_PACKED_QUEUE
    assert(flushes>flushed && forgets>forgotten);
    flushed=flushes;forgotten=forgets;
#endif
    for(unsigned i=0;i<dim*(unsigned)count;i++)assert(v[i]==(float)(received+i));
}
static void three(GLint loc,GLsizei n,const GLfloat *v){
    stage(0);assert(n==1+(received%9==0));check_value(loc,n,v,3);
}
static void four(GLint loc,GLsizei n,const GLfloat *v){
    stage(1);assert(n==1+(received%7==0));check_value(loc,n,v,4);
}
static void matrix(GLint loc,GLsizei n,GLboolean transpose,const GLfloat *v){
    stage(2);assert(n==1+(received%11==0));assert(transpose==(received%143==0));check_value(loc,n,v,16);
}
static void bind_buffer(GLenum k,GLuint name){
    stage(3);assert(k==GL_ARRAY_BUFFER&&name==received+11);
}
static void data(GLenum k,GLsizeiptr n,const void *b,GLenum use){
    stage(4);assert(k==GL_ARRAY_BUFFER&&use==GL_STREAM_DRAW);
    assert(n==1+(received%61)&&b);
    const unsigned char *s=b;
    for(unsigned i=0;i<(unsigned)n;i++)assert(s[i]==(unsigned char)(received+i));
    phase=0;received++;
}
static GLenum result(void){assert(!phase);return received;}
static void create(GLsizei n,GLuint *names){
    assert(n==NAME_BATCH);for(int i=0;i<n;i++)names[i]=++total;
}
static void exercise(void){
    api_glUniform3fv=three;api_glUniform4fv=four;api_glUniformMatrix4fv=matrix;
    api_glBindBuffer=bind_buffer;api_glBufferData=data;api_glGetError=result;api_glGenBuffers=create;
    start_queue();assert(queue_on);
    unsigned last_name=0;
    for(unsigned n=0;n<90000;n++){
        unsigned i=complete++;
        float v[32];
        unsigned char c[64];
        for(unsigned j=0;j<32;j++)v[j]=(float)(i+j);
        for(unsigned j=0;j<64;j++)c[j]=(unsigned char)(i+j);
        queue_glUniform3fv(5,1+(i%9==0),v);
        queue_glUniform4fv(5,1+(i%7==0),v);
        queue_glUniformMatrix4fv(5,1+(i%11==0),i%143==0,v);
        queue_glBindBuffer(GL_ARRAY_BUFFER,i+11);
        queue_glBufferData(GL_ARRAY_BUFFER,1+i%61,c,GL_STREAM_DRAW);
        memset(v,0,sizeof(v));memset(c,0,sizeof(c));
        if(n%493==0)assert(queue_glGetError()==i+1);
        if(n%823==0){
            GLuint name=0;queue_glGenBuffers(1,&name);assert(name>last_name);last_name=name;
        }
        if(n%407==0)submit_frame();
    }
    submit_frame();stop_queue();
    assert(received==complete&&!phase&&!queue_on&&tail==head);
    printf("stride=%u calls=%u swaps=%u blocks=%u\n",QUEUE_ALIGN,received*5,sent,head);
}
static unsigned compressed_calls;
static void compressed(GLenum t,GLint l,GLenum code,GLsizei w,GLsizei h,GLint b,GLsizei n,const void *p){
    unsigned j=compressed_calls++;
    assert(t==GL_TEXTURE_2D&&l==0&&!b&&w==h);
    assert(code==BC_RGB+(j&3u)&&w==(1<<(j%10)));
    assert(n==(int)block_size(code,w,h));
    const uint8_t *s=p;
    assert(p);
    for(int i=0;i<n;i++)assert(s[i]==(uint8_t)(i+j));
}
static void compressed_test(void){
    api_glCompressedTexImage2D=compressed;
    uint8_t *buf=malloc(262144);assert(buf);
    start_queue();assert(queue_on);
    for(unsigned j=0;j<1117;j++){
        int dim=1<<(j%10);
        unsigned code=BC_RGB+(j&3u),bytes=block_size(code,dim,dim);
        assert(bytes&&bytes<=262144);
        for(unsigned i=0;i<bytes;i++)buf[i]=(uint8_t)(i+j);
        queue_glCompressedTexImage2D(GL_TEXTURE_2D,0,code,dim,dim,0,bytes,buf);
        memset(buf,0,bytes);
    }
    stop_queue();free(buf);
    assert(compressed_calls==1117&&!queue_on&&tail==head);
    puts("1117 compressed data lifetimes checked");
}
static void generate(unsigned type,GLsizei n,GLuint *a){
    assert(a&&n>0);
    for(int j=0;j<n;j++){
        a[j]=++created[type];assert(a[j]<sizeof(lifetime[0]));
    }
}
static void names_buf(GLsizei n,GLuint *a){generate(0,n,a);}
static void names_tex(GLsizei n,GLuint *a){generate(1,n,a);}
static void names_test(void){
    api_glGenBuffers=names_buf;api_glGenTextures=names_tex;
    checking=1;
    unsigned issued=0;
    for(unsigned j=0;j<30;j++){
        memset(lifetime,0,sizeof(lifetime));created[0]=created[1]=0;
        start_queue();assert(queue_on);
        unsigned count=j<8?1+j*NAME_BATCH:4093+j*109;
        for(unsigned k=0;k<count;k++){
            unsigned type=(k*371u+j*171u)%11u<7u;
            GLsizei n=k%199==13?3:1;
            GLuint v[3]={0};
            if(type)queue_glGenTextures(n,v);else queue_glGenBuffers(n,v);
            for(int i=0;i<n;i++){
                assert(v[i]&&v[i]<sizeof(lifetime[0])&&!lifetime[type][v[i]]);
                lifetime[type][v[i]]=1;
                issued++;
            }
        }
        stop_queue();
        for(int t=0;t<2;t++){
            for(unsigned i=1;i<=created[t];i++)assert(lifetime[t][i]);
            for(unsigned i=created[t]+1;i<sizeof(lifetime[0]);i++)assert(!lifetime[t][i]);
        }
    }
    checking=0;
    printf("Generated names: %u unique allocations, 30 queue lifetimes and clean returns\n",issued);
}
#ifdef GLES_PACKED_QUEUE
/* Exercise the generated paths as well as the shared cache. Calls are
 * executed asynchronously. A synchronous query observes all prior writes. */
static unsigned observed,used,program_edits;
static GLfloat transform[32];
static void keep_uniform(GLint loc,GLsizei n,const GLfloat *value){
    assert((loc==7||loc==1031||loc==-1)&&n>=1&&n<=2&&value);
    observed++;
}
static void keep_matrix(GLint loc,GLsizei n,GLboolean t,const GLfloat *value){
    assert(loc==7&&n==1&&t<=1&&value);
    observed++;
}
static void use_id(GLuint id){used=id;}
static void edit_id(GLuint id){assert(id>0);++program_edits;}
static void write_float(GLint loc,GLfloat v){assert(loc==9&&v==3.f);}
static void direct_float(GLuint id,GLint loc,GLfloat v){assert(id==3&&loc==9&&v==3.f);}
static GLenum observe_count(void){return observed;}
static void uniform_test(void){
    api_glUseProgram=use_id;api_glLinkProgram=api_glDeleteProgram=edit_id;
    api_glUniform4fv=api_glUniform3fv=keep_uniform;api_glUniformMatrix4fv=keep_matrix;
    api_glGetError=observe_count;api_glUniform1f=write_float;api_glProgramUniform1f=direct_float;
    for(unsigned pass=0;pass<2;pass++){
        start_queue();assert(queue_on);
        unsigned expected=observed;
        assert(!input_state.program&&!input_state.observed);
        queue_glUseProgram(3);
        #define VEC(L) queue_glUniform4fv((L),1,transform)
        #define CHECK(N) do{expected+=(N);assert(queue_glGetError()==expected);}while(0)
        VEC(7);VEC(7);CHECK(1);
        transform[0]=-0.f;VEC(7);VEC(7);CHECK(1);
        transform[0]=0.f;VEC(7);CHECK(1);
        VEC(1031);VEC(7);CHECK(2); /* hash alias */
        queue_glUniform3fv(7,1,transform);VEC(7);CHECK(2);
        queue_glUseProgram(5);VEC(7);VEC(7);queue_glUseProgram(3);VEC(7);CHECK(1);
        queue_glUniform4fv(7,2,transform);VEC(7);CHECK(2);
        queue_glUniform1f(9,3.f);VEC(7);CHECK(1);
        queue_glProgramUniform1f(3,9,3.f);VEC(7);CHECK(1);
        queue_glLinkProgram(3);VEC(7);CHECK(1);
        queue_glDeleteProgram(3);queue_glUseProgram(3);VEC(7);VEC(7);CHECK(1);
        queue_glUniformMatrix4fv(7,1,GL_FALSE,transform);
        queue_glUniformMatrix4fv(7,1,GL_FALSE,transform);
        queue_glUniformMatrix4fv(7,1,GL_TRUE,transform);
        queue_glUniformMatrix4fv(7,1,GL_FALSE,transform);CHECK(3);
        transform[15]=1.f;queue_glUniformMatrix4fv(7,1,GL_FALSE,transform);CHECK(1);
        transform[15]=0.f;VEC(-1);VEC(-1);CHECK(2);
        queue_glUseProgram(0);VEC(7);VEC(7);CHECK(2);
        queue_glUseProgram(MAX_PROGRAM);VEC(7);VEC(7);CHECK(2);
        queue_glUseProgram(3);input_state.epoch[3]=UINT32_MAX;
        VEC(7);VEC(7);CHECK(1);
        invalidate_input(3);VEC(7);CHECK(1);
        assert(input_state.epoch[3]==0&&input_state.removed==7&&used==3);
        stop_queue();
        assert(!queue_on&&tail==head&&!input_state.observed);
        #undef VEC
        #undef CHECK
    }
    assert(program_edits==4);
    puts("GLES uniforms: alias, arrays, exact bytes, relink, deletion, wrap and restart passed");
}
#endif
int main(void){
#ifdef GLES_PACKED_QUEUE
    uniform_test();
#endif
    names_test();
    compressed_test();
    exercise();exercise();
    assert(sent==2*((90000+406)/407+1));
    return 0;
}
