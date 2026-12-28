/* Combine consecutive material changes only inside the existing alpha-off
 * program. Its alternate sampler locations are outside the game's used units. */
#include "group_shaders.h"
#ifdef WIDER_GROUPS
#ifdef STRIP_GROUPS
#error "Wider groups only accept disjoint triangle lists"
#endif
enum { JOIN_SIZE=8, JOIN_UNIFORMS=9 };
#else
enum { JOIN_SIZE=4, JOIN_UNIFORMS=4 };
#endif
static struct {
    unsigned armed,enabled,unit,frame,groups,saved,plain,limit,slot,indices;
    GLuint texture[JOIN_SIZE],waiting;
    unsigned min[JOIN_SIZE],last,length[JOIN_SIZE],audit_serial;
    unsigned cutout,cutout_serial;
    uintptr_t first,off[JOIN_SIZE];
    GLenum mode;
    FILE *log,*audit;
} join;
/* In a diagnostic run use 8-frame ABBA blocks. Each frame uses exactly
 * one path. Flip only after the frame's final draw has been submitted. */
#ifdef STRIP_BENCH
static inline int joined_path(void) { return ((join.frame / 8u + 1u) & 2u)!=0; }
#else
static inline int joined_path(void) { return 1; }
#endif
static void join_compare(GLint fb);
#ifdef SELECT_GROUPS
extern int gta_use_groups(void);
#else
static int gta_use_groups(void) {return 1;}
#endif
static __typeof__(&glBindTexture) j_texture;
#ifdef STRIP_GROUPS
#include "strip.h"
#endif
#ifdef STRIP_LOD
#include "strip_sampling.h"
#endif
static int join_create(GLuint extra,const GLuint *ids){
    GLint units=0;
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS,&units);
    if(units<7+JOIN_SIZE)return 0;
    for(int k=0;k<2;++k){
        GLint type=0;
        glGetShaderiv(ids[k],GL_SHADER_TYPE,&type);
        GLuint item=merge_compile(ids[k],type);
        if(!item)return 0;
        glAttachShader(extra,item);
        glDeleteShader(item);
    }
    return 1;
}
static int join_ready(GLuint p){
    int valid=glGetUniformLocation(p,"davos_split")==30 &&
        glGetUniformLocation(p,"davos_s1")==31 && glGetUniformLocation(p,"davos_s2")==32 &&
        glGetUniformLocation(p,"davos_s3")==33;
    GLint unit=-1;
    if(valid)for(int k=0;k<3;k++) {
        glGetUniformiv(p,31+k,&unit);if(unit!=k+8)valid=0;
    }
#ifdef WIDER_GROUPS
    if(glGetUniformLocation(p,"davos_hi")!=34)valid=0;
    if(valid)for(int k=4;k<=7;k++) {
        char name[]="davos_s4";
        name[7]=(char)('0'+k);
        if(glGetUniformLocation(p,name)!=31+k)return 0;
        glGetUniformiv(p,31+k,&unit);
        if(unit!=k+7)return 0;
    }
#endif
    return valid;
}
void join_flush(void) {
    if(!join.slot)return;
#ifdef STRIP_GROUPS
    StripItem *group=NULL;
    if(join.mode==GL_TRIANGLE_STRIP && join.slot>1) {
        group=strip_lookup();
        if(!group) {
            ++strip.fail;
            if(!join.plain){glUniform3i(30,65536,65536,65536);join.plain=1;}
            for(unsigned k=0;k<join.slot;++k){
                if(k)j_texture(GL_TEXTURE_2D,join.texture[k]);
                drv_draw(join.mode,join.length[k],GL_UNSIGNED_SHORT,(void*)join.off[k]);
            }
            if(join.waiting)j_texture(GL_TEXTURE_2D,join.waiting);
            join.slot=join.waiting=0;
            return;
        }
        ++strip.total;
        strip.saved+=join.slot-1;
        memcpy(join.min,group->split,sizeof(join.min));
    }
#endif
    if(join.slot>1){
        for(unsigned i=1;i<join.slot;++i) {
            glActiveTexture(GL_TEXTURE0+7+i);
            j_texture(GL_TEXTURE_2D,join.texture[i]);
        }
        glActiveTexture(GL_TEXTURE0);
        glUniform3i(30,join.min[1],join.slot>=3?join.min[2]:65536,join.slot>=4?join.min[3]:65536);
#ifdef WIDER_GROUPS
        glUniform4i(34,join.slot>=5?join.min[4]:65536,join.slot>=6?join.min[5]:65536,
            join.slot>=7?join.min[6]:65536,join.slot>=8?join.min[7]:65536);
#endif
        ++join.groups;
        join.saved+=join.slot-1;
        join.plain=0;
    } else if(!join.plain) {
        glUniform3i(30,65536,65536,65536);
#ifdef WIDER_GROUPS
        glUniform4i(34,65536,65536,65536,65536);
#endif
        join.plain=1;
    }
    GLint fb=0;
#ifdef STRIP_LIST
    int sample=join.audit && join.slot>1 && (++join.audit_serial%173)==9;
#else
    int sample=join.audit && (++join.audit_serial%883)==9;
#endif
    if(join.audit && join.cutout && join.slot>1 && ++join.cutout_serial%71==9)sample=1;
    int test=sample && mirror_copy(&fb);
    if(test) {
        GLint tex=0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&tex);
        join.texture[0]=tex;
    }
