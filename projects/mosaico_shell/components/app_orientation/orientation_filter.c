#include "orientation_filter.h"
#include <math.h>

bool orientation_filter_update(orientation_filter_t *s,float x,float y,float z,
                               uint64_t now,unsigned *degrees)
{
    if (!s || !degrees) return false;
    float magnitude=x*x+y*y+z*z;
    if (!isfinite(magnitude) || magnitude<0.42f || magnitude>1.82f) {
        s->initialized=false;s->tracking=false;return false;
    }
    if (!s->initialized || now<s->last_ms || now-s->last_ms>200) {
        s->x=x;s->y=y;s->initialized=true;s->tracking=false;
    } else {
        s->x+=0.25f*(x-s->x);s->y+=0.25f*(y-s->y);
    }
    s->last_ms=now;
    const float ax=fabsf(s->x),ay=fabsf(s->y);
    unsigned candidate;
    if (s->x*s->x+s->y*s->y<0.35f) { s->tracking=false;return false; }
    /* BSP 90 maps logical UP to panel -X; 270 maps UP to +X.
     * Resting acceleration points UP, so +X requires BSP 270, not 90. */
    if (ax>ay*1.35f) candidate=s->x>0 ? 270 : 90;
    else if (ay>ax*1.35f) candidate=s->y<0 ? 0 : 180;
    else { s->tracking=false;return false; }
    if (!s->tracking || s->candidate!=candidate) {
        s->candidate=candidate;s->since_ms=now;s->tracking=true;
    }
    if (now-s->since_ms<250) return false;
    *degrees=candidate;return true;
}
