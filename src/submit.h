/* One producer, one GLES thread. Commands are kept in order, no skipped frames. */
#include <stdint.h>
#ifdef GL_STAGE_PROFILE
#include "opcost.h"
#endif
#if defined(VK_PACKED_QUEUE) && !defined(PORT_QUEUE)
#error The packed format is only used for Vulkan command streams.
#endif
#if defined(GLES_PACKED_QUEUE) && defined(PORT_QUEUE)
#error Select one producer path at a time.
#endif
#if defined(VK_PACKED_QUEUE) || defined(GLES_PACKED_QUEUE)
#define PACKED_QUEUE
#endif
#ifdef GLES_PACKED_QUEUE
/* The two SDL ports own a single application context, serialized by
 * this queue. Track only the values submitted by that one producer. */
enum { MAX_PROGRAM=4096, MAX_UNIFORM=4096 };
#include "uniform_cache.h"
#endif
#ifdef PACKED_QUEUE
typedef struct Op {
    uint32_t code;
    uint32_t len;
} Op;
enum { OP_SWAP=512, OP_VEC3, OP_VEC4, OP_MAT4, OP_COUNT };
typedef void (*QueueExecutor)(Op *);
static QueueExecutor const queue_executors[OP_COUNT];
#define QUEUE_OP(tag,func) .code=(tag)
#define QUEUE_RUN(op) queue_executors[(op)->code](op)
#define QUEUE_ALIGN 8u
#else
typedef struct Op {
    void (*exec)(struct Op *);
    size_t len;
} Op;
#define QUEUE_OP(tag,func) .exec=(func)
#define QUEUE_RUN(op) (op)->exec(op)
#define QUEUE_ALIGN 16u
#endif
#if defined(STREAM_QUEUE) && defined(WIDE_QUEUE)
enum { CHUNK=262144+256, RING=28, LIMIT=16384 };
#elif defined(STREAM_QUEUE)
enum { CHUNK=262144+256, RING=12, LIMIT=16384 };
#elif defined(WIDE_QUEUE)
enum { CHUNK=131072, RING=28, LIMIT=16384 };
#else
enum { CHUNK=131072, RING=12, LIMIT=16384 };
#endif
typedef struct {
    _Alignas(16) unsigned char area[CHUNK];
    size_t len;
    Op *sync;
} Block;
_Static_assert(CHUNK%QUEUE_ALIGN==0 && sizeof(Op)%QUEUE_ALIGN==0,"queue stride");
static Block blocks[RING];
static pthread_mutex_t qlock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t event=PTHREAD_COND_INITIALIZER;
static pthread_t renderer;
static unsigned head, tail, last_swap;
static int queue_on, exit_queue, qstatus;
#ifdef COMBINE_UPLOAD
static struct {
    unsigned armed,frame,total,pairs,complete,bytes;
    size_t offset;
    FILE *log;
} uploads_fast;
#endif
#ifdef TRACE_QUEUE
static FILE *timing_cpu,*timing_app;
#ifdef SYNC_DIAG
static FILE *timing_sync;
#endif
static long frame_wait,frame_sync,frame_blocks,frame_replies,queued_frames;
static long trace_clock(clockid_t kind) {
    struct timespec t;clock_gettime(kind,&t);
    return t.tv_sec*1000000L+t.tv_nsec/1000;
}
#endif
static GLuint bound_array, bound_elements;
#ifdef STATE_QUEUE
static unsigned enabled_attr,pending_off;
static void flush_attr(void);
#endif
#ifdef STREAM_QUEUE
/* Only the game consumes these reserved, unused names. Names are allocated
 * on the GL thread and never recycled by us. Discard unused ones at teardown. */
#ifdef PACKED_QUEUE
/* Reserve unused object names in two batches. Only GLES on the render
 * thread generates them. The application only reads a spare batch after
 * the queue has retired its block. No object is exposed twice. */
