#include "photo_review_host_test_types.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
const char *camera_test_root;
static mosaico_photo_review_view view;
static unsigned presentations;static bool busy,decode_error,close_busy,active;
void mosaico_interact_keys_set_active(bool value) {active=value;}
int platform_present_jpeg(void *p,const uint8_t *bytes,size_t size,mosaico_image_timing *timing)
{
 (void)p;(void)timing;assert(size==4 && bytes[0]==255 && bytes[1]==216);
 if(busy)return MOSAICO_BUSY;if(decode_error)return MOSAICO_ERROR;++presentations;return 0;
}
int platform_image_close(app_platform_t *p) {if(close_busy)return MOSAICO_BUSY;p->canvas_visible=false;return 0;}
static int poll_view(app_platform_t *p,int direction)
{int result=platform_photo_review_poll(p,direction);if(result==0)assert(platform_photo_review_view(p,&view)==0);return result;}
static void photo(const char *path) {FILE *f=fopen(path,"wb");assert(f);const unsigned char jpg[]={255,216,255,217};assert(fwrite(jpg,1,4,f)==4);assert(fclose(f)==0);}
int main(void)
{
 char root[]="/tmp/mosaico-review-XXXXXX";camera_test_root=mkdtemp(root);assert(camera_test_root);
 char dir[128],path[160];snprintf(dir,sizeof(dir),"%s/light_camera",root);assert(mkdir(dir,0700)==0);
 app_platform_t *p=calloc(1,sizeof(*p));assert(p);strcpy(p->foreground_id,"light_camera");
 assert(platform_photo_review_open(p)==0 && active);
 assert(poll_view(p,0)==0 && view.state==MOSAICO_REVIEW_EMPTY && view.count==0);
 assert(platform_photo_review_close(p)==0 && !active && !p->photo_review && !p->canvas_visible);
 snprintf(dir,sizeof(dir),"%s/light_camera/data",root);assert(mkdir(dir,0700)==0);
 const char *names[]={"IMG_00000001.jpg","IMG_00000003.jpg","IMG_4294967295.jpg","IMG_00000002.jpg.part","IMG_4.jpg"};
 for(unsigned i=0;i<5;++i){snprintf(path,sizeof(path),"%s/%s",dir,names[i]);photo(path);}
 snprintf(path,sizeof(path),"%s/IMG_00000002.jpg",dir);assert(symlink("IMG_00000001.jpg",path)==0);
 assert(platform_photo_review_open(p)==0);busy=true;
 assert(poll_view(p,0)==MOSAICO_BUSY && presentations==0);
 assert(platform_photo_review_delete(p,UINT32_MAX)==MOSAICO_ERROR);
 busy=false;assert(poll_view(p,0)==0 && view.id==UINT32_MAX && view.index==3 && view.count==3);
 unsigned before=presentations;assert(poll_view(p,0)==0 && presentations==before && presentations==1);
 assert(poll_view(p,1)==0 && view.id==UINT32_MAX && view.index==3);
 assert(poll_view(p,-1)==0 && view.id==3 && view.index==2);
 assert(poll_view(p,-1)==0 && view.id==1 && view.index==1);
 assert(poll_view(p,-1)==0 && view.id==1 && view.index==1);
 assert(poll_view(p,1)==0 && view.id==3 && view.index==2);
 decode_error=true;assert(poll_view(p,1)==0 && view.state==MOSAICO_REVIEW_ERROR);
 decode_error=false;assert(poll_view(p,-1)==0 && view.id==3 && view.state==MOSAICO_REVIEW_READY);
 snprintf(path,sizeof(path),"%s/IMG_00000001.jpg",dir);FILE *f=fopen(path,"wb");assert(f);assert(fclose(f)==0);
 before=presentations;assert(poll_view(p,-1)==0 && view.state==MOSAICO_REVIEW_ERROR && presentations==before);
 assert(poll_view(p,2)==MOSAICO_ERROR);
 close_busy=true;assert(platform_photo_review_close(p)==MOSAICO_BUSY && p->photo_review);
 close_busy=false;assert(platform_photo_review_close(p)==0 && !p->photo_review);
 snprintf(path,sizeof(path),"%s/IMG_00000003.jpg",dir);struct stat st;assert(stat(path,&st)==0 && st.st_size==4);
 strcpy(p->foreground_id,"delete_test");
 char gallery[160],selected[192],retained[192];
 snprintf(gallery,sizeof(gallery),"%s/delete_test",root);assert(mkdir(gallery,0700)==0);
 snprintf(gallery,sizeof(gallery),"%s/delete_test/data",root);assert(mkdir(gallery,0700)==0);
 snprintf(selected,sizeof(selected),"%s/IMG_00000003",gallery);assert(mkdir(selected,0700)==0);
 snprintf(selected,sizeof(selected),"%s/IMG_00000003/2026-11-20-12-14-08.jpg",gallery);photo(selected);
 snprintf(retained,sizeof(retained),"%s/IMG_00000001.jpg",gallery);photo(retained);
 assert(platform_photo_review_open(p)==0);
 assert(platform_photo_review_delete(p,3)==MOSAICO_ERROR);
 assert(poll_view(p,0)==0 && view.id==3 && view.count==2);
 char filename[PHOTO_SHARE_FILENAME_BYTES];
 assert(platform_photo_review_filename(p,filename,sizeof(filename))==0 &&
        !strcmp(filename,"2026-11-20-12-14-08.jpg"));
 assert(platform_photo_review_delete(p,1)==MOSAICO_ERROR && access(selected,F_OK)==0);
 assert(platform_photo_review_delete(p,3)==0 && access(selected,F_OK)!=0 && access(retained,F_OK)==0);
 assert(platform_photo_review_delete(p,3)==MOSAICO_ERROR);
 assert(poll_view(p,0)==0 && view.id==1 && view.count==1 && view.index==1);
 assert(unlink(retained)==0 && symlink(path,retained)==0);
 assert(platform_photo_review_delete(p,1)==MOSAICO_ERROR && access(path,F_OK)==0);
 assert(unlink(retained)==0);photo(retained);
 assert(platform_photo_review_delete(p,1)==0);
 assert(poll_view(p,0)==0 && view.state==MOSAICO_REVIEW_EMPTY && view.count==0);
 assert(platform_photo_review_delete(p,0)==MOSAICO_ERROR && stat(path,&st)==0 && st.st_size==4);
 assert(platform_photo_review_close(p)==0);assert(rmdir(gallery)==0);
 snprintf(gallery,sizeof(gallery),"%s/delete_test",root);assert(rmdir(gallery)==0);
 strcpy(p->foreground_id,"light_camera");
 for(unsigned i=0;i<5;++i){snprintf(path,sizeof(path),"%s/%s",dir,names[i]);assert(unlink(path)==0);}
 snprintf(path,sizeof(path),"%s/IMG_00000002.jpg",dir);assert(unlink(path)==0);assert(rmdir(dir)==0);
 assert(symlink(".",dir)==0);assert(platform_photo_review_open(p)==MOSAICO_ERROR);
 assert(platform_photo_review_close(p)==0);assert(unlink(dir)==0);
 snprintf(dir,sizeof(dir),"%s/light_camera",root);assert(rmdir(dir)==0);assert(rmdir(root)==0);free(p);
 puts("Photo review: latest/order/gaps, empty, symlink/partial exclusion, BUSY retry, read/decode errors and close fences passed");
}
