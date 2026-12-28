"""Generate typed calls for GLES 3.2. Copy short-lived inputs or wait for a reply."""
import re
from pathlib import Path

import sys
header=Path(sys.argv[1] if len(sys.argv)>1 else '/usr/include/GLES3/gl32.h').read_text()
proto=re.compile(r'^GL_APICALL (.+?)\s*GL_APIENTRY (gl\w+) \((.*)\);$',re.M)
funcs=proto.findall(header)
assert 300<len(funcs)<512
packed={'glUniform3fv':('VEC3',3),'glUniform4fv':('VEC4',4),'glUniformMatrix4fv':('MAT4',16)}
print("""#ifdef ENABLE_MERGE
extern void merge_flush(void);
extern void merge_unit(GLenum unit);
extern void merge_dirty(GLint location);
#endif
#ifdef ENABLE_OPAQUE
extern void opaque_restore(void);
#endif
#ifdef ENABLE_JOIN
extern void join_flush(void);
extern void join_unit(GLenum);
#endif""")
delayed=set(('ActiveTexture BindBuffer BindTexture BindFramebuffer BlendFunc Clear ClearColor ClearDepthf '
    'DepthFunc DepthMask Disable DisableVertexAttribArray DrawArrays DrawElements Enable '
    'EnableVertexAttribArray TexParameteri TexParameterf UseProgram VertexAttribPointer '
    'PixelStorei BlendFuncSeparate CullFace Scissor Viewport ColorMask PolygonOffset '
    'StencilFunc StencilOp StencilMask CopyTexSubImage2D BufferData BufferSubData '
    'Uniform1i Uniform1f Uniform2f Uniform3f Uniform4f Uniform1fv Uniform2fv '
    'Uniform3fv Uniform4fv UniformMatrix3fv UniformMatrix4fv').split())