enum { NAME_BATCH=192 };
typedef struct {
    GLuint id[NAME_BATCH],spare[NAME_BATCH];
    unsigned remaining,pending,marker,batches,blocked;
    uint64_t waited,worst;
} NamePool;
static inline uint64_t name_now(void){
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint64_t)ts.tv_sec*1000000000u+ts.tv_nsec;
}
static void collect_names(NamePool *pool){
    if(!pool->pending||pool->remaining)return;
    pthread_mutex_lock(&qlock);
    /* At most RING-1 published blocks can still be in flight. */
    if(pool->marker-tail>0&&pool->marker-tail<RING){
        uint64_t before=name_now();
        pool->blocked++;
        while(pool->marker-tail>0&&pool->marker-tail<RING)
            pthread_cond_wait(&event,&qlock);
        uint64_t elapsed=name_now()-before;
        pool->waited+=elapsed;
#if defined(TRACE_QUEUE) && defined(SYNC_DIAG)
        if(timing_sync)fprintf(timing_sync,"%ld,nameBatch,%ld,0,0,0,0,%u\n",queued_frames,(long)(elapsed/1000),NAME_BATCH);
#endif
        if(elapsed>pool->worst)pool->worst=elapsed;
    }
    pthread_mutex_unlock(&qlock);
    memcpy(pool->id,pool->spare,sizeof(pool->id));
    pool->remaining=pool->id[0]&&pool->id[NAME_BATCH-1]?NAME_BATCH:0;
    pool->pending=0;
}
static void release_names(NamePool *pool,void (*drop)(GLsizei,const GLuint *),const char *what){
    /* Called on the original context after pthread_join, with no writer. */
    if(pool->remaining)drop(pool->remaining,pool->id+NAME_BATCH-pool->remaining);
    if(pool->pending&&pool->spare[0]&&pool->spare[NAME_BATCH-1])drop(NAME_BATCH,pool->spare);
    if(getenv("GTA_MEASURE"))fprintf(stderr,"VK names %s batches=%u blocked=%u wait_us=%llu worst_us=%llu\n",
        what,pool->batches,pool->blocked,(unsigned long long)pool->waited/1000,(unsigned long long)pool->worst/1000);
    memset(pool,0,sizeof(*pool));
}
#else
enum { NAME_BATCH=32 };
typedef struct { GLuint id[NAME_BATCH]; unsigned remaining; } NamePool;
#endif
static NamePool stream_vbo,stream_texture;
static struct {GLint alignment,row,skip_x,skip_y,buffer;} unpack;
static void stream_start(void) {
    stream_vbo.remaining=stream_texture.remaining=0;
    glGetIntegerv(GL_UNPACK_ALIGNMENT,&unpack.alignment);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH,&unpack.row);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS,&unpack.skip_x);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS,&unpack.skip_y);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&unpack.buffer);
}
static void stream_stop(void) {
#ifdef PACKED_QUEUE
    release_names(&stream_vbo,glDeleteBuffers,"buffers");
    release_names(&stream_texture,glDeleteTextures,"textures");
#else
    if(stream_vbo.remaining)glDeleteBuffers(stream_vbo.remaining,stream_vbo.id+NAME_BATCH-stream_vbo.remaining);
    if(stream_texture.remaining)glDeleteTextures(stream_texture.remaining,stream_texture.id+NAME_BATCH-stream_texture.remaining);
    stream_vbo.remaining=stream_texture.remaining=0;
#endif
}
static void stream_layout(GLenum pname,GLint value) {
    switch(pname) {
        case GL_UNPACK_ALIGNMENT:
            if(value==1 || value==2 || value==4 || value==8)unpack.alignment=value;
            break;
        case GL_UNPACK_ROW_LENGTH:if(value>=0)unpack.row=value;break;
        case GL_UNPACK_SKIP_PIXELS:if(value>=0)unpack.skip_x=value;break;
        case GL_UNPACK_SKIP_ROWS:if(value>=0)unpack.skip_y=value;break;
    }
}
static int stream_rgba(GLenum target,GLsizei width,GLsizei height,GLenum format,GLenum type) {
    return target==GL_TEXTURE_2D && width>0 && width<=256 && height>0 && height<=256 &&
        format==GL_RGBA && type==GL_UNSIGNED_BYTE && !unpack.buffer && !unpack.row &&
        !unpack.skip_x && !unpack.skip_y && unpack.alignment>0 && !(width*4%unpack.alignment);
}
#endif
static void finish_frame(void);
#ifdef ENABLE_MERGE
extern void merge_arm(void);
#endif
static void *submit_loop(void *unused) {
    (void)unused;
    int ok=eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,original);
