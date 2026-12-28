/* Use the existing opaque pipeline for static geometry only while the alpha
 * test is disabled. Check the linked declarations and the matching shader
 * pair before use. A private program keeps all original states independent. */
#include "mirror.h"
#ifdef ENABLE_JOIN
#include "join.h"
#endif
enum { OPA_LIMIT=24 };
typedef struct {
    GLuint base,extra,cutout;
#ifdef STRIP_BENCH
    GLuint control;
#endif
    GLint alpha;
    GLenum types[OPA_LIMIT];
    unsigned valid,solid;
    char *vertex,*fragment;
} OpaqueProgram;
static struct {
    OpaqueProgram map[MAX_PROG],*choice;
    GLuint alt;
    int active;
    unsigned frame,covered,changes,eligible,serial;
    FILE *log,*audit;
} opq;
static __typeof__(&glUniform4fv) o_vec;
static void opaque_sync(const OpaqueProgram *p,unsigned from,unsigned to) {
    GLfloat x[16];
    glUseProgram(to);
    for(unsigned mask=p->valid;mask;mask&=mask-1) {
        int k=__builtin_ctz(mask);
        if(p->types[k]==GL_SAMPLER_2D) {
            GLint unit=0;
            glGetUniformiv(from,k,&unit);glUniform1i(k,unit);continue;
        }
        glGetUniformfv(from,k,x);
        switch(p->types[k]) {
            case GL_FLOAT_MAT4:glUniformMatrix4fv(k,1,GL_FALSE,x);break;
            case GL_FLOAT_VEC4:glUniform4fv(k,1,x);break;
            case GL_FLOAT_VEC3:glUniform3fv(k,1,x);break;
        }
    }
    ++opq.changes;
}
#ifdef ENABLE_JOIN
/* Against an independent depth/color copy, replay the original material
 * sequence with the original alpha-test program and all original samplers. */
