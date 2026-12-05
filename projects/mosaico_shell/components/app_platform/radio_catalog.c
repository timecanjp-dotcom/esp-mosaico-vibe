#include "radio_catalog.h"
#include "mosaico_radio_presets.h"
#include <string.h>

#define PRESET_ROW(name, frequency, detail, url) name "\t" url "\n"
const char radio_catalog_defaults[]=MOSAICO_RADIO_WIRE_HEADER MOSAICO_RADIO_PRESETS(PRESET_ROW);
#undef PRESET_ROW

static bool station_name(const char *name,size_t n)
{
    size_t i=0;
    if (!n || n>=MOSAICO_RADIO_NAME_BYTES || name[0]==' ' || name[n-1]==' ') return false;
    while (i<n) {
        unsigned c=(unsigned char)name[i++];
        if (c<0x80) {
            if (c<0x20 || c==0x7f) return false;
            continue;
        }
        if (c<0xc2 || c>0xf4 || i==n) return false;
        unsigned next=(unsigned char)name[i];
        if ((c==0xe0 && next<0xa0) || (c==0xed && next>=0xa0)
            || (c==0xf0 && next<0x90) || (c==0xf4 && next>=0x90)) return false;
        unsigned continuation=c<0xe0 ? 1 : c<0xf0 ? 2 : 3;
        while (continuation--) {
            if (i==n || ((unsigned char)name[i++]&0xc0)!=0x80) return false;
        }
    }
    return true;
}

static bool station_url(const char *url,size_t n)
{
    const size_t scheme=sizeof("https://")-1;
    if (n<=scheme || n>=MOSAICO_RADIO_URL_BYTES || memcmp(url,"https://",scheme)) return false;
    const char *path=memchr(url+scheme,'/',n-scheme);
    if (!path || path==url+scheme || memchr(url+scheme,'@',(size_t)(path-url)-scheme)
        || memchr(url+scheme,'?',(size_t)(path-url)-scheme)) return false;
    for (size_t i=scheme;i<n;++i) {
        unsigned ch=(unsigned char)url[i];
        if (ch<=0x20 || ch>=0x7f || ch=='#' || ch=='\\') return false;
    }
    return true;
}

bool radio_catalog_decode(const char *data,size_t n,mosaico_radio_catalog *out)
{
    const size_t header=sizeof(MOSAICO_RADIO_WIRE_HEADER)-1;
    if (n<header || n>MOSAICO_RADIO_WIRE_BYTES || memcmp(data,MOSAICO_RADIO_WIRE_HEADER,header)) return false;
    const char *row=data+header,*end=data+n;
    unsigned count=0;
    if (out) out->count=0;
    while (row<end) {
        const char *newline=memchr(row,'\n',(size_t)(end-row));
        if (!newline || count==MOSAICO_RADIO_STATIONS) return false;
        const char *tab=memchr(row,'\t',(size_t)(newline-row));
        if (!tab || !station_name(row,(size_t)(tab-row)) || !station_url(tab+1,(size_t)(newline-tab-1))) return false;
        if (out) {
            mosaico_radio_station *dest=&out->stations[count];
            size_t name_size=(size_t)(tab-row),url_size=(size_t)(newline-tab-1);
            memcpy(dest->name,row,name_size);dest->name[name_size]=0;
            memcpy(dest->url,tab+1,url_size);dest->url[url_size]=0;
        }
        ++count;row=newline+1;
    }
    if (out) out->count=count;
    return true;
}

uint32_t radio_catalog_revision(const char *bytes,size_t size)
{
    uint32_t hash=2166136261u;
    for (size_t i=0;i<size;++i) hash=(hash^(unsigned char)bytes[i])*16777619u;
    return hash;
}