#ifdef ENABLE_MERGE
    if(ok)merge_arm();
#endif
    pthread_mutex_lock(&qlock);
    qstatus=ok ? 1:-1;
    pthread_cond_broadcast(&event);
    while (ok) {
        while (head==tail && !exit_queue) pthread_cond_wait(&event,&qlock);
        if (head==tail && exit_queue) break;
        Block *b=&blocks[tail%RING];
        pthread_mutex_unlock(&qlock);
        for (size_t off=0;off<b->len;) {
            Op *op=(Op*)(b->area+off);
            QUEUE_RUN(op);
            off+=op->len;
        }
        if (b->sync) QUEUE_RUN(b->sync);
        b->sync=NULL;
        b->len=0;
        pthread_mutex_lock(&qlock);
        tail++;
        pthread_cond_broadcast(&event);
    }
    pthread_mutex_unlock(&qlock);
    if (ok) eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    return NULL;
}
static void publish(Op *sync,int frame) {
#ifdef COMBINE_UPLOAD
    uploads_fast.armed=0;
#endif
    Block *b=&blocks[head%RING];
    b->sync=sync;
    pthread_mutex_lock(&qlock);
    ++head;
    pthread_cond_broadcast(&event);
#ifdef TRACE_QUEUE
    long since=trace_clock(CLOCK_MONOTONIC);
#endif
    /* At most one previously submitted frame can be in the render queue. */
    while (head-tail>=RING || (sync && tail!=head) || (frame && tail<last_swap))
        pthread_cond_wait(&event,&qlock);
    if (frame) last_swap=head;
    pthread_mutex_unlock(&qlock);
#ifdef TRACE_QUEUE
    long wait=trace_clock(CLOCK_MONOTONIC)-since;
    if(sync){++frame_replies;frame_sync+=wait;}
    else if(!frame)frame_wait+=wait;
    ++frame_blocks;
#endif
}
static void run_now(Op *sync) { publish(sync,0); }
static inline void *reserve_op(size_t len) {
    Block *b=&blocks[head%RING];
    if (b->len+len>CHUNK) { publish(NULL,0); b=&blocks[head%RING]; }
    return b->area+b->len;
}
static inline void commit_op(Op *op,size_t len) {
    op->len=(len+QUEUE_ALIGN-1)&~(size_t)(QUEUE_ALIGN-1);
    Block *b=&blocks[head%RING];
    b->len+=op->len;
    if (b->len>=LIMIT) publish(NULL,0);
}
static void do_swap(Op *u) {
    (void)u;
#ifdef ENABLE_CLIP
    clip_frame();
#endif
#ifdef TRACE_QUEUE
    long submitted=trace_clock(CLOCK_MONOTONIC);
#endif
    #ifdef GL_STAGE_PROFILE
    stage_frame(sent);
    #endif
    finish_frame();
#ifdef TRACE_QUEUE
    if(timing_cpu)fprintf(timing_cpu,"%u,%ld,%ld,%ld\n",sent-1,
            trace_clock(CLOCK_THREAD_CPUTIME_ID),submitted,trace_clock(CLOCK_MONOTONIC));
#endif
}
static void submit_frame(void) {
#ifdef COMBINE_UPLOAD
    if(uploads_fast.log)fprintf(uploads_fast.log,"%u,%u,%u,%u,%u\n",uploads_fast.frame++,
             uploads_fast.total,uploads_fast.pairs,uploads_fast.complete,uploads_fast.bytes);
    uploads_fast.total=uploads_fast.pairs=uploads_fast.complete=uploads_fast.bytes=0;
#endif
#ifdef STATE_QUEUE
    flush_attr();
#endif
    Op *op=reserve_op(sizeof(Op));
    *op=(Op){QUEUE_OP(OP_SWAP,do_swap),.len=sizeof(Op)};
    blocks[head%RING].len+=sizeof(Op);
    publish(NULL,1);
#ifdef TRACE_QUEUE
    if(timing_app)fprintf(timing_app,"%ld,%ld,%ld,%ld,%ld,%ld\n",queued_frames++,frame_blocks,
            frame_wait,frame_replies,frame_sync,trace_clock(CLOCK_MONOTONIC));
    frame_wait=frame_sync=frame_blocks=frame_replies=0;
#endif
}
static void start_queue(void) {
    head=tail=last_swap=exit_queue=qstatus=0;
#ifdef GLES_PACKED_QUEUE
    memset(&input_state,0,sizeof(input_state));
#endif
#ifdef COMBINE_UPLOAD
    memset(&uploads_fast,0,sizeof(uploads_fast));
    if(getenv("GTA_MEASURE"))uploads_fast.log=fopen("uploads.csv","wx");
    if(uploads_fast.log)fprintf(uploads_fast.log,"frame,total,pairs,complete,bytes\n");
#endif
#ifdef GL_STAGE_PROFILE
    stage_begin();
#endif
#ifdef STATE_QUEUE
    enabled_attr=pending_off=0;
#endif
    GLint value;
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&value);
    bound_array=value;
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING,&value);
    bound_elements=value;
