/* Private VAOs for consecutive materials with disjoint or shared vertices.
 * Use the cache only while each original GL object is still the same upload.
 * Entries are disposable. The original VAO and buffers stay untouched. */
#include "strip_geometry.h"
#ifdef STRIP_LIST
#include "dense_triangles.h"
#endif
enum { STRIP_BANK=512, STRIP_BYTES=6*1024*1024 };
typedef struct {
    StripKey key;
    unsigned split[4],byte_offset,count,bytes,used;
#ifdef STRIP_LIST
    unsigned vertices;
#endif
    GLuint vao,buffer;
} StripItem;
typedef struct {
    GLuint vao,buffer[6];
    unsigned stride[6],off[6],mask;
    unsigned unsafe;
} StripFormat;
static StripFormat shape;
static struct {
    StripItem slot[STRIP_BANK][2];
    StripData data;
#ifdef STRIP_LIST
    uint16_t list[STRIP_MAX*3];
#endif
    unsigned serial,bytes,hit,build,fail,total,saved;
    unsigned frame,peak,samples,probe;
    FILE *log;
} strip;
static void strip_attribute(GLuint i,GLint size,GLenum type,GLboolean norm,GLsizei stride,const void *ptr) {
    if(i!=0 && i!=2 && i!=5)return;
    shape.buffer[i]=0;
    if(!s.array || stride<24 || stride>128 || (uintptr_t)ptr>120)return;
    if(i==0 && (size!=3 || type!=GL_FLOAT || norm || ptr))return;
    if(i==2 && (size!=4 || type!=GL_UNSIGNED_BYTE || !norm))return;
    if(i==5 && (size!=2 || type!=GL_FLOAT || norm || (uintptr_t)ptr%4))return;
    shape.buffer[i]=s.array;
    shape.stride[i]=stride;
    shape.off[i]=(unsigned)(uintptr_t)ptr;
}
void strip_block(void){shape.unsafe=1;}
static int strip_possible(void) {
    return !shape.unsafe && s.position && shape.buffer[0]==s.position &&
        shape.buffer[2]==s.position && shape.buffer[5]==s.position &&
        (shape.mask&37)==37 && shape.stride[2]==s.stride && shape.stride[5]==s.stride &&
        !s.offset && shape.stride[0]==s.stride && shape.off[2]+4<=s.stride &&
        shape.off[5]+8<=s.stride && s.index && s.index<MAX_BUF && s.position<MAX_BUF;
}
static void strip_observe(GLenum m,GLsizei n) {
    if(!strip.log || strip.samples>=9 || (++strip.probe%457)!=79)return;
    ++strip.samples;
    GLint vao=0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);
    fprintf(stderr,"GTA strip %x n%d vao%d/%u mask%x attrs%u/%u/%u pos%u stride%u off%u ok%d\n",
       m,n,vao,shape.vao,shape.mask,shape.buffer[0],shape.buffer[2],shape.buffer[5],
       s.position,s.stride,s.offset,strip_possible());
    for(int j=0;j<=5;j++)if(j==0 || j==2 || j==5) {
        GLint on=0,type=0,width=0,normalized=0,stride=0,buffer=0,divisor=0;
        void *pointer=NULL;
        glGetVertexAttribiv(j,GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING,&buffer);
        glGetVertexAttribiv(j,GL_VERTEX_ATTRIB_ARRAY_SIZE,&width);
        glGetVertexAttribiv(j,GL_VERTEX_ATTRIB_ARRAY_TYPE,&type);
        glGetVertexAttribiv(j,GL_VERTEX_ATTRIB_ARRAY_ENABLED,&on);
        glGetVertexAttribiv(j,GL_VERTEX_ATTRIB_ARRAY_NORMALIZED,&normalized);
        glGetVertexAttribiv(j,GL_VERTEX_ATTRIB_ARRAY_STRIDE,&stride);
        glGetVertexAttribiv(j,GL_VERTEX_ATTRIB_ARRAY_DIVISOR,&divisor);
        glGetVertexAttribPointerv(j,GL_VERTEX_ATTRIB_ARRAY_POINTER,&pointer);
        fprintf(stderr,"GTA layout a%d use%d b%d %dx%x norm%d st%d off%lu div%d\n",
             j,on,buffer,width,type,normalized,stride,(unsigned long)(uintptr_t)pointer,divisor);
    }
}
static void strip_discard(StripItem *v) {
    if(v->vao)glDeleteVertexArrays(1,&v->vao);
    if(v->buffer)glDeleteBuffers(1,&v->buffer);
    strip.bytes-=v->bytes;
    *v=(StripItem){0};
}
static StripItem *strip_lookup(void){
    if(!strip_possible())return NULL;
    const StaticData *v=&s.buffer[s.position],*i=&s.buffer[s.index];
    if(!v->data || !i->data)return NULL;
    StripKey key={.vertex=v->stamp,.index=i->stamp,.stride=s.stride,.color=shape.off[2],
                  .uv=shape.off[5],.parts=join.slot};
    uint32_t h=i->stamp*2654435761u;
    for(unsigned t=0;t<join.slot;t++) {
        key.first[t]=join.off[t];key.count[t]=join.length[t];
        h=(h^key.first[t])*16777619u;
    }
    StripItem *pair=strip.slot[h>>23],*dst=&pair[0];
    ++strip.serial;
    for(int t=0;t<2;++t){
        if(pair[t].vao && !memcmp(&key,&pair[t].key,sizeof(key))){
            pair[t].used=strip.serial;
            ++strip.hit;
            return &pair[t];
        }
        if(pair[t].used<dst->used)dst=&pair[t];
    }
    StripData *d=&strip.data;
    if(!strip_build(d,&key,v,i))return NULL;
#ifdef STRIP_LIST
    const unsigned length=dense_triangles(strip.list,STRIP_MAX*3,d->order,d->indices,d->vertices);
    if(!length)return NULL;
    const uint16_t *elements=strip.list;
#else
    const unsigned length=d->indices;
    const uint16_t *elements=d->order;
#endif
    unsigned offset=d->vertices*24,size=offset+length*2;
    if(strip.bytes+size>STRIP_BYTES+dst->bytes)return NULL;
    if(dst->vao)strip_discard(dst);
    GLint previous=0,array=0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&previous);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&array);
    if((GLuint)previous!=shape.vao || array<0 || (GLuint)array!=s.array)return NULL;
    glGenVertexArrays(1,&dst->vao);
    glGenBuffers(1,&dst->buffer);
    if(!dst->vao || !dst->buffer){strip_discard(dst);return NULL;}
    glBindVertexArray(dst->vao);
    glBindBuffer(GL_ARRAY_BUFFER,dst->buffer);
    glBufferData(GL_ARRAY_BUFFER,size,NULL,GL_STATIC_DRAW);
    GLint actual=-1;
    glGetBufferParameteriv(GL_ARRAY_BUFFER,GL_BUFFER_SIZE,&actual);
    if(actual==(GLint)size) {
        glBufferSubData(GL_ARRAY_BUFFER,0,offset,d->input);
        glBufferSubData(GL_ARRAY_BUFFER,offset,length*2,elements);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,24,NULL);
        glVertexAttribPointer(2,4,GL_UNSIGNED_BYTE,GL_TRUE,24,(void*)12);
        glVertexAttribPointer(5,2,GL_FLOAT,GL_FALSE,24,(void*)16);
        glEnableVertexAttribArray(0);glEnableVertexAttribArray(2);glEnableVertexAttribArray(5);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,dst->buffer);
    }
    glBindVertexArray(previous);
    glBindBuffer(GL_ARRAY_BUFFER,array);
    if(actual!=(GLint)size){strip_discard(dst);return NULL;}
