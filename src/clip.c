/* Conservative view-frustum test for the two unmodified GLES ports.
 * Only static indexed geometry with explicit world/view/projection matrices.
 * Unknown formats, invalidated data, animation and missing state use the driver.
 */
#include <GLES3/gl32.h>
#include <arm_neon.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_BUF=32768, MAX_PROG=256, SETS=8192, CACHE_LIMIT=10*1024*1024, QUERIES=192 };
typedef struct {
    unsigned char *data;
    uint32_t size,stamp;
} StaticData;
typedef struct {
    uint32_t vertex,index,count,first,offset,stride;
    float center[3],radius[3];
    uint16_t lowest,highest;
} Box;
typedef struct {
    int inspected,eligible,valid,dirty;
    GLint locations[3];
    float matrix[3][16];
#ifdef ENABLE_TILES
    float clip[16];
    int uniform_alpha,static_mesh,opaque;
#endif
    float32x4_t x,y,z,w,ax,ay,az;
} Transform;
static struct {
    StaticData buffer[MAX_BUF];
    Box cache[SETS][2];
    unsigned char replace[SETS];
    Transform transforms[MAX_PROG], *current;
    GLuint array,index,position,offset,stride;
    uint32_t serial,bytes;
    int enabled,active,mode,disable;
    FILE *log;
    unsigned long frame,draws,covered,outside,hits,misses,submitted,checked,errors;
    GLuint query[QUERIES];
    unsigned char pending[QUERIES];
    int head,budget;
} s;

static __typeof__(&glUseProgram) drv_use;
static __typeof__(&glDeleteProgram) drv_drop;
static __typeof__(&glLinkProgram) drv_link;
static __typeof__(&glBindBuffer) drv_bind;
static __typeof__(&glDeleteBuffers) drv_delete;
static __typeof__(&glBufferData) drv_data;
static __typeof__(&glBufferSubData) drv_sub;
static __typeof__(&glMapBufferRange) drv_map;
static __typeof__(&glCopyBufferSubData) drv_copy;
static __typeof__(&glBindVertexArray) drv_array;
static __typeof__(&glVertexAttribPointer) drv_attribute;
static __typeof__(&glEnableVertexAttribArray) drv_enable;
static __typeof__(&glDisableVertexAttribArray) drv_disable;
static __typeof__(&glUniformMatrix4fv) drv_matrix;
static __typeof__(&glDrawElements) drv_draw;
/* Both limits are available from scanning every index for the clip test. */
static inline void draw_known(const Box *b,GLenum mode,GLsizei n,GLenum type,const void *ptr) {
#ifdef VALID_RANGE
    if(b && !s.mode){glDrawRangeElements(mode,b->lowest,b->highest,n,type,ptr);return;}
#else
    (void)b;
#endif
    drv_draw(mode,n,type,ptr);
}
#ifdef ENABLE_MERGE
#include "merge.h"
#endif
#ifdef ENABLE_TILES
#include "tiles.h"
#endif
#ifdef ENABLE_OPAQUE
#include "opaque.h"
#endif

