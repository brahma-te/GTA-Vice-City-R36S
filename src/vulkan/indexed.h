#pragma once
/* An in-process transport for the one-level, 8-bit D3D8 textures used
 * on this card. The game already has a fast path for a one-byte-per-pixel
 * block stream. Tag a copy in the read buffer and reverse its block flip
 * here. Never encode the colours with a lossy compressor. No file writes.
 * The palette and displaced first bytes remain immutable for the process. */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <stdatomic.h>
enum { INDEX_BUCKETS=16384, INDEX_CEILING=8192, INDEX_HEAD=32, INDEX_EXTENT=1152 };
typedef struct {
    uint32_t where,dim;
    uint32_t rgba[256];
    uint8_t first[INDEX_HEAD];
} IndexColours;
static _Atomic(IndexColours*) books[INDEX_BUCKETS];
static pthread_mutex_t book_lock=PTHREAD_MUTEX_INITIALIZER;
static unsigned book_count;
static const unsigned char marker[16]={'G','T','A','D','A','V','O','S','P','A','L','8','R','A','M',1};
static inline uint16_t take16(const void *p){
    uint16_t x;memcpy(&x,p,2);return x;
}
static inline uint32_t take32(const void *p){
    uint32_t x;memcpy(&x,p,4);return x;
}
static inline void put32(void *p,uint32_t x){memcpy(p,&x,4);}
static inline int pal_dims(unsigned d){
    return d==32||d==64||d==128||d==256;
}
/* Caller owns book_lock. A full or changed entry simply leaves this
 * texture on the port's normal path. Cache size is bounded across reloads. */
static int index_key(uint32_t off,unsigned dim,const uint8_t *palette,const uint8_t *indices,int alpha){
    unsigned slot=((off>>2)*2654435769u)>>18;
    for(unsigned j=0;j<128;j++,slot=(slot+1)&(INDEX_BUCKETS-1)){
        IndexColours *a=atomic_load_explicit(books+slot,memory_order_acquire);
        if(a&&a->where!=off)continue;
        IndexColours value={.where=off,.dim=dim};
        memcpy(value.first,indices,INDEX_HEAD);
        memcpy(value.rgba,palette,1024);
        if(!alpha)for(unsigned k=0;k<256;k++)value.rgba[k]|=0xff000000u;
        if(a)return !memcmp(a,&value,sizeof(value))?(int)slot:-1;
        if(book_count>=INDEX_CEILING||!(a=malloc(sizeof(*a))))return -1;
        *a=value;
        atomic_store_explicit(books+slot,a,memory_order_release);
        book_count++;
        return (int)slot;
    }
    return -1;
}
static void index_release(void){
    for(unsigned i=0;i<INDEX_BUCKETS;i++)
        free(atomic_exchange_explicit(books+i,NULL,memory_order_acq_rel));
    book_count=0;
}
static inline int stream_ver(uint32_t v){
    return v==0x0800ffffu||v==0x0401ffffu||v==0x0c02ffffu;
}
static inline int pal_candidate(const uint8_t *p,unsigned length){
    if(length<INDEX_EXTENT+1024||take32(p)!=21||!stream_ver(take32(p+8))||
       take32(p+12)!=1||take32(p+20)!=take32(p+8)||take32(p+24)!=8)return 0;
    unsigned dim=take16(p+104),fmt=take32(p+96),alpha=take32(p+100);
    if(!pal_dims(dim)||dim!=take16(p+106)||
       !((fmt==0x2600u&&alpha==0)||(fmt==0x2500u&&alpha==1))||
       p[108]!=8||p[109]!=1||p[110]!=4||p[111]!=0)return 0;
    unsigned bytes=dim*dim;
    if(length!=INDEX_EXTENT+bytes||take32(p+4)!=length-12||take32(p+16)!=1116+bytes||
       take32(p+1136)!=bytes||take32(p+length-12)!=3||take32(p+length-8)||
       take32(p+length-4)!=take32(p+8))return 0;
    /* Some files declare alpha but use only opaque palette entries. Let
     * the port determine its blend mode in these ambiguous cases. */
    if(alpha){
        for(unsigned i=0;i<bytes;i++)if(p[115+4u*p[1140+i]]!=255)return 1;
        return 0;
    }
    return 1;
}
/* Validate the entire dictionary first. Never treat sector padding or a
 * partial archive read as texture storage, and leave unknown entries alone. */
