#pragma once
/* Expand four adjacent BC1, BC2 or BC3 blocks with integer NEON. Each lane keeps
 * the same floor rounding as the scalar path. For all endpoint codes,
 * floor(1053*x/128) = floor(255*x/31) for red and blue. Green uses
 * floor((259*x+3)/64) = floor(255*x/63). qdmulh(v,10923) divides
 * by three exactly on 0..765. The selector table is just 4 KiB. */
#include <arm_neon.h>
#include <pthread.h>
static uint8_t choices[256][16];
static pthread_once_t table_lock=PTHREAD_ONCE_INIT;
static void block_tables(void){
    for(unsigned m=0;m<256;m++)for(unsigned j=0;j<16;j++)
        choices[m][j]=((m>>(2u*(j>>2)))&3u)*4u+(j&3u);
}
static inline uint8x16_t select_pair(uint32x2_t endpoints,int four,int transparent){
    uint8x8_t v=vreinterpret_u8_u32(endpoints);
    uint8x8_t other=vreinterpret_u8_u32(vrev64_u32(endpoints));
    uint16x8_t sum=vaddw_u8(vaddl_u8(v,other),v);
    uint8x8_t tail=vmovn_u16(vreinterpretq_u16_s16(vqdmulhq_n_s16(vreinterpretq_s16_u16(sum),10923)));
    uint32x2_t m=vreinterpret_u32_u8(vhadd_u8(v,other));
    uint8x8_t half=vreinterpret_u8_u32(vset_lane_u32(transparent?0:0xff000000u,m,1));
    uint8x8_t mask=vdup_n_u8(four?255u:0u);
    return vcombine_u8(v,vbsl_u8(mask,tail,half));
}
static inline void line16(uint32_t *d,const uint8_t *s,
        uint8x16_t c0,uint8x16_t c1,uint8x16_t c2,uint8x16_t c3){
    uint8x16_t v0=vqtbl1q_u8(c0,vld1q_u8(choices[s[4]]));
    uint8x16_t v1=vqtbl1q_u8(c1,vld1q_u8(choices[s[12]]));
    uint8x16_t v2=vqtbl1q_u8(c2,vld1q_u8(choices[s[20]]));
    uint8x16_t v3=vqtbl1q_u8(c3,vld1q_u8(choices[s[28]]));
    vst1q_u8((uint8_t*)d,v0);vst1q_u8((uint8_t*)(d+4),v1);
    vst1q_u8((uint8_t*)(d+8),v2);vst1q_u8((uint8_t*)(d+12),v3);
}
/* BC2 stores sixteen four-bit opacity values. BC3 stores two endpoints
 * and sixteen three-bit selectors. In both cases return alpha bytes in
 * pixel order. For a numerator no higher than 1785 the Q15 products
 * below give the exact floor of n/7 or n/5 over the respective domains. */
static inline uint8x8_t alpha_table(unsigned a,unsigned b){
    int seven=a>b;
    uint8x8_t k=seven?(uint8x8_t){7,0,6,5,4,3,2,1}:(uint8x8_t){5,0,4,3,2,1,0,0};
    uint8x8_t j=seven?(uint8x8_t){0,7,1,2,3,4,5,6}:(uint8x8_t){0,5,1,2,3,4,0,0};
    uint16x8_t v=vmlal_u8(vmull_u8(k,vdup_n_u8(a)),j,vdup_n_u8(b));
    int16x8_t scaled=vqdmulhq_n_s16(vreinterpretq_s16_u16(v),seven?4682:6554);
    uint8x8_t q=vmovn_u16(vreinterpretq_u16_s16(scaled));
    return seven?q:vset_lane_u8(255,q,7);
}
static inline uint8x16_t tile_alpha(const uint8_t *p,int explicit_alpha){
    if(explicit_alpha){
        uint8x8_t packed=vld1_u8(p);
        uint8x8x2_t digits=vzip_u8(vand_u8(packed,vdup_n_u8(15)),vshr_n_u8(packed,4));
        uint8x16_t n=vcombine_u8(digits.val[0],digits.val[1]);
        return vorrq_u8(n,vshlq_n_u8(n,4));
    }
    uint8x16_t bits=vld1q_u8(p);
    uint8x16_t loc={2,3,2,3,2,3,3,4,3,4,3,4,4,5,4,5};
    int16x8_t shifts={0,-3,-6,-1,-4,-7,-2,-5};
    uint16x8_t lo=vreinterpretq_u16_u8(vqtbl1q_u8(bits,loc));
    uint16x8_t hi=vreinterpretq_u16_u8(vqtbl1q_u8(bits,vaddq_u8(loc,vdupq_n_u8(3))));
    uint8x16_t indices=vcombine_u8(vmovn_u16(vshlq_u16(lo,shifts)),vmovn_u16(vshlq_u16(hi,shifts)));
    uint8x8_t lut=alpha_table(p[0],p[1]);
    return vqtbl1q_u8(vcombine_u8(lut,lut),vandq_u8(indices,vdupq_n_u8(7)));
}
static inline void emit_alpha(unsigned w,uint32_t *out,uint8x16_t pal,const uint8_t *b,int kind){
    uint8x16_t a=tile_alpha(b,kind);
    uint8x16_t pattern={32,32,32,0,32,32,32,1,32,32,32,2,32,32,32,3};
    for(unsigned y=0;y<4;y++){
        uint8x16_t pixels=vqtbl1q_u8(pal,vld1q_u8(choices[b[12+y]]));
        uint8x16_t alpha=vqtbl1q_u8(a,vaddq_u8(pattern,vdupq_n_u8(y*4)));
        vst1q_u8((uint8_t*)(out+w*y),vorrq_u8(pixels,alpha));
    }
}
/* Hold the four palettes in registers. Alpha is zero in the colour
 * entries for BC2 and BC3, so the emitted opacity is never overridden. */
