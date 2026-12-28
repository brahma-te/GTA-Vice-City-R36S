/* The two filters must be identical and the texture must
 * expose only its original base image. Never lower a detail setting.
 * A change to sampling parameters requires another check before grouping. */
static struct {
    unsigned char state[32768];
    GLuint current;
    unsigned disabled,anisotropy,checked,good;
} single;
static void sample_start(void) {
    memset(&single,0,sizeof(single));
    const char *ext=(const char*)glGetString(GL_EXTENSIONS);
    single.anisotropy=ext && strstr(ext,"GL_EXT_texture_filter_anisotropic");
    GLint current=0;
    glGetIntegerv(GL_ACTIVE_TEXTURE,&current);
    for(int i=0;i<4;i++){
        GLint sampler=0;
        glActiveTexture(i?GL_TEXTURE7+i:GL_TEXTURE0);
        glGetIntegerv(GL_SAMPLER_BINDING,&sampler);
        if(sampler)single.disabled=1;
    }
    glActiveTexture(current);
}
static void sample_state(GLuint id) {
    GLint lo=-1,hi=-1,base=-1,last=-1;
    GLfloat ratio=1.f;
    glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,&lo);
    glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,&hi);
    glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,&base);
    glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,&last);
    if(single.anisotropy)glGetTexParameterfv(GL_TEXTURE_2D,0x84FE,&ratio);
    int good=lo==GL_LINEAR && hi==lo && !base && !last && ratio==1.f;
    single.state[id]=good?2:1;
    ++single.checked;
    single.good+=good;
}
void sample_change(GLenum target) {
    if(target!=GL_TEXTURE_2D || !join.armed)return;
    GLint id=0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&id);
    if(id>0 && (unsigned)id<sizeof(single.state))single.state[id]=0;
}
void sample_remove(GLsizei count,const GLuint *ids) {
    if(!ids)return;
    for(int i=0;i<count;++i)if(ids[i]<sizeof(single.state))single.state[ids[i]]=0;
}
void sample_stop(void) {single.disabled=1;}
static int sample_eligible(void) {
    return !single.disabled && single.current && single.current<sizeof(single.state) &&
        single.state[single.current]==2;
}
