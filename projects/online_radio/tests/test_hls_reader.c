#define MOSAICO_AUDIO_HLS_HOST_TEST
#include "hls_host_types.h"
static const char first[]="#EXTM3U\n#EXT-X-MEDIA-SEQUENCE:40\n#EXTINF:1,\na.ts\n#EXTINF:1,\nb.ts\n";
static const char second[]="#EXTM3U\n#EXT-X-MEDIA-SEQUENCE:41\n#EXTINF:1,\nb.ts\n#EXTINF:1,\nc.ts\n";
static const char oversized[65536]={0};
struct fake_http {char url[384];const char *body;size_t pos,len;};
struct fake_semaphore {pthread_mutex_t lock;pthread_cond_t ready;unsigned value;};
static atomic_llong now;
static bool allocation_fail;
static atomic_bool test_cancel;
static atomic_uint total_opens,segment_opens,playlist_opens,clients,cleaned;
static atomic_uint retry_phase,retry_reads;
static atomic_int mode;
static unsigned created,fail_task_after=99;
static void *heap_caps_calloc(size_t a,size_t b,int caps){(void)caps;return allocation_fail ? NULL : calloc(a,b);}
static int64_t esp_timer_get_time(void){return atomic_load(&now);}
static void vTaskDelay(unsigned ms){atomic_fetch_add(&now,(int64_t)ms*1000);usleep(1000);}
static SemaphoreHandle_t xSemaphoreCreateBinary(void)
{SemaphoreHandle_t s=calloc(1,sizeof(*s));assert(s);pthread_mutex_init(&s->lock,NULL);pthread_cond_init(&s->ready,NULL);return s;}
static int xSemaphoreGive(SemaphoreHandle_t s)
{pthread_mutex_lock(&s->lock);int ok=!s->value;s->value=1;pthread_cond_signal(&s->ready);pthread_mutex_unlock(&s->lock);return ok;}
static int xSemaphoreTake(SemaphoreHandle_t s,unsigned ticks)
{(void)ticks;pthread_mutex_lock(&s->lock);while(!s->value)pthread_cond_wait(&s->ready,&s->lock);s->value=0;pthread_mutex_unlock(&s->lock);return 1;}
static void vSemaphoreDelete(SemaphoreHandle_t s)
{pthread_cond_destroy(&s->ready);pthread_mutex_destroy(&s->lock);free(s);}
struct thread_start {void (*fn)(void *);void *context;};
static void *thread_main(void *p){struct thread_start start=*(struct thread_start *)p;free(p);start.fn(start.context);return NULL;}
static int xTaskCreateWithCaps(void (*fn)(void *),const char *name,unsigned stack,void *context,unsigned priority,void *task,unsigned caps)
{(void)name;(void)stack;(void)priority;(void)task;(void)caps;if(created++>=fail_task_after)return 0;struct thread_start *s=malloc(sizeof(*s));assert(s);*s=(struct thread_start){fn,context};pthread_t t;assert(!pthread_create(&t,NULL,thread_main,s));pthread_detach(t);return 1;}
static void vTaskDeleteWithCaps(void *p){(void)p;pthread_exit(NULL);}
static int esp_crt_bundle_attach(void *p){(void)p;return 0;}
static esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *cfg)
{assert(cfg->crt_bundle_attach==esp_crt_bundle_attach);if(atomic_load(&mode)==4)return NULL;struct fake_http *c=calloc(1,sizeof(*c));assert(c);strcpy(c->url,cfg->url);atomic_fetch_add(&clients,1);return c;}
static int esp_http_client_cleanup(esp_http_client_handle_t c){free(c);atomic_fetch_add(&cleaned,1);return 0;}
static int fake_setsockopt(int fd,int level,int option,const void *value,socklen_t size)
{(void)level;(void)option;(void)value;(void)size;assert(fd==42);return 0;}
static int esp_http_client_set_timeout_ms(esp_http_client_handle_t c,int ms){(void)c;assert(ms==1000 || ms==5000);return 0;}
static int esp_http_client_get_socket(esp_http_client_handle_t c){(void)c;return 42;}
static int esp_http_client_read(esp_http_client_handle_t c,char *b,int n)
{
    assert(n>0);
    if(atomic_load(&mode)==7 && strstr(c->url,"/a.ts")) {
        if(c->pos)return 0;
        b[0]='A';c->pos=1;return 1;
    }
    if(atomic_load(&mode)==6 && strstr(c->url,"/a.ts")) {
        if(atomic_load(&retry_phase)==0){b[0]='A';c->pos=1;atomic_store(&retry_phase,1);return 1;}
        if(atomic_load(&retry_phase)==1) {
            atomic_fetch_add(&now,1000000);
            if(atomic_fetch_add(&retry_reads,1)==4)atomic_store(&retry_phase,2);
            return -ESP_ERR_HTTP_EAGAIN;
        }
    }
    size_t count=c->len-c->pos;if(count>(unsigned)n)count=(unsigned)n;memcpy(b,c->body+c->pos,count);c->pos+=count;return (int)count;
}
static int esp_http_client_set_url(esp_http_client_handle_t c,const char *url)
{assert(strlen(url)<sizeof(c->url) && !strncmp(url,"https://",8));strcpy(c->url,url);return 0;}
static int esp_http_client_set_header(esp_http_client_handle_t c,const char *key,const char *value)
{(void)c;assert(!strcmp(key,"Connection") && !strcmp(value,"keep-alive"));return 0;}
static int esp_http_client_get_url(esp_http_client_handle_t c,char *url,int size)
{if(strlen(c->url)>=(unsigned)size)return ESP_ERR_INVALID_SIZE;strcpy(url,c->url);return 0;}
static int esp_http_client_open(esp_http_client_handle_t c,int length)
{
    assert(length==0);atomic_fetch_add(&total_opens,1);c->pos=0;
    if(atomic_load(&mode)==2)return ESP_FAIL;
    if(atomic_load(&mode)==3){atomic_store(&test_cancel,true);return ESP_FAIL;}
    if(atomic_load(&mode)==5){c->body=oversized;c->len=sizeof(oversized);return 0;}
    if(strstr(c->url,"m3u8")){c->body=second;atomic_fetch_add(&playlist_opens,1);}
    else {atomic_fetch_add(&segment_opens,1);if(strstr(c->url,"a.ts"))usleep(20000);c->body=strstr(c->url,"a.ts") ? "ABC" : strstr(c->url,"b.ts") ? "DEF" : "GHI";}
    c->len=strlen(c->body);return 0;
}
static int esp_http_client_close(esp_http_client_handle_t c){(void)c;return 0;}
static int64_t esp_http_client_fetch_headers(esp_http_client_handle_t c){return (int64_t)c->len;}
static bool esp_http_client_is_chunked_response(esp_http_client_handle_t c){(void)c;return false;}
static bool esp_http_client_is_complete_data_received(esp_http_client_handle_t c){return c->pos==c->len;}
static int esp_http_client_get_status_code(esp_http_client_handle_t c){(void)c;return atomic_load(&mode)==1 ? 302 : 200;}
static int esp_http_client_set_redirection(esp_http_client_handle_t c){strcpy(c->url,"http://bad.test/a.ts");return 0;}
#include "../../mosaico_shell/components/app_platform/platform_audio_hls.c"
static void initial(struct fake_http *c)
{memset(c,0,sizeof(*c));strcpy(c->url,"https://radio.test/alive/fm.m3u8");c->body=first;c->len=strlen(first);atomic_store(&test_cancel,false);atomic_store(&now,0);atomic_store(&mode,0);atomic_store(&retry_phase,0);atomic_store(&retry_reads,0);atomic_store(&total_opens,0);atomic_store(&segment_opens,0);atomic_store(&playlist_opens,0);atomic_store(&clients,0);atomic_store(&cleaned,0);created=0;fail_task_after=99;}
static void destroy(audio_hls_t *s)
{audio_hls_delete(s);assert(atomic_load(&clients)==atomic_load(&cleaned));}
int main(void)
{
    struct fake_http c;initial(&c);audio_hls_t *s=audio_hls_new(c.url,&test_cancel);assert(s);
    char output[10]={0};unsigned used=0;
    while(used<9){int n=audio_hls_read(s,&c,output+used,2);assert(n>0 && n<=2);used+=(unsigned)n;}
    assert(!strcmp(output,"ABCDEFGHI") && atomic_load(&segment_opens)==3 && atomic_load(&playlist_opens)>=1);
    assert(audio_hls_read(s,&c,output,2)<0 && atomic_load(&now)>=20000000 && atomic_load(&segment_opens)==3);
    unsigned opens=atomic_load(&total_opens);atomic_store(&test_cancel,true);assert(audio_hls_read(s,&c,output,2)<0 && atomic_load(&total_opens)==opens);destroy(s);
    initial(&c);atomic_store(&mode,1);s=audio_hls_new(c.url,&test_cancel);assert(audio_hls_read(s,&c,output,2)<0);destroy(s);
    initial(&c);atomic_store(&mode,2);s=audio_hls_new(c.url,&test_cancel);assert(audio_hls_read(s,&c,output,2)<0 && atomic_load(&total_opens)<=27);destroy(s);
    initial(&c);atomic_store(&mode,3);s=audio_hls_new(c.url,&test_cancel);assert(audio_hls_read(s,&c,output,2)<0);destroy(s);
    initial(&c);atomic_store(&mode,4);s=audio_hls_new(c.url,&test_cancel);assert(audio_hls_read(s,&c,output,2)<0);destroy(s);
    initial(&c);atomic_store(&mode,5);s=audio_hls_new(c.url,&test_cancel);assert(audio_hls_read(s,&c,output,2)<0);destroy(s);
    initial(&c);atomic_store(&mode,6);s=audio_hls_new(c.url,&test_cancel);used=0;
    while(used<3){int n=audio_hls_read(s,&c,output+used,2);assert(n>0);used+=(unsigned)n;}
    assert(!memcmp(output,"ABC",3) && atomic_load(&retry_reads)>=5);destroy(s);
    initial(&c);atomic_store(&mode,7);s=audio_hls_new(c.url,&test_cancel);assert(audio_hls_read(s,&c,output,2)<0);destroy(s);
    initial(&c);c.body="#EXTM3U\n#EXT-X-KEY:METHOD=AES-128\n#EXTINF:1,\na.ts\n";c.len=strlen(c.body);s=audio_hls_new(c.url,&test_cancel);assert(audio_hls_read(s,&c,output,2)<0 && !atomic_load(&total_opens));destroy(s);
    initial(&c);fail_task_after=1;assert(!audio_hls_new(c.url,&test_cancel));assert(atomic_load(&clients)==atomic_load(&cleaned));
    allocation_fail=true;assert(!audio_hls_new(c.url,&test_cancel));audio_hls_delete(NULL);
    return 0;
}
