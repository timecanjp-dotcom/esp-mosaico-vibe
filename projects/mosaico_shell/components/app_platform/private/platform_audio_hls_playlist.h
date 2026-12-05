#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { HLS_SEGMENTS=16,HLS_URI_BYTES=256,HLS_URL_BYTES=384,HLS_PLAYLIST_BYTES=8192 };
/* shortcut: clear MPEG-TS media lists only; extend when a station needs variants or encryption. */
typedef struct {
    uint64_t sequence;
    unsigned count;
    bool ended;
    char uri[HLS_SEGMENTS][HLS_URI_BYTES];
} audio_hls_playlist_t;
static bool audio_hls_parse(char *text,audio_hls_playlist_t *out)
{
    memset(out,0,sizeof(*out));
    if(strncmp(text,"#EXTM3U",7) || (text[7]!='\n' && text[7]!='\r'))return false;
    bool segment=false,sequence=false;
    for(char *line=text;line && *line;) {
        char *next=strchr(line,'\n');if(next)*next++=0;
        size_t n=strlen(line);if(n && line[n-1]=='\r')line[--n]=0;
        if(!strncmp(line,"#EXT-X-MEDIA-SEQUENCE:",22)) {
            if(sequence || out->count)return false;
            const char *p=line+22;if(!*p)return false;
            for(;*p;++p) {
                if(*p<'0' || *p>'9' || out->sequence>(UINT64_MAX-(unsigned)(*p-'0'))/10)return false;
                out->sequence=out->sequence*10+(unsigned)(*p-'0');
            }
            sequence=true;
        } else if(!strncmp(line,"#EXTINF:",8)) {
            if(segment)return false;
            segment=true;
        } else if(!strcmp(line,"#EXT-X-ENDLIST"))out->ended=true;
        else if(!strncmp(line,"#EXT-X-KEY:",11) || !strncmp(line,"#EXT-X-MAP:",11)
                || !strncmp(line,"#EXT-X-STREAM-INF:",18) || !strncmp(line,"#EXT-X-BYTERANGE:",17)
                || !strcmp(line,"#EXT-X-DISCONTINUITY"))return false;
        else if(n && line[0]!='#') {
            if(!segment || out->count==HLS_SEGMENTS || n>=HLS_URI_BYTES)return false;
            for(const unsigned char *p=(const void *)line;*p;++p)if(*p<=32 || *p>=127)return false;
            memcpy(out->uri[out->count++],line,n+1);segment=false;
        }
        line=next;
    }
    return !segment && out->count>0 && out->sequence<=UINT64_MAX-out->count;
}
static bool audio_hls_resolve(const char *base,const char *uri,char *out,size_t capacity)
{
    if(!strncmp(uri,"https://",8)) {
        size_t n=strlen(uri);if(n>=capacity)return false;
        memmove(out,uri,n+1);return true;
    }
    if(strstr(uri,":") || strstr(uri,"..") || !strncmp(uri,"//",2) || strncmp(base,"https://",8))return false;
    const char *host_end=strchr(base+8,'/');if(!host_end)return false;
    size_t end=strcspn(base,"?#"),prefix=(size_t)(host_end-base);
    if(uri[0]!='/') {
        prefix=end;
        while(prefix && base[prefix-1]!='/')--prefix;
    }
    size_t n=strlen(uri);if(prefix+n>=capacity)return false;
    memcpy(out,base,prefix);memcpy(out+prefix,uri,n+1);return true;
}
