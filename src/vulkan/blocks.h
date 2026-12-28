#pragma once
/* Decode the BC texture blocks accepted by the two-port GL front end.
 * Keep the same integer conversion as their RGBA upload path, including
 * the fourth transparent selector for the three-colour BC1 mode. */
#include <stdint.h>
#include <string.h>
#ifdef VK_INDEXED
#include "index_api.h"
#endif
enum { BC_RGB=0x83f0, BC_RGBA, BC_EXPLICIT, BC_INTERPOLATED };
static inline unsigned block_size(unsigned code,unsigned w,unsigned h){
    if(code<BC_RGB||code>BC_INTERPOLATED||!w||!h||w>4096||h>4096)return 0;
    return ((w+3u)>>2)*((h+3u)>>2)*(code<=BC_RGBA?8u:16u);
}
static inline uint32_t block_rgb(uint32_t c){
    unsigned r=(c>>11)*255u/31u,g=((c>>5)&63u)*255u/63u,b=(c&31u)*255u/31u;
    return r|(g<<8)|(b<<16);
}
static inline uint32_t block_thirds(unsigned a,unsigned b){
    unsigned r=((a&255u)*2+(b&255u))/3;
    unsigned g=(((a>>8)&255u)*2+((b>>8)&255u))/3;
    unsigned v=((a>>16)*2+(b>>16))/3;
    return r|(g<<8)|(v<<16);
}
static inline unsigned block_avg(unsigned a,unsigned b){
    return (a&b)+(((a^b)&0xfefefeu)>>1);
}
static inline void bc_alpha(uint8_t table[8],unsigned a,unsigned b){
    table[0]=a;table[1]=b;
    unsigned den=a>b?7u:5u;
    for(unsigned i=1;i<den;i++)table[i+1]=((den-i)*a+i*b)/den;
    if(den==5){table[6]=0;table[7]=255;}
}
/* One packed row has four independent palette lookups. Partial blocks
 * are needed for the smallest mips, also for 1-by-N and N-by-1 images. */
static inline void bc_tile(uint32_t *p,unsigned pitch,const uint8_t *block,
                            unsigned code,unsigned rows,unsigned columns){
    const uint8_t *s=block+(code<=BC_RGBA?0:8);
    uint16_t x,y;memcpy(&x,s,2);memcpy(&y,s+2,2);
    uint32_t palette[4];
    unsigned a=block_rgb(x),b=block_rgb(y);
    unsigned opaque=code<=BC_RGBA?0xff000000u:0u;
    palette[0]=a|opaque;palette[1]=b|opaque;
    if(x>y||code==BC_EXPLICIT){
        palette[2]=block_thirds(a,b)|opaque;
        palette[3]=block_thirds(b,a)|opaque;
    }else{
        palette[2]=block_avg(a,b)|opaque;
        palette[3]=code==BC_RGB?0xff000000u:0u;
    }
    uint64_t bits=0;
    uint8_t lut[8]={0};
    if(code>BC_RGBA){
        memcpy(&bits,block,8);
        if(code==BC_INTERPOLATED){
            bc_alpha(lut,block[0],block[1]);bits>>=16;
        }
    }
    for(unsigned j=0;j<rows;j++){
        unsigned u=s[4+j];
        uint32_t *row=p+j*pitch;
        if(code<=BC_RGBA&&columns==4){
            row[0]=palette[u&3];row[1]=palette[(u>>2)&3];
            row[2]=palette[(u>>4)&3];row[3]=palette[u>>6];
        }else{
            for(unsigned i=0;i<columns;i++){
                unsigned v=palette[(u>>(2*i))&3];
                if(code==BC_EXPLICIT)v|=((unsigned)(bits>>(4*i))&15u)*0x11000000u;
                if(code==BC_INTERPOLATED)v|=(unsigned)lut[(bits>>(3*i))&7u]<<24;
                row[i]=v;
            }
        }
        bits>>=code==BC_EXPLICIT?16:12;
    }
}
#ifdef __aarch64__
#include "bc_neon.h"
#endif
static inline int unpack_blocks(unsigned code,unsigned w,unsigned h,const void *in,unsigned bytes,
                                uint32_t *out,unsigned capacity){
    unsigned n=block_size(code,w,h);
    if(!in||!out||!n||n!=bytes||w*h>capacity)return 0;
#ifdef VK_INDEXED
    if(code==BC_EXPLICIT&&index_colours(w,h,in,n,out,capacity))return 1;
#endif
#ifdef __aarch64__
    if(!(w%16u)&&!(h%4u)){
        if(code<=BC_RGBA)multi_rows(w,h,in,out,code==BC_RGBA);
        else alpha_rows(w,h,in,out,code);
        return 1;
    }
#endif
    const uint8_t *data=in;
    for(unsigned y=0;y<h;y+=4){
        unsigned rows=h-y<4?h-y:4;
        for(unsigned x=0;x<w;x+=4){
            unsigned cols=w-x<4?w-x:4;
            bc_tile(out+y*w+x,w,data,code,rows,cols);
            data+=code>BC_RGBA?16:8;
        }
    }
    return 1;
}
