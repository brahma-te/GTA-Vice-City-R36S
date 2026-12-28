/* Build Vulkan stages from the running application's own linked programs.
 * Never copy game materials to the package or write their source to disk. */
#pragma once
#include <ctype.h>
#include <GLES3/gl32.h>
enum { MAX_PROGRAM=256, MAX_ATTR=16, MAX_UNIFORM=256, MAX_CONSTANT=8192, MAX_NAME=64, MAX_VARIABLE=96 };
typedef struct { int offset; unsigned short step,count; } Slot;
typedef struct {
    unsigned id,attributes,samplers,nbytes,valid,serial,pos4;
    VkShaderModule translated,translated_batch,base_frag,base_solid;
    Slot slots[MAX_UNIFORM];
    unsigned written_at,block_offset;
    unsigned char unit[2];
    VkShaderModule vert,frag,solid_fragment,batch_vert,batch_frag,batch_solid;
    VkShaderModule tile_fragment;
    int alpha,extended,cover_xform,snapshot_lookup;
    int camera,projection,view,camera_dirty,world;
    _Alignas(16) float view_projection[16];
    _Alignas(16) unsigned char data[MAX_CONSTANT];
} Program;
static Program programs[MAX_PROGRAM];
typedef struct {
    char name[MAX_NAME],type[24];
    int n,loc,size,offset;
} Variable;
typedef struct {
    Variable uniform[MAX_VARIABLE],io[MAX_VARIABLE];
    int nu,ni;
    Program *p;
} Symbols;
static FILE *interface_log;
static unsigned program_count;
static int var_index(Variable *v,int n,const char *name){
    for(int i=0;i<n;i++)if(!strcmp(v[i].name,name))return i;
    return -1;
}
static int next_symbol(const char **text,char *out,size_t cap){
    const char *s=*text;
    while(*s&&isspace((unsigned char)*s))s++;
    size_t n=0;
    while(*s&&(isalnum((unsigned char)*s)||*s=='_')){
        ASSERT(n+1<cap);
        out[n++]=*s++;
    }
    out[n]=0; *text=s;
    return n;
}
static inline const char *no_space(const char *s){
    while(*s && isspace((unsigned char)*s))s++;
    return s;
}
static char *preprocess(GLuint sh,int fragment){
    GLint n=0;
    glGetShaderiv(sh,GL_SHADER_SOURCE_LENGTH,&n); ASSERT(n>0&&n<100000);
    char *src=malloc(n+1); ASSERT(src);
    glGetShaderSource(sh,n,NULL,src);
    if(!vk.compiler)vk.compiler=shaderc_compiler_initialize();
    ASSERT(vk.compiler);
    shaderc_compile_options_t opts=shaderc_compile_options_initialize(); ASSERT(opts);
    shaderc_compilation_result_t r=shaderc_compile_into_preprocessed_text(vk.compiler,src,strlen(src),
        fragment?shaderc_fragment_shader:shaderc_vertex_shader,"sh","main",opts);
    ASSERT(r);
    if(shaderc_result_get_compilation_status(r)!=shaderc_compilation_status_success)
        fail("preprocessor %d, %.16s %s",sh,src,shaderc_result_get_error_message(r));
    char *text=strndup(shaderc_result_get_bytes(r),shaderc_result_get_length(r));
    shaderc_result_release(r); shaderc_compile_options_release(opts);
    free(src);
    return text;
}
static void record_uniform(Symbols *s,Variable v){
    int id=var_index(s->uniform,s->nu,v.name);
    if(id>=0){
        ASSERT(s->uniform[id].n==v.n&&!strcmp(s->uniform[id].type,v.type));
        return;
    }
    ASSERT(s->nu<MAX_VARIABLE);
    v.loc=glGetUniformLocation(s->p->id,v.name);
    if(!strcmp(v.type,"mat4"))v.size=64;
    else if(!strcmp(v.type,"vec4")||!strcmp(v.type,"vec3"))v.size=16;
    else if(!strcmp(v.type,"sampler2D")){
        ASSERT(!strcmp(v.name,"tex0")||!strcmp(v.name,"tex1"));
        v.size=0;
    } else fail("uniform type %s",v.type);
    s->uniform[s->nu++]=v;
}
static void assign_locations(Symbols *s){
    Program *p=s->p;
    /* Inactive declarations belong after live fields. They don't need to be uploaded. */
    int offset=0;
    for(int inactive=0;inactive<2;inactive++){
        for(int i=0;i<s->nu;i++){
            Variable *v=s->uniform+i;
            if((v->loc<0)!=inactive)continue;
            v->offset=offset;
            offset+=v->n*v->size;
            ASSERT(offset<=MAX_CONSTANT);
            if(!inactive){
                ASSERT(v->loc<MAX_UNIFORM&&v->n>=1&&v->loc+v->n<=MAX_UNIFORM);
                if(!v->size){
                    unsigned tex=v->name[3]-'0';
                    p->slots[v->loc]=(Slot){-1-(int)tex,0,1};
                    p->samplers|=1u<<tex;
                }else{
                    for(int j=0;j<v->n;j++){
                        if(j){
                            char element[MAX_NAME+16];
                            snprintf(element,sizeof(element),"%s[%d]",v->name,j);
                            GLint array_loc=glGetUniformLocation(p->id,element);
                            if(array_loc<0)continue;
                            ASSERT(array_loc==v->loc+j);
                        }
                        p->slots[v->loc+j]=(Slot){v->offset+v->size*j,v->size,v->n-j};
                    }
                }
                p->nbytes=offset;
            }
        }
    }
    if(!p->nbytes)p->nbytes=16;
}
typedef struct { char *data; size_t len,cap; } Source;
__attribute__((format(printf,2,3)))
static void append(Source *b,const char *fmt,...){
    va_list ap;va_start(ap,fmt);
    int n=vsnprintf(b->data+b->len,b->cap-b->len,fmt,ap);
    va_end(ap); ASSERT(n>=0&&(size_t)n<b->cap-b->len); b->len+=n;
}
static void transform(Symbols *s,char *text,int fragment,Source *dst){
    char *save=NULL;
    for(char *line=strtok_r(text,"\n",&save);line;line=strtok_r(NULL,"\n",&save)){
        const char *start=no_space(line);
        if(!start[0] || start[0]=='#') continue;
        const char *pos=start;
        char first[48];
        next_symbol(&pos,first,sizeof(first));
        if(!strcmp(first,"layout")){
            pos=strchr(start,')'); ASSERT(pos);pos++;
            next_symbol(&pos,first,sizeof(first));
        }
        int uniform=!strcmp(first,"uniform");
        int input=!strcmp(first,"in")||!strcmp(first,"attribute");
        int output=!strcmp(first,"out");
        int varying=!strcmp(first,"varying");
        if(varying){ input=fragment;output=!fragment; }
        if(uniform||input||output){
            Variable v={.n=1,.loc=-1};
            next_symbol(&pos,v.type,sizeof(v.type));
            char prec[12]="";
            if(!strcmp(v.type,"lowp")||!strcmp(v.type,"mediump")||!strcmp(v.type,"highp")){
                strcpy(prec,v.type); next_symbol(&pos,v.type,sizeof(v.type));
            }
            next_symbol(&pos,v.name,sizeof(v.name));
            pos=no_space(pos);
            if(*pos=='['){
                char *end;v.n=strtol(pos+1,&end,10); ASSERT(v.n>0&&v.n<=128 && *no_space(end)==']');
                pos=no_space(no_space(end)+1);
            }
            if(interface_log)fprintf(interface_log,"%u %s %s %s %s %s %d end=%c\n",s->p->id,fragment?"F":"V",first,prec,v.type,v.name,v.n,*pos?*pos:'-');
            if(*pos!=';'||*no_space(pos+1))fail("unrecognized declaration %s %s tail=%.12s",v.type,v.name,pos);
            if(uniform){
                record_uniform(s,v);
                if(!strcmp(v.type,"sampler2D"))
                    append(dst,"layout(set=0,binding=%u) uniform %s sampler2D %s;\n",(unsigned)(1+v.name[3]-'0'),prec,v.name);
            }else{
                int loc=0;
                if(input&&!fragment){
                    loc=glGetAttribLocation(s->p->id,v.name);
                    if(loc<0){
                        append(dst,"const %s %s %s = %s(0);\n",prec,v.type,v.name,v.type);
                        continue;
                    }
                    ASSERT(loc<MAX_ATTR);s->p->attributes|=1u<<loc;
                    if(!loc)s->p->pos4=!strcmp(v.type,"vec4");
                }else if((output&&!fragment)||(input&&fragment)){
                    loc=var_index(s->io,s->ni,v.name);
                    if(loc<0){
                        ASSERT(s->ni<MAX_VARIABLE);loc=s->ni;
                        s->io[s->ni++]=v;
                    }
                }
                ASSERT(v.n==1);
                append(dst,"layout(location=%d) %s %s %s %s;\n",loc,input?"in":"out",prec,v.type,v.name);
            }
        }else append(dst,"%s\n",start);
    }
}
static VkShaderModule compile_variant(Symbols *s,Source body,int frag,int batch){
    Source out={.cap=body.len+20000};
    out.data=malloc(out.cap); ASSERT(out.data);
    append(&out,"#version 450\n#define main game_main\n#define texture2D texture\n#define textureCube texture\n");
    if(batch==4){
        ASSERT(frag&&s->p->snapshot_lookup);
        /* The recognized post shader has one sample, with nearest filtering
         * at the current pixel. Force alpha to one just like the RGB view.
         * Colour 1 preserves the unmodified full precision RGBA result. */
        append(&out,"#extension GL_EXT_shader_tile_image : require\n"
              "layout(location=0) tileImageEXT highp attachmentEXT davosAttachment;\n"
              "layout(location=1) out vec4 davosCopy;\nvec4 davosCurrent;\n"
              "#define texture(s,p) vec4(davosCurrent.rgb,1.0)\n");
    }
    if(batch==1||batch==3){
        if(!frag){
            append(&out,"layout(push_constant)uniform Segments { ivec4 starts; } faces;\n"
                "layout(location=12)flat out int surface_index;\n");
        }else if(batch==3){
            append(&out,"layout(location=12)flat in int surface_index;\n"
                "layout(set=0,binding=2)uniform sampler2D layer1;\n"
                "layout(set=0,binding=3)uniform sampler2D layer2;\n"
                "layout(set=0,binding=4)uniform sampler2D layer3;\n"
                "vec4 fetch_surface(sampler2D first, vec2 p){\n"
                "if(surface_index==0)return textureLod(first,p,0.0);\n"
                "if(surface_index==1)return textureLod(layer1,p,0.0);\n"
                "if(surface_index==2)return textureLod(layer2,p,0.0);\n"
                "return textureLod(layer3,p,0.0);}\n"
                "#define texture fetch_surface\n");
        }else{
            append(&out,"layout(location=12)flat in int surface_index;\n"
                "layout(set=0,binding=2)uniform sampler2D layer1;\n"
                "layout(set=0,binding=3)uniform sampler2D layer2;\n"
                "layout(set=0,binding=4)uniform sampler2D layer3;\n"
                "vec4 fetch_surface(sampler2D first, vec2 p){\n"
                "vec2 dx=dFdx(p),dy=dFdy(p);\n"
                "if(surface_index==0)return textureGrad(first,p,dx,dy);\n"
                "if(surface_index==1)return textureGrad(layer1,p,dx,dy);\n"
                "if(surface_index==2)return textureGrad(layer2,p,dx,dy);\n"
                "return textureGrad(layer3,p,dx,dy);}\n"
                "#define texture fetch_surface\n");
        }
    }
    if(frag && strstr(body.data,"gl_FragColor"))append(&out,"layout(location=0) out vec4 _out;\n#define gl_FragColor _out\n");
    append(&out,"layout(std140,set=0,binding=0) uniform PerDraw {\n");
    for(int pass=0;pass<2;pass++)for(int i=0;i<s->nu;i++){
        Variable *v=&s->uniform[i];
        if(!v->size || (v->loc<0)!=pass)continue;
        append(&out,"layout(offset=%d) %s %s",v->offset,v->type,v->name);
        if(v->n>1)append(&out,"[%d]",v->n);
        append(&out,";\n");
    }
    if(batch==4)
        append(&out,"};\n%s\n#undef main\nvoid main(){davosCurrent=colorAttachmentReadEXT(davosAttachment);"
                    "davosCopy=davosCurrent;game_main();}\n",body.data);
    else append(&out,"};\n%s\n#undef main\nvoid main(){game_main();%s}\n",body.data,
        frag?"":batch?"gl_Position.z=(gl_Position.z+gl_Position.w)*0.5;surface_index=int(gl_VertexIndex>=faces.starts.x)+int(gl_VertexIndex>=faces.starts.y)+int(gl_VertexIndex>=faces.starts.z);":"gl_Position.z=(gl_Position.z+gl_Position.w)*0.5;");
    VkShaderModule module=shader(out.data,frag?shaderc_fragment_shader:shaderc_vertex_shader,1);
    free(out.data);
    return module;
}
/* Specialize only the exact identity basis. The complete final column
 * remains dynamic. No position is quantized, no motion is predicted. */