static GLuint bound(GLenum target) {
    return target==GL_ARRAY_BUFFER ? s.array : target==GL_ELEMENT_ARRAY_BUFFER ? s.index : 0;
}
static void discard(GLuint id) {
    if(id && id<MAX_BUF) {
        StaticData *b=&s.buffer[id];
        if(b->data) {
            s.bytes-=b->size;
            free(b->data);
            *b=(StaticData){0};
        }
    }
}
static void bind(GLenum target,GLuint id) {
    if(target==GL_ARRAY_BUFFER) s.array=id;
    if(target==GL_ELEMENT_ARRAY_BUFFER) s.index=id;
    drv_bind(target,id);
}
static void release(GLsizei n,const GLuint *ids) {
    for(int i=0;i<n;++i) {
        discard(ids[i]);
#ifdef STRIP_GROUPS
        for(int j=0;j<6;j++)if(shape.buffer[j]==ids[i])shape.buffer[j]=0;
#endif
        if(ids[i]==s.array) s.array=0;
        if(ids[i]==s.index) s.index=0;
        if(ids[i]==s.position) s.position=0;
    }
    drv_delete(n,ids);
}
static void store(GLenum target,GLsizeiptr n,const void *data,GLenum hint) {
    drv_data(target,n,data,hint);
    GLuint id=bound(target);
    if(!id || id>=MAX_BUF)return;
    discard(id);
    if(!data || hint!=GL_STATIC_DRAW || n<=0 || n>2097152 || n>CACHE_LIMIT-s.bytes) return;
    StaticData *b=&s.buffer[id];
    b->data=malloc(n);
    if(!b->data) return;
    memcpy(b->data,data,n);
    s.bytes+=n;
    b->size=n;
    if(++s.serial==0){
        memset(s.cache,0,sizeof(s.cache));++s.serial;
#ifdef STRIP_GROUPS
        strip_reset_cache();
#endif
    }
    b->stamp=s.serial;
}
static void modify(GLenum t,GLintptr o,GLsizeiptr n,const void *data) {
    discard(bound(t));
    drv_sub(t,o,n,data);
}
static void *map(GLenum t,GLintptr o,GLsizeiptr n,GLbitfield access) {
    if(access&GL_MAP_WRITE_BIT) {
        if(t!=GL_ARRAY_BUFFER && t!=GL_ELEMENT_ARRAY_BUFFER)s.disable=1;
        discard(bound(t));
    }
    return drv_map(t,o,n,access);
}
static void copy(GLenum src,GLenum dst,GLintptr a,GLintptr b,GLsizeiptr n) {
    if(dst!=GL_ARRAY_BUFFER && dst!=GL_ELEMENT_ARRAY_BUFFER)s.disable=1;
    discard(bound(dst));
    drv_copy(src,dst,a,b,n);
}
static void vertex_array(GLuint id) {
#ifdef STRIP_GROUPS
    shape=(StripFormat){.vao=id,.unsafe=shape.unsafe};
#endif
    s.position=s.index=s.enabled=0;
    drv_array(id);
}
static void attribute(GLuint i,GLint size,GLenum type,GLboolean norm,GLsizei stride,const void *p) {
    if(!i) {
        s.position=(size==3 && type==GL_FLOAT && !norm && stride>=0 && stride<512 &&
                    (uintptr_t)p<2097152) ? s.array:0;
        s.offset=(GLuint)(uintptr_t)p;
        s.stride=stride?stride:12;
    }
#ifdef STRIP_GROUPS
    strip_attribute(i,size,type,norm,stride,p);
#endif
    drv_attribute(i,size,type,norm,stride,p);
}
static void enable(GLuint i){
#ifdef STRIP_GROUPS
    if(i<6)shape.mask|=1u<<i;
#endif
    if(!i)s.enabled=1;
    drv_enable(i);
}
static void disable(GLuint i){
#ifdef STRIP_GROUPS
    if(i<6)shape.mask&=~(1u<<i);
#endif
    if(!i)s.enabled=0;
    drv_disable(i);
}
static void forget(GLuint id) {
#ifdef ENABLE_OPAQUE
    opaque_forget(id);
#endif
#ifdef ENABLE_MERGE
    merge_forget(id);
#endif
    if(id<MAX_PROG) {
        if(s.current==&s.transforms[id])s.current=NULL;
        memset(&s.transforms[id],0,sizeof(Transform));
    }
}
static void drop_program(GLuint id){forget(id); drv_drop(id);}
static void link_program(GLuint id){
    forget(id); drv_link(id);
#ifdef ENABLE_OPAQUE
    opaque_link(id);
#endif
#ifdef ENABLE_MERGE
    merge_link(id);
#endif
}
static void use(GLuint id) {
#ifdef ENABLE_OPAQUE
    opaque_use(id);
#endif
    drv_use(id);
#ifdef ENABLE_MERGE
    merge_use(id);
#endif
    s.current=NULL;
    if(!id || id>=MAX_PROG)return;
    Transform *p=&s.transforms[id];
    if(!p->inspected) {
        p->inspected=1;
        p->locations[0]=glGetUniformLocation(id,"u_world");
        p->locations[1]=glGetUniformLocation(id,"u_view");
        p->locations[2]=glGetUniformLocation(id,"u_proj");
        p->eligible=p->locations[0]>=0 && p->locations[1]>=0 && p->locations[2]>=0 &&
            glGetAttribLocation(id,"in_pos")==0 && glGetUniformLocation(id,"u_matColor")>=0 &&
            glGetUniformLocation(id,"u_surfProps")>=0 && glGetAttribLocation(id,"in_weights")<0 &&
            glGetUniformLocation(id,"u_boneMatrices[0]")<0;
#ifdef ENABLE_TILES
        p->uniform_alpha=glGetUniformLocation(id,"u_alphaRef");
        p->static_mesh=p->eligible && p->uniform_alpha>=0 && glGetAttribLocation(id,"in_color")==2 &&
            glGetAttribLocation(id,"in_normal")<0 && glGetAttribLocation(id,"in_tex0")==5 &&
            glGetUniformLocation(id,"tex1")<0 && glGetUniformLocation(id,"u_ambLight")>=0 &&
            glGetUniformLocation(id,"u_fogData")>=0 && glGetUniformLocation(id,"tex0")>=0;
#endif
    }
    if(p->eligible)s.current=p;
}
static void update(GLint loc,GLsizei n,GLboolean transpose,const GLfloat *v) {
    drv_matrix(loc,n,transpose,v);
    Transform *p=s.current;
    if(!p || loc<0) return;
    for(int i=0;i<3;++i) if(p->locations[i]==loc) {
        p->dirty=1;
        p->valid&=~(1<<i);
        if(n==1 && !transpose && v) {
            memcpy(p->matrix[i],v,64);
            p->valid|=1<<i;
        }
        return;
    }
}
static void multiply(float *restrict out,const float *restrict a,const float *restrict b) {
    for(int i=0;i<4;++i) {
        float32x4_t r=vmulq_n_f32(vld1q_f32(a),b[4*i]);
        for(int k=1;k<4;++k)r=vfmaq_n_f32(r,vld1q_f32(a+4*k),b[4*i+k]);
        vst1q_f32(out+4*i,r);
    }
}
static inline float32x4_t sides(const float *v) {
    return (float32x4_t){v[3]+v[0],v[3]-v[0],v[3]+v[1],v[3]-v[1]};
}
static void planes(Transform *p) {
    float mv[16],m[16];
    multiply(mv,p->matrix[1],p->matrix[0]);
    multiply(m,p->matrix[2],mv);
#ifdef ENABLE_TILES
    memcpy(p->clip,m,sizeof(m));
#endif
    p->x=sides(m);p->y=sides(m+4);p->z=sides(m+8);
    p->ax=vabsq_f32(p->x);p->ay=vabsq_f32(p->y);p->az=vabsq_f32(p->z);
    p->w=vaddq_f32(sides(m+12),vdupq_n_f32(0.25f));
    p->dirty=0;
}
static int beyond(const Box *box,Transform *p) {
    if(p->dirty)planes(p);
    float32x4_t d=vfmaq_n_f32(p->w,p->x,box->center[0]);
    float32x4_t r=vmulq_n_f32(p->ax,box->radius[0]);
    d=vfmaq_n_f32(d,p->y,box->center[1]);
    r=vfmaq_n_f32(r,p->ay,box->radius[1]);
    d=vfmaq_n_f32(d,p->z,box->center[2]);
    r=vfmaq_n_f32(r,p->az,box->radius[2]);
    /* Each lane is the maximum over the padded box for one clip half-space. */
    return vminvq_f32(vaddq_f32(d,r))<0.f;
}
static Box *build(Box *box,const StaticData *v,const StaticData *i,unsigned first,unsigned count) {
    if(first+2*count>i->size)return NULL;
    float lo[3]={1e6,1e6,1e6},hi[3]={-1e6,-1e6,-1e6};
    uint16_t smallest=65535,biggest=0;
    for(unsigned j=0;j<count;++j) {
        uint16_t k;
        memcpy(&k,i->data+first+2*j,2);
        uint32_t start=s.offset+k*s.stride;
        if(start+12>v->size || k==65535)return NULL;
        if(k<smallest)smallest=k;
        if(k>biggest)biggest=k;
        float xyz[3];
        memcpy(xyz,v->data+start,12);
        for(int a=0;a<3;++a) {
            if(!(fabsf(xyz[a])<1e5f))return NULL;
            if(xyz[a]<lo[a])lo[a]=xyz[a];
            if(xyz[a]>hi[a])hi[a]=xyz[a];
        }
    }
    for(int a=0;a<3;++a) {
        box->center[a]=.5f*(hi[a]+lo[a]);
        box->radius[a]=.5f*(hi[a]-lo[a])+.5f;
    }
    box->vertex=v->stamp;box->index=i->stamp;box->first=first;box->count=count;
    box->stride=s.stride;box->offset=s.offset;box->lowest=smallest;box->highest=biggest;
    return box;
}
static Box *bounds(GLenum m,GLsizei n,GLenum type,uintptr_t first) {
    if(!s.active || s.disable || !s.current || s.current->valid!=7 || !s.enabled ||
       (m!=GL_TRIANGLES && m!=GL_TRIANGLE_STRIP) || type!=GL_UNSIGNED_SHORT ||
       n<3 || n>262144 || first>2097152 || first%2 ||
       !s.position || !s.index || s.index>=MAX_BUF || s.position>=MAX_BUF)return NULL;
    const StaticData *v=&s.buffer[s.position],*i=&s.buffer[s.index];
    if(!v->data || !i->data)return NULL;
    unsigned h=((i->stamp*2654435761u)^((uint32_t)first*671903u))>>19;
    for(int way=0;way<2;way++) {
        Box *box=&s.cache[h][way];
        if(box->vertex==v->stamp && box->index==i->stamp && box->first==first &&
           box->count==(unsigned)n && box->offset==s.offset && box->stride==s.stride) {
            ++s.hits;return box;
        }
    }
    ++s.misses;
    s.replace[h]^=1;
    return build(&s.cache[h][s.replace[h]],v,i,first,n);
}
#ifdef OBSERVE_STATE
#include "focus.h"
#endif
static void draw(GLenum m,GLsizei n,GLenum type,const void *ptr) {
    ++s.draws;
    Box *b=bounds(m,n,type,(uintptr_t)ptr);
    if(b) {
        ++s.covered;
        if(beyond(b,s.current)) {
            ++s.outside;
            if(s.mode!=1) return;
            if(s.budget>0 && !s.pending[s.head] && (s.outside+s.frame)%5==0) {
                if(!s.query[0])glGenQueries(QUERIES,s.query);
                glBeginQuery(GL_ANY_SAMPLES_PASSED,s.query[s.head]);
                drv_draw(m,n,type,ptr);
                glEndQuery(GL_ANY_SAMPLES_PASSED);
                s.pending[s.head]=1;
                s.head=(s.head+1)%QUERIES;
                --s.budget;++s.submitted;
                return;
            }
        } else if(s.mode==2) {
            glDrawRangeElements(m,b->lowest,b->highest,n,type,ptr);
            return;
        }
    }
#ifdef ENABLE_TILES
    if(b && tile_draw(b,m,n,type,ptr))return;
#endif
#ifdef ENABLE_OPAQUE
    if(opaque_draw(b,m,n,type,ptr))return;
#endif
#ifdef ENABLE_MERGE
    if(merge_draw(b,m,n,type,ptr))return;
#endif
#ifdef OBSERVE_STATE
    focus_draw(b,m,n,type,ptr);
#else
    draw_known(b,m,n,type,ptr);
#endif
}
#ifdef ENABLE_OPAQUE
/* Deferred draws depend on the queue's ordering barriers. */
void clip_basic(void) { opq.active=0; }
#endif
void clip_start(void) {
    s.active=1;
#ifdef ENABLE_OPAQUE
    opaque_start();
#endif
#ifdef ENABLE_TILES
    tile_start();
#endif
#ifdef ENABLE_MERGE
    merge_start();
#endif
    if(getenv("GTA_MEASURE")) {
        const char *choice=getenv("GTA_CLIP_TEST");
        s.mode=choice&&!strcmp(choice,"audit")?1:choice&&!strcmp(choice,"range")?2:0;
        s.log=fopen("clip.csv","wx");
        if(s.log)fprintf(s.log,"frame,draws,eligible,outside,hits,misses,bytes,queries,checked,errors,disabled\n");
        fprintf(stderr,"GTA clip mode %d\n",s.mode);
    }
}
void clip_frame(void) {
#ifdef ENABLE_OPAQUE
    opaque_frame();
#endif
#ifdef ENABLE_TILES
    tile_frame();
#endif
#ifdef ENABLE_MERGE
    merge_frame();
#endif
#ifdef OBSERVE_STATE
    focus_frame();
#endif
    if(!s.log)return;
    if(s.mode==1 && s.query[0]) for(int i=0;i<QUERIES;++i) if(s.pending[i]) {
        GLuint ready=0;
        glGetQueryObjectuiv(s.query[i],GL_QUERY_RESULT_AVAILABLE,&ready);
        if(!ready)continue;
        GLuint result=0;
        glGetQueryObjectuiv(s.query[i],GL_QUERY_RESULT,&result);
        ++s.checked;
        if(result)++s.errors;
        s.pending[i]=0;
    }
    fprintf(s.log,"%lu,%lu,%lu,%lu,%lu,%lu,%u,%lu,%lu,%lu,%d\n",s.frame,
        s.draws,s.covered,s.outside,s.hits,s.misses,s.bytes,s.submitted,s.checked,s.errors,s.disable);
    ++s.frame;
    s.budget=24;
    s.draws=s.covered=s.outside=s.hits=s.misses=0;
}
void clip_stop(void) {
#ifdef ENABLE_OPAQUE
    opaque_stop();
#endif
#ifdef ENABLE_TILES
    tile_stop();
#endif
#ifdef ENABLE_MERGE
    merge_stop();
#endif
#ifdef OBSERVE_STATE
    if(focus.log)fclose(focus.log);
#endif
    if(s.log)fclose(s.log);
    for(unsigned i=1;i<MAX_BUF;++i)free(s.buffer[i].data);
    memset(&s,0,sizeof(s));
}
void *clip_proc(const char *name,void *p) {
    if(!p)return NULL;
#ifdef ENABLE_TILES
    p=tile_proc(name,p);
#endif
#ifdef OBSERVE_STATE
    p=focus_proc(name,p);
#endif
#define H(n,a,b) if(!strcmp(name,#n)){a=p;return b;}
#ifdef ENABLE_OPAQUE
    H(glUniform4fv,o_vec,opaque_vec)
#endif
#ifdef ENABLE_JOIN
    H(glBindTexture,j_texture,join_tex)
#endif
#ifdef ENABLE_MERGE
    H(glBindTexture,drv_texture,merge_texture)
#endif
    H(glUseProgram,drv_use,use)
    H(glDeleteProgram,drv_drop,drop_program)
    H(glLinkProgram,drv_link,link_program)
    H(glBindBuffer,drv_bind,bind)
    H(glDeleteBuffers,drv_delete,release)
    H(glBufferData,drv_data,store)
    H(glBufferSubData,drv_sub,modify)
    H(glMapBufferRange,drv_map,map)
    H(glCopyBufferSubData,drv_copy,copy)
    H(glBindVertexArray,drv_array,vertex_array)
    H(glVertexAttribPointer,drv_attribute,attribute)
    H(glEnableVertexAttribArray,drv_enable,enable)
    H(glDisableVertexAttribArray,drv_disable,disable)
    H(glUniformMatrix4fv,drv_matrix,update)
    H(glDrawElements,drv_draw,draw)
#undef H
    return p;
}
