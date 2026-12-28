#pragma once
#include <stdint.h>
/* The tagged representation can only be returned to a renderer that
 * requested and received our DXT upload functions. */
void index_enable(void);
void index_disable(void);
int index_colours(unsigned w,unsigned h,const void *data,unsigned n,uint32_t *out,unsigned room);
