#include "platform_audio_hls_playlist.h"
#include <assert.h>
static audio_hls_playlist_t list;
int main(void)
{
    char valid[]="#EXTM3U\r\n#EXT-X-MEDIA-SEQUENCE:42\r\n#EXTINF:1.0,\r\na.ts\r\n#EXTINF:1.1,\r\nb.ts\r\n";
    assert(audio_hls_parse(valid,&list) && list.sequence==42 && list.count==2 && !strcmp(list.uri[1],"b.ts"));
    char out[384];assert(audio_hls_resolve("https://radio.test/alive/fm.m3u8?q=x/y","a.ts",out,sizeof(out)) && !strcmp(out,"https://radio.test/alive/a.ts"));
    assert(audio_hls_resolve("https://radio.test/alive/fm.m3u8","/a.ts",out,sizeof(out)) && !strcmp(out,"https://radio.test/a.ts"));
    assert(audio_hls_resolve("https://radio.test/x","https://cdn.test/a.ts",out,sizeof(out)));
    assert(!audio_hls_resolve("https://radio.test/x","http://other/a",out,sizeof(out)));
    assert(!audio_hls_resolve("https://radio.test/x","../a.ts",out,sizeof(out)));
    assert(!audio_hls_resolve("https://radio.test/x","a.ts",out,4));
    char encrypted[]="#EXTM3U\n#EXT-X-KEY:METHOD=AES-128\n#EXTINF:1,\na.ts\n";assert(!audio_hls_parse(encrypted,&list));
    char master[]="#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=64000\na.m3u8\n";assert(!audio_hls_parse(master,&list));
    char overflow[]="#EXTM3U\n#EXT-X-MEDIA-SEQUENCE:18446744073709551616\n#EXTINF:1,\na.ts\n";assert(!audio_hls_parse(overflow,&list));
    char missing[]="#EXTM3U\n#EXTINF:1,\n";assert(!audio_hls_parse(missing,&list));
    char bad[]="#EXTM3U\n#EXTINF:1,\na b.ts\n";assert(!audio_hls_parse(bad,&list));
    char end[]="#EXTM3U\n#EXTINF:1,\na.ts\n#EXT-X-ENDLIST\n";assert(audio_hls_parse(end,&list) && list.ended);
    char many[1024]="#EXTM3U\n";
    for(unsigned i=0;i<HLS_SEGMENTS+1;++i)strcat(many,"#EXTINF:1,\na.ts\n");
    assert(!audio_hls_parse(many,&list));
    return 0;
}
