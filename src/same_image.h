/* One immediately preceding, successful screen blit. The caller clears
 * the record on EVERY GLES command except texture binding, sampling
 * parameters and this copy operation. Each new attempt consumes the
 * record. No cross-frame, cross-destination or cross-rectangle reuse.
 * direct_transfer validates the same fixed rectangle and format again. */
typedef struct {unsigned frame,object,source,valid;} SceneCopy;
static SceneCopy scene_prior;
static inline void scene_forget(void) { scene_prior.valid=0; }
static inline void scene_sampler(GLenum target,GLenum pname) {
    if(target!=GL_TEXTURE_2D || (pname!=GL_TEXTURE_MIN_FILTER && pname!=GL_TEXTURE_MAG_FILTER &&
       pname!=GL_TEXTURE_WRAP_S && pname!=GL_TEXTURE_WRAP_T))scene_forget();
}
static inline SceneCopy scene_take(void) {
    SceneCopy was=scene_prior;
    scene_forget();
    return was;
}
static inline void scene_record(unsigned frame,unsigned source,unsigned dst) {
    scene_prior=(SceneCopy){frame,dst,source,1};
}
static inline int scene_same(SceneCopy old,unsigned frame,unsigned source,unsigned dst) {
    return old.valid && old.frame==frame && old.object==dst && old.source==source && source && dst;
}
#ifdef SCENE_TRIAL
static struct {
    unsigned direct,repeated,duplicates,checked,check_skip;
    FILE *log;
} scene_trial;
static int scene_test_on(unsigned frame) {return (((frame/8u)+1u)&2u)!=0;}
static void scene_open(void) {
    scene_forget();
    if(getenv("GTA_MEASURE"))scene_trial.log=fopen("same-image.csv","wx");
    if(scene_trial.log)fprintf(scene_trial.log,"frame,mode,direct,repeated,duplicates,checked,checked_repeat\n");
}
static void scene_finish_frame(unsigned frame) {
    scene_forget();
    if(scene_trial.log)fprintf(scene_trial.log,"%u,%d,%u,%u,%u,%u,%u\n",frame,scene_test_on(frame),
       scene_trial.direct,scene_trial.repeated,scene_trial.duplicates,scene_trial.checked,scene_trial.check_skip);
    scene_trial.direct=scene_trial.repeated=scene_trial.duplicates=scene_trial.checked=scene_trial.check_skip=0;
}
static void scene_stop(void) {
    if(scene_trial.log)fclose(scene_trial.log);
    memset(&scene_trial,0,sizeof(scene_trial));
    scene_forget();
}
#endif
