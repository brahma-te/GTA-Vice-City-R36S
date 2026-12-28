/* Static strips only. The last vertex stays the provoking vertex.
 * Degenerate strip edges generate no fragments. Original VBOs are unchanged. */
static unsigned dense_triangles(uint16_t *out,unsigned capacity,
        const uint16_t *in,unsigned n,unsigned vertices) {
    if(!out || !in || n<3 || n>STRIP_MAX || !vertices || vertices>STRIP_MAX)return 0;
    unsigned total=0;
    if(in[0]>=vertices || in[1]>=vertices)return 0;
    for(unsigned i=2;i<n;++i) {
        uint16_t a=in[i-2+(i&1u)],b=in[i-1-(i&1u)],c=in[i];
        if(c>=vertices)return 0;
        if(a==b || b==c || a==c)continue;
        if(capacity-total<3)return 0;
        out[total++]=a;out[total++]=b;out[total++]=c;
    }
    return total;
}
