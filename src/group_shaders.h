static char *merge_source(GLuint sh) {
    GLint length=0;
    glGetShaderiv(sh,GL_SHADER_SOURCE_LENGTH,&length);
    if(length<=0||length>20000)return NULL;
    char *v=calloc(1,length+1);
    if(v)glGetShaderSource(sh,length,NULL,v);
    return v;
}
static GLuint merge_compile(GLuint old,GLenum type) {
    char *body=merge_source(old);
    if(!body)return 0;
    char *v=strstr(body,"#version 310 es"),*first=v?strchr(v,'\n'):NULL;
    if(!first || strstr(body,"gl_VertexID") || strstr(body,"davos_")) { free(body);return 0; }
    GLuint sh=0;
    if(type==GL_VERTEX_SHADER) {
        const GLchar *parts[]={body,
            "#define main davos_orig\n",
            first+1,
            "\n#undef main\nlayout(location=30) uniform highp ivec3 davos_split;\nflat out highp int davos_idx;\n"
#ifdef WIDER_GROUPS
            "layout(location=34) uniform highp ivec4 davos_hi;\n"
            "void main(){davos_orig();davos_idx=int(gl_VertexID>=davos_hi.x)"
            "+int(gl_VertexID>=davos_hi.y)+int(gl_VertexID>=davos_hi.z)"
            "+int(gl_VertexID>=davos_hi.w)+int(gl_VertexID>=davos_split.x)"
#else
            "void main(){davos_orig();davos_idx=int(gl_VertexID>=davos_split.x)"
#endif
            "+int(gl_VertexID>=davos_split.y)+int(gl_VertexID>=davos_split.z);}\n"};
        GLint lengths[]={(GLint)(first+1-body),-1,-1,-1};
        sh=glCreateShader(type);
        glShaderSource(sh,4,parts,lengths);
    } else if(type==GL_FRAGMENT_SHADER) {
        char *sample=strstr(first,"texture(tex0,");
        if(sample && !strstr(sample+1,"texture(") && strstr(first,"uniform sampler2D tex0;")) {
            const GLchar *parts[]={body,
#ifdef STRIP_LOD
                "layout(location=30) uniform highp ivec3 davos_split;\n"
#endif
                "flat in highp int davos_idx;\n"
                "layout(location=31,binding=8) uniform lowp sampler2D davos_s1;layout(location=32,binding=9) uniform lowp sampler2D davos_s2;layout(location=33,binding=10) uniform lowp sampler2D davos_s3;\n"
#ifdef WIDER_GROUPS
                "layout(location=35,binding=11) uniform lowp sampler2D davos_s4;\n"
                "layout(location=36,binding=12) uniform lowp sampler2D davos_s5;\n"
                "layout(location=37,binding=13) uniform lowp sampler2D davos_s6;\n"
                "layout(location=38,binding=14) uniform lowp sampler2D davos_s7;\n"
#endif
                "highp vec4 davos_fetch(lowp sampler2D t,highp vec2 p){"
#ifdef STRIP_LOD
                "if(davos_split.x==65536)return texture(t,p);"
                "if(davos_idx==0)return textureLod(t,p,0.0);"
                "if(davos_idx==1)return textureLod(davos_s1,p,0.0);"
                "if(davos_idx==2)return textureLod(davos_s2,p,0.0);"
                "return textureLod(davos_s3,p,0.0);}\n",
#elif defined(FETCH_ALL)
                "highp vec4 a=texture(t,p),b=texture(davos_s1,p),c=texture(davos_s2,p),d=texture(davos_s3,p);"
                "return davos_idx==0?a:(davos_idx==1?b:(davos_idx==2?c:d));}\n",
#else
                "highp vec2 dx=dFdx(p),dy=dFdy(p);"
#ifdef WIDER_GROUPS
                "if(davos_idx>=4){"
                "if(davos_idx==4)return textureGrad(davos_s4,p,dx,dy);"
                "if(davos_idx==5)return textureGrad(davos_s5,p,dx,dy);"
                "if(davos_idx==6)return textureGrad(davos_s6,p,dx,dy);"
                "return textureGrad(davos_s7,p,dx,dy);}"
#endif
                "if(davos_idx==0)return textureGrad(t,p,dx,dy);"
                "if(davos_idx==1)return textureGrad(davos_s1,p,dx,dy);"
                "if(davos_idx==2)return textureGrad(davos_s2,p,dx,dy);"
                "return textureGrad(davos_s3,p,dx,dy);}\n",

#endif
                first+1,"davos_fetch",sample+7};
            GLint lengths[]={(GLint)(first+1-body),-1,(GLint)(sample-first-1),-1,-1};
            sh=glCreateShader(type);
            glShaderSource(sh,5,parts,lengths);
        }
    }
    free(body);
    if(!sh)return 0;
    glCompileShader(sh);
    GLint ok=0;
    glGetShaderiv(sh,GL_COMPILE_STATUS,&ok);
    if(!ok) {
        if(getenv("GTA_MEASURE")){
            char info[256]={0};glGetShaderInfoLog(sh,sizeof(info),NULL,info);
            fprintf(stderr,"GTA group compile %x %.240s\n",type,info);
        }
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}