static inline int unit_basis(const Program *p){
    if(p->world<0||p->world>=MAX_UNIFORM)return 0;
    Slot s=p->slots[p->world];
    if(s.step!=64||s.count!=1||s.offset<0||(unsigned)s.offset+64>p->nbytes)return 0;
    static const float id[12]={1,0,0,0,0,1,0,0,0,0,1,0};
    return !memcmp(p->data+s.offset,id,sizeof(id));
}
static inline Source fixed_basis(Source original){
    Source out={.cap=original.len+420};
    out.data=malloc(out.cap);ASSERT(out.data);
    append(&out,"mat4 davos_basis(){return mat4(vec4(1,0,0,0),vec4(0,1,0,0),vec4(0,0,1,0),u_world[3]);}\n"
                "#define u_world davos_basis()\n%s\n#undef u_world\n",original.data);
    return out;
}
static VkShaderModule compile_stage(Symbols *s,Source body,int frag){
    return compile_variant(s,body,frag,0);
}
static char *stage_text(GLuint program,int fragment){
    GLuint sh[2];GLsizei n=0;
    glGetAttachedShaders(program,2,&n,sh);
    if(n!=2)return NULL;
    GLint type,len=0;glGetShaderiv(sh[0],GL_SHADER_TYPE,&type);
    GLuint id=sh[(type==GL_FRAGMENT_SHADER)^fragment];
    glGetShaderiv(id,GL_SHADER_SOURCE_LENGTH,&len);
    if(len<=0||len>100000)return NULL;
    char *p=calloc(len+1,1);ASSERT(p);glGetShaderSource(id,len,NULL,p);return p;
}
/* Accept only an application-supplied program pair. Their complete vertex
 * sources must be identical. The fragment pair must differ by exactly one
 * preprocessor define for the alpha test, and all other input slots must match. */
