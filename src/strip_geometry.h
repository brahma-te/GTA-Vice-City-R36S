/* Re-index at most 4 triangle strips without touching the game's buffers.
 * Preserve all bits of the three inputs of the verified static shader.
 * Add only degenerate connector triangles, with even strip parity. */
enum { STRIP_MAX=8192 };
typedef struct {
    unsigned vertex,index,stride,color,uv,parts;
    unsigned first[4],count[4];
} StripKey;
typedef struct {
    unsigned char input[STRIP_MAX][24];
    uint16_t order[STRIP_MAX];
    unsigned tagged[65536],tag;
    uint16_t dense[65536];
    unsigned split[4],vertices,indices;
} StripData;
static int strip_build(StripData *d,const StripKey *k,const StaticData *v,const StaticData *i) {
    if(!v->data || !i->data || k->stride<24 || k->stride>128 || k->parts<2 || k->parts>4 ||
       k->color>k->stride-4 || k->uv>k->stride-8)return 0;
    d->vertices=d->indices=0;
    for(unsigned j=0;j<k->parts;++j) {
        unsigned n=k->count[j],a=k->first[j];
        if(n<3 || n>STRIP_MAX-3 || a>i->size || (a&1) || 2*n>i->size-a ||
           d->indices+3+n>STRIP_MAX)return 0;
        if(++d->tag==0){memset(d->tagged,0,sizeof(d->tagged));++d->tag;}
        d->split[j]=d->vertices;
        if(j) {
            unsigned at=d->indices;
            d->order[at]=d->order[at-1];
            d->order[at+1]=d->vertices;
            if(at&1)d->order[at+2]=d->vertices;
            d->indices+=2+(at&1);
        }
        for(unsigned q=0;q<n;++q) {
            uint16_t id;
            memcpy(&id,i->data+a+q*2,2);
            if(id==65535 || (id+1u)*k->stride>v->size)return 0;
            if(d->tagged[id]!=d->tag){
                d->tagged[id]=d->tag;
                d->dense[id]=d->vertices;
                unsigned char *out=d->input[d->vertices++];
                const unsigned char *p=v->data+id*k->stride;
                memcpy(out,p,12);
                memcpy(out+12,p+k->color,4);
                memcpy(out+16,p+k->uv,8);
            }
            d->order[d->indices++]=d->dense[id];
        }
    }
    return 1;
}