static void join_compare(GLint fb) {
    const size_t count=640*480;
    uint32_t *pixels=malloc(2*count*sizeof(*pixels));
    if(pixels)glReadPixels(0,0,640,480,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    glBindFramebuffer(GL_FRAMEBUFFER,shadow.mirror);
    opaque_sync(opq.choice,opq.alt,opq.choice->base);
    GLuint q=0,passed=0;
    glGenQueries(1,&q);
    glBeginQuery(GL_ANY_SAMPLES_PASSED,q);
    for(unsigned i=0;i<join.slot;++i) {
        j_texture(GL_TEXTURE_2D,join.texture[i]);
        drv_draw(join.mode,join.length[i],GL_UNSIGNED_SHORT,(void*)join.off[i]);
    }
    glEndQuery(GL_ANY_SAMPLES_PASSED);
    glUseProgram(opq.alt);
    j_texture(GL_TEXTURE_2D,join.texture[0]);
    int changed=-1;
    if(pixels) {
        glReadPixels(0,0,640,480,GL_RGBA,GL_UNSIGNED_BYTE,pixels+count);
        changed=0;
        for(size_t i=0;i<count;++i)changed+=(pixels[i]!=pixels[i+count]);
        free(pixels);
    }
    glBindFramebuffer(GL_FRAMEBUFFER,fb);
    glGetQueryObjectuiv(q,GL_QUERY_RESULT,&passed);
    glDeleteQueries(1,&q);
    fprintf(join.audit,"%u,%u,%u,%u,%d,%u,%u\n",opq.frame,join.slot,join.indices,passed,changed,glGetError(),
            opq.alt==opq.choice->cutout);
}
#endif
void opaque_restore(void) {
#ifdef ENABLE_JOIN
    join_flush();
#endif
    if(!opq.alt)return;
    opaque_sync(opq.choice,opq.alt,opq.choice->base);
    opq.alt=0;
}
static void opaque_use(GLuint id) {
    opaque_restore();
    opq.choice=id<MAX_PROG && opq.map[id].base?&opq.map[id]:NULL;
}
static void opaque_forget(GLuint id) {
    if(!id||id>=MAX_PROG)return;
    OpaqueProgram *p=&opq.map[id];
    if(opq.choice==p)opaque_use(0);
#ifdef STRIP_BENCH
    if(p->control)glDeleteProgram(p->control);
#endif
    if(p->extra)glDeleteProgram(p->extra);
    if(p->cutout)glDeleteProgram(p->cutout);
    free(p->vertex);free(p->fragment);
    *p=(OpaqueProgram){0};
}
static char *opaque_text(GLuint shader) {
    GLint len=0;
    glGetShaderiv(shader,GL_SHADER_SOURCE_LENGTH,&len);
    if(len<1||len>20000)return NULL;
    char *src=calloc(1,len+1);
    if(src)glGetShaderSource(shader,len,NULL,src);
    return src;
}
static int opaque_pair(const char *orig,const char *other) {
    const char *a=orig,*b=other;
    while(*a && *b && *a==*b){++a;++b;}
    while(a>orig && a[-1]!='\n'){--a;--b;}
    const char *e=strchr(b,'\n');
    if(!e || strncmp(b,"#define ",8) || e-b>80)return 0;
    const char *flag=strstr(b,"ALPHA");
    return flag && flag<e && !strcmp(a,e+1);
}
static int opaque_match(OpaqueProgram *q,GLuint second,int added) {
    GLint n=0,k=0;
    glGetProgramiv(q->base,GL_ACTIVE_UNIFORMS,&n);
    glGetProgramiv(second,GL_ACTIVE_UNIFORMS,&k);
    k-=added;
    if(n<4 || n>OPA_LIMIT || n!=k+1 || glGetUniformLocation(second,"u_alphaRef")!=-1)return 0;
    q->valid=0;
    for(int i=0;i<n;++i) {
        char name[128]={0};
        GLint count=0;GLenum type=0;
        glGetActiveUniform(q->base,i,sizeof(name),NULL,&count,&type,name);
        GLint loc=glGetUniformLocation(q->base,name);
        if(count!=1 || loc>=OPA_LIMIT || loc<0)return 0;
        if(loc==q->alpha) {
            if(type!=GL_FLOAT_VEC4)return 0;
            continue;
        }
        if(glGetUniformLocation(second,name)!=loc ||
           !(type==GL_FLOAT_VEC4 || type==GL_FLOAT_VEC3 || type==GL_FLOAT_MAT4 || type==GL_SAMPLER_2D))return 0;
        q->types[loc]=type;q->valid|=1u<<loc;
    }
    return __builtin_popcount(q->valid)==k;
}
#ifdef GROUP_ALPHA
static GLuint cutout_link(GLuint id,GLuint *ids) {
    GLuint alt=glCreateProgram();
    if(!alt)return 0;
    GLint ok=0,base=0,built=0;
    if(join_create(alt,ids)) {
        glBindAttribLocation(alt,0,"in_pos");glBindAttribLocation(alt,2,"in_color");
        glBindAttribLocation(alt,5,"in_tex0");
        glLinkProgram(alt);
        glGetProgramiv(alt,GL_LINK_STATUS,&ok);
    }
    if(ok && join_ready(alt) && glGetAttribLocation(alt,"in_pos")==0 &&
       glGetAttribLocation(alt,"in_color")==2 && glGetAttribLocation(alt,"in_tex0")==5) {
        glGetProgramiv(id,GL_ACTIVE_UNIFORMS,&base);
        glGetProgramiv(alt,GL_ACTIVE_UNIFORMS,&built);
        if(base>0 && base<=OPA_LIMIT && built==base+JOIN_UNIFORMS){
            int n=0;
            for(;n<base;n++) {
                GLuint index=0;GLenum type=0;
                char name[128]={0};GLint count=0,other=0;
                glGetActiveUniform(id,n,sizeof(name),NULL,&count,&type,name);
                const GLchar *addr=name;
                glGetUniformIndices(alt,1,&addr,&index);
                if(index==GL_INVALID_INDEX || count!=1 ||
                   glGetUniformLocation(id,name)!=glGetUniformLocation(alt,name))break;
                glGetActiveUniformsiv(alt,1,&index,GL_UNIFORM_TYPE,&other);
                if((GLenum)other!=type)break;
            }
            if(n==base)return alt;
        }
    }
    glDeleteProgram(alt);
    return 0;
}
#endif
static void opaque_link(GLuint id) {
    if(!id||id>=MAX_PROG)return;
    GLint ok=0,n=0;
    glGetProgramiv(id,GL_LINK_STATUS,&ok);
    glGetProgramiv(id,GL_ACTIVE_ATTRIBUTES,&n);
    if(!ok || n!=3 || glGetAttribLocation(id,"in_pos")!=0 ||
       glGetAttribLocation(id,"in_color")!=2 || glGetAttribLocation(id,"in_tex0")!=5 ||
       glGetUniformLocation(id,"u_world")<0 || glGetUniformLocation(id,"u_matColor")<0 ||
       glGetUniformLocation(id,"u_surfProps")<0 || glGetUniformLocation(id,"tex0")<0 ||
       glGetUniformLocation(id,"tex1")>=0)return;
    glGetProgramiv(id,GL_ATTACHED_SHADERS,&n);
    if(n!=2)return;
    GLuint ids[2];GLint type=0;
    glGetAttachedShaders(id,2,NULL,ids);
    glGetShaderiv(ids[0],GL_SHADER_TYPE,&type);
    char *vert=opaque_text(ids[type==GL_VERTEX_SHADER?0:1]);
    char *frag=opaque_text(ids[type==GL_VERTEX_SHADER?1:0]);
    if(!vert || !frag){free(vert);free(frag);return;}
    GLint alpha=glGetUniformLocation(id,"u_alphaRef");
    if(alpha>=0) {
        opq.map[id]=(OpaqueProgram){.base=id,.vertex=vert,.fragment=frag,.alpha=alpha};
#ifdef GROUP_ALPHA
        if(gta_use_groups())opq.map[id].cutout=cutout_link(id,ids);
#endif
        return;
    }
    for(int i=1;i<MAX_PROG;++i) {
        OpaqueProgram *p=&opq.map[i];
        if(!p->base||p->extra||!p->vertex||!p->fragment)continue;
        int common=!strcmp(p->vertex,vert),paired=opaque_pair(p->fragment,frag);
        if(getenv("GTA_MEASURE"))
            fprintf(stderr,"GTA solid candidate %u %u matching %d %d\n",p->base,id,common,paired);
        if(!common || !paired || !opaque_match(p,id,0))continue;
        GLuint alt=glCreateProgram();
        if(!alt)break;
        int extra=0;
#ifdef ENABLE_JOIN
        if(gta_use_groups()){
            if(!join_create(alt,ids)){glDeleteProgram(alt);break;}
            extra=JOIN_UNIFORMS;
        }else
#endif
        {glAttachShader(alt,ids[0]);glAttachShader(alt,ids[1]);}
        glBindAttribLocation(alt,0,"in_pos");glBindAttribLocation(alt,2,"in_color");
        glBindAttribLocation(alt,5,"in_tex0");
        glLinkProgram(alt);
        glGetProgramiv(alt,GL_LINK_STATUS,&ok);
        if(!ok || glGetAttribLocation(alt,"in_pos")!=0 || glGetAttribLocation(alt,"in_color")!=2 ||
           glGetAttribLocation(alt,"in_tex0")!=5 || !opaque_match(p,alt,extra)
#ifdef ENABLE_JOIN
           || (extra && !join_ready(alt))
#endif
          ) {
            glDeleteProgram(alt);continue;
        }
#ifdef STRIP_BENCH
        GLuint control=glCreateProgram();
        if(!control){glDeleteProgram(alt);break;}
        glAttachShader(control,ids[0]);glAttachShader(control,ids[1]);
        glBindAttribLocation(control,0,"in_pos");glBindAttribLocation(control,2,"in_color");
        glBindAttribLocation(control,5,"in_tex0");
        glLinkProgram(control);
        glGetProgramiv(control,GL_LINK_STATUS,&ok);
        if(!ok || glGetAttribLocation(control,"in_pos")!=0 || glGetAttribLocation(control,"in_color")!=2 ||
                glGetAttribLocation(control,"in_tex0")!=5 || !opaque_match(p,control,0)){
            glDeleteProgram(control);glDeleteProgram(alt);break;
        }
        p->control=control;
        fprintf(stderr,"GTA strip ABBA control ready for %d\n",i);
#endif
        p->extra=alt;
#ifdef GROUP_ALPHA
        if(getenv("GTA_MEASURE") && p->cutout)fprintf(stderr,"GTA cutout ready for %d\n",i);
#endif
        free(p->vertex);p->vertex=NULL;free(p->fragment);p->fragment=NULL;
        if(getenv("GTA_MEASURE"))fprintf(stderr,"GTA solid path ready for %d\n",i);
        break;
    }
    free(vert);free(frag);
}
static void opaque_vec(GLint loc,GLsizei n,const GLfloat *v) {
    if(opq.choice && loc==opq.choice->alpha) {
        opaque_restore();
        opq.choice->solid=n==1 && v && v[0]==-1000.f && v[1]==1000.f;
    }
    o_vec(loc,n,v);
}
static void opaque_compare(GLint fb,GLenum m,GLsizei n,GLenum type,const void *ptr) {
    /* The alternate draw has just completed. Draw the same primitives
     * using the stock program against an independent copy of the scene. */
    opaque_restore();
    size_t count=640*480;
    uint32_t *pixels=malloc(2*count*sizeof(*pixels));
    if(pixels)glReadPixels(0,0,640,480,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    glBindFramebuffer(GL_FRAMEBUFFER,shadow.mirror);
    GLuint q=0,passed=0;
    glGenQueries(1,&q);
    glBeginQuery(GL_ANY_SAMPLES_PASSED,q);
    drv_draw(m,n,type,ptr);
    glEndQuery(GL_ANY_SAMPLES_PASSED);
    GLint changed=-1;
    if(pixels) {
        glReadPixels(0,0,640,480,GL_RGBA,GL_UNSIGNED_BYTE,pixels+count);
        changed=0;
        for(size_t i=0;i<count;++i)changed+=pixels[i]!=pixels[i+count];
        free(pixels);
    }
    glBindFramebuffer(GL_FRAMEBUFFER,fb);
    glGetQueryObjectuiv(q,GL_QUERY_RESULT,&passed);
    glDeleteQueries(1,&q);
    fprintf(opq.audit,"%u,%d,%u,%d,%u\n",opq.frame,n,passed,changed,glGetError());
}
static int opaque_draw(const Box *b,GLenum m,GLsizei n,GLenum type,const void *ptr) {
    if(opq.choice)++opq.eligible;
    if(!b || !opq.active || !opq.choice || !opq.choice->extra || s.mode ||
#ifdef STRIP_BENCH
       (!opq.choice->solid && !joined_path()) ||
#endif
       (!opq.choice->solid && !opq.choice->cutout)) {
        opaque_restore();return 0;
    }
    if(!opq.alt) {
        opq.alt=opq.choice->solid?opq.choice->extra:opq.choice->cutout;
#ifdef STRIP_BENCH
        if(!joined_path())opq.alt=opq.choice->control;
#endif
        opaque_sync(opq.choice,opq.choice->base,opq.alt);
#ifdef GROUP_ALPHA
        if(!opq.choice->solid) {
            GLfloat limits[4];
            glGetUniformfv(opq.choice->base,opq.choice->alpha,limits);
            glUniform4fv(opq.choice->alpha,1,limits);
        }
#endif
#ifdef ENABLE_JOIN
        join.plain=0;
        join.cutout=opq.alt==opq.choice->cutout;
#endif
    }
    ++opq.covered;
#ifdef ENABLE_JOIN
    if(join.armed && joined_path() && join_queue(b,m,n,type,ptr))return 1;
#endif
    GLint fb=0;
    if(opq.audit && ++opq.serial%2311==79 && mirror_copy(&fb)){
        draw_known(b,m,n,type,ptr);
        opaque_compare(fb,m,n,type,ptr);
        return 1;
    }
    return 0;
}
static void opaque_start(void) {
#ifdef ENABLE_JOIN
    if(gta_use_groups())join_start();
#endif
    opq.active=1;
    if(getenv("GTA_MEASURE"))opq.log=fopen("opaque.csv","wx");
    if(opq.log)fprintf(opq.log,"frame,eligible,opaque,changes\n");
    if(opq.log && getenv("GTA_OPAQUE_VERIFY"))opq.audit=fopen("solid-rgba.csv","wx");
    if(opq.audit)fprintf(opq.audit,"frame,indices,passed,changed,error\n");
}
static void opaque_frame(void) {
#ifdef ENABLE_JOIN
    join_frame();
#endif
    opaque_restore();
    if(opq.log)fprintf(opq.log,"%u,%u,%u,%u\n",opq.frame++,opq.eligible,opq.covered,opq.changes);
    opq.eligible=opq.covered=opq.changes=0;
}
static void opaque_stop(void) {
    opaque_restore();
#ifdef ENABLE_JOIN
    join_end();
#endif
    for(int i=1;i<MAX_PROG;++i)opaque_forget(i);
    if(opq.log)fclose(opq.log);
    if(opq.audit)fclose(opq.audit);
    mirror_stop();
    memset(&opq,0,sizeof(opq));
}
