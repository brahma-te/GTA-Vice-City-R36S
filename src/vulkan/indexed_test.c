#include "pal_read.c"
#include <assert.h>
#include "model_cache_test.h"
#include "effects_test.h"
#include "traffic_test.h"
#include <stdio.h>
/* Synthetic archive fragments. Exercise parsing, signed format flags,
 * invalid length and cancellation paths without reading game content. */
static unsigned seq=1346;
static uint8_t octet(void){seq=seq*1664525u+1013904223u;return seq>>24;}
static unsigned write_test(uint8_t *p,unsigned d,unsigned alpha){
    unsigned n=d*d,ver=0x0800ffffu;
    memset(p,0,INDEX_EXTENT+n);
    put32(p,21);put32(p+4,n+1140);put32(p+8,ver);
    put32(p+12,1);put32(p+16,n+1116);put32(p+20,ver);
    put32(p+24,8);put32(p+28,0x1101);
    for(unsigned i=32;i<96;i++)p[i]=octet();
    put32(p+96,alpha?0x2500:0x2600);put32(p+100,alpha);
    put32(p+104,d*(1+65536u));put32(p+108,0x040108);
    for(unsigned i=112;i<1136;i++)p[i]=octet();
    put32(p+1136,n);
    for(unsigned i=0;i<n;i++)p[1140+i]=octet();
    put32(p+1140+n,3);put32(p+1148+n,ver);
    return n+INDEX_EXTENT;
}
static void port_transfer(uint8_t *dst,const uint8_t *src,unsigned dim){
    for(unsigned y=0;y<dim/4;y++)
        for(unsigned x=0;x<dim/4;x++){
            const uint8_t *p=src+(y*(dim/4)+x)*16;
            uint8_t *q=dst+((dim/4-1-y)*(dim/4)+x)*16;
            for(int j=0;j<4;j++){
                memcpy(q+2*j,p+2*(3-j),2);q[8+j]=p[8+j];q[12+j]=p[15-j];
            }
        }
}
enum { CAP=524288 };
static uint8_t *sample,*copy,*sent;
static uint32_t *image;
static unsigned long pixels;
static void cycle(unsigned j){
    unsigned pos=28,ver=0x0800ffffu;
    memset(sample,0,CAP);put32(sample,22);put32(sample+8,ver);
    put32(sample+12,1);put32(sample+16,4);put32(sample+20,ver);
    unsigned count=6,offset[7],dim[7];
    put32(sample+24,count);
    for(unsigned i=0;i<count;i++){
        dim[i]=32u<<((i+j)%4);offset[i]=pos;
        pos+=write_test(sample+pos,dim[i],(i+j)%2);
    }
    sample[offset[3]+108]=4; /* one unsupported entry must not change */
    put32(sample+pos,3);put32(sample+pos+8,ver);
    put32(sample+4,pos);
    unsigned len=pos+12;assert(len<CAP);memcpy(copy,sample,CAP);
    uint32_t base=0x100000u+j*CAP;
    assert(!pal_pack(copy,len-1,base)&&!memcmp(sample,copy,CAP));
    assert(!pal_pack(copy,len,UINT32_MAX-len+1)&&!memcmp(sample,copy,CAP));
    assert(!index_range(1,copy,len)&&!index_range(0,copy,len-1));
    assert(pal_pack(copy,CAP,base)==count-1);
    unsigned size,items;
    assert(pal_complete(copy,CAP,&size,&items)&&items==count&&size==len-1024*(count-1));
    pos=28;
    for(unsigned i=0;i<count;i++){
        const uint8_t *a=sample+offset[i],*b=copy+pos;
        unsigned w=dim[i],n=w*w;
        if(i==3){
            assert(!memcmp(a,b,n+INDEX_EXTENT));
        }else{
            assert(take32(b+4)==n+116&&take32(b+16)==n+92&&take32(b+112)==n);
            assert(!memcmp(a+24,b+24,72)&&take32(b+96)==(take32(a+96)&~0x2000u));
            assert(take32(b+100)==take32(a+100)&&b[108]==16&&b[109]==1&&b[110]==4&&b[111]==3);
            port_transfer(sent,b+116,w);
            assert(!pal_out(w,w,sent,n,image,n-1)&&!pal_out(w,w,sent,n-1,image,n));
            assert(pal_out(w,w,sent,n,image,n));
            for(unsigned y=0;y<w;y++)for(unsigned x=0;x<w;x++){
                unsigned id=a[1140+(w-y-1)*w+x];
                uint32_t wanted=take32(a+112+4*id);
                if(!take32(a+100))wanted|=0xff000000u;
                assert(wanted==image[y*w+x]);pixels++;
            }
            sent[n-w*4]^=1;
            assert(!pal_out(w,w,sent,n,image,n));
        }
        pos+=take32(b+4)+12;
    }
    assert(pos+12==size);
    unsigned before=book_count;
    memcpy(copy,sample,CAP);
    assert(pal_pack(copy,CAP,base)==count-1&&before==book_count);
    memcpy(copy,sample,CAP);
    copy[28+1140]^=1;assert(pal_pack(copy,CAP,base)==count-2);
    for(unsigned k=0;k<20;k++){
        memcpy(copy,sample,len);
        copy[(size_t)octet()*len/256]^=octet();
        pal_pack(copy,len,base);
    }
}
int main(void){
    model_sweep_test();model_read_test();effect_files_test();traffic_test();
    assert(!atomic_load(&indexed_enabled));
    index_enable();assert(!atomic_load(&indexed_enabled));
    sample=malloc(CAP);copy=malloc(CAP);sent=malloc(65536);image=malloc(4*65536);
    assert(sample&&copy&&sent&&image);
    for(unsigned j=0;j<192;j++)cycle(j);
    assert(pixels==20889600ul&&book_count==960);
    for(unsigned j=0;j<256;j++){
        uint8_t *short_block=malloc(j+1);assert(short_block);memset(short_block,0,j+1);
        assert(!pal_pack(short_block,j+1,3));
        assert(!pal_candidate(short_block,j+1));free(short_block);
    }
    unsigned length=write_test(sample,64,1);
    for(unsigned i=0;i<256;i++)sample[115+4*i]=255;
    assert(!pal_candidate(sample,length));
    sample[115+4*sample[1140]]=19;assert(pal_candidate(sample,length));
    assert(!index_directory(sample,80)&&!index_directory(sample,PAL_DIR));
    index_release();assert(!book_count);
    free(sample);free(copy);free(sent);free(image);
    printf("Index archive: %lu RGBA matches after transfer, 960 palette lifetimes and short input checks\n",pixels);
    return 0;
}
