#pragma once
static void cover_test(void){
    const char *vs="layout(location=0) in vec4 in_pos; void main() { gl_Position=in_pos; gl_Position.w=1.0;"
        "gl_Position.xy=gl_Position.xy*u_xform.xy+u_xform.zw;gl_Position.xyz*=gl_Position.w; }";
    const char *fs="layout(location=0) out highp vec4 fc;void main(){fc=vec4(0);}";
    const char *pre="void DoAlphaTest(float a){if(a<u_alphaRef.x||a>=u_alphaRef.y)discard;}";
    char *t=cover_compact(vs);ASSERT(cover_position(t));free(t);
    char f[512],v[512];
    snprintf(f,sizeof(f),"%s%s",pre,fs);
    t=cover_compact(f);ASSERT(cover_fragment(t));free(t);
    const char *extras[]={
        "void DoAlphaTest(float alpha){if(alpha<u_alphaRef.x||alpha>=u_alphaRef.y)discard;}",
        "void DoAlphaTest(float a){a=clamp(a,0.,1.);if(a<u_alphaRef.x||a>=u_alphaRef.y)discard;}",
        "void DoAlphaTest(float x){if(x<u_alphaRef.x||x>=u_alphaRef.y)discard;}"
    };
    for(unsigned i=0;i<sizeof(extras)/sizeof(*extras);i++){
        snprintf(f,sizeof(f),"%s%s",extras[i],fs);
        t=cover_compact(f);ASSERT(cover_unused_test(t)&&cover_fragment(t));free(t);
        snprintf(f,sizeof(f),"%svoid live(){DoAlphaTest(0.);}%s",extras[i],fs);
        t=cover_compact(f);ASSERT(!cover_unused_test(t)&&!cover_fragment(t));free(t);
    }
    const char *reject[]={
        "void DoAlphaTest(float a){}void other(float a){if(a<u_alphaRef.x||a>=u_alphaRef.y)discard;}",
        "void DoAlphaTest(float a);void other(float a){if(a<u_alphaRef.x||a>=u_alphaRef.y)discard;}",
        "void DoAlphaTest(float a){if(a<u_alphaRef.x||a>=u_alphaRef.y)discard;discard;}",
        "void DoAlphaTest(float a){if(a<u_alphaRef.x||b>=u_alphaRef.y)discard;}",
        "void DoAlphaTest(float a){if(x){if(a<u_alphaRef.x||a>=u_alphaRef.y)discard;}}",
        "void DoAlphaTest(float a){if(a<u_alphaRef.x||a>=u_alphaRef.y)discard;}void call(){DoAlphaTest(0.);}",
        "void other(float a){if(a<u_alphaRef.x||a>=u_alphaRef.y)discard;}void DoAlphaTest(float a){}"
    };
    for(unsigned i=0;i<sizeof(reject)/sizeof(*reject);i++){
        snprintf(f,sizeof(f),"%s%s",reject[i],fs);
        t=cover_compact(f);ASSERT(!cover_unused_test(t)&&!cover_fragment(t));free(t);
    }
    const char *bad0[]={"gl_Position.x+=1.;","gl_Position.z-=0.4;","gl_Position.w=0.;",
        "gl_ClipDistance[0]=-1.;","return;","if (c) return;","gl_Position.w=1.0;"};
    for(unsigned i=0;i<sizeof(bad0)/sizeof(*bad0);i++){
        snprintf(v,sizeof(v),"%.*s%s}",(int)strlen(vs)-1,vs,bad0[i]);
        t=cover_compact(v);ASSERT(!cover_position(t));free(t);
    }
    const char *bad1[]={"discard;","if (a>0) discard;","DoAlphaTest(1.0);","gl_FragDepth=0.;",
        "return;","gl_SampleMask[0]=0;","if(a)","demote;","for(int i=0;i<3;i++)"};
    for(unsigned i=0;i<sizeof(bad1)/sizeof(*bad1);i++){
        snprintf(f,sizeof(f),"%slayout(location=0)out vec4 c;void main(){%sc=vec4(1);}",pre,bad1[i]);
        t=cover_compact(f);ASSERT(!cover_fragment(t));free(t);
    }
    ASSERT(!cover_fragment("layout(location=0)outvec3c;voidmain(){c=vec3(0);}"));
    ASSERT(!cover_fragment("layout(location=0)outvec4c;voidmain(){c.rgb=vec3(0);}"));
    ASSERT(!cover_fragment("layout(location=0)outvec4c;voidmain(){a=c;}"));
    const char *intro="layout(location=0)out vec4 col;void main(){";
    const char *loop="for(int i=0;i<3;i++){v[i]*=0.5;}";
    const char *paren_ok[]={"(col=c);","(col=_v1);","vec4 x;(col=x);","(col=VEC);;"};
    const char *paren_bad[]={"(col==c);","f(col=c);","valid&&(col=c);","(col=c.x);","(col=c+v);",
        "(col=call());","((col=c));","(col.rgb=c);","(col=c);f();","(mycol=c);","(col=1);"};
    for(unsigned n=0;n<2;n++){
        for(unsigned i=0;i<sizeof(paren_ok)/sizeof(*paren_ok);i++){
            snprintf(f,sizeof(f),"%s%s%s%s}",pre,intro,n?loop:"",paren_ok[i]);
            t=cover_compact(f);ASSERT(cover_fragment(t));free(t);
        }
        for(unsigned i=0;i<sizeof(paren_bad)/sizeof(*paren_bad);i++){
            snprintf(f,sizeof(f),"%s%s%s%s}",pre,intro,n?loop:"",paren_bad[i]);
            t=cover_compact(f);ASSERT(!cover_fragment(t));free(t);
        }
    }
    const char *ok[]={"col=vec4(0);","col.rgb=c.rgb;col.a=0.5;","col.a=x;col.rgb=y;"};
    const char *bad[]={"col.rgb=c.rgb;","col.a=0.5;","col.r=x;col.a=y;","col.a==x;col.rgb=c;",
        "if(a)col=vec4(1);","return;col=vec4(1);","mycol=vec4(1);","discard;col=vec4(1);",
        "for(int k=0;k<3;k++){col=vec4(1);}","vec4 u=col;","col.rgb+=x;col.a=y;"};
    for(unsigned n=0;n<2;n++){
        for(unsigned i=0;i<sizeof(ok)/sizeof(*ok);i++){
            snprintf(f,sizeof(f),"%s%s%s%s}",pre,intro,n?loop:"",ok[i]);
            t=cover_compact(f);ASSERT(cover_fragment(t));free(t);
        }
        for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){
            snprintf(f,sizeof(f),"%s%s%s%s}",pre,intro,n?loop:"",bad[i]);
            t=cover_compact(f);ASSERT(!cover_fragment(t));free(t);
        }
    }
    ASSERT(!cover_fragment("layout(location=0)outvec4fc;voidmain(){for(;;){fc.a=0.;}fc.rgb=x;}"));
    ASSERT(!cover_fragment("layout(location=0)outvec4fc;voidmain(){for(;;){if(a)return;}fc=b;}"));
    ASSERT(!cover_fragment("layout(location=0)outvec4fc;voidmain(){for(;;){discard;}fc=b;}"));
    ASSERT(!cover_fragment("layout(location=0)outvec4fc;voidmain(){for(;;){fc=b;}}"));
    ASSERT(!cover_position("voidmain(){gl_Position=in_pos;}"));
    float points[4][7]={{0,0,-1,.9f},{1024,0,-1,.9f},{0,512,-1,.9f},{1024,512,-1,.9f}};
    uint16_t ids[6]={0,1,2,1,3,2};
    Attr attr={.source=1,.type=GL_FLOAT,.stride=28,.n=4,.enabled=1};
    Geometry verts={.shadow=(uint8_t*)points,.size=sizeof(points),.filled=sizeof(points)};
    Geometry ix={.shadow=(uint8_t*)ids,.size=sizeof(ids),.filled=sizeof(ids)};
    unsigned yes=0;
    for(unsigned pat=0;pat<4096;pat++){
        for(unsigned i=0;i<6;i++)ids[i]=(pat>>(2*i))&3;
        int two=cover_rectangle(&attr,&verts,&ix,GL_UNSIGNED_SHORT,0);
        int valid=1;
        for(unsigned i=0;i<2;i++){
            const uint16_t *q=ids+3*i;
            valid&=q[0]!=q[1]&&q[1]!=q[2]&&q[0]!=q[2];
        }
        unsigned sum=0;
        for(unsigned j=0;j<4;j++){
            int count=0;
            for(unsigned i=0;i<6;i++)count+=ids[i]==j;
            valid&=count>0;
            if(count==2)sum+=j;
        }
        ASSERT(two==(valid&&sum==3));
        yes+=two;
    }
    ASSERT(yes==144);
    memcpy(ids,(uint16_t[]){0,1,2,1,3,2},sizeof(ids));
    ASSERT(cover_rectangle(&attr,&verts,&ix,GL_UNSIGNED_SHORT,0));
    ASSERT(!cover_rectangle(&attr,&verts,&ix,GL_UNSIGNED_SHORT,2));
    ASSERT(!cover_rectangle(&attr,&verts,&ix,GL_UNSIGNED_INT,~(uintptr_t)3));
    uint32_t wide[6]={0,1,2,1,3,2};
    Geometry iw={.shadow=(uint8_t*)wide,.size=sizeof(wide),.filled=sizeof(wide)};
    ASSERT(cover_rectangle(&attr,&verts,&iw,GL_UNSIGNED_INT,0));
    wide[2]=UINT32_MAX;ASSERT(!cover_rectangle(&attr,&verts,&iw,GL_UNSIGNED_INT,0));
    for(unsigned i=0;i<4;i++)for(unsigned k=0;k<4;k++){
        float saved=points[i][k];
        points[i][k]=NAN;ASSERT(!cover_rectangle(&attr,&verts,&ix,GL_UNSIGNED_SHORT,0));
        points[i][k]=saved+.01f;ASSERT(!cover_rectangle(&attr,&verts,&ix,GL_UNSIGNED_SHORT,0));
        points[i][k]=saved;
    }
    Program p={.pos4=1,.attributes=0x21,.samplers=1,.cover_xform=3};
    p.slots[3]=(Slot){0,16,1};p.nbytes=16;
    memcpy(p.data,(float[]){2.f/W,-2.f/H,-1,1},16);
    __typeof__(state) old=state;
    VertexArray prior=geom.va;
    Geometry prior_ix=geom.vbo[2];geom.va.attrs[0]=attr;geom.va.index=2;geom.vbo[2]=ix;
    for(unsigned mask=0;mask<1024;mask++){
        RenderFrame f={0};f.tail.primary=(VkCommandBuffer)(uintptr_t)1;f.tail.color.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;
        state.view=(VkViewport){0,0,W,H,0,1};
        state.rect=(VkRect2D){{0,0},{W,H}};
        state.fixed=(FixedState){.depth_test=1,.depth_func=GL_ALWAYS,.mask=15};
        if(mask&1)state.fixed.cull=1;
        if(mask&2)state.fixed.blend=1;
        if(mask&4)state.fixed.stencil=1;
        if(mask&8)state.fixed.mask=7;
        if(mask&16)state.fixed.depth_func=GL_LEQUAL;
        if(mask&32){state.fixed.scissor=1;state.rect.extent.width--;}
        if(mask&64)state.view.x=1;
        if(mask&128)state.fixed.offset=1;
        if(mask&256)state.view.height=H-1;
        if(mask&512)state.fixed.mask=0;
        cover_draw(&f,&p,&verts,GL_TRIANGLES,0,6,GL_UNSIGNED_SHORT,0);
        ASSERT(f.tail.checked&&f.tail.color.loadOp==(mask?VK_ATTACHMENT_LOAD_OP_LOAD:VK_ATTACHMENT_LOAD_OP_DONT_CARE));
        state.fixed=(FixedState){.mask=15};
        cover_draw(&f,&p,&verts,GL_TRIANGLES,0,6,GL_UNSIGNED_SHORT,0);
        ASSERT(f.tail.color.loadOp==(mask?VK_ATTACHMENT_LOAD_OP_LOAD:VK_ATTACHMENT_LOAD_OP_DONT_CARE));
    }
    ASSERT(overwrite.seen==1024&&overwrite.changed==1);
    cover_close();
    state=old;geom.va=prior;geom.vbo[2]=prior_ix;
    puts("Fullscreen overwrite: 4096 triangle pairs, 1024 state combinations, shader and bounds guards");
}