for operation,(ret,name,params) in enumerate(funcs):
    assert operation<512
    suffix=name[2:]
    deferred=suffix in delayed
    if deferred:
        assert ret=='void'
    args=[] if params=="void" else [re.search(r'(\w+)$',s.strip())[1] for s in params.split(',')]
    call=','.join(args)
    fields=';' .join(params.split(','))+';' if args else ''
    if ret!='void':
        fields+=ret+' result_;'
    print(f'static {ret} (*api_{name})({params});')
    print(f'typedef struct {{ Op op; {fields} }} Msg_{name};')
    print('#ifdef PACKED_QUEUE')
    print(f'_Static_assert(_Alignof(Msg_{name})<=QUEUE_ALIGN,"{name}");')
    if name in packed:
        key,n=packed[name]
        print(f'typedef struct {{Op op; GLint loc; GLfloat v[{n}];}} Unit_{key};')
        print(f'static void do_{name}(Op *cmd_);')
        print(f'static void apply_{key}(Op *op_)'+'{')
        print(f'Unit_{key} *m_=(Unit_{key}*)op_;')
        tail='GL_FALSE,' if key=='MAT4' else ''
        print('#ifdef GLES_PACKED_QUEUE')
        # Preserve scene invalidation and flush pending GLES batches before the uniform.
        print(f'Msg_{name} msg_={{.location=m_->loc,.count=1,.value=m_->v}};')
        print(f'do_{name}(&msg_.op);')
        print('#else')
        print(f'api_{name}(m_->loc,1,{tail}m_->v);')
        print('#endif')
        print('}')
    print('#endif')
    print(f'static void do_{name}(Op *cmd_) {{')
    print(f'Msg_{name} *m_=(Msg_{name}*)cmd_;(void)m_;')
    if name not in ('glBindTexture','glActiveTexture','glCopyTexSubImage2D'):
        print('#ifdef SCENE_REUSE')
        if name=='glTexParameteri':
            print('scene_sampler(m_->target,m_->pname);')
        else:print('scene_forget();')
        print('#endif')
    print('#ifdef GL_STAGE_PROFILE')
    print(f'GLTimer step_ __attribute__((cleanup(stage_stop)))=stage_start({operation},"{name}");')
    print('#endif')
    if name.startswith(('glGet','glProgramUniform','glDrawArrays','glDrawRange','glLinkProgram','glDeleteProgram')):
        print('#ifdef ENABLE_OPAQUE\nopaque_restore();\n#endif')
    if name not in ('glDrawElements','glBindTexture'):
        print('#ifdef ENABLE_JOIN')
        print('join_flush();')
        if name=='glActiveTexture':
            print('join_unit(m_->texture);')
        print('#endif')
        print('#ifdef ENABLE_MERGE')
        print('merge_flush();')
        if name=='glActiveTexture':
            print('merge_unit(m_->texture);')
        if name.startswith('glUniform') and 'location' in args:
            print('merge_dirty(m_->location);')
        print('#endif')
    if name in ('glVertexAttribDivisor','glVertexAttribIPointer','glBindVertexBuffer','glVertexAttribFormat',
                'glVertexAttribIFormat','glVertexAttribBinding','glVertexBindingDivisor'):
        print('#ifdef STRIP_GROUPS\nextern void strip_block(void);strip_block();\n#endif')
    if name.startswith('glTexParameter'):
        print('#ifdef STRIP_LOD\nextern void sample_change(GLenum);sample_change(m_->target);\n#endif')
    if name=='glDeleteTextures':
        print('#ifdef STRIP_LOD\nextern void sample_remove(GLsizei,const GLuint *);sample_remove(m_->n,m_->textures);\n#endif')
    if name=='glBindSampler':
        print('#ifdef STRIP_LOD\nextern void sample_stop(void);sample_stop();\n#endif')
    if name=='glBindFramebuffer':
        print('if(!m_->framebuffer)m_->framebuffer=slots[sent%2].game_fb;')
    if name=='glCopyTexSubImage2D':
        print('#ifdef TRANSFER\nif(direct_transfer('+','.join('m_->'+a for a in args)+'))return;\n#endif')
    result='' if ret=='void' else 'm_->result_='
    print(f'{result}api_{name}('+','.join('m_->'+a for a in args)+');}')
    print(f'static {ret} queue_{name}({params})'+'{')
    print('if(!queue_on){return api_'+name+'('+call+');}')
    # The application and the rendering thread have separate state. Only
    # elide complete, byte-identical writes from the one producer. No GL
    # error checks, handles, draws, or changed values leave the normal path.
    action=''
    if suffix=='UseProgram':
        action='input_state.program=program;'
    elif suffix=='DeleteProgram':
        action='invalidate_input(program);if(input_state.program==program)input_state.program=0;'
    elif suffix in ('LinkProgram','ProgramBinary') or suffix.startswith('ProgramUniform'):
        action='invalidate_input(program);'
    elif name in packed:
        unit,dim=packed[name]
        action=f'if(known_input(location,count,value,{dim}*sizeof(*value)))return;'
        if unit=='MAT4': action='if(transpose)invalidate_input(input_state.program);else '+action
    elif suffix.startswith('Uniform') and 'location' in args:
        action='invalidate_input(input_state.program);'
    if action:
        print('#ifdef GLES_PACKED_QUEUE\n'+action+'\n#endif')
    if suffix in ('EnableVertexAttribArray','DisableVertexAttribArray'):
        print('#ifdef STATE_QUEUE')
        print('if(index<16){unsigned bit=1u<<index;')
        if suffix=='EnableVertexAttribArray':
            print('if(pending_off&bit){pending_off&=~bit;return;}enabled_attr|=bit;')
        else:
            print('if(enabled_attr&bit){pending_off|=bit;return;}')
        print('}\n#endif')
    elif not deferred or suffix.startswith("Draw"):
        print('#ifdef STATE_QUEUE\nif(pending_off)flush_attr();')
        if 'VertexArray' in name:
            print('enabled_attr=0;')
        print('#endif')
    if name=='glBindBuffer':
        print('if(target==GL_ARRAY_BUFFER)bound_array=buffer;')
        print('if(target==GL_ELEMENT_ARRAY_BUFFER)bound_elements=buffer;')
        print('#ifdef STREAM_QUEUE\nif(target==GL_PIXEL_UNPACK_BUFFER)unpack.buffer=buffer;\n#endif')
    if suffix=='PixelStorei':
        print('#ifdef STREAM_QUEUE\nstream_layout(pname,param);\n#endif')
    if suffix=='BindVertexArray':
        print('bound_elements=0;')  # Recheck after the next explicit index-buffer bind.
    if suffix=='DeleteBuffers':
        print('''if(buffers)for(GLsizei i_=0;i_<n;++i_) {
            if(bound_elements==buffers[i_])bound_elements=0;
            if(bound_array==buffers[i_])bound_array=0;
#ifdef STREAM_QUEUE
            if((GLuint)unpack.buffer==buffers[i_])unpack.buffer=0;
#endif
        }''')
    if suffix=='BufferSubData':
        print("""#ifdef COMBINE_UPLOAD
        ++uploads_fast.total;
        if(uploads_fast.armed && data && !offset && size>0 && size<=CHUNK/2) {
            Block *b_=&blocks[head%RING];
            Msg_glBufferData *prev_=(void*)(b_->area+uploads_fast.offset);
            if(uploads_fast.offset+prev_->op.len==b_->len && prev_->target==target) {
                ++uploads_fast.pairs;
                if(size==prev_->size && uploads_fast.offset+sizeof(*prev_)+(size_t)size<=CHUNK) {
                    ++uploads_fast.complete;
                    uploads_fast.bytes+=size;
                    memcpy(prev_+1,data,size);
                    prev_->data=(const void*)(prev_+1);
                    b_->len=uploads_fast.offset;
                    uploads_fast.armed=0;
                    commit_op(&prev_->op,sizeof(*prev_)+size);
                    return;
                }
            }
        }
        uploads_fast.armed=0;
#endif""")
    copy=None
    if suffix in ('BufferData','BufferSubData'):
        copy=('data','size')
    if suffix.startswith('Uniform') and suffix.endswith('fv'):
        dim=int(suffix[-3])
        copy=('value',f'(size_t)count*{dim*dim if "Matrix" in suffix else dim}*sizeof(float)')
    fields=','.join('.'+a+'='+a for a in args)
    initial='{.op={QUEUE_OP('+str(operation)+',do_'+name+')},'+fields+'}'
    if name in packed:
        key,count=packed[name]
        test='&& !transpose' if key=='MAT4' else ''
        print('#ifdef PACKED_QUEUE')
        print(f'if(count==1 && value {test})'+'{')
        print(f'Unit_{key} *m_=reserve_op(sizeof(*m_));')
        print(f'm_->op.code=OP_{key};m_->loc=location;')
        print('memcpy(m_->v,value,sizeof(m_->v));')
        print('commit_op(&m_->op,sizeof(*m_));return;}')
        print('#endif')
    stream_only=suffix in ('DeleteBuffers','DeleteTextures','TexImage2D','TexSubImage2D','CompressedTexImage2D')
    if suffix in ('GenBuffers','GenTextures'):
        dest,pool=('buffers','stream_vbo') if suffix=='GenBuffers' else ('textures','stream_texture')
        print('#ifdef STREAM_QUEUE')
        print(f'if(n==1 && {dest})'+'{')
        print(f'NamePool *pool_=&{pool};')
        print('#ifdef PACKED_QUEUE\ncollect_names(pool_);\n#endif')
        print('if(!pool_->remaining){')
        print(f'Msg_{name} replenish_={{.op={{QUEUE_OP({operation},do_{name})}},.n=NAME_BATCH,.{dest}=pool_->id}};')
        print('memset(pool_->id,0,sizeof(pool_->id));run_now(&replenish_.op);')
        print('if(pool_->id[0] && pool_->id[NAME_BATCH-1])pool_->remaining=NAME_BATCH; }')
        print('#ifdef PACKED_QUEUE')
        print('if(pool_->remaining&&!pool_->pending){')
        print(f'Msg_{name} *more_=reserve_op(sizeof(*more_));')
        print('unsigned sequence_=head;')
        print('memset(pool_->spare,0,sizeof(pool_->spare));')
        print(f'*more_=(Msg_{name}){{.op={{QUEUE_OP({operation},do_{name})}},.n=NAME_BATCH,.{dest}=pool_->spare}};')
        print('commit_op(&more_->op,sizeof(*more_));')
        print('if(sequence_==head)publish(NULL,0);')
        print('pool_->marker=head;pool_->pending=1;pool_->batches++;}')
        print('#endif')
        print('if(pool_->remaining){')
        print(f'*{dest}=pool_->id[NAME_BATCH-pool_->remaining];--pool_->remaining;return;'+'}}')
        print('#endif')
    if stream_only:
        if suffix=='CompressedTexImage2D':
            print('#if defined(STREAM_QUEUE) && defined(PACKED_QUEUE)')
        else:
            print('#ifdef STREAM_QUEUE')
        if suffix.startswith('Delete'):
            copy=(args[1],'(size_t)n*sizeof(GLuint)')
        elif suffix=='CompressedTexImage2D':
            copy=('data','imageSize')
        else:
            copy=('pixels','(size_t)width*(size_t)height*4')
    if deferred or stream_only:
        if copy:
            arg,num=copy
            print(f'size_t bytes_={arg} ? (size_t)({num}):0;')
        else:
            print('size_t bytes_=0;')
        condition='bytes_<=CHUNK/2'
        if stream_only:
            if suffix.startswith('Delete'):
                condition+=' && n>=0 && (n==0 || '+args[1]+')'
            elif suffix=='CompressedTexImage2D':
                # Copy only the four supported formats. Unpack buffer offsets
                # are never CPU pointers. All other cases must stay synchronous.
                condition=('data && !border && !unpack.buffer && target==GL_TEXTURE_2D && '
                           'imageSize>0 && bytes_<=262144 && bytes_==block_size(internalformat,width,height)')
            else:
                condition='stream_rgba(target,width,height,format,type) && bytes_<=262144'
                if suffix=='TexImage2D':condition+=' && !border'
                else:condition+=' && pixels'
        if suffix=='DrawElements': condition+=' && bound_elements'
        if suffix=='VertexAttribPointer': condition+=' && bound_array'
        print('if('+condition+'){')
        print(f'Msg_{name} *m_=reserve_op(sizeof(*m_)+bytes_);')
        print(f'*m_=(Msg_{name}){initial};')
        if copy:
            print(f'if(bytes_){{memcpy(m_+1,{arg},bytes_);m_->{arg}=(void*)(m_+1);}}')
        if suffix=='BufferData':
            print("""#ifdef COMBINE_UPLOAD
            uploads_fast.armed=!data && size>0 && size<=CHUNK/2 &&
                ((target==GL_ARRAY_BUFFER && bound_array) || (target==GL_ELEMENT_ARRAY_BUFFER && bound_elements)) &&
                (usage==GL_STREAM_DRAW || usage==GL_DYNAMIC_DRAW);
            uploads_fast.offset=blocks[head%RING].len;
#endif""")
        print('commit_op(&m_->op,sizeof(*m_)+bytes_);return;}')
    if stream_only:print('#endif')
    print(f'Msg_{name} job_={initial};')
    print('#ifdef SYNC_DIAG\nlong start_reply_=trace_clock(CLOCK_MONOTONIC);\n#endif')
    print('run_now(&job_.op);')
    print('#ifdef SYNC_DIAG')
    fields=','.join('(long)'+n if n in args else '0L' for n in ('format','type','width','height','size'))
    print('if(timing_sync)fprintf(timing_sync,"%ld,'+name+',%ld,%ld,%ld,%ld,%ld,%ld\\n",queued_frames,trace_clock(CLOCK_MONOTONIC)-start_reply_,'+fields+');')
    print('#endif')
    if ret!='void':
        print('return job_.result_;')
    print('}')
print("""#ifdef STATE_QUEUE
/* Observe the same vertex-array state at every draw, query and boundary.
 * A model often disables three arrays and the next re-enables all three. */
static void flush_attr(void) {
    enabled_attr&=~pending_off;
    while(pending_off) {
        GLuint index=__builtin_ctz(pending_off);
        pending_off&=pending_off-1;
        queue_glDisableVertexAttribArray(index);
    }
}
#endif""")
print('#ifdef PACKED_QUEUE')
print('static QueueExecutor const queue_executors[OP_COUNT]={')
for i,(_,name,_) in enumerate(funcs):
    print(f'[{i}]=do_{name},')
for key,n in packed.values():
    print(f'[OP_{key}]=apply_{key},')
print('[OP_SWAP]=do_swap};')
print('#endif')
print('static void *intercept(const char *name,void *p){')
for ret,name,params in funcs:
    print(f'if(!strcmp(name,"{name}"))'+'{'+f'api_{name}=p;return queue_{name};'+'}')
print('return p;}')
