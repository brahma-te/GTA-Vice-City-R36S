/* Cache each distinct geometry layout + draw state. Vulkan command recording
 * has no shader compilation or pipeline creation on cache hits. */
#pragma once
enum { PIPE_BINS=512 };
#include "pipeline_state.h"
static struct {
    unsigned enabled,diagnostic,shapes,prepared,created;
    uint64_t changed,lookups;
    FILE *csv;
} variants;
static void variants_begin(void){
    variants.enabled=getenv("VKT_SHARED_STATES")!=NULL;
    variants.diagnostic=variants.enabled&&gpu.diagnostic;
    if(variants.diagnostic&&!gpu.verify){
        variants.csv=fopen("draw-keys.csv","wx");ASSERT(variants.csv);
        fprintf(variants.csv,"frame,number,program,attributes,samplers,pos4,translation,topology,depth,stride,missing,inverted,solid,grouped,base,dual,local,depth_test,depth_write,blend,cull,stencil,mask,scissor,offset,depth_func,src,dst,src_alpha,dst_alpha,front,culled,st_func,st_sfail,st_depth_fail,st_pass,st_read_mask,st_write_mask,st_reference,a0,a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,us\n");
    }
}
typedef struct Pipeline {
    struct Pipeline *next;
    PipelineKey key;
    unsigned anticipate;
    VkPipeline pipe;
} Pipeline;
static struct { Pipeline *buckets[PIPE_BINS],*last;unsigned count; } pipes;
static VkBlendFactor blend_factor(GLenum x){
    switch(x){
        case GL_ZERO:return VK_BLEND_FACTOR_ZERO;
        case GL_ONE:return VK_BLEND_FACTOR_ONE;
        case GL_SRC_COLOR:return VK_BLEND_FACTOR_SRC_COLOR;
        case GL_ONE_MINUS_SRC_COLOR:return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
        case GL_DST_COLOR:return VK_BLEND_FACTOR_DST_COLOR;
        case GL_ONE_MINUS_DST_COLOR:return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
        case GL_SRC_ALPHA:return VK_BLEND_FACTOR_SRC_ALPHA;
        case GL_ONE_MINUS_SRC_ALPHA:return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        case GL_DST_ALPHA:return VK_BLEND_FACTOR_DST_ALPHA;
        case GL_ONE_MINUS_DST_ALPHA:return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
        case GL_SRC_ALPHA_SATURATE:return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
        default:fail("blend factor %x",x);
    }
}
static VkStencilOp stencil_op(GLenum x){
    switch(x){
        case GL_KEEP:return VK_STENCIL_OP_KEEP;
        case GL_REPLACE:return VK_STENCIL_OP_REPLACE;
        case GL_ZERO:return VK_STENCIL_OP_ZERO;
        case GL_INCR:return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
        case GL_DECR:return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
        case GL_INVERT:return VK_STENCIL_OP_INVERT;
        case GL_INCR_WRAP:return VK_STENCIL_OP_INCREMENT_AND_WRAP;
        case GL_DECR_WRAP:return VK_STENCIL_OP_DECREMENT_AND_WRAP;
        default:fail("stencil op %x",x);
    }
}
static VkPrimitiveTopology primitive(GLenum x){
    switch(x){
        case GL_POINTS:return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
        case GL_LINES:return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
        case GL_LINE_STRIP:return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
        case GL_TRIANGLES:return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        case GL_TRIANGLE_STRIP:return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        case GL_TRIANGLE_FAN:return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
        default:fail("primitive %x",x);
    }
}
static inline VkFormat element_type(const Attr *a){
    if(a->type==GL_FLOAT){
        switch(a->n){
            case 2:return VK_FORMAT_R32G32_SFLOAT;
            case 3:return VK_FORMAT_R32G32B32_SFLOAT;
            case 4:return VK_FORMAT_R32G32B32A32_SFLOAT;
        }
    }
    if(a->type==GL_UNSIGNED_BYTE&&a->n==4)
        return a->norm?VK_FORMAT_R8G8B8A8_UNORM:VK_FORMAT_R8G8B8A8_USCALED;
    fail("vertex %x %d %d",a->type,a->n,a->norm);
}
static VkPipeline create_pipeline(const PipelineKey *k){
    uint64_t start=ticks();
    Program *p=state.program;
    VkPipelineShaderStageCreateInfo sh[2]={
        {INFO(PIPELINE_SHADER_STAGE_CREATE_INFO),.stage=VK_SHADER_STAGE_VERTEX_BIT,.pName="main",.module=
          k->translation?(k->grouped?p->translated_batch:p->translated):(k->grouped?p->batch_vert:p->vert)},
        {INFO(PIPELINE_SHADER_STAGE_CREATE_INFO),.stage=VK_SHADER_STAGE_FRAGMENT_BIT,.pName="main",.module=k->local?p->tile_fragment:k->base?(k->solid?p->base_solid:p->base_frag):k->grouped?(k->solid?p->batch_solid:p->batch_frag):(k->solid?p->solid_fragment:p->frag)}
    };
    VkVertexInputBindingDescription bindings[]={{0,k->stride,VK_VERTEX_INPUT_RATE_VERTEX},{1,0,VK_VERTEX_INPUT_RATE_VERTEX}};
    VkVertexInputAttributeDescription attrs[MAX_ATTR];
    int count=0;
    for(int i=0;i<MAX_ATTR;i++)if(p->attributes&(1u<<i))
        attrs[count++]=(VkVertexInputAttributeDescription){i,!!(k->missing&(1u<<i)),k->format[i].format,k->format[i].offset};
    VkPipelineVertexInputStateCreateInfo vert={INFO(PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO),
        .vertexBindingDescriptionCount=k->missing?2:1,.pVertexBindingDescriptions=bindings,
        .vertexAttributeDescriptionCount=count,.pVertexAttributeDescriptions=attrs};
    VkPipelineInputAssemblyStateCreateInfo input={INFO(PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO),.topology=k->topology,
        .primitiveRestartEnable=k->grouped&&k->topology==VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP};
    VkPipelineViewportStateCreateInfo viewport={INFO(PIPELINE_VIEWPORT_STATE_CREATE_INFO),.viewportCount=1,.scissorCount=1};
    const FixedState *s=&k->fixed;
    ASSERT(!s->offset);
    VkPipelineRasterizationStateCreateInfo raster={INFO(PIPELINE_RASTERIZATION_STATE_CREATE_INFO),.lineWidth=1,.polygonMode=VK_POLYGON_MODE_FILL,
        .frontFace=((s->front==GL_CCW)^k->inverted)?VK_FRONT_FACE_CLOCKWISE:VK_FRONT_FACE_COUNTER_CLOCKWISE,
        .cullMode=!s->cull?VK_CULL_MODE_NONE:s->culled==GL_BACK?VK_CULL_MODE_BACK_BIT:s->culled==GL_FRONT?VK_CULL_MODE_FRONT_BIT:VK_CULL_MODE_FRONT_AND_BACK};
    /* Request the diamond exit rule for aliased lines. Triangles,
     * points and post-processing keep their ordinary fill rules. */
    VkPipelineRasterizationLineStateCreateInfoEXT line={INFO(PIPELINE_RASTERIZATION_LINE_STATE_CREATE_INFO_EXT),
        .lineRasterizationMode=VK_LINE_RASTERIZATION_MODE_BRESENHAM_EXT};
    if(vk.bresenham&&(k->topology==VK_PRIMITIVE_TOPOLOGY_LINE_LIST||k->topology==VK_PRIMITIVE_TOPOLOGY_LINE_STRIP))
        raster.pNext=&line;
    VkPipelineMultisampleStateCreateInfo ms={INFO(PIPELINE_MULTISAMPLE_STATE_CREATE_INFO),.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT};
    VkPipelineColorBlendAttachmentState att={.colorWriteMask=s->mask,.blendEnable=s->blend,.srcColorBlendFactor=blend_factor(s->src),
        .srcAlphaBlendFactor=blend_factor(s->src_alpha),.dstColorBlendFactor=blend_factor(s->dst),.dstAlphaBlendFactor=blend_factor(s->dst_alpha)};
    ASSERT(!k->local||(k->dual&&k->inverted&&p->tile_fragment&&!s->blend&&s->mask==15));
    VkPipelineColorBlendAttachmentState pair[2]={att,{.colorWriteMask=k->local?15u:0u}};
    VkPipelineColorBlendStateCreateInfo color={INFO(PIPELINE_COLOR_BLEND_STATE_CREATE_INFO),
        .attachmentCount=k->dual?2u:1u,.pAttachments=pair};
    VkStencilOpState face={.failOp=stencil_op(s->face.sfail),.passOp=stencil_op(s->face.pass),.depthFailOp=stencil_op(s->face.depth_fail),
        .compareOp=s->face.func-GL_NEVER,.compareMask=s->face.read_mask,.writeMask=s->face.write_mask,.reference=(uint32_t)s->face.reference};
    VkPipelineDepthStencilStateCreateInfo ds={INFO(PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO),
        .depthTestEnable=s->depth_test&&k->depth,.depthWriteEnable=s->depth_test&&s->depth_write&&k->depth,
        .depthCompareOp=s->depth_func-GL_NEVER,.stencilTestEnable=s->stencil&&k->depth,.front=face,.back=face};
    VkDynamicState dyns[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn={INFO(PIPELINE_DYNAMIC_STATE_CREATE_INFO),.dynamicStateCount=2,.pDynamicStates=dyns};
    VkFormat format=k->inverted?VK_FORMAT_B8G8R8A8_UNORM:VK_FORMAT_R8G8B8A8_UNORM;
    VkFormat formats[2]={format,VK_FORMAT_B8G8R8A8_UNORM};
    VkPipelineRenderingCreateInfo render={INFO(PIPELINE_RENDERING_CREATE_INFO),
        .colorAttachmentCount=color.attachmentCount,.pColorAttachmentFormats=formats,
        .depthAttachmentFormat=k->depth,.stencilAttachmentFormat=k->depth};
    VkGraphicsPipelineCreateInfo pi={INFO(GRAPHICS_PIPELINE_CREATE_INFO),.stageCount=2,.pStages=sh,.pNext=&render,.layout=gpu.layout,
        .pVertexInputState=&vert,.pInputAssemblyState=&input,.pViewportState=&viewport,.pRasterizationState=&raster,
        .pMultisampleState=&ms,.pColorBlendState=&color,.pDepthStencilState=&ds,.pDynamicState=&dyn};
    VkPipeline pipe;
    OK(vkCreateGraphicsPipelines(vk.dev,gpu.cache,1,&pi,NULL,&pipe));
    uint64_t elapsed=ticks()-start;
    gpu.current->compiled+=elapsed;
    pipes.count++;
    if(variants.csv){
        /* Numeric pipeline state only. No shader, uniform, image or geometry data. */
        fprintf(variants.csv,"%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u",
            (unsigned)gpu.index,
            (unsigned)pipes.count,
            (unsigned)p->id,
            (unsigned)p->attributes,
            (unsigned)p->samplers,
            (unsigned)p->pos4,
            (unsigned)k->translation,
            (unsigned)k->topology,
            (unsigned)k->depth,
            (unsigned)k->stride,
            (unsigned)k->missing,
            (unsigned)k->inverted,
            (unsigned)k->solid,
            (unsigned)k->grouped,
            (unsigned)k->base,
            (unsigned)k->dual,
            (unsigned)k->local,
            (unsigned)s->depth_test,
            (unsigned)s->depth_write,
            (unsigned)s->blend,
            (unsigned)s->cull,
            (unsigned)s->stencil,
            (unsigned)s->mask,
            (unsigned)s->scissor,
            (unsigned)s->offset,
            (unsigned)s->depth_func,
            (unsigned)s->src,
            (unsigned)s->dst,
            (unsigned)s->src_alpha,
            (unsigned)s->dst_alpha,
            (unsigned)s->front,
            (unsigned)s->culled,
            (unsigned)s->face.func,
            (unsigned)s->face.sfail,
            (unsigned)s->face.depth_fail,
            (unsigned)s->face.pass,
            (unsigned)s->face.read_mask,
            (unsigned)s->face.write_mask,
            (unsigned)s->face.reference);
        for(unsigned i=0;i<MAX_ATTR;i++)
            fprintf(variants.csv,",%u",((unsigned)k->format[i].offset<<16)|k->format[i].format);
        fprintf(variants.csv,",%llu\n",(unsigned long long)(elapsed/1000));
    }
    if(gpu.diagnostic)fprintf(stderr,"VKP %u #%u program=%u geom=%u missing=%x layout=%x color=%x mode=%x depth=%d blend=%d cull=%d %.3f ms\n",
        gpu.index,pipes.count,p->id,k->stride,k->missing,p->attributes,s->mask,k->topology,s->depth_test,s->blend,s->cull,elapsed/1e6);
    return pipe;
}
static inline VkPipeline find_pipeline(PipelineKey *key){
    if(variants.enabled){
        unsigned mask=share_fixed(key);
        if(variants.diagnostic){variants.lookups++;variants.changed+=!!mask;}
    }
    if(gpu.fast && pipes.last && !memcmp(key,&pipes.last->key,sizeof(*key)))return pipes.last->pipe;
    const uint32_t *data=(const uint32_t*)key;
    uint32_t h=0x84222325;
    for(unsigned i=0;i<sizeof(*key)/4;i++)h=(h^data[i])*16777619u;
    h^=h>>16;
    Pipeline **slot=&pipes.buckets[h&(PIPE_BINS-1)];
    for(Pipeline *p=*slot;p;p=p->next)
        if(!memcmp(key,&p->key,sizeof(*key))){pipes.last=p;return p->pipe;}
    Pipeline *p=malloc(sizeof(*p));ASSERT(p);
    p->key=*key;p->pipe=create_pipeline(key);p->anticipate=0;p->next=*slot;*slot=p;pipes.last=p;
    return p->pipe;
}
#include "drive_start.h"
#include "overlay.h"
static void prewarm_variants(Program *p,PipelineKey key){
    if(!getenv("VKT_VARIANTS"))return;
    ASSERT(state.program==p&&!key.grouped&&!key.translation&&!key.base&&key.serial==p->serial);
    unsigned flags=warm_selection(p,key.solid);
    key.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    key.fixed.cull=key.fixed.blend=0;
    key.fixed.src=key.fixed.src_alpha=GL_ONE;
    key.fixed.dst=key.fixed.dst_alpha=GL_ZERO;
    if(flags&WARM_OPAQUE){
        PipelineKey extra=key;
        extra.solid=1;
        find_pipeline(&extra);
    }
    if(flags&WARM_LEVEL){
        key.grouped=key.base=1;
        key.fixed.cull=1;
        find_pipeline(&key);
        if(flags&WARM_TRANSLATION){
            key.translation=1;
            find_pipeline(&key);
        }
    }
}
static void prewarm_overlay(Program *p){
    OverlayLayout l;
    if(!overlay_layout(&l,p->pos4,p->attributes,p->samplers))return;
    PipelineKey k={.serial=p->serial,.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .depth=vk.depth,.stride=l.stride,.inverted=gpu.kms};
    k.fixed=(FixedState){.depth_test=1,.depth_func=GL_ALWAYS,.blend=l.blend,.mask=15,
        .front=GL_CCW,.culled=GL_BACK,.face={GL_ALWAYS,GL_KEEP,GL_KEEP,GL_KEEP,0,0,0}};
    k.fixed.src=k.fixed.src_alpha=l.blend?GL_SRC_ALPHA:GL_ONE;
    k.fixed.dst=k.fixed.dst_alpha=l.blend?GL_ONE_MINUS_SRC_ALPHA:GL_ZERO;
    k.format[0].format=VK_FORMAT_R32G32B32A32_SFLOAT;
    if(l.colour){k.format[2].format=VK_FORMAT_R8G8B8A8_UNORM;k.format[2].offset=16;}
    k.format[5].format=VK_FORMAT_R32G32_SFLOAT;k.format[5].offset=20;
    if(l.dual){k.format[6].format=VK_FORMAT_R32G32_SFLOAT;k.format[6].offset=28;}
    Program *old=state.program;
    state.program=p;
    find_pipeline(&k);
    if(p->solid_fragment){k.solid=1;find_pipeline(&k);}
    state.program=old;
}
/* Compile a representative pipeline before the first scene. Other combinations
 * of topology and fixed state can then reuse Mali's vertex/fragment code. */
static void prewarm(GLuint id){
    if(!getenv("VKT_WARM"))return;
    Program *p=programs+id;
    if(!p->valid)return;
    if(p->pos4){
        if(getenv("VKT_OVERLAY"))prewarm_overlay(p);
        return;
    }
    unsigned attrs=p->attributes;
    if(attrs!=0x25 && attrs!=0x27 && attrs!=0x65 && attrs!=0x3f && attrs!=0x3d && attrs!=0x21)return;
    if(id>70)return;
    PipelineKey key={.fixed=state.fixed,.serial=p->serial,.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .depth=vk.depth,.inverted=gpu.kms};
    key.fixed.depth_test=1; key.fixed.depth_write=1;key.fixed.depth_func=GL_LEQUAL;
    key.fixed.face=(StencilGL){GL_ALWAYS,GL_KEEP,GL_KEEP,GL_KEEP,0,0,0};
    key.format[0].format=VK_FORMAT_R32G32B32_SFLOAT;
    if(attrs&2u){
        key.stride=32;key.missing=4;
        key.format[1].format=VK_FORMAT_R32G32B32_SFLOAT;key.format[1].offset=12;
        key.format[2].format=VK_FORMAT_R32G32B32A32_SFLOAT;
        key.format[5].offset=24;
    }else{
        key.stride=24;
        if(attrs&4u){key.format[2].format=VK_FORMAT_R8G8B8A8_UNORM;key.format[2].offset=12;}
        key.format[5].offset=16;
    }
    key.format[5].format=VK_FORMAT_R32G32_SFLOAT;
    if(attrs&64u){key.missing|=64;key.format[6].format=VK_FORMAT_R32G32B32A32_SFLOAT;}
    if(attrs&8u){
        key.stride=52;key.format[3].offset=32;key.format[3].format=VK_FORMAT_R32G32B32A32_SFLOAT;
        key.format[4].offset=48;key.format[4].format=VK_FORMAT_R8G8B8A8_USCALED;
    }
    Program *old=state.program;
    state.program=p;
    find_pipeline(&key);
    prewarm_variants(p,key);
    if(variants.enabled&&skin_shape(&key,attrs)){
        PipelineKey alternate=key;
        variants.shapes++;
        for(int dual=0;dual<=!!vk.tile;dual++)for(int write=0;write<=1;write++){
            skin_style(&alternate,dual,write);
            unsigned before=pipes.count;
            find_pipeline(&alternate);
            variants.created+=pipes.count-before;
            variants.prepared++;
        }
    }
    if(p->batch_vert){key.grouped=1;find_pipeline(&key);key.grouped=0;}
    if(p->translated){
        key.translation=1;find_pipeline(&key);
        if(p->translated_batch){key.grouped=1;find_pipeline(&key);key.grouped=0;}
        key.translation=0;
    }
    if(p->alpha<0){
        for(unsigned j=1;j<MAX_PROGRAM;j++){
            Program *base=programs+j;
            if(base->solid_fragment&&base->attributes==attrs&&base->samplers==p->samplers){
                state.program=base;key.serial=base->serial;key.solid=1;
                find_pipeline(&key);
                prewarm_variants(base,key);
                if(base->batch_solid){key.grouped=1;find_pipeline(&key);key.grouped=0;}
                if(base->translated){
                    key.translation=1;find_pipeline(&key);
                    if(base->translated_batch&&base->batch_solid){key.grouped=1;find_pipeline(&key);key.grouped=0;}
                    key.translation=0;
                }
            }
        }
    }
    state.program=old;
}
static void drop_pipes(void){
    drive_stop();
    for(unsigned i=0;i<PIPE_BINS;i++){
        while(pipes.buckets[i]){
            Pipeline *p=pipes.buckets[i];
            vkDestroyPipeline(vk.dev,p->pipe,NULL);pipes.buckets[i]=p->next;free(p);
        }
    }
    if(variants.diagnostic)fprintf(stderr,
        "VK sharing lookups=%llu changed=%llu shapes=%u prepared=%u created=%u keys=%u\n",
        (unsigned long long)variants.lookups,(unsigned long long)variants.changed,
        variants.shapes,variants.prepared,variants.created,pipes.count);
    if(variants.csv)ASSERT(!fclose(variants.csv));
    memset(&variants,0,sizeof(variants));
    pipes.count=0;pipes.last=NULL;
}
static struct { uint64_t count,hits,indices,low,high,disabled,valid; } particles;
static void render(GLenum mode,GLint first,GLsizei count,GLenum type,const void *indices){
    if(count==0)return;
    RenderFrame *f=gpu.current;
    ASSERT(first>=0&&count>0&&state.program&&state.program->valid);
    Geometry post;
    uint8_t data[112];
    int adjusted=0,local=0;
    if(tile_post.pending){
        unsigned id=geom.va.attrs[0].source;
        local=id&&id<MAX_OBJECT&&tile_matches(state.program,geom.vbo+id,mode,first,count,type,(uintptr_t)indices);
        if(!local)close_pass();
    }
    if(snapshot.pending&&!state.framebuffer){
        unsigned id=geom.va.attrs[0].source;ASSERT(id&&id<MAX_OBJECT);
        adjusted=snapshot_prepare(&post,data,state.program,geom.vbo+id,mode,first,count,type,(uintptr_t)indices);
        if(!adjusted)snapshot_screen(f);
    }
    if(!adjusted&&snapshot.owner&&
       (snapshot_uses(state.program)||(state.framebuffer&&tex.table+tex.fbo[state.framebuffer].color==snapshot.owner)))
        snapshot_materialize();
    if(state.framebuffer)prepare_feedback(state.program);
    if(!f->pass)open_pass(0);
    late_mark(f,&state.fixed);
    VkCommandBuffer cmd=f->cmd;
    Program *p=state.program;
    const Attr *pos=geom.va.attrs;
    ASSERT(pos->enabled&&pos->source);
    Geometry *v=adjusted?&post:resident(pos->source);
    if(f->tail.primary&&!f->tail.checked)
        cover_draw(f,p,v,mode,first,count,type,(uintptr_t)indices);
    if(adjusted)ASSERT(f->tail.primary&&f->tail.checked&&f->tail.color.loadOp==VK_ATTACHMENT_LOAD_OP_DONT_CARE);
    PipelineKey key={.fixed=state.fixed,.serial=p->serial,.topology=primitive(mode),
        .dual=!state.framebuffer&&tile_post.slot,.local=local,
        .depth=active_depth()?vk.depth:0,.stride=pos->stride,.inverted=gpu.kms&&!state.framebuffer,.solid=opaque_material(p),.grouped=group.active};
    if(p->base_frag&&(!key.solid||p->base_solid)&&fixed_level()){
        key.base=1;gpu.base_draws++;gpu.base_elements+=(unsigned)count;
    }
    if(p->translated&&unit_basis(p)){
        ASSERT(!key.grouped||p->translated_batch);
        key.translation=1;gpu.translation_draws++;gpu.translation_elements+=(unsigned)count;
    }
    if(key.solid){f->solid++;f->extended+=p->extended;}
    if(gpu.diagnostic && p->pos4&&p->attributes==0x25&&p->samplers==1){
        particles.count++;
        if(p->solid_fragment)particles.valid++;
        if(key.solid){particles.hits++;particles.indices+=count;}
        if(p->alpha>=0){
            const float *v=(const float*)(p->data+p->slots[p->alpha].offset);
            if(v[0]==-1000.f&&v[1]==1000.f)particles.disabled++;
            if(v[0]<=0.f)particles.low++;
            if(v[1]>1.f)particles.high++;
        }
    }
    if(workload.file && gpu.index%97==29)workload_record(mode,count,key.solid);
    if(!key.fixed.blend){
        key.fixed.src=key.fixed.src_alpha=GL_ONE;key.fixed.dst=key.fixed.dst_alpha=GL_ZERO;
    }
    if(!key.fixed.stencil)key.fixed.face=(StencilGL){GL_ALWAYS,GL_KEEP,GL_KEEP,GL_KEEP,0,0,0};
    unsigned mask=p->attributes;
    while(mask){
        unsigned i=__builtin_ctz(mask);mask&=mask-1;
        const Attr *a=geom.va.attrs+i;
        if(!a->enabled){
            key.missing|=1u<<i;
            key.format[i].format=VK_FORMAT_R32G32B32A32_SFLOAT;
        }else{
            ASSERT(a->source==pos->source && a->stride==pos->stride && a->offset<2048);
            key.format[i].format=element_type(a);
            key.format[i].offset=a->offset;
        }
    }
    VkPipeline pipe=find_pipeline(&key);
    if(gpu.diagnostic&&pipes.last->anticipate){pipes.last->anticipate=0;driving.hit++;}
    if(pipe!=state.pipe){vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipe);state.pipe=pipe;f->pipes++;}
    if(state.viewport){
        Image *target=active_color();
        VkRect2D r={{0,0},{target->width,target->height}};
        VkViewport view=state.view;
        if(state.fixed.scissor)r=state.rect;
        if(key.inverted){
            view.y=H-view.y;view.height=-view.height;
            r.offset.y=H-r.offset.y-r.extent.height;
        }
        vkCmdSetViewport(cmd,0,1,&view);vkCmdSetScissor(cmd,0,1,&r);
        state.viewport=0;
    }
    /* Keep shared buffers bound. Address the same bytes via firstIndex and
     * vertexOffset; preserve any non-stride-aligned prefix in the binding. */
    unsigned base=0,shift=v->offset;
    if(gpu.fast && pos->stride && (!group.active||gpu.align_mesh) && type){
        base=v->offset/pos->stride;
        shift=v->offset-base*pos->stride;
    }
    if(state.bound!=v->buf||state.delta!=shift){
        VkDeviceSize offset=shift;
        vkCmdBindVertexBuffers(cmd,0,1,&v->buf,&offset);state.bound=v->buf;state.delta=offset;f->vbind++;
    }
    if(key.missing&&(!gpu.fast||!state.zeros_bound)){
        VkDeviceSize zero=region_bytes();
        vkCmdBindVertexBuffers(cmd,1,1,&gpu.ring.buf,&zero);state.zeros_bound=1;
    }
    VkDescriptorSet set=lookup_set();
    if(adjusted)snapshot.sample=NULL;
    if(set!=state.set || state.dirty){
        uint32_t offset=constants();
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,gpu.layout,0,1,&set,1,&offset);
        state.set=set;f->bindings++;
    }
    if(group.active){
        /* gl_VertexIndex includes base vertex. Move every split by the
         * same amount, including the 65536 sentinel for unused layers. */
        unsigned starts[4];
        split_offsets(starts,group.split,base);
        vkCmdPushConstants(cmd,gpu.layout,VK_SHADER_STAGE_VERTEX_BIT,0,16,starts);
    }
    if(type){
        Geometry *g=resident(geom.va.index);
        VkIndexType it=type==GL_UNSIGNED_SHORT?VK_INDEX_TYPE_UINT16:VK_INDEX_TYPE_UINT32;
        unsigned bytes=it==VK_INDEX_TYPE_UINT16?2:4;
        ASSERT((type==GL_UNSIGNED_SHORT||type==GL_UNSIGNED_INT)&&!((uintptr_t)indices%bytes)&&
            (uintptr_t)indices+bytes*(unsigned)count<=g->filled);
        VkBuffer ibuf=g->buf;
        unsigned index_start=gpu.fast?0:g->offset;
        unsigned first_index=((uintptr_t)indices+g->offset-index_start)/bytes;
        unsigned elements=count;
        if(group.active && mode==GL_TRIANGLE_STRIP && group.slots>1){
            /* A restart resets strip parity, including after an odd-length
             * mesh. The final vertex of one mesh never joins the next. */
            ASSERT(g->shadow && type==GL_UNSIGNED_SHORT && group.count==elements);
            elements+=group.slots-1;
            unsigned cached=strip_offset(g,(uintptr_t)indices,elements,group.slots,group.lengths);
            if(cached)first_index=(g->offset+cached-index_start)/2;
            else{
                unsigned off=ring_space(2u*elements);
                uint16_t *dst=(uint16_t*)((uint8_t*)gpu.ring.map+off);
                const uint16_t *in=(uint16_t*)(g->shadow+(uintptr_t)indices);
                join_strips(dst,in,group.slots,group.lengths);
                ibuf=gpu.ring.buf;
                index_start=0;first_index=off/2;
            }
        }
        if(ibuf!=state.ibuf||state.ioffset!=index_start||it!=state.itype){
            vkCmdBindIndexBuffer(cmd,ibuf,index_start,it);state.ibuf=ibuf;state.ioffset=index_start;state.itype=it;f->ibind++;
        }
        vkCmdDrawIndexed(cmd,elements,1,first_index,(int32_t)base,0);
    }else {
        if((unsigned)(first+count)*pos->stride>v->filled)fail("incomplete array %u need %u filled %u",pos->source,(first+count)*pos->stride,v->filled);
        vkCmdDraw(cmd,count,1,first,0);
    }
    if(local)tile_commit();
    f->draws++;f->indices+=count;
    if(!state.framebuffer)f->write_id++;
}
