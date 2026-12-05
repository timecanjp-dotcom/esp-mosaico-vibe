#include "orientation_filter.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static unsigned stable(orientation_filter_t *s,float x,float y,float z,uint64_t start)
{
    unsigned result=999;bool ready=false;
    for(uint64_t t=start;t<=start+1000;t+=50)
        ready=orientation_filter_update(s,x,y,z,t,&result);
    assert(ready);return result;
}
int main(void)
{
    orientation_filter_t s={0};unsigned degrees=999;
    assert(stable(&s,0,-1,0,0)==0);
    assert(stable(&s,1,0,0,1050)==270);
    assert(stable(&s,0,1,0,2100)==180);
    assert(stable(&s,-1,0,0,3150)==90);
    assert(stable(&s,0,-1,0,4200)==0);
    for(uint64_t t=5250;t<7250;t+=50)
        (void)orientation_filter_update(&s,0.707f,-0.707f,0,t,&degrees);
    assert(!orientation_filter_update(&s,0.707f,-0.707f,0,7250,&degrees));
    for(uint64_t t=7300;t<8300;t+=50)
        (void)orientation_filter_update(&s,0,0,1,t,&degrees);
    assert(!orientation_filter_update(&s,0,0,1,8300,&degrees));
    assert(!orientation_filter_update(&s,NAN,0,1,8350,&degrees));
    assert(!orientation_filter_update(&s,2,0,0,8400,&degrees));
    assert(!orientation_filter_update(&s,0,0,0,8450,&degrees));
    assert(!orientation_filter_update(&s,1,0,0,8500,&degrees));
    assert(!orientation_filter_update(&s,1,0,0,8600,&degrees));
    assert(!orientation_filter_update(&s,1,0,0,8900,&degrees)); /* Missing samples reset dwell. */
    assert(!orientation_filter_update(&s,1,0,0,8950,&degrees));
    assert(stable(&s,1,0,0,9000)==270);
    assert(!orientation_filter_update(&s,1,0,0,100,&degrees)); /* Backwards time. */
    assert(!orientation_filter_update(NULL,1,0,0,0,&degrees));
    puts("Gravity classifier: four directions, flat/diagonal hold, shock/NaN and sample-gap guards passed");
}
