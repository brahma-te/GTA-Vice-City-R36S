#pragma once
/* The port decides whether to unpack D3D textures on its game thread by
 * enumerating GL extensions. Offer our software S3TC upload path through
 * these queries only. Neither the system driver nor other apps change. */
static const char s3_name[]="GL_EXT_texture_compression_s3tc";
static struct {
    __typeof__(&glGetIntegerv) limits;
    __typeof__(&glGetStringi) item;
    __typeof__(&glGetString) list;
    __typeof__(&glTexImage2D) plain;
    GLint count;
    int compressed;
    char names[65536];
} s3;
static int s3_contains(const char *p){
    size_t n=sizeof(s3_name)-1;
    const char *s=p;
    while((s=strstr(s,s3_name))){
        if((s==p||s[-1]==' ')&&(!s[n]||s[n]==' '))return 1;
        s+=n;
    }
    return 0;
}
static void s3_count(GLenum e,GLint *value){
    s3.limits(e,value);
    if(e!=GL_NUM_EXTENSIONS||!value)return;
    s3.count=0;
    if(*value<=0||*value>=4096||!s3.item)return;
    for(GLint j=0;j<*value;j++){
        const GLubyte *p=s3.item(GL_EXTENSIONS,j);
        if(!p||!strcmp((const char*)p,s3_name))return;
    }
    s3.count=*value;
    *value+=1;
#ifdef VK_INDEXED
    if(s3.plain&&s3.compressed)index_enable();
#endif
}
static const GLubyte *s3_item(GLenum e,GLuint i){
    if(e==GL_EXTENSIONS&&s3.count&&i==(GLuint)s3.count)return (const GLubyte*)s3_name;
    return s3.item(e,i);
}
static const GLubyte *s3_list(GLenum e){
    const GLubyte *p=s3.list(e);
    if(e!=GL_EXTENSIONS||!p||s3_contains((const char*)p))return p;
    size_t n=strlen((const char*)p);
    if(n+1+sizeof(s3_name)>sizeof(s3.names))return p;
    memcpy(s3.names,p,n);
    if(n)s3.names[n++]=' ';
    memcpy(s3.names+n,s3_name,sizeof(s3_name));
    return (const GLubyte*)s3.names;
}
/* The D3D reader first reserves an empty level, then supplies actual
 * compressed mip levels. Use the final uncompressed format on both APIs. */
static void s3_storage(GLenum t,GLint l,GLint fmt,GLsizei w,GLsizei h,GLint b,GLenum mode,GLenum type,const void *p){
    if(fmt>=BC_RGB&&fmt<=BC_INTERPOLATED){
        ASSERT((mode==GL_RGB||mode==GL_RGBA)&&type==GL_UNSIGNED_BYTE);
        if(!p)mode=GL_RGBA;
        fmt=mode;
    }
    s3.plain(t,l,fmt,w,h,b,mode,type,p);
}
static void *s3_proc(const char *name,void *p){
    if(!p||!getenv("VKT_S3TC"))return p;
    if(!strcmp(name,"glCompressedTexImage2D"))s3.compressed=1;
    if(!strcmp(name,"glTexImage2D")){s3.plain=p;return s3_storage;}
    if(!strcmp(name,"glGetIntegerv")){s3.limits=p;return s3_count;}
    if(!strcmp(name,"glGetStringi")){s3.item=p;return s3_item;}
    if(!strcmp(name,"glGetString")){s3.list=p;return s3_list;}
    return p;
}
static void s3_reset(void){
#ifdef VK_INDEXED
    index_disable();
#endif
    s3.count=0;
}
