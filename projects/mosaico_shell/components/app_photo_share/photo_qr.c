#include "photo_share.h"
#include "qrcodegen.h"
#include <stdlib.h>
bool photo_share_qr(uint16_t *pixels,const char *url)
{
    enum { MAX_VERSION=6, BYTES=qrcodegen_BUFFER_LEN_FOR_VERSION(MAX_VERSION) };
    struct qr_work { uint8_t temp[BYTES],code[BYTES]; } *work=malloc(sizeof(*work));
    if (!work || !pixels || !url) { free(work);return false; }
    bool ok=qrcodegen_encodeText(url,work->temp,work->code,qrcodegen_Ecc_MEDIUM,
        qrcodegen_VERSION_MIN,MAX_VERSION,qrcodegen_Mask_AUTO,true);
    if (ok) {
        for (unsigned i=0;i<480*480;++i) pixels[i]=0xffff;
        int edge=qrcodegen_getSize(work->code),scale=240/(edge+8);
        int x0=(480-(edge+8)*scale)/2+4*scale,y0=104+4*scale;
        for (int y=0;y<edge;++y) for (int x=0;x<edge;++x)
            if (qrcodegen_getModule(work->code,x,y))
                for(int dy=0;dy<scale;++dy) for(int dx=0;dx<scale;++dx)
                    pixels[(y0+y*scale+dy)*480+x0+x*scale+dx]=0;
    }
    free(work);return ok;
}