static int pal_complete(const uint8_t *p,unsigned capacity,unsigned *span,unsigned *count){
    if(capacity<40||take32(p)!=22||take32(p+4)>capacity-12||!stream_ver(take32(p+8))||
       take32(p+12)!=1||take32(p+16)!=4||take32(p+20)!=take32(p+8)||take16(p+26))return 0;
    unsigned n=take16(p+24),size=take32(p+4)+12,pos=28;
    if(!n||n>1024||size<40)return 0;
    for(unsigned j=0;j<n;j++){
        if(size-pos<12||take32(p+pos)!=21||take32(p+pos+4)>size-pos-12)return 0;
        pos+=take32(p+pos+4)+12;
    }
    if(size-pos!=12||take32(p+pos)!=3||take32(p+pos+4)||take32(p+pos+8)!=take32(p+8))return 0;
    *span=size;*count=n;
    return 1;
}
/* The temporary payload is marked for our own renderer. Keep the texture
 * name, mask, sampling, dimension, alpha semantics and extension. Only the
 * reader's supported representation and the enclosing lengths change. */
static unsigned pal_pack(uint8_t *buf,unsigned cap,uint32_t where){
    unsigned len,count,src=28,dst=28,hits=0;
    if(!pal_complete(buf,cap,&len,&count)||where>UINT32_MAX-len)return 0;
    pthread_mutex_lock(&book_lock);
    for(unsigned i=0;i<count;i++){
        uint8_t *p=buf+src,*q=buf+dst;
        unsigned length=12+take32(p+4);
        int slot=-1;
        if(pal_candidate(p,length)){
            slot=index_key(where+src,take16(p+104),p+112,p+1140,take32(p+100)!=0);
        }
        if(slot>=0){
            unsigned dim=take16(p+104),n=dim*dim;
            memmove(q,p,112);
            put32(q+4,length-1036);put32(q+16,n+92);
            put32(q+96,take32(q+96)&~0x2000u);
            q[108]=16;q[111]=3;
            put32(q+112,n);
            memcpy(q+116,marker,sizeof(marker));
            put32(q+132,(unsigned)slot);put32(q+136,where+src);
            put32(q+140,dim);put32(q+144,~(unsigned)slot);
            memmove(q+148,p+1172,n-32+12);
            dst+=length-1024;hits++;
        }else{
            if(q!=p)memmove(q,p,length);
            dst+=length;
        }
        src+=length;
    }
    if(hits){
        memmove(buf+dst,buf+src,12);
        put32(buf+4,dst);
        memset(buf+dst+12,0,len-dst-12);
    }
    pthread_mutex_unlock(&book_lock);
    return hits;
}
/* Undo the engine's vertical flip of a DXT3 transport block. Index
 * rows are then expanded in their actual bottom-up GL order. */
static inline void reverse_transport(uint8_t *d,const uint8_t *s){
    d[0]=s[6];d[1]=s[7];d[2]=s[4];d[3]=s[5];
    d[4]=s[2];d[5]=s[3];d[6]=s[0];d[7]=s[1];
    memcpy(d+8,s+8,4);
    d[12]=s[15];d[13]=s[14];d[14]=s[13];d[15]=s[12];
}
static int pal_out(unsigned w,unsigned h,const void *data,unsigned n,uint32_t *out,unsigned room){
    if(!data||!out||!pal_dims(w)||w!=h||n!=w*h||room<n)return 0;
    const uint8_t *src=data;
    uint8_t header[INDEX_HEAD];
    reverse_transport(header,src+n-4*w);
    if(memcmp(header,marker,sizeof(marker)))return 0;
    reverse_transport(header+16,src+n-4*w+16);
    uint32_t key=take32(header+16);
    if(key>=INDEX_BUCKETS||take32(header+28)!=~key||take32(header+24)!=w)return 0;
    IndexColours *c=atomic_load_explicit(books+key,memory_order_acquire);
    if(!c||c->where!=take32(header+20)||c->dim!=w)return 0;
    const uint32_t *lut=c->rgba;
    for(unsigned y=0;y<h;y++){
        uint32_t *dest=out+y*w;
        const uint8_t *row=src+(y^3u)*w;
        unsigned x=0;
        if(y+1==h){
            for(;x<INDEX_HEAD;x++)dest[x]=lut[c->first[x]];
        }
        for(;x<w;x+=16){
            const uint8_t *s=row+x;
            uint32_t *d=dest+x;
            d[0]=lut[s[6]]; d[1]=lut[s[7]]; d[2]=lut[s[4]]; d[3]=lut[s[5]];
            d[4]=lut[s[2]]; d[5]=lut[s[3]]; d[6]=lut[s[0]]; d[7]=lut[s[1]];
            d[8]=lut[s[8]]; d[9]=lut[s[9]]; d[10]=lut[s[10]]; d[11]=lut[s[11]];
            d[12]=lut[s[15]]; d[13]=lut[s[14]]; d[14]=lut[s[13]]; d[15]=lut[s[12]];
        }
    }
    return 1;
}
