#include "radio_catalog.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static bool valid(const char *text)
{ return radio_catalog_decode(text,strlen(text),NULL); }

int main(void)
{
    mosaico_radio_catalog catalog;
    assert(radio_catalog_decode(radio_catalog_defaults,strlen(radio_catalog_defaults),&catalog));
    assert(catalog.count==3 && !strcmp(catalog.stations[0].name,"北京文艺广播"));
    assert(strstr(catalog.stations[2].url,"fm1039.m3u8"));
    assert(radio_catalog_decode(MOSAICO_RADIO_WIRE_HEADER,sizeof(MOSAICO_RADIO_WIRE_HEADER)-1,&catalog));
    assert(catalog.count==0); /* Removing all entries is distinct from no saved catalog. */
    const char added[]=MOSAICO_RADIO_WIRE_HEADER "東京 Radio\thttps://radio.example/live.mp3?x=1\n";
    assert(radio_catalog_decode(added,strlen(added),&catalog));
    assert(catalog.count==1 && !strcmp(catalog.stations[0].name,"東京 Radio"));
    const char edited[]=MOSAICO_RADIO_WIRE_HEADER "東京 Radio 2\thttps://radio.example/live.m3u8\n";
    assert(radio_catalog_revision(added,strlen(added))!=radio_catalog_revision(edited,strlen(edited)));
    assert(!valid("bad schema\n"));
    assert(!valid(MOSAICO_RADIO_WIRE_HEADER "Radio\thttp://radio.example/live.mp3\n"));
    assert(!valid(MOSAICO_RADIO_WIRE_HEADER "Radio\thttps://user@radio.example/live.mp3\n"));
    assert(!valid(MOSAICO_RADIO_WIRE_HEADER "Radio\thttps:///live.mp3\n"));
    assert(!valid(MOSAICO_RADIO_WIRE_HEADER "Radio\thttps://radio.example/live.mp3#frag\n"));
    assert(!valid(MOSAICO_RADIO_WIRE_HEADER "Radio\thttps://radio.example/live.mp3"));
    assert(!valid(MOSAICO_RADIO_WIRE_HEADER "Ra\x01" "dio\thttps://radio.example/live.mp3\n"));
    assert(!valid(MOSAICO_RADIO_WIRE_HEADER "Ra\xc0\x80" "dio\thttps://radio.example/live.mp3\n"));
    assert(!valid(MOSAICO_RADIO_WIRE_HEADER "Ra\xed\xa0\xb4" "dio\thttps://radio.example/live.mp3\n"));
    char many[1024]=MOSAICO_RADIO_WIRE_HEADER;
    for (unsigned i=0;i<MOSAICO_RADIO_STATIONS;++i)
        strcat(many,"Radio\thttps://radio.example/live.mp3\n");
    assert(valid(many));
    strcat(many,"Radio\thttps://radio.example/overflow.mp3\n");
    assert(!valid(many));
    char maximum[MOSAICO_RADIO_WIRE_BYTES+1]={0};
    char name[MOSAICO_RADIO_NAME_BYTES],url[MOSAICO_RADIO_URL_BYTES];
    memset(name,'n',sizeof(name)-1);name[sizeof(name)-1]=0;
    memset(url,'u',sizeof(url)-1);url[sizeof(url)-1]=0;
    memcpy(url,"https://radio.example/",sizeof("https://radio.example/")-1);
    strcpy(maximum,MOSAICO_RADIO_WIRE_HEADER);
    for (unsigned i=0;i<MOSAICO_RADIO_STATIONS;++i) {
        strcat(maximum,name);strcat(maximum,"\t");strcat(maximum,url);strcat(maximum,"\n");
    }
    assert(strlen(maximum)==MOSAICO_RADIO_WIRE_BYTES && valid(maximum));
    puts("Radio catalog: presets, empty list, custom UTF-8, revision, malformed names/URLs and capacity passed");
}
