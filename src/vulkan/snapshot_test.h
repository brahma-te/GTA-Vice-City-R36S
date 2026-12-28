#pragma once
static void snapshot_test(void){
    const char *vs="layout(location=5)invec2in_tex0;outvec2v_tex0;voidmain(){v_tex0=in_tex0;}";
    const char *fs="uniformsampler2Dtex0;invec2v_tex0;voidmain(){c=texture(tex0,vec2(v_tex0.x,1.0-v_tex0.y));}";
    ASSERT(cover_lookup(vs,fs));
    ASSERT(!cover_lookup("v_tex0=in_tex0;",fs));
    ASSERT(!cover_lookup(vs,"uniformsampler2Dtex0;invec2v_tex0;voidmain(){c=texture(tex0,vec2(v_tex0.x,v_tex0.y));}"));
    char suffix[512];snprintf(suffix,sizeof(suffix),"%svec2 x=v_tex0;",fs);
    ASSERT(!cover_lookup(vs,suffix));
    for(unsigned h=0;h<=2;h++)for(unsigned last=0;last<=2;last++){
        unsigned pick=other_slot(last,h);
        ASSERT(pick>=1&&pick<=2&&pick!=h);
    }
    float points[5][7]={{0,0,-1,.9f,1,0,0},{1024,0,-1,.9f,1,1,0},
        {1024,512,-1,.9f,1,1,1},{0,512,-1,.9f,1,0,1},{0,0,-1,.9f,1,0,0}};
    float original[5][7];memcpy(original,points,sizeof(points));
    uint16_t idx[]={11,0,1,2,0,2,3};
    Geometry verts={.shadow=(uint8_t*)points,.size=sizeof(points),.filled=sizeof(points)};
    Geometry indices={.shadow=(uint8_t*)idx,.size=sizeof(idx),.filled=sizeof(idx)};
    Attr a[6]={{.source=2,.type=GL_FLOAT,.stride=28,.n=4,.enabled=1},
        [5]={.source=2,.type=GL_FLOAT,.stride=28,.n=2,.enabled=1,.offset=20}};
    uint8_t scratch[114];memset(scratch,0x6c,sizeof(scratch));
    ASSERT(snapshot_flip(scratch+1,a,&verts,&indices,GL_UNSIGNED_SHORT,2));
    ASSERT(scratch[0]==0x6c&&scratch[113]==0x6c&&!memcmp(original,points,sizeof(points)));
    for(unsigned i=0;i<16;i++)
        ASSERT(snapshot_redirect(i&1,i&2,i&4,i&8)==(i==1));
    for(unsigned k=0;k<4;k++)points[k][3]=.05f;
    ASSERT(snapshot_flip(scratch+1,a,&verts,&indices,GL_UNSIGNED_SHORT,2));
    for(unsigned k=0;k<4;k++){
        float q[7];memcpy(q,scratch+1+k*28,28);
        ASSERT(q[2]==-1.f&&q[3]==.05f&&q[6]==1.f-points[k][6]);
        points[k][3]=.9f;ASSERT(!snapshot_flip(scratch+1,a,&verts,&indices,GL_UNSIGNED_SHORT,2));
        points[k][3]=.05f;
    }
    const float invalid[]={0.f,-.05f,.05001f,.04999f,.2f,4.1f,NAN,INFINITY};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++){
        for(unsigned k=0;k<4;k++)points[k][3]=invalid[i];
        ASSERT(!snapshot_flip(scratch+1,a,&verts,&indices,GL_UNSIGNED_SHORT,2));
    }
    for(unsigned k=0;k<4;k++){points[k][3]=.05f;points[k][2]=0;}
    ASSERT(!snapshot_flip(scratch+1,a,&verts,&indices,GL_UNSIGNED_SHORT,2));
    memcpy(points,original,sizeof(points));
    ASSERT(snapshot_flip(scratch+1,a,&verts,&indices,GL_UNSIGNED_SHORT,2));
    ASSERT(scratch[0]==0x6c&&scratch[113]==0x6c);
    for(unsigned k=0;k<4;k++){
        ASSERT(snapshot_flip(scratch+1,a,&verts,&indices,GL_UNSIGNED_SHORT,2));
        float q[7];memcpy(q,scratch+1+k*28,28);
        ASSERT(!memcmp(q,points[k],24)&&q[6]==1.f-points[k][6]);
        for(unsigned j=5;j<7;j++){
            points[k][j]+=.001f;
            ASSERT(!snapshot_flip(scratch+1,a,&verts,&indices,GL_UNSIGNED_SHORT,2));
            points[k][j]=original[k][j];
        }
    }
    idx[1]=4;ASSERT(!snapshot_flip(scratch+1,a,&verts,&indices,GL_UNSIGNED_SHORT,2));idx[1]=0;
    a[5].offset=16;ASSERT(!snapshot_flip(scratch+1,a,&verts,&indices,GL_UNSIGNED_SHORT,2));
    a[5].offset=20;ASSERT(!snapshot_flip(scratch+1,a,&verts,&indices,GL_UNSIGNED_SHORT,4));
    for(unsigned y=0;y<H;y++)for(unsigned x=0;x<W;x++){
        float u=((float)x+.5f)/1024.f,v=((float)y+.5f)/512.f;
        unsigned old_x=(unsigned)(u*1024),old_y=(unsigned)((1.f-v)*512);
        unsigned new_y=(unsigned)((1.f-(1.f-v))*512);
        ASSERT(old_x==x&&old_y>=32&&old_y<512&&H-1-(old_y-32)==y&&new_y==y);
    }
    Texture t={.image={.img=(VkImage)(uintptr_t)1,.fmt=VK_FORMAT_R8G8B8A8_UNORM},
        .rgb=1,.width=1024,.height=512,.levels=1,.layout=TEX_LAYOUT};
    ASSERT(snapshot_target(&t));t.rgb=0;ASSERT(!snapshot_target(&t));t.rgb=1;
    Texture other={0};
    snapshot.owner=&t;snapshot.pending=snapshot.saved=2;
    snapshot_reset(&other);ASSERT(snapshot.owner==&t&&!snapshot.deleted);
    snapshot_reset(&t);ASSERT(!snapshot.owner&&snapshot.deleted==1&&snapshot.pending==2);
    memset(&snapshot,0,sizeof(snapshot));
    {
        __typeof__(state) old=state;
        VertexArray va=geom.va;
        Geometry prev=geom.vbo[3];
        Texture before=tex.table[23],*copy=tex.table+23;
        RenderFrame *prior=gpu.current;RenderFrame frame={.pass=1};gpu.current=&frame;
        Program p={.pos4=1,.attributes=0x21,.samplers=1,.cover_xform=3,.snapshot_lookup=1,
                   .tile_fragment=(VkShaderModule)(uintptr_t)1};
        p.slots[3]=(Slot){0,16,1};p.nbytes=16;
        memcpy(p.data,(float[]){2.f/W,-2.f/H,-1,1},16);
        memcpy(geom.va.attrs,a,sizeof(a));geom.va.index=3;geom.vbo[3]=indices;
        state.framebuffer=0;state.texture[0]=23;
        state.view=(VkViewport){0,0,W,H,0,1};
        state.fixed=(FixedState){.mask=15,.depth_test=1,.depth_func=GL_ALWAYS};
        *copy=t;copy->filter.min=copy->filter.mag=GL_NEAREST;
        for(unsigned j=0;j<1024;j++){
            tile_post.slot=(j&1)?0:2;tile_post.wrote=!!(j&2);
            frame.pass=!(j&4);frame.held=(VkCommandBuffer)(uintptr_t)!!(j&8);
            state.framebuffer=!!(j&16);
            snapshot.active=!!(j&32);snapshot.pending=!!(j&64);
            snapshot.owner=j&128?&other:copy;
            copy->rgb=!(j&256);
            ASSERT(tile_arm(&frame,copy,!(j&512))==(j==0));
            if(!j){
                ASSERT(!snapshot.owner&&snapshot.discarded==1&&tile_post.pending==copy);
                ASSERT(!tile_arm(&frame,copy,1));
                snapshot_reset(&other);ASSERT(tile_post.pending==copy);
                snapshot_reset(copy);ASSERT(!tile_post.pending&&tile_post.cancelled==1);
            }else ASSERT(!tile_post.pending);
        }
        ASSERT(tile_post.requests==1&&snapshot.discarded==1);
        snapshot.active=snapshot.pending=0;snapshot.owner=NULL;
        tile_post.slot=2;tile_post.wrote=0;frame.pass=1;frame.held=VK_NULL_HANDLE;
        state.framebuffer=0;copy->rgb=1;
        ASSERT(tile_arm(&frame,copy,1));
        for(unsigned j=0;j<4096;j++){
            copy->filter.min=j&1?GL_LINEAR:GL_NEAREST;
            copy->filter.mag=j&2?GL_LINEAR:GL_NEAREST;
            p.snapshot_lookup=!(j&4);
            state.texture[0]=j&8?0:23;
            frame.pass=!(j&16);
            state.fixed.blend=!!(j&32);
            p.tile_fragment=(VkShaderModule)(uintptr_t)!(j&64);
            points[2][6]=j&128?.999f:1.f;
            state.view.width=j&256?W-1:W;
            ASSERT(tile_matches(&p,&verts,j&512?GL_LINES:GL_TRIANGLES,0,j&1024?3:6,
                                GL_UNSIGNED_SHORT,j&2048?4:2)==(j==0));
        }
        *copy=t;copy->filter.min=copy->filter.mag=GL_NEAREST;frame.pass=1;
        points[2][6]=1.f;state.view.width=W;state.fixed.blend=0;
        p.snapshot_lookup=1;p.tile_fragment=(VkShaderModule)(uintptr_t)1;state.texture[0]=23;
        ASSERT(tile_matches(&p,&verts,GL_TRIANGLES,0,6,GL_UNSIGNED_SHORT,2));
        tile_commit();
        ASSERT(!tile_post.pending&&tile_post.wrote&&tile_post.requests==2&&tile_post.completed==1);
        ASSERT(snapshot.saved==2&&snapshot.owner==copy&&snapshot.recorded==1&&snapshot.post==1);
        ASSERT(!tile_arm(&frame,copy,1));
        snapshot_reset(copy);ASSERT(!snapshot.owner&&snapshot.deleted==1);
        memset(&snapshot,0,sizeof(snapshot));memset(&tile_post,0,sizeof(tile_post));
        *copy=before;geom.va=va;geom.vbo[3]=prev;gpu.current=prior;state=old;
        ASSERT(!memcmp(original,points,sizeof(points)));
        puts("Tile colour: 1024 activation and 4096 draw guards, ownership and cancellation");
    }
    puts("Deferred screen: 307200 texel centres, UV bounds, target lifetime and fallback guards");
}