#ifdef STRIP_GROUPS
    if(group) {
        glBindVertexArray(group->vao);
#ifdef STRIP_LIST
        glDrawRangeElements(GL_TRIANGLES,0,group->vertices-1,group->count,
            GL_UNSIGNED_SHORT,(const void*)(uintptr_t)group->byte_offset);
#else
        drv_draw(GL_TRIANGLE_STRIP,group->count,GL_UNSIGNED_SHORT,(void*)(uintptr_t)group->byte_offset);
#endif
        glBindVertexArray(shape.vao);
    }else
#endif
#ifdef VALID_RANGE
    glDrawRangeElements(join.mode,join.min[0],join.last,join.indices,GL_UNSIGNED_SHORT,(const void*)join.first);
#else
    drv_draw(join.mode,join.indices,GL_UNSIGNED_SHORT,(const void*)join.first);
#endif
    if(test)join_compare(fb);
    if(join.waiting)j_texture(GL_TEXTURE_2D,join.waiting);
    else if(join.slot>1)j_texture(GL_TEXTURE_2D,join.texture[join.slot-1]);
    join.slot=join.waiting=0;
}
static void join_tex(GLenum target,GLuint id) {
#ifdef STRIP_LOD
    if(join.armed && join.unit==GL_TEXTURE0 && target==GL_TEXTURE_2D){
        single.current=id;
        if(joined_path() && !single.disabled && id && id<sizeof(single.state) && !single.state[id]){
            join_flush();
            j_texture(target,id);
            sample_state(id);
            return;
        }
    }
#endif
    if(join.slot && id && !join.waiting && target==GL_TEXTURE_2D){
        join.waiting=id;
        return;
    }
    join_flush();j_texture(target,id);
}
void join_unit(GLenum u) {
    join.unit=u;
    if(u>=GL_TEXTURE8 && u<GL_TEXTURE7+JOIN_SIZE)join.enabled=0;
}
static void join_start(void){
    GLint unit=0;
    glGetIntegerv(GL_ACTIVE_TEXTURE,&unit);
#ifdef STRIP_GROUPS
    strip_start();
#endif
#ifdef STRIP_LOD
    sample_start();
#endif
    join.armed=join.enabled=1;
    join_unit(unit);
    for(int i=0;i<JOIN_SIZE-1;++i) {
        GLint current=0;
        glActiveTexture(GL_TEXTURE8+i);
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&current);
        if(current)join.enabled=0;
    }
    glActiveTexture(unit);
    if(getenv("GTA_MEASURE"))join.log=fopen("joined.csv","wx");
    if(join.log)fprintf(join.log,"frame,groups,saved,enabled\n");
    if(join.log && getenv("GTA_GROUP_VERIFY")) {
        join.audit=fopen("group-rgba.csv","wx");
        if(join.audit)fprintf(join.audit,"frame,group,indices,passed,changed,error,alpha\n");
    }
}
static int join_queue(const Box *b,GLenum m,GLsizei n,GLenum type,const void *ptr) {
    int accepted=m==GL_TRIANGLES && n%3==0;
#ifdef STRIP_GROUPS
    strip_observe(m,n);
    if(m==GL_TRIANGLE_STRIP && n>=3 && n<=4096 && strip_possible())accepted=1;
#endif
#ifdef STRIP_LOD
    if(!sample_eligible())accepted=0;
#endif
    if(!join.enabled || !b || !accepted || type!=GL_UNSIGNED_SHORT || join.unit!=GL_TEXTURE0) {
        join_flush();
        if(!join.plain){
            glUniform3i(30,65536,65536,65536);
#ifdef WIDER_GROUPS
            glUniform4i(34,65536,65536,65536,65536);
#endif
            join.plain=1;
        }
        return 0;
    }
    if(join.slot && (!join.waiting || join.slot==JOIN_SIZE || m!=join.mode || (m==GL_TRIANGLES &&
            (join.first+2*join.indices!=(uintptr_t)ptr || b->lowest<=join.last))))join_flush();
    if(!join.slot){
        join.mode=m;
        join.first=(uintptr_t)ptr;
        join.indices=0;
    } else join.texture[join.slot]=join.waiting;
    join.waiting=0;
    join.off[join.slot]=(uintptr_t)ptr;
    join.length[join.slot]=n;
    join.min[join.slot]=b->lowest;
    join.last=b->highest;
    ++join.slot;join.indices+=n;
    return 1;
}
static void join_frame(void) {
    join_flush();
#ifdef STRIP_GROUPS
    strip_frame();
#endif
    if(join.log)fprintf(join.log,"%u,%u,%u,%u\n",join.frame++,join.groups,join.saved,join.enabled);
    join.groups=join.saved=0;
}
static void join_end(void) {
    join_flush();
#ifdef STRIP_GROUPS
    strip_end();
#endif
#ifdef STRIP_LOD
    if(join.log)fprintf(stderr,"GTA base level %u of %u disabled=%u\n",single.good,single.checked,single.disabled);
#endif
    if(join.log)fclose(join.log);
    if(join.audit)fclose(join.audit);
    memset(&join,0,sizeof(join));
}
