"""Generate type-checked handlers for the operations used by these two ports."""
from pathlib import Path
import re,sys
h=Path(sys.argv[1] if len(sys.argv)>1 else '/usr/include/GLES3/gl32.h').read_text()
funcs={n:(r,p) for r,n,p in re.findall(r'^GL_APICALL (.+?)\s*GL_APIENTRY gl(\w+) \((.*)\);$',h,re.M)}
assert len(funcs)>300
def routine(s,body,when="gpu.verify",before=False):
    ret,params=funcs[s]
    args=[] if params=="void" else [re.search(r'(\w+)$',v.strip())[1] for v in params.split(',')]
    print('static '+ret+' run_'+s+'('+params+'){')
    print('if(!vk.dev)start_gpu();')
    redundant={
        'UniformMatrix4fv':'!transpose&&same_input(location,count,value,64)',
        'Uniform3fv':'same_input(location,count,value,12)',
        'Uniform4fv':'same_input(location,count,value,16)',
        'UseProgram':'state.program&&state.program->valid&&state.program->id==program',
        'ActiveTexture':'texture==GL_TEXTURE0+(unsigned)state.texture_unit',
        'BindBuffer':'(target==GL_ARRAY_BUFFER&&geom.array==buffer)||(target==GL_ELEMENT_ARRAY_BUFFER&&geom.va.index==buffer)',
    }
    if s in redundant:
        counter='uniform_hits' if s.startswith('Uniform') else 'state_hits'
        print('if(gpu.reuse&&('+redundant[s]+')){gpu.'+counter+'++;if(gpu.verify)gl'+s+'('+','.join(args)+');return;}')
    if s not in ('BindTexture','DrawElements'):print("if(group.slots)flush_group();")
    actual='gl'+s+'('+','.join(args)+');'
    real=actual if when=='1' else ('if('+when+'){'+actual+'}' if when else '')
    if before:print(real)
    print(body)
    if not before:print(real)
    print('}')
    wrappers.append(s)
