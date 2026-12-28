/* The producer paces itself. The display thread counts completed presentations. */
#pragma once
#include <stdint.h>
enum { FPS_X=504, FPS_Y=12, FPS_W=124, FPS_H=37, FPS_SPANS=7*7*3,
       LIVE_X=6, LIVE_Y=4, LIVE_W=92, LIVE_H=20 };
typedef struct { int x,y,w,h; } FpsSpan;
typedef struct { FpsSpan pixels[FPS_SPANS],box; unsigned n,value; } FpsBadge;
void fps_after_frame(void);
int fps_badge(FpsBadge *out);
/* Call only after a successful swap or page flip, never for replaced frames.
 * A zero timestamp asks for CLOCK_MONOTONIC, only when the meter is on. */
void fps_presented(uint64_t timestamp_ns);
const FpsBadge *fps_counter(void);
