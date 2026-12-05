#include "photo_share.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static const char token[]="0123456789abcdef0123456789abcdef";
static const char prefix[]="/s/0123456789abcdef0123456789abcdef/";
typedef struct {
    unsigned status,finished,joins;size_t used;
    char data[32768],type[64],disposition[64];
    photo_share_wifi_t wifi;
    bool fail_send;
} response_t;
static int headers(void *p,unsigned status,const char *type,const char *disposition)
{
    response_t *r=p;r->status=status;strcpy(r->type,type);
    if(disposition)strcpy(r->disposition,disposition);return 0;
}
static int send_bytes(void *p,const void *bytes,size_t size)
{
    response_t *r=p;if(r->fail_send)return -1;
    if(!bytes){++r->finished;return 0;}
    assert(r->used+size<sizeof(r->data));memcpy(r->data+r->used,bytes,size);r->used+=size;r->data[r->used]=0;return 0;
}
static int join(void *p,const photo_share_wifi_t *wifi)
{ response_t *r=p;r->wifi=*wifi;++r->joins;return 0; }
static int thumbnail(void *p,int fd,size_t length)
{
    char bytes[4];assert(length==sizeof(bytes) && read(fd,bytes,sizeof(bytes))==sizeof(bytes));
    assert(!memcmp(bytes,"JPEG",4));
    return headers(p,200,"image/jpeg",NULL) || send_bytes(p,"thumb",5) || send_bytes(p,NULL,0);
}
static void request(photo_share_t *s,response_t *r,const char *method,const char *path,const char *body)
{
    memset(r,0,sizeof(*r));photo_share_response_t callbacks={r,headers,send_bytes,join,thumbnail};
    assert(photo_share_handle(s,method,path,body,body ? strlen(body) : 0,&callbacks)==0);
    assert(r->finished==1);
}
int main(int argc,char **argv)
{
    assert(argc==2);const char *dir=argv[1];assert(mkdir(dir,0700)==0);
    photo_share_t *s=photo_share_create(dir,token);assert(s);
    response_t *r=calloc(1,sizeof(*r));assert(r);
    request(s,r,"GET",prefix,NULL);assert(r->status==200 && strstr(r->data,"还没有照片"));
    char path[512],uri[128];
    snprintf(uri,sizeof(uri),"%slist",prefix);request(s,r,"GET",uri,NULL);
    assert(r->status==200 && !strcmp(r->data,"{\"ids\":[],\"next\":0}"));
    for(unsigned i=1;i<=26;++i){snprintf(path,sizeof(path),"%s/IMG_%08u.jpg",dir,i);FILE *f=fopen(path,"wb");assert(f);fwrite("JPEG",1,4,f);fclose(f);}
    snprintf(path,sizeof(path),"%s/IMG_00000027.jpg.part",dir);FILE *f=fopen(path,"wb");assert(f);fclose(f);
    request(s,r,"GET",prefix,NULL);
    assert(strstr(r->data,"IMG_00000026") && !strstr(r->data,"IMG_00000002") && !strstr(r->data,".part"));
    assert(strstr(r->data,"page/3"));
    snprintf(path,sizeof(path),"%s/gallery.html",dir);f=fopen(path,"wb");assert(f);fwrite(r->data,1,r->used,f);fclose(f);
    snprintf(uri,sizeof(uri),"%spage/3",prefix);request(s,r,"GET",uri,NULL);
    assert(strstr(r->data,"IMG_00000002") && !strstr(r->data,"IMG_00000003"));
    snprintf(uri,sizeof(uri),"%slist",prefix);request(s,r,"GET",uri,NULL);
    assert(!strcmp(r->type,"application/json") && !strcmp(r->data,
        "{\"ids\":[26,25,24,23,22,21,20,19,18,17,16,15,14,13,12,11,10,9,8,7,6,5,4,3],\"next\":3}"));
    snprintf(uri,sizeof(uri),"%slist/3",prefix);request(s,r,"GET",uri,NULL);
    assert(!strcmp(r->data,"{\"ids\":[2,1],\"next\":0}"));
    snprintf(uri,sizeof(uri),"%slist/2x",prefix);request(s,r,"GET",uri,NULL);assert(r->status==400);
    snprintf(uri,sizeof(uri),"%sthumb/IMG_00000001.jpg",prefix);request(s,r,"GET",uri,NULL);
    assert(r->status==200 && r->used==5 && !memcmp(r->data,"thumb",5));
    snprintf(uri,sizeof(uri),"%sdownload/IMG_00000001.jpg",prefix);request(s,r,"GET",uri,NULL);
    assert(r->status==200 && r->used==4 && !memcmp(r->data,"JPEG",4) && strstr(r->disposition,"attachment"));
    snprintf(uri,sizeof(uri),"%sphoto/IMG_00000001.jpg",prefix);request(s,r,"GET",uri,NULL);assert(strstr(r->disposition,"inline"));
    const char *bad[]={"/s/wrong/","/apps/light_camera/data/IMG_00000001.jpg","../IMG_00000001.jpg","photo/../active.bin","photo/IMG_00000001.jpg.part","photo/IMG_00000001.jpg?x=1","photo/%2e%2e/active.bin"};
    for(size_t i=0;i<sizeof(bad)/sizeof(*bad);++i){snprintf(uri,sizeof(uri),"%s%s",prefix,bad[i]);request(s,r,"GET",uri,NULL);assert(r->status==404);}
    request(s,r,"GET","/",NULL);assert(r->status==404);
    snprintf(uri,sizeof(uri),"%swifi",prefix);request(s,r,"POST",uri,"ssid=Home+WiFi&password=abcd%26efgh");
    assert(r->status==202 && r->joins==1 && !strcmp(r->wifi.ssid,"Home WiFi") && !strcmp(r->wifi.password,"abcd&efgh"));
    const char *forms[]={"ssid=x&ssid=y&password=12345678","ssid=x%00&password=12345678","ssid=x%zz&password=12345678","ssid=x&password=short","ssid=&password=12345678","ssid=x&password=12345678&evil=y"};
    for(size_t i=0;i<sizeof(forms)/sizeof(*forms);++i){request(s,r,"POST",uri,forms[i]);assert(r->status==400 && !r->joins);}
    request(s,r,"POST",uri,"ssid=Open&password=");assert(r->status==202);
    snprintf(path,sizeof(path),"%s/IMG_00000030.jpg",dir);assert(symlink("/etc/hosts",path)==0);
    snprintf(uri,sizeof(uri),"%sphoto/IMG_00000030.jpg",prefix);request(s,r,"GET",uri,NULL);assert(r->status==404);
    snprintf(path,sizeof(path),"%s/IMG_00000028",dir);assert(mkdir(path,0700)==0);
    snprintf(path,sizeof(path),"%s/IMG_00000028/2026-11-20-12-14-08.jpg",dir);
    f=fopen(path,"wb");assert(f);assert(fwrite("JPEG",1,4,f)==4 && fclose(f)==0);
    snprintf(path,sizeof(path),"%s/IMG_00000029",dir);assert(mkdir(path,0700)==0);
    snprintf(path,sizeof(path),"%s/IMG_00000029/2026-11-20-12-14-08-02.jpg.part",dir);
    f=fopen(path,"wb");assert(f);assert(fclose(f)==0);
    snprintf(uri,sizeof(uri),"%slist",prefix);request(s,r,"GET",uri,NULL);
    assert(strstr(r->data,"{\"ids\":[28,26,25,") && !strstr(r->data,"29"));
    request(s,r,"GET",prefix,NULL);
    assert(strstr(r->data,"2026-11-20-12-14-08.jpg") && !strstr(r->data,".part"));
    snprintf(uri,sizeof(uri),"%sdownload/IMG_00000028.jpg",prefix);request(s,r,"GET",uri,NULL);
    assert(r->status==200 && !strcmp(r->disposition,"attachment; filename=\"2026-11-20-12-14-08.jpg\""));
    memset(r,0,sizeof(*r));r->fail_send=true;photo_share_response_t callbacks={r,headers,send_bytes,join,thumbnail};
    assert(photo_share_handle(s,"GET",prefix,NULL,0,&callbacks)==-1);
    uint16_t *pixels=malloc(480*480*2);assert(pixels);
    assert(photo_share_qr(pixels,"http://192.168.4.1:8080/s/0123456789abcdef0123456789abcdef/"));
    snprintf(path,sizeof(path),"%s/qr.pgm",dir);f=fopen(path,"wb");assert(f);fprintf(f,"P5\n480 480\n255\n");
    for(unsigned i=0;i<480*480;++i)fputc(pixels[i] ? 255 : 0,f);fclose(f);
    free(pixels);free(r);photo_share_destroy(s);
    puts("photo share: gallery, pagination, JPEG bytes, download headers, scoped paths, forms, disconnect and QR passed");
}
