/* The producer paces itself. Only the presentation code consumes the badge. */
#pragma once
#include <stdint.h>
enum { FPS_X=504, FPS_Y=12, FPS_W=124, FPS_H=37, FPS_SPANS=126 };
typedef struct { int x,y,w,h; } FpsSpan;
typedef struct { FpsSpan pixels[FPS_SPANS]; unsigned n; } FpsBadge;
void fps_after_frame(void);
int fps_badge(FpsBadge *out);
