#pragma once
/* Optional per-pass workload counts. Sampling does not introduce GPU barriers
 * or capture uniforms, texture contents, shader source, or input data. */
static struct {
    FILE *file;
} workload;
static void workload_open(void){
    if(!gpu.diagnostic||!getenv("VKT_WORKLOAD"))return;
    workload.file=fopen("workload.csv","wx");ASSERT(workload.file);
    setvbuf(workload.file,NULL,_IOFBF,65536);
    fprintf(workload.file,"frame,draw,pass,target,copies,program,mode,indices,depth,write,stencil,blend,mask,solid,texture,w,h,group,src,dst\n");
}
static void workload_record(unsigned mode,unsigned n,unsigned opaque){
    RenderFrame *f=gpu.current;
    unsigned texid=state.texture[0];
    Texture *t=tex.table+texid;
    FixedState *s=&state.fixed;
    fprintf(workload.file,"%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        gpu.index,f->draws,f->pass_id,state.framebuffer,f->copies,state.program->id,mode,n,
        s->depth_test,s->depth_write,s->stencil,s->blend,s->mask,opaque,texid,t->width,t->height,
        group.active?group.slots:1,s->src,s->dst);
}
static void workload_close(void){
    if(workload.file){fclose(workload.file);workload.file=NULL;}
}