wrappers=[]
routine("LinkProgram","translate(program);prewarm(program);","1",True)
routine("UseProgram","select_program(program);")
routine("Uniform1i","sampler_unit(location,v0);")
routine("Uniform3fv","update_value(location,count,value,12);")
routine("Uniform4fv","update_value(location,count,value,16);")
routine("UniformMatrix4fv","ASSERT(!transpose);update_value(location,count,value,64);")
routine("ActiveTexture","ASSERT(texture>=GL_TEXTURE0 && texture<GL_TEXTURE0+MAX_UNITS);state.texture_unit=texture-GL_TEXTURE0;")
routine("BindTexture","texture_bind(target,texture);")
routine("DeleteTextures","texture_delete(n,textures);","1")
routine("TexImage2D","texture_data(target,level,internalformat,width,height,border,format,type,pixels);","gpu.verify")
routine("CompressedTexImage2D",r"""
if(internalformat>=BC_RGB&&internalformat<=BC_INTERPOLATED)
    texture_blocks(target,level,internalformat,width,height,border,imageSize,data);
else glCompressedTexImage2D(target,level,internalformat,width,height,border,imageSize,data);""",None)
routine("PixelStorei","if(pname==GL_UNPACK_ALIGNMENT)state.alignment=param;else ASSERT(pname==GL_PACK_ALIGNMENT);","1")
routine("TexParameteri","texture_param(target,pname,param);")
routine("CopyTexSubImage2D","copy_screen(target,level,xoffset,yoffset,x,y,width,height);")
routine("BindBuffer","buffer_bind(target,buffer);")
routine("DeleteBuffers","buffer_delete(n,buffers);","1")
routine("BufferData","buffer_data(target,size,data,usage);")
routine("BufferSubData","buffer_sub(target,offset,size,data);")
routine("VertexAttribPointer","attribute(index,size,type,normalized,stride,pointer);")
routine("EnableVertexAttribArray","ASSERT(index<MAX_ATTR);geom.va.attrs[index].enabled=1;")
routine("DisableVertexAttribArray","ASSERT(index<MAX_ATTR);geom.va.attrs[index].enabled=0;")
routine("BindVertexArray","if(vk_vao!=array){ASSERT(!vk_vao||!array);vk_vao=array;geom.va=(VertexArray){0};}","1")
routine("BindFramebuffer","ASSERT(target==GL_FRAMEBUFFER);switch_target(framebuffer);")
routine("BindRenderbuffer","ASSERT(target==GL_RENDERBUFFER&&renderbuffer<MAX_FBO);tex.rb=renderbuffer;")
routine("RenderbufferStorage","ASSERT(target==GL_RENDERBUFFER);render_storage(internalformat,width,height);")
routine("DeleteRenderbuffers",r"""
for(int i_=0;i_<n;i_++){
    GLuint id_=renderbuffers[i_];ASSERT(id_<MAX_FBO);
    if(!id_)continue;
    if(id_==tex.rb)tex.rb=0;
    if(tex.fbo[state.framebuffer].depth==id_){close_pass();tex.fbo[state.framebuffer].depth=0;}
    retire_image(tex.depth[id_]);tex.depth[id_]=(Image){0};
}""","1")
routine("DeleteFramebuffers",r"""
for(int i_=0;i_<n;i_++){
    GLuint id_=framebuffers[i_];ASSERT(id_<MAX_FBO);
    if(!id_)continue;
    if(state.framebuffer==id_)switch_target(0);
    tex.fbo[id_]=(Target){0};
}""","1")
routine("FramebufferTexture2D",r"""
ASSERT(target==GL_FRAMEBUFFER&&textarget==GL_TEXTURE_2D&&state.framebuffer&&level==0);
close_pass();
if(attachment==GL_COLOR_ATTACHMENT0)tex.fbo[state.framebuffer].color=texture;
else {ASSERT(attachment==GL_DEPTH_STENCIL_ATTACHMENT&&!texture);tex.fbo[state.framebuffer].depth=0;}""")
routine("FramebufferRenderbuffer",r"""
ASSERT(target==GL_FRAMEBUFFER&&state.framebuffer&&attachment==GL_DEPTH_STENCIL_ATTACHMENT&&
       renderbuffertarget==GL_RENDERBUFFER&&renderbuffer<MAX_FBO);
close_pass();tex.fbo[state.framebuffer].depth=renderbuffer;""")
routine("CheckFramebufferStatus",r"""
if(gpu.verify)return glCheckFramebufferStatus(target);
ASSERT(target==GL_FRAMEBUFFER);
if(state.framebuffer){
   Texture *t_=offscreen(); Image *d_=active_depth();
   ASSERT(t_->image.img&&(!d_||(d_->width==t_->width&&d_->height==t_->height)));
}
return GL_FRAMEBUFFER_COMPLETE;""",None)
routine("ReadPixels",r"""
if(gpu.verify){
    void *test_=malloc((size_t)width*height*4);ASSERT(test_);
    read_region(x,y,width,height,format,type,test_);
    glReadPixels(x,y,width,height,format,type,pixels);
    size_t n_=(size_t)width*height*(format==GL_RGBA?4:3),diff_=0;
    for(size_t i_=0;i_<n_;i_++)diff_+=((unsigned char*)test_)[i_]!=((unsigned char*)pixels)[i_];
    fprintf(stderr,"VK readback %zu / %zu different\n",diff_,n_);
    free(test_);
}else read_region(x,y,width,height,format,type,pixels);""",None)
routine("Enable","set_cap(cap,GL_TRUE);")
routine("Disable","set_cap(cap,GL_FALSE);")
routine("ClearColor","state.clear=(VkClearColorValue){{red,green,blue,alpha}};")
routine("Clear","open_pass(mask);")
routine("DepthMask","state.fixed.depth_write=flag;")
routine("DepthFunc","state.fixed.depth_func=func;")
routine("BlendFunc","state.fixed.src=state.fixed.src_alpha=sfactor;state.fixed.dst=state.fixed.dst_alpha=dfactor;")
routine("CullFace","state.fixed.culled=mode;")
routine("StencilFunc","state.fixed.face.func=func;state.fixed.face.reference=ref;state.fixed.face.read_mask=mask;")
routine("StencilMask","state.fixed.face.write_mask=mask;")
routine("StencilOp","state.fixed.face.sfail=fail;state.fixed.face.depth_fail=zfail;state.fixed.face.pass=zpass;")
routine("Viewport","state.view=(VkViewport){x,y,width,height,0,1};state.viewport=1;")
routine("DrawArrays","render(mode,first,count,0,NULL);")
routine("DrawElements","draw_indexed(mode,count,type,indices);", "gpu.verify && !vk_filtered")
print("static void *vk_proc(const char *name,void *p){if(!p)return NULL;")
for s in wrappers:print('if(!strcmp(name,"gl'+s+'"))return run_'+s+';')
print('return p;}')
