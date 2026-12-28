/* Synthetic, isolated names only. */
#define INDEX_TEST 1
#include "audio_index.c"
#include <assert.h>
#include <fcntl.h>

static unsigned verify_names(const char *path){
    DIR *d=opendir(path);assert(d);
    DIR *b=game_open_dir(path);assert(b);
    unsigned n=0;
    for(;;){
        errno=0;struct dirent *one=readdir(d);
        int e=errno;
        errno=0;struct dirent *two=game_read_dir(b);
        assert(errno==e);
        if(!one||!two){assert(!one&&!two);break;}
        assert(!strcmp(one->d_name,two->d_name)&&one->d_type==two->d_type&&one->d_ino==two->d_ino);
        assert(one->d_off==two->d_off&&one->d_reclen==two->d_reclen);
        n++;
    }
    assert(!game_close_dir(b)&&!closedir(d));
    return n;
}
static void *other(void *unused){
    (void)unused;
    for(unsigned i=0;i<40;i++)assert(verify_names("audio")==3);
    return NULL;
}
static void create(const char *path){
    int fd=open(path,O_WRONLY|O_CLOEXEC|O_CREAT|O_EXCL,0600);
    assert(fd>=0);assert(!close(fd));
}
int main(void){
    char dir[]="/tmp/davos-idx-XXXXXX";
    int root=open(".",O_DIRECTORY|O_RDONLY);
    assert(root>=0&&mkdtemp(dir)&&!chdir(dir));
    assert(!mkdir("audio",0700)&&!mkdir("elsewhere",0700));
    setenv("VKT_CATALOG","1",1);
    assert(verify_names(".")==4);
    assert(verify_names("audio")==2);
    assert(!listing.reuse&&listing.refresh==2);
    for(int i=0;i<100;i++){
        assert(verify_names("audio")==2);
        assert(verify_names(".")==4);
    }
    assert(listing.reuse==200);
    assert(verify_names("elsewhere")==2&&listing.reuse==200);
    create("audio/beta");assert(verify_names("audio")==3);
    assert(verify_names("audio")==3);
    assert(!rename("audio/beta","audio/Gamma"));
    for(int i=0;i<3;i++)assert(verify_names("audio")==3);
    DIR *one=opendir("audio");assert(one&&readdir(one));
    unsigned prior=listing.reuse;
    assert(verify_names("audio")==3&&listing.reuse==prior);
    assert(!closedir(one));
    pthread_t t;assert(!pthread_create(&t,NULL,other,NULL));
    for(int i=0;i<40;i++)assert(verify_names("audio")==3);
    assert(!pthread_join(t,NULL));
    assert(listing.reuse==prior+40);
    assert(!unlink("audio/Gamma"));assert(verify_names("audio")==2);
    char name[100];
    for(int i=0;i<110;i++){snprintf(name,sizeof(name),"audio/test%d",i);create(name);}
    for(int i=0;i<4;i++)assert(verify_names("audio")==112);
    assert(listing.directory[1].capacity==INDEX_III && listing.directory[1].total==112);
    assert(!listing.overflow);
    for(int i=110;i<198;i++){snprintf(name,sizeof(name),"audio/test%d",i);create(name);}
    for(int i=0;i<5;i++)assert(verify_names("audio")==200);
    assert(listing.directory[1].total==200 && !listing.overflow);
    for(int i=198;i<255;i++){snprintf(name,sizeof(name),"audio/test%d",i);create(name);}
    for(int i=0;i<5;i++)assert(verify_names("audio")==257);
    assert(listing.overflow>=2 && !listing.directory[1].live);
    unsigned before=listing.overflow;
    listing.directory[1].capacity=INDEX_VC;
    for(int i=255;i<1222;i++){snprintf(name,sizeof(name),"audio/test%d",i);create(name);}
    for(int i=0;i<5;i++)assert(verify_names("audio")==1224);
    assert(listing.directory[1].total==1224 && listing.overflow==before);
    for(int i=1222;i<1278;i++){snprintf(name,sizeof(name),"audio/test%d",i);create(name);}
    for(int i=0;i<4;i++)assert(verify_names("audio")==1280);
    assert(listing.directory[1].total==1280 && listing.overflow==before);
    create("audio/test1278");
    for(int i=0;i<4;i++)assert(verify_names("audio")==1281);
    assert(listing.overflow>=before+2 && !listing.directory[1].live);
    for(int i=0;i<1279;i++){snprintf(name,sizeof(name),"audio/test%d",i);assert(!unlink(name));}
    assert(verify_names("audio")==2);
    assert(!rename("audio","old")&&!mkdir("audio",0700));
    for(int i=0;i<3;i++)assert(verify_names("audio")==2);
    assert(listing.watch<0);
    errno=0;assert(!opendir("missing")&&errno==ENOENT);
    assert(!rmdir("audio")&&!rmdir("old")&&!rmdir("elsewhere"));
    assert(!fchdir(root)&&!close(root)&&!rmdir(dir));
    printf("Index matches directory scans, changes, large directory, alternate thread and fallback\n");
}