static int alpha_pair(const char *a,const char *b){
    const char *x=a,*y=b;
    while(*x&&*x==*y){x++;y++;}
    while(x!=a&&x[-1]!='\n'){x--;y--;}
    const char *end=strchr(y,'\n');
    if(!end||strncmp(y,"#define ",8)||end-y>80)return 0;
    const char *flag=strstr(y,"ALPHA");
    return flag&&flag<end&&!strcmp(x,end+1);
}
static void pair_solid(Program *other,Symbols *sym,Source *body){
    if(other->alpha>=0||other->pos4)return;
    for(unsigned i=1;i<MAX_PROGRAM;i++){
        Program *base=programs+i;
        if(!base->valid||base->alpha<0||base->solid_fragment||base->pos4||
           base->attributes!=other->attributes||base->samplers!=other->samplers||
           base->nbytes!=other->nbytes+16||!glIsProgram(base->id))continue;
        char *a=stage_text(base->id,0),*b=stage_text(other->id,0);
        int match=a&&b&&!strcmp(a,b);free(a);free(b);
        if(!match)continue;
        a=stage_text(base->id,1);b=stage_text(other->id,1);
        match=a&&b&&alpha_pair(a,b);free(a);free(b);
        if(!match)continue;
        Symbols aligned=*sym;aligned.p=base;
        for(int j=0;j<aligned.nu;j++){
            Variable *v=&aligned.uniform[j];
            int loc=glGetUniformLocation(base->id,v->name);
            if(v->loc>=0&&loc<0){match=0;break;}
            v->loc=loc;
        }
        Program temp={.id=base->id};aligned.p=&temp;
        assign_locations(&aligned);
        if(!match||temp.nbytes!=base->nbytes||memcmp(temp.slots,base->slots,sizeof(temp.slots)))continue;
        aligned.p=base;
        base->solid_fragment=compile_stage(&aligned,*body,1);
        if(base->batch_vert)base->batch_solid=compile_variant(&aligned,*body,1,1);
        if(base->base_frag)base->base_solid=compile_variant(&aligned,*body,1,3);
        fprintf(stderr,"VK paired programs %u %u alpha=%d\n",i,other->id,base->alpha);
        return;
    }
}
static inline int opaque_material(const Program *p){
    if(!p->solid_fragment)return 0;
    const float *ref=(const float*)(p->data+p->slots[p->alpha].offset);
    return ref[0]==-1000.f&&ref[1]==1000.f;
}
static void forget_shader(Program *p){
    if(p->valid){
        vkDestroyShaderModule(vk.dev,p->vert,NULL);
        vkDestroyShaderModule(vk.dev,p->frag,NULL);
        if(p->tile_fragment){
            vkDestroyShaderModule(vk.dev,p->tile_fragment,NULL);
            ASSERT(vk.tile_programs);vk.tile_programs--;
        }
        if(p->solid_fragment)vkDestroyShaderModule(vk.dev,p->solid_fragment,NULL);
        if(p->translated)vkDestroyShaderModule(vk.dev,p->translated,NULL);
        if(p->translated_batch)vkDestroyShaderModule(vk.dev,p->translated_batch,NULL);
        if(p->batch_vert)vkDestroyShaderModule(vk.dev,p->batch_vert,NULL);
        if(p->batch_frag)vkDestroyShaderModule(vk.dev,p->batch_frag,NULL);
        if(p->batch_solid)vkDestroyShaderModule(vk.dev,p->batch_solid,NULL);
        if(p->base_frag)vkDestroyShaderModule(vk.dev,p->base_frag,NULL);
        if(p->base_solid)vkDestroyShaderModule(vk.dev,p->base_solid,NULL);
        *p=(Program){0};
    }
}
static unsigned occurrences(const char *text,const char *needle){
    unsigned n=0;
    for(const char *p=text;(p=strstr(p,needle))!=NULL;p+=strlen(needle))n++;
    return n;
}
/* The original vertex stage forms projection times view for every vertex.
 * Only fold an isolated, left-associated pair when the projection uniform
 * has no other use. The view matrix remains intact for lighting and fog. */
