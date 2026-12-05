#include "photo_share.h"
#include "recorder_filename.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdarg.h>
enum { PAGE_SIZE=24, IO_BYTES=2048, PHOTO_MAX=262144, BODY_MAX=320 };
#ifdef ESP_PLATFORM
#define photo_stat stat /* LittleFS does not support symbolic links. */
#else
#define photo_stat lstat
#endif
struct photo_share {
    char directory[160],prefix[40],path[208],buffer[IO_BYTES];
    uint32_t ids[PAGE_SIZE+1];
    photo_share_wifi_t wifi;
};
bool photo_share_name(const char *s,uint32_t *id)
{
    size_t n=strlen(s);
    if (n<16 || n>18 || strncmp(s,"IMG_",4) || strcmp(s+n-4,".jpg")) return false;
    uint64_t value=0;
    for (size_t i=4;i<n-4;++i) {
        if (s[i]<'0' || s[i]>'9') return false;
        value=value*10+(unsigned)(s[i]-'0');
    }
    if (!value || value>UINT32_MAX) return false;
    char canonical[24];snprintf(canonical,sizeof(canonical),"IMG_%08lu.jpg",(unsigned long)value);
    if (strcmp(s,canonical)) return false;
    if (id) *id=(uint32_t)value;
    return true;
}
bool photo_share_entry_id(const char *name,uint32_t *id)
{
    if (photo_share_name(name,id)) return true;
    size_t length=strlen(name);
    if (length<12 || length>14) return false;
    char legacy[19];
    memcpy(legacy,name,length);
    memcpy(legacy+length,".jpg",5);
    return photo_share_name(legacy,id);
}
bool photo_share_path(const char *directory,uint32_t id,char *path,size_t capacity)
{
    struct stat st;
    int length=snprintf(path,capacity,"%s/IMG_%08lu.jpg",directory,(unsigned long)id);
    if (length<0 || (size_t)length>=capacity) return false;
    if (photo_stat(path,&st)==0) return S_ISREG(st.st_mode);
    if (errno!=ENOENT) return false;
    size_t folder_length=(size_t)length-4;
    path[folder_length]=0;
    if (photo_stat(path,&st)!=0 || !S_ISDIR(st.st_mode)) return false;
    DIR *dir=opendir(path);
    if (!dir) return false;
    bool found=false;
    struct dirent *entry;
    while ((entry=readdir(dir))) {
        const char *name=entry->d_name;
        size_t n=strlen(name);
        if (n<4 || n>=PHOTO_SHARE_FILENAME_BYTES || strcmp(name+n-4,".jpg") ||
            !recorder_is_timestamp_name(name,n-4) || folder_length+1+n>=capacity) continue;
        path[folder_length]='/';
        memcpy(path+folder_length+1,name,n+1);
        if (photo_stat(path,&st)==0 && S_ISREG(st.st_mode)) {found=true;break;}
        path[folder_length]=0;
    }
    return closedir(dir)==0 && found;
}
bool photo_share_next(const char *directory,const char *timestamp,uint32_t *id,
                      char filename[PHOTO_SHARE_FILENAME_BYTES])
{
    DIR *dir=opendir(directory);
    if (!dir) return false;
    uint32_t latest=*id;
    unsigned suffix=0;
    bool ok=true;
    for (;;) {
        errno=0;
        const struct dirent *entry=readdir(dir);
        if (!entry) {ok=errno==0;break;}
        uint32_t current;
        if (!photo_share_entry_id(entry->d_name,&current)) continue;
        if (current>latest) latest=current;
        if (!timestamp || photo_share_name(entry->d_name,NULL)) continue;
        char path[208];
        if (!photo_share_path(directory,current,path,sizeof(path))) continue;
        const char *name=strrchr(path,'/')+1;
        if (strncmp(name,timestamp,RECORDER_TIMESTAMP_BYTES-1)) continue;
        unsigned used=1;
        if (name[RECORDER_TIMESTAMP_BYTES-1]=='-') {
            used=(unsigned)(name[20]-'0')*10u+(unsigned)(name[21]-'0');
        }
        if (used>suffix) suffix=used;
    }
    if (closedir(dir)!=0 || !ok || latest==UINT32_MAX || suffix>=99) return false;
    *id=latest+1;
    if (!timestamp) snprintf(filename,PHOTO_SHARE_FILENAME_BYTES,"IMG_%08lu.jpg",(unsigned long)*id);
    else if (!suffix) snprintf(filename,PHOTO_SHARE_FILENAME_BYTES,"%s.jpg",timestamp);
    else snprintf(filename,PHOTO_SHARE_FILENAME_BYTES,"%s-%02u.jpg",timestamp,suffix+1);
    return true;
}
photo_share_t *photo_share_create(const char *directory,const char *token)
{
    if (!directory || strlen(directory)>=160 || !token || strlen(token)!=32) return NULL;
    for (unsigned i=0;i<32;++i) if (!strchr("0123456789abcdef",token[i])) return NULL;
    photo_share_t *s=calloc(1,sizeof(*s));if (!s) return NULL;
    strcpy(s->directory,directory);snprintf(s->prefix,sizeof(s->prefix),"/s/%s/",token);return s;
}
void photo_share_destroy(photo_share_t *s) { if (s) { memset(&s->wifi,0,sizeof(s->wifi));free(s); } }
static int send_text(const photo_share_response_t *r,const char *text)
{ return r->send(r->context,text,strlen(text)); }
static int formatted(photo_share_t *s,const photo_share_response_t *r,const char *fmt,...)
{
    va_list args;va_start(args,fmt);int n=vsnprintf(s->buffer,sizeof(s->buffer),fmt,args);va_end(args);
    if (n<0 || (size_t)n>=sizeof(s->buffer)) return -1;
    return r->send(r->context,s->buffer,(size_t)n);
}
static int error(const photo_share_response_t *r,unsigned status,const char *message)
{
    if (r->headers(r->context,status,"text/plain; charset=utf-8",NULL) || send_text(r,message)) return -1;
    return r->send(r->context,NULL,0);
}
static const char page_start[]=
"<!doctype html><html lang=zh-CN><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
"<title>光影相机 · 照片</title><style>body{margin:0;background:#f5f5f1;color:#18241f;font:16px system-ui}"
"main{max-width:900px;margin:auto;padding:24px}h1{font-size:28px}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(145px,1fr));gap:16px}"
"article,details{background:white;border-radius:18px;padding:12px;margin:16px 0}img{width:100%;aspect-ratio:1;border-radius:10px}"
"a{color:#196747;display:inline-block;padding:10px 0;overflow-wrap:anywhere}p{line-height:1.6}"
"input,button{box-sizing:border-box;width:100%;padding:13px;margin:8px 0;border:1px solid #ccc;border-radius:10px;font:inherit}"
"button{background:#196747;color:white}small{color:#52655a}</style>";
static int collect(photo_share_t *s,uint64_t before)
{
    DIR *dir=opendir(s->directory);
    if (!dir && errno!=ENOENT) return -1;
    size_t count=0;struct dirent *entry;
    while (dir && (entry=readdir(dir))) {
        uint32_t id;
        if (!photo_share_entry_id(entry->d_name,&id) || id>=before ||
            !photo_share_path(s->directory,id,s->path,sizeof(s->path))) continue;
        size_t at=0;while (at<count && s->ids[at]>id) ++at;
        if (at<count && s->ids[at]==id) continue;
        if (at>=PAGE_SIZE+1) continue;
        if (count<PAGE_SIZE+1) ++count;
        for (size_t i=count-1;i>at;--i) s->ids[i]=s->ids[i-1];
        s->ids[at]=id;
    }
    if (dir) closedir(dir);
    return (int)count;
}
static int album(photo_share_t *s,const photo_share_response_t *r,uint64_t before)
{
    int count=collect(s,before);
    if (count<0) return error(r,500,"无法读取照片，请稍后重试");
    if (r->headers(r->context,200,"application/json",NULL) || send_text(r,"{\"ids\":[")) return -1;
    int shown=count>PAGE_SIZE ? PAGE_SIZE : count;
    for (int i=0;i<shown;++i)
        if (formatted(s,r,"%s%lu",i ? "," : "",(unsigned long)s->ids[i])) return -1;
    unsigned long next=count>PAGE_SIZE ? s->ids[PAGE_SIZE-1] : 0;
    if (formatted(s,r,"],\"next\":%lu}",next)) return -1;
    return r->send(r->context,NULL,0);
}
static int gallery(photo_share_t *s,const photo_share_response_t *r,uint64_t before)
{
    int count=collect(s,before);
    if (count<0) return error(r,500,"无法读取照片，请稍后重试");
    if (r->headers(r->context,200,"text/html; charset=utf-8",NULL)
        || send_text(r,page_start) || formatted(s,r,"<base href='%s'><main><h1>光影相机</h1>",s->prefix)
        || send_text(r,"<p>选一张照片，打开原图或下载。iPhone 可长按原图保存到相册，安卓可长按图片保存。</p>"
            "<small>仅显示已保存照片；下载不会删除开发板上的原图。</small><p><a href='./'>刷新照片</a></p><section class=grid>")) return -1;
    size_t shown=count>PAGE_SIZE ? PAGE_SIZE : count;
    if (!shown && send_text(r,"<p>还没有照片，关闭传输页面后拍一张吧。</p>")) return -1;
    for (size_t i=0;i<shown;++i) {
        unsigned long id=s->ids[i];
        if (!photo_share_path(s->directory,s->ids[i],s->path,sizeof(s->path))) continue;
        const char *filename=strrchr(s->path,'/')+1;
        if (formatted(s,r,"<article><a href='photo/IMG_%08lu.jpg'><img loading=lazy alt='照片 %lu' src='photo/IMG_%08lu.jpg'></a>"
            "<small>%s</small><br><a href='download/IMG_%08lu.jpg' download>下载照片</a></article>",id,id,id,filename,id)) return -1;
    }
    if (send_text(r,"</section>")) return -1;
    if (count>PAGE_SIZE && formatted(s,r,"<a href='page/%lu'>更早的照片 →</a>",(unsigned long)s->ids[PAGE_SIZE-1])) return -1;
    if (r->join_wifi && send_text(r,"<details><summary>连接家庭 Wi-Fi</summary><p>首次连接可在这里配网。提交后查看开发板的新二维码，手机切回同一个 Wi-Fi 再扫码。"
        "连接失败仍可使用当前热点下载。Wi-Fi 密码仅保留至本次传输关闭。</p>"
        "<form method=post action=wifi accept-charset=UTF-8><label>Wi-Fi 名称<input name=ssid maxlength=32 required autocomplete=off></label>"
        "<label>Wi-Fi 密码<input name=password type=password maxlength=63 autocomplete=off></label><button>连接 Wi-Fi</button></form></details>"
        "")) return -1;
    if (!r->join_wifi && send_text(r,"<p>连接家庭 Wi-Fi：先在开发板返回桌面，打开设置 → Wi-Fi 完成连接，再打开相机的传输页面。</p>")) return -1;
    if (send_text(r,"<p><small>使用完毕，请在开发板上点“返回拍照”关闭传输。</small></p></main></html>")) return -1;
    return r->send(r->context,NULL,0);
}
static int photo(photo_share_t *s,const photo_share_response_t *r,const char *name,bool download,bool thumbnail)
{
    uint32_t id;
    if (!photo_share_name(name,&id) || !photo_share_path(s->directory,id,s->path,sizeof(s->path)))
        return error(r,404,"照片不存在");
    name=strrchr(s->path,'/')+1;
    int flags=O_RDONLY;
#ifdef O_NOFOLLOW
    flags|=O_NOFOLLOW;
#endif
    int fd=open(s->path,flags);struct stat st;
    if (fd<0) return error(r,404,"照片不存在");
    if (fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<4 || st.st_size>PHOTO_MAX) {
        close(fd);return error(r,404,"照片不可读取");
    }
    if (thumbnail) {
        int result=r->thumbnail ? r->thumbnail(r->context,fd,(size_t)st.st_size)
                                : error(r,404,"缩略图不可读取");
        close(fd);
        return result;
    }
    char disposition[64];snprintf(disposition,sizeof(disposition),"%s; filename=\"%s\"",download ? "attachment" : "inline",name);
    int result=r->headers(r->context,200,"image/jpeg",disposition);
    off_t remaining=st.st_size;
    while (!result && remaining>0) {
        size_t size=remaining<IO_BYTES ? (size_t)remaining : IO_BYTES;
        ssize_t got=read(fd,s->buffer,size);
        if (got<=0) { result=-1;break; }
        result=r->send(r->context,s->buffer,(size_t)got);remaining-=got;
    }
    close(fd);
    return result ? -1 : r->send(r->context,NULL,0);
}
static int hex(char c)
{ if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1; }
static bool decode(const char *src,size_t n,char *out,size_t capacity)
{
    size_t at=0;
    for (size_t i=0;i<n;++i) {
        unsigned char c=(unsigned char)src[i];
        if (c=='+') c=' ';
        else if (c=='%') {
            if (i+2>=n || hex(src[i+1])<0 || hex(src[i+2])<0) return false;
            c=(unsigned char)((hex(src[i+1])<<4)|hex(src[i+2]));i+=2;
        }
        if (!c || c<32 || c==127 || at+1>=capacity) return false;
        out[at++]=(char)c;
    }
    out[at]=0;return true;
}
static int join(photo_share_t *s,const photo_share_response_t *r,const char *body,size_t length)
{
    if (!r->join_wifi || !body || !length || length>BODY_MAX || memchr(body,0,length)) return error(r,400,"配网数据无效");
    memset(&s->wifi,0,sizeof(s->wifi));bool ssid=false,password=false,valid=true;
    for (size_t at=0;at<length;) {
        size_t end=at;while (end<length && body[end]!='&') ++end;
        size_t eq=at;while (eq<end && body[eq]!='=') ++eq;
        if (eq==end) { valid=false;break; }
        if (eq-at==4 && !memcmp(body+at,"ssid",4) && !ssid) {
            ssid=true;valid=decode(body+eq+1,end-eq-1,s->wifi.ssid,sizeof(s->wifi.ssid));
        } else if (eq-at==8 && !memcmp(body+at,"password",8) && !password) {
            password=true;valid=decode(body+eq+1,end-eq-1,s->wifi.password,sizeof(s->wifi.password));
        } else valid=false;
        if (!valid) break;
        at=end+1;
    }
    size_t n=strlen(s->wifi.password);
    valid=valid && ssid && password && s->wifi.ssid[0] && (!n || (n>=8 && n<=63));
    int result=valid ? r->join_wifi(r->context,&s->wifi) : -1;
    memset(&s->wifi,0,sizeof(s->wifi));
    return error(r,result==0 ? 202 : valid ? 503 : 400,result==0 ? "正在连接。请查看开发板提示，手机切回同一个 Wi-Fi 后扫描新二维码。" : "连接请求未接受，请检查名称和密码或稍后重试。");
}
int photo_share_handle(photo_share_t *s,const char *method,const char *uri,const char *body,size_t length,const photo_share_response_t *r)
{
    if (!s || !r || !r->send || !r->headers || !method || !uri) return -1;
    size_t prefix=strlen(s->prefix);
    if (strncmp(uri,s->prefix,prefix)) return error(r,404,"页面不存在，请重新扫码");
    const char *path=uri+prefix;
    if (!strcmp(method,"POST") && !strcmp(path,"wifi")) return join(s,r,body,length);
    if (strcmp(method,"GET")) return error(r,405,"不支持此操作");
    if (!*path) return gallery(s,r,(uint64_t)UINT32_MAX+1);
    if (!strncmp(path,"photo/",6)) return photo(s,r,path+6,false,false);
    if (!strncmp(path,"download/",9)) return photo(s,r,path+9,true,false);
    if (!strncmp(path,"thumb/",6)) return photo(s,r,path+6,false,true);
    if (!strcmp(path,"list")) return album(s,r,(uint64_t)UINT32_MAX+1);
    bool listing=!strncmp(path,"list/",5);
    if (listing || !strncmp(path,"page/",5)) {
        uint64_t value=0;const char *p=path+5;
        if (!*p || strlen(p)>10) return error(r,400,"页码无效");
        for (;*p;++p) { if(*p<'0'||*p>'9')return error(r,400,"页码无效");value=value*10+(unsigned)(*p-'0'); }
        if (value && value<=UINT32_MAX) return listing ? album(s,r,value) : gallery(s,r,value);
    }
    return error(r,404,"页面不存在");
}