static inline uint8x16x4_t four_palettes(uint32x4_t ids,unsigned code){
    unsigned opaque=code<=BC_RGBA?255:0;
    uint16x8_t p=vreinterpretq_u16_u32(ids);
    uint8x8_t r=vshrn_n_u16(vmulq_n_u16(vshrq_n_u16(p,11),1053),7);
    uint16x8_t gq=vandq_u16(vshrq_n_u16(p,5),vdupq_n_u16(63));
    uint8x8_t g=vshrn_n_u16(vmlaq_n_u16(vdupq_n_u16(3),gq,259),6);
    uint8x8_t b=vshrn_n_u16(vmulq_n_u16(vandq_u16(p,vdupq_n_u16(31)),1053),7);
    uint8x8x2_t rg=vzip_u8(r,g),ba=vzip_u8(b,vdup_n_u8(opaque));
    uint16x4x2_t a0=vzip_u16(vreinterpret_u16_u8(rg.val[0]),vreinterpret_u16_u8(ba.val[0]));
    uint16x4x2_t a1=vzip_u16(vreinterpret_u16_u8(rg.val[1]),vreinterpret_u16_u8(ba.val[1]));
    uint8x16x4_t result;
#define BC_PALETTE(k,end) do { \
    uint32_t ep=vgetq_lane_u32(ids,k); \
    result.val[k]=select_pair(vreinterpret_u32_u16(end),code==BC_EXPLICIT||(ep&65535u)>(ep>>16),code!=BC_RGB); \
} while(0)
    BC_PALETTE(0,a0.val[0]);BC_PALETTE(1,a0.val[1]);
    BC_PALETTE(2,a1.val[0]);BC_PALETTE(3,a1.val[1]);
#undef BC_PALETTE
    return result;
}
static inline void multi_rows(unsigned w,unsigned h,const uint8_t* src,uint32_t *out,int alpha){
    pthread_once(&table_lock,block_tables);
    for(unsigned y=0;y<h;y+=4)for(unsigned x=0;x<w;x+=16,src+=32){
        uint8x16_t lo=vld1q_u8(src),hi=vld1q_u8(src+16);
        uint32x4_t ids=vuzp1q_u32(vreinterpretq_u32_u8(lo),vreinterpretq_u32_u8(hi));
        uint8x16x4_t c=four_palettes(ids,alpha?BC_RGBA:BC_RGB);
        uint32_t *d=out+y*w+x;
        for(unsigned j=0;j<4;j++)line16(d+j*w,src+j,c.val[0],c.val[1],c.val[2],c.val[3]);
    }
}
static inline void alpha_rows(unsigned w,unsigned h,const uint8_t* src,uint32_t *out,unsigned code){
    pthread_once(&table_lock,block_tables);
    for(unsigned y=0;y<h;y+=4)for(unsigned x=0;x<w;x+=16,src+=64){
        uint32_t ends[4];
        for(unsigned j=0;j<4;j++)memcpy(ends+j,src+16*j+8,4);
        uint8x16x4_t c=four_palettes(vld1q_u32(ends),code);
        uint32_t *d=out+y*w+x;
        for(unsigned j=0;j<4;j++)emit_alpha(w,d+j*4,c.val[j],src+j*16,code==BC_EXPLICIT);
    }
}