static void fold_camera(Program *p,Source *stage){
    int projection=glGetUniformLocation(p->id,"u_proj"),view=glGetUniformLocation(p->id,"u_view");
    if(projection<0||view<0||projection>=MAX_UNIFORM||view>=MAX_UNIFORM||
       p->pos4||p->slots[projection].step!=64||p->slots[view].step!=64)return;
    if(occurrences(stage[0].data,"u_proj")!=1||strstr(stage[1].data,"u_proj"))return;
    char *token=strstr(stage[0].data,"u_proj"),*start=token;
    while(start>stage[0].data&&isspace((unsigned char)start[-1]))start--;
    if(start==stage[0].data||!strchr("=(,",start[-1]))return;
    const char *op=no_space(token+6);
    if(*op!='*')return;
    const char *second=no_space(op+1);
    if(strncmp(second,"u_view",6))return;
    const char *next=no_space(second+6);
    if(*next!='*'&&*next!=')'&&*next!=';')return;
    memset(token+6,' ',second-token);
    p->camera=p->camera_dirty=1;p->projection=projection;p->view=view;
}
/* Additional materials do not all supply a second program for disabled
 * alpha testing. Recognize only the normalized-alpha range check used by
 * these ports. Keep the original shader for every other threshold. */
static int simple_cutout(const char *text){
    if(occurrences(text,"discard")!=1||occurrences(text,"u_alphaRef")!=2)return 0;
    const char *lo=strstr(text,"<u_alphaRef.x||");
    if(!lo)return 0;
    const char *begin=lo;
    while(begin>text&&(isalnum((unsigned char)begin[-1])||begin[-1]=='_'||begin[-1]=='.'))begin--;
    if(begin-text<3||memcmp(begin-3,"if(",3))return 0;
    size_t n=lo-begin;
    const char *hi=lo+strlen("<u_alphaRef.x||");
    if(n<1||n>=MAX_NAME||strncmp(begin,hi,n))return 0;
    return !strncmp(hi+n,">=u_alphaRef.y)discard;",strlen(">=u_alphaRef.y)discard;"));
}
/* The same post-process program can occur under different IDs. Restrict
 * the load elision to a straight-line full-colour write with the exact
 * screen mapping. Work on the already preprocessed stage, before freeing
 * it. The prelude may contain an unused alpha helper. */
