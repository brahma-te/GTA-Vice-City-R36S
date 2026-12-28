/* Independent component-by-component decoder for synthetic 4x4 blocks. */
#include "blocks.h"
#include <stdio.h>
#include <assert.h>
#include <stdlib.h>
static unsigned random_step(void){
    static unsigned s=99812;s=s*1664525u+1013904223u;return s>>8;
}
static unsigned sample(const unsigned char *base,unsigned first,unsigned bits){
    unsigned v=0;
    for(unsigned k=0;k<bits;k++){
        unsigned n=first+k;
        if(base[n/8]&(1u<<(n%8)))v+=1u<<k;
    }
    return v;
}
static unsigned expand(unsigned v,unsigned k){
    static const unsigned shift[]={11,5,0},maximum[]={31,63,31};
    return (((v>>shift[k])&maximum[k])*255u)/maximum[k];
}
static unsigned reference(unsigned code,const unsigned char *data,unsigned pos){
    const unsigned char *rgb=data+(code>=BC_EXPLICIT?8:0);
    unsigned c0=sample(rgb,0,16),c1=sample(rgb,16,16);
    unsigned key=sample(rgb,32+2*pos,2),pixel=0;
    int four=code==BC_EXPLICIT||c0>c1;
    for(unsigned i=0;i<3;i++){
        unsigned v=expand(c0,i),w=expand(c1,i);
        unsigned result;
        if(key<2)result=key?w:v;
        else if(four)result=((4u-key)*v+(key-1u)*w)/3u;
        else result=key==2?(v+w)/2u:0u;
        pixel+=result<<(i*8);
    }
    unsigned a=255;
    if(code==BC_RGBA&&!four&&key==3)a=0;
    if(code==BC_EXPLICIT)a=sample(data,4*pos,4)*17u;
    if(code==BC_INTERPOLATED){
        unsigned n=sample(data,16+3*pos,3);
        if(n<2)a=data[n];
        else if(data[0]>data[1])a=((8-n)*data[0]+(n-1)*data[1])/7u;
        else if(n<6)a=((6-n)*data[0]+(n-1)*data[1])/5u;
        else a=n==6?0:255;
    }
    return pixel|(a<<24);
}
static void wide_cases(void){
    uint8_t bytes[32*47+1];
    uint32_t out[16*4*47];
    unsigned long total=0;
    for(unsigned batch=0;batch<350;batch++){
        unsigned code=batch&1?BC_RGB:BC_RGBA;
        for(unsigned j=0;j<188;j++){
            unsigned k=batch*188+j;
            uint16_t a=(uint16_t)k;
            uint16_t b=j%3?(uint16_t)~a:a;
            uint8_t *p=bytes+1+8*j;
            memcpy(p,&a,2);memcpy(p+2,&b,2);
            for(unsigned i=0;i<4;i++)p[4+i]=(uint8_t)(j+i*85);
        }
        assert(unpack_blocks(code,16,188,bytes+1,32*47,out,16*188));
        for(unsigned y=0;y<188;y++)for(unsigned x=0;x<16;x++){
            const uint8_t *p=bytes+1+(y/4*4+x/4)*8;
            assert(out[16*y+x]==reference(code,p,4*(y%4)+x%4));total++;
        }
    }
    assert(total==1052800ul);
    printf("BC1 four-block rows, unaligned input: %lu pixels\n",total);
}
/* Include every opacity endpoint pair and both colour orderings in
 * aligned and unaligned groups. On ARM64 these exercise the NEON path. */
static void wide_alpha_cases(void){
    uint8_t raw[16*4+4];uint32_t pixels[66];
    unsigned checks=0;
    for(unsigned code=BC_EXPLICIT;code<=BC_INTERPOLATED;code++){
        for(unsigned batch=0;batch<16384;batch++){
            uint8_t *src=raw+batch%4;
            for(unsigned j=0;j<4;j++){
                unsigned key=batch*4+j;
                uint8_t *block=src+16*j;
                block[0]=key;block[1]=key>>8;
                for(unsigned k=2;k<16;k++)block[k]=random_step();
                if(batch%5==0)memcpy(block+10,block+8,2);
                if(key<8)memset(block+2,key?255:0,6);
            }
            pixels[0]=pixels[65]=0x85337211u;
            assert(unpack_blocks(code,16,4,src,64,pixels+1,64));
            assert(pixels[0]==0x85337211u&&pixels[65]==0x85337211u);
            for(unsigned y=0;y<4;y++)for(unsigned x=0;x<16;x++){
                assert(pixels[1+y*16+x]==reference(code,src+16*(x/4),y*4+(x&3)));
                checks++;
            }
        }
    }
    assert(checks==2097152);
    printf("BC2 and BC3 wide alpha cases: %u exact pixels\n",checks);
}
int main(void){
    wide_alpha_cases();
    wide_cases();
    assert(block_size(BC_RGB,1,1)==8&&block_size(BC_INTERPOLATED,4,4)==16);
    assert(block_size(BC_RGBA,1024,2)==2048&&block_size(BC_EXPLICIT,4096,4096)==16777216);
    assert(block_size(BC_EXPLICIT,4097,4096)==0&&block_size(BC_RGB,0,4)==0);
    assert(block_size(BC_RGB-1,4,4)==0&&block_size(BC_INTERPOLATED+1,4,4)==0);
    for(unsigned k=0;k<65536;k++){
        unsigned v=block_rgb(k);
        for(unsigned q=0;q<3;q++)assert(((v>>(8*q))&255)==expand(k,q));
    }
    unsigned checks=0,distinct=0;
    unsigned char in[4400];
    uint32_t out[4200];
    for(unsigned code=BC_RGB;code<=BC_INTERPOLATED;code++)for(unsigned k=0;k<2500;k++){
        unsigned w=1+random_step()%63,h=1+random_step()%64;
        if(k<64){w=k+1;h=64-k;}
        unsigned bytes=block_size(code,w,h);
        assert(bytes&&bytes+4<=sizeof(in));
        unsigned char *p=in+(k%4);
        for(unsigned j=0;j<bytes;j++)p[j]=(unsigned char)random_step();
        if(k<10)memset(p,k*25,bytes);
        memset(out,0x31,sizeof(out));
        assert(!unpack_blocks(code,w,h,NULL,bytes,out+1,w*h));
        assert(!unpack_blocks(code,w,h,p,bytes,NULL,w*h));
        assert(!unpack_blocks(code,w,h,p,bytes+1,out+1,w*h));
        assert(!unpack_blocks(code,w,h,p,bytes-1,out+1,w*h));
        assert(!unpack_blocks(code,w,h,p,bytes,out+1,w*h-1));
        assert(out[1]==0x31313131u&&out[w*h]==0x31313131u);
        assert(unpack_blocks(code,w,h,p,bytes,out+1,w*h));
        assert(out[0]==0x31313131u&&out[1+w*h]==0x31313131u);
        for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
            unsigned tile=x/4+(y/4)*((w+3)/4);
            const unsigned char *block=p+tile*(code>=BC_EXPLICIT?16:8);
            unsigned v=reference(code,block,(x%4)+4*(y%4));
            assert(out[1+x+y*w]==v);
            checks++;
        }
        distinct++;
    }
    printf("Compressed uploads: %u varied layouts, %u exact samples\n",distinct,checks);
}