#ifdef STRIP_LIST
    dst->vertices=d->vertices;
#endif
    dst->key=key;dst->bytes=size;dst->byte_offset=offset;dst->count=length;
    memcpy(dst->split,d->split,sizeof(dst->split));
    dst->used=strip.serial;
    ++strip.build;
    strip.bytes+=size;
    if(strip.bytes>strip.peak)strip.peak=strip.bytes;
    return dst;
}
static void strip_reset_cache(void) {
    for(int i=0;i<STRIP_BANK;i++)for(int j=0;j<2;j++)strip_discard(&strip.slot[i][j]);
}
static void strip_start(void) {
    GLint initial=0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&initial);
    shape.vao=initial;
    if(getenv("GTA_MEASURE"))strip.log=fopen("strips.csv","wx");
#ifdef STRIP_LIST
    if(strip.log)fprintf(stderr,"GTA packed VC triangles active\n");
#endif
    if(strip.log)fprintf(strip.log,"frame,groups,saved,hits,builds,fallbacks,peak,disabled\n");
}
static void strip_frame(void) {
    if(strip.log)fprintf(strip.log,"%u,%u,%u,%u,%u,%u,%u,%u\n",strip.frame++,
        strip.total,strip.saved,strip.hit,strip.build,strip.fail,strip.peak,shape.unsafe);
    strip.total=strip.saved=strip.hit=strip.build=strip.fail=0;
}
static void strip_end(void) {
    strip_reset_cache();
    if(strip.log)fclose(strip.log);
    memset(&strip,0,sizeof(strip));
    memset(&shape,0,sizeof(shape));
}