static char *cover_compact(const char *s){
    size_t n=strlen(s),j=0;
    char *t=malloc(n+1);ASSERT(t);
    for(size_t i=0;i<n;i++)if(!isspace((unsigned char)s[i]))t[j++]=s[i];
    t[j]=0;return t;
}
static inline const char *cover_main(const char *t){
    const char *m=strstr(t,"voidmain(");
    if(!m||occurrences(t,"voidmain(")!=1)return NULL;
    m=strchr(m,'{');
    if(!m||strchr(m+1,'{')||occurrences(m,"}")!=1||strchr(m,'}')[1])return NULL;
    if(strstr(m,"if(")||strstr(m,"for(")||strstr(m,"while(")||strstr(m,"switch(")||
       strchr(m,'?')||strstr(m,"return")||strstr(t,"inout"))return NULL;
    return m;
}
static int cover_position(const char *t){
    const char *m=cover_main(t);
    if(!m||strstr(t,"(out")||strstr(t,",out")||!(strstr(t,"layout(location=0)invec4in_pos;")||strstr(t,"layout(location=0)inhighpvec4in_pos;"))||
       strstr(t,"outvec4gl_Position")||strstr(t,"gl_Clip")||strstr(t,"gl_Cull")||strstr(t,"gl_Layer")||strstr(t,"gl_Viewport"))return 0;
    const char *x=strstr(m,"gl_Position=in_pos;");
    const char *y=x?strstr(x,"gl_Position.xy=gl_Position.xy*u_xform.xy+u_xform.zw;"):NULL;
    const char *z=y?strstr(y,"gl_Position.xyz*=gl_Position.w;"):NULL;
    if(!z)return 0;
    const char *w=strstr(m,"gl_Position.w=1.0;");
    if(w&&!(w>x&&w<z))return 0;
    /* A read by the fog helper is harmless. No other position writes,
     * offsets, depth remaps or clip distances are permitted. */
    unsigned count=5+!!w+occurrences(m,"gl_Position.z)")+occurrences(m,"gl_Position.w)");
    return occurrences(t,"gl_Position")==count;
}
/* Some post-process programs loop over colour components before the
 * final writes. Only accept a single braced loop with an unconditional
 * suffix and no possibility of skipping the suffix. The other checks in
 * cover_fragment still apply, including the discard and depth guards. */
