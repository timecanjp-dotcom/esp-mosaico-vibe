#include "mosaico_app_v2.h"
#include <assert.h>
#include <stdio.h>
int app_main(int argc, char **argv);
static const mosaico_app_v2 *published;
static int publish(void *context, const mosaico_app_v2 *app)
{
    assert(context==&published); published=app; return 0;
}
int main(void)
{
    mosaico_host_v2 host={.abi=2,.size=sizeof(host),.context=&published,.publish=publish};
    char *args[]={(char *)&host};
    assert(app_main(0,args)==MOSAICO_ERROR);
    host.abi=1; assert(app_main(1,args)==MOSAICO_ERROR && !published);
    host.abi=2; assert(app_main(1,args)==0 && published);
    void *context=NULL;
    for (int i=0;i<2;++i) {
        assert(published->start(&context)==0);
        assert(published->poll(context)==0);
        assert(published->stop(context)==MOSAICO_BUSY);
        assert(published->stop(context)==0);
        assert(published->stop(context)==0);
    }
    puts("ABI 2 app: publish, start, poll, deferred stop and reopen passed");
    return 0;
}