#ifdef STREAM_QUEUE
    stream_start();
#endif
#ifdef TRACE_QUEUE
    timing_cpu=fopen("submit.csv","wx");
    if(timing_cpu)fprintf(timing_cpu,"frame,cpu_us,submit_us,ready_us\n");
    timing_app=fopen("driver.csv","wx");
    if(timing_app)fprintf(timing_app,"frame,blocks,wait_us,replies,sync_us,return_us\n");
#ifdef SYNC_DIAG
    timing_sync=fopen("synchronous.csv","wx");
    if(timing_sync)fprintf(timing_sync,"frame,op,time_us,format,type,width,height,size\n");
#endif
#endif
    if (!eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT)) return;
    if (!pthread_create(&renderer,NULL,submit_loop,NULL)) {
        pthread_mutex_lock(&qlock);
        while (!qstatus) pthread_cond_wait(&event,&qlock);
        pthread_mutex_unlock(&qlock);
        if (qstatus>0) {
            queue_on=1;
            fprintf(stderr,"GTA presenter: GLES queue ready\n");
            return;
        }
        pthread_join(renderer,NULL);
    }
    eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,original);
}
static void stop_queue(void) {
#ifdef COMBINE_UPLOAD
    if(uploads_fast.log)fclose(uploads_fast.log);
    uploads_fast.log=NULL;
#endif
    if (!queue_on) return;
#ifdef STATE_QUEUE
    flush_attr();
#endif
    publish(NULL,0);
    pthread_mutex_lock(&qlock);
    exit_queue=1;
    pthread_cond_broadcast(&event);
    pthread_mutex_unlock(&qlock);
    pthread_join(renderer,NULL);
    queue_on=0;
#ifdef GLES_PACKED_QUEUE
    if(getenv("GTA_MEASURE")&&input_state.observed)
        fprintf(stderr,"GLES inputs observed=%lu removed=%lu bytes=%lu\n",
            input_state.observed,input_state.removed,input_state.bytes);
    memset(&input_state,0,sizeof(input_state));
#endif
#ifdef GL_STAGE_PROFILE
    stage_end();
#endif
#ifdef TRACE_QUEUE
    if(timing_cpu)fclose(timing_cpu);
    if(timing_app)fclose(timing_app);
    timing_cpu=timing_app=NULL;
#ifdef SYNC_DIAG
    if(timing_sync)fclose(timing_sync);
    timing_sync=NULL;
#endif
#endif
    eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,original);
#ifdef STREAM_QUEUE
    stream_stop();
#endif
}
#include "generated.h"