static const char *cover_colour_tail(const char *t){
    const char *m=cover_main(t);
    if(m)return m;
    m=strstr(t,"voidmain(");
    if(!m||occurrences(t,"voidmain(")!=1||strstr(t,"inout")||strstr(m,"return")||
       strstr(m,"if(")||strstr(m,"switch(")||strstr(m,"while(")||strchr(m,'?')||
       occurrences(m,"for(")!=1||occurrences(m,"{")!=2||occurrences(m,"}")!=2)return NULL;
    const char *head=strchr(m,'{'),*loop=strstr(m,"for(");
    if(loop<head)return NULL;
    const char *body=strchr(loop,'{'),*end=strchr(head,'}');
    if(!body||!end||end<body||body-loop<=4||body[-1]!=')')return NULL;
    const char *tail=strchr(end+1,'}');
    if(!tail||tail[1])return NULL;
    if(loop[-1]!='{'&&loop[-1]!=';')return NULL;
    return end;
}
static int cover_member(const char *body,const char *field,size_t len,const char *suffix){
    const char *first=body;
    while((body=strstr(body,field))!=NULL){
        if(body>first&&(body[-1]=='{'||body[-1]==';'||body[-1]=='}')&&
           !strncmp(body+len,suffix,strlen(suffix))&&body[len+strlen(suffix)]!='=')return 1;
        /* The preprocessed output macro can use a parenthesized, standalone
         * assignment. Require a single identifier as its complete RHS and
         * a terminal statement. Reject comparisons, conditions and calls. */
        if(body-first>=2&&body[-1]=='('&&(body[-2]==';'||body[-2]=='{'||body[-2]=='}')&&
           suffix[0]=='='&&!suffix[1]&&body[len]=='='){
            const char *rhs=body+len+1;
            if(isalpha((unsigned char)*rhs)||*rhs=='_'){
                while(isalnum((unsigned char)*rhs)||*rhs=='_')rhs++;
                if(!strcmp(rhs,");}")||!strcmp(rhs,");;}"))return 1;
            }
        }
        body+=len;
    }
    return 0;
}
/* Only the preprocessed stage reaches this predicate. A single discard
 * contained in the definition of an uncalled helper cannot kill a fragment.
 * Check the exact helper name, its scope, and the original threshold test. */
static int cover_unused_test(const char *t){
    const char *head=strstr(t,"voidDoAlphaTest(float");
    const char *main=strstr(t,"voidmain(");
    if(!head||!main||head>=main||occurrences(t,"DoAlphaTest")!=1||!simple_cutout(t))return 0;
    const char *brace=strchr(head,'{'),*close=strchr(head,'}');
    const char *discard=strstr(t,"discard;");
    if(!brace||!close||!discard||!(brace<discard&&discard<close&&close<main))return 0;
    const char *param=head+strlen("voidDoAlphaTest(float");
    if(brace<param+2||brace[-1]!=')')return 0;
    for(const char *c=param;c<brace-1;c++)
        if(!isalnum((unsigned char)*c)&&*c!='_')return 0;
    const char *inner=strchr(brace+1,'{');
    return !inner||inner>close;
}
static int cover_fragment(const char *t){
    const char *m=cover_colour_tail(t);
    if(!m||strstr(t,"gl_FragDepth")||strstr(t,"gl_SampleMask")||strstr(t,"demote")||
       strstr(t,"terminateInvocation")||strstr(t,"subpassLoad")||strstr(t,"imageStore")||
       strstr(t,"atomic")||strstr(t,"framebufferFetch"))return 0;
    if(strstr(t,"discard")&&!cover_unused_test(t))return 0;
    static const char prefix[]="layout(location=0)out";
    const char *out=strstr(t,prefix);
    if(!out)return strstr(m,";gl_FragColor=")||strstr(m,"{gl_FragColor=");
    if(out>=m||occurrences(t,prefix)!=1)return 0;
    out+=sizeof(prefix)-1;
    if(!strncmp(out,"lowp",4))out+=4;
    else if(!strncmp(out,"highp",5))out+=5;
    else if(!strncmp(out,"mediump",7))out+=7;
    if(strncmp(out,"vec4",4))return 0;
    out+=4;
    size_t len=0;
    while(isalnum((unsigned char)out[len])||out[len]=='_')len++;
    if(!len||len>=MAX_NAME||out[len]!=';')return 0;
    char field[MAX_NAME+1];
    memcpy(field,out,len);field[len]=0;
    return cover_member(m,field,len,"=")||
        (cover_member(m,field,len,".rgb=")&&cover_member(m,field,len,".a="));
}
static int cover_lookup(const char *v,const char *f){
    if(!strstr(v,"v_tex0=in_tex0;")||occurrences(v,"v_tex0")!=2||occurrences(v,"in_tex0")!=2||
       !(strstr(v,"layout(location=5)invec2in_tex0;")||strstr(v,"layout(location=5)inhighpvec2in_tex0;"))||
       occurrences(f,"tex0")!=5||occurrences(f,"v_tex0")!=3||strstr(f,"textureSize")||
       strstr(f,"dFdx")||strstr(f,"dFdy"))return 0;
    return !!(strstr(f,"texture(tex0,vec2(v_tex0.x,1.0-v_tex0.y))")||
              strstr(f,"texture2D(tex0,vec2(v_tex0.x,1.0-v_tex0.y))"));
}
static void cover_locate(Program *p,const char *vertex,const char *fragment){
    p->cover_xform=-1;p->snapshot_lookup=0;
    if(!p->pos4||p->attributes!=0x21||p->samplers!=1||!getenv("VKT_OVERWRITE"))return;
    int id=glGetUniformLocation(p->id,"u_xform");
    char *v=cover_compact(vertex),*f=cover_compact(fragment);
    int a=cover_position(v),b=cover_fragment(f);
    if(id>=0&&id<MAX_UNIFORM&&a&&b){
        Slot slot=p->slots[id];
        if(slot.offset>=0&&slot.step==16&&slot.count==1&&(unsigned)slot.offset+16<=p->nbytes)
            p->cover_xform=id;
    }
    if(getenv("VKT_SNAPSHOT")){
        if(getenv("GTA_MEASURE"))
            fprintf(stderr,"VK post counts main=%u tail=%u discard=%u cut=%d call=%u loop=%u rgb=%u alpha=%u all=%u id=%d\n",
                !!cover_main(f),!!cover_colour_tail(f),occurrences(f,"discard"),simple_cutout(f),
                occurrences(f,"DoAlphaTest("),occurrences(f,"for("),occurrences(f,"fragColor.rgb="),
                occurrences(f,"fragColor.a="),occurrences(f,"fragColor="),id);
        if(getenv("GTA_MEASURE")){
            const char *tail=cover_colour_tail(f);
            fprintf(stderr,"VK post guard unused=%d name=%u output=%u writes=%d tail=%d depth=%u\n",
                cover_unused_test(f),occurrences(f,"DoAlphaTest"),occurrences(f,"vec4fragColor;"),
                tail?cover_member(tail,"fragColor",9,"="):0,!!tail,occurrences(f,"gl_FragDepth"));
        }
        p->snapshot_lookup=p->cover_xform>=0&&cover_lookup(v,f);
        if(getenv("GTA_MEASURE"))
            fprintf(stderr,"VK snapshot program=%u map=%d sample=%d uv=%u/%u/%u\n",p->id,
                p->snapshot_lookup,cover_lookup(v,f),occurrences(v,"v_tex0"),occurrences(v,"in_tex0"),occurrences(f,"v_tex0"));
    }
    if(getenv("GTA_MEASURE"))
        fprintf(stderr,"VK overwrite program=%u position=%d colour=%d uniform=%d uses=%u/%u/%u/%u outputs=%u\n",
             p->id,a,b,p->cover_xform,occurrences(v,"gl_Position"),occurrences(v,"gl_Position.w"),
             occurrences(v,"gl_Position.z"),occurrences(v,"gl_Position.xy"),occurrences(f,"layout(location=0)out"));
    free(v);free(f);
}
/* Match only the single-sampler sprite layout. The alternate fragment
 * is still selected by opaque_material's exact disabled-test values.
 * Never infer them from the depth state or from blend factors. */
static int simple_sprite(const Program *p){
    return p->pos4&&p->attributes==0x25&&p->samplers==1&&p->alpha>=0&&
           p->alpha<MAX_UNIFORM&&p->slots[p->alpha].count==1&&p->slots[p->alpha].step==16&&
           p->world<0&&!p->batch_vert&&!p->solid_fragment;
}
static void extra_solid(Program *p,Symbols *sym,Source body){
    int sprite=p->pos4&&getenv("VKT_SPRITE")&&simple_sprite(p);
    if(!sprite&&(p->pos4||p->alpha<0||p->world<0||p->solid_fragment||p->batch_vert))return;
    if(!sprite&&!(p->attributes==0x65||glGetUniformLocation(p->id,"u_specColor")>=0||
       glGetUniformLocation(p->id,"u_lightMap")>=0||glGetUniformLocation(p->id,"u_rimData")>=0||
       glGetUniformLocation(p->id,"u_reflProps")>=0||glGetUniformLocation(p->id,"u_rampStart")>=0))return;
    char *t=malloc(body.len+1);ASSERT(t);
    size_t n=0;
    for(size_t j=0;j<body.len;j++)if(!isspace((unsigned char)body.data[j]))t[n++]=body.data[j];
    t[n]=0;
    int valid=simple_cutout(t);
    free(t);
    if(!valid)return;
    char *site=strstr(body.data,"discard");
    if(!site||strstr(site+7,"discard"))return;
    memset(site,' ',7);
    p->solid_fragment=compile_stage(sym,body,1);
    p->extended=1;
    memcpy(site,"discard",7);
}
static void translate(GLuint id){
    ASSERT(id>0&&id<MAX_PROGRAM);
    GLint ok=0;
    glGetProgramiv(id,GL_LINK_STATUS,&ok);
    if(!ok)return;
    GLuint attached[2];GLsizei count;
    glGetAttachedShaders(id,2,&count,attached);ASSERT(count==2);
    GLint type;glGetShaderiv(attached[0],GL_SHADER_TYPE,&type);
    Program *p=&programs[id];
    if(p->valid)forget_shader(p);
    p->id=id; p->serial=program_count+1;
    Symbols symbols={.p=p};
    Source stage[2]={{0}};
    uint64_t start=ticks();
    for(int i=0;i<2;i++){
        char *text=preprocess(attached[(type==GL_FRAGMENT_SHADER)^i],i);
        stage[i].cap=strlen(text)+65536;
        stage[i].data=calloc(stage[i].cap,1); ASSERT(stage[i].data);
        transform(&symbols,text,i,stage+i);
        free(text);
    }
    assign_locations(&symbols);
    p->alpha=glGetUniformLocation(id,"u_alphaRef");
    cover_locate(p,stage[0].data,stage[1].data);
    if(getenv("VKT_CAMERA"))fold_camera(p,stage);
    p->vert=compile_stage(&symbols,stage[0],0);
    p->frag=compile_stage(&symbols,stage[1],1);
    if(vk.tile&&p->snapshot_lookup){
        p->tile_fragment=compile_variant(&symbols,stage[1],1,4);
        vk.tile_programs++;
    }
    p->world=glGetUniformLocation(id,"u_world");
    int static_surface=p->attributes==0x25&&p->samplers==1&&!p->pos4&&p->alpha>=0&&p->world>=0&&
       glGetUniformLocation(id,"u_matColor")>=0&&glGetUniformLocation(id,"u_surfProps")>=0&&
       var_index(symbols.uniform,symbols.nu,"tex1")<0;
    if(getenv("VKT_JOIN")&&static_surface){
        p->batch_vert=compile_variant(&symbols,stage[0],0,1);
        p->batch_frag=compile_variant(&symbols,stage[1],1,1);
        if(getenv("VKT_LEVEL0"))p->base_frag=compile_variant(&symbols,stage[1],1,3);
        fprintf(stderr,"VK grouping candidate %u\n",id);
    }
    if(getenv("VKT_BASIS")&&static_surface&&p->camera&&p->slots[p->world].step==64&&
       p->slots[p->world].count==1&&strstr(stage[0].data,"u_world")&&!strstr(stage[0].data,"davos_basis")){
        Source code=fixed_basis(stage[0]);
        p->translated=compile_variant(&symbols,code,0,0);
        if(p->batch_vert)p->translated_batch=compile_variant(&symbols,code,0,1);
        free(code.data);
    }
    if(getenv("VKT_EXTRA"))extra_solid(p,&symbols,stage[1]);
    p->valid=1;
    program_count++;
    if(getenv("VKT_SOLID"))pair_solid(p,&symbols,stage+1);
    free(stage[0].data); free(stage[1].data);
    fprintf(stderr,"VKS %u attr=%x tex=%x bytes=%u n=%d t=%.2f ms\n",id,p->attributes,p->samplers,p->nbytes,symbols.nu,(ticks()-start)/1e6);
}
