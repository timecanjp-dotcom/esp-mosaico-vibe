#include "app_storage.h"
#include "esp_littlefs.h"
#include "lfs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { SECTOR = 4096 };
static uint8_t flash[0x8f0000];
static esp_partition_t partition;
static lfs_t fs;
static unsigned mounts,formats;
static bool io_failure,format_failure,registration_failure;
static esp_err_t first_error;

const esp_partition_t *esp_partition_find_first(int type,int subtype,const char *label)
{
    assert(type==1 && subtype==0x83 && !strcmp(label,"app_store"));
    return &partition;
}

esp_err_t esp_partition_read(const esp_partition_t *part,size_t offset,void *buffer,size_t size)
{
    assert(part==&partition && offset<=part->size && size<=part->size-offset);
    if (io_failure) return ESP_FAIL;
    memcpy(buffer,flash+offset,size);
    return ESP_OK;
}

static int read_block(const struct lfs_config *c,lfs_block_t block,lfs_off_t offset,
                      void *buffer,lfs_size_t size)
{
    (void)c;
    return esp_partition_read(&partition,block*SECTOR+offset,buffer,size)==ESP_OK ? 0 : LFS_ERR_IO;
}

static int program_block(const struct lfs_config *c,lfs_block_t block,lfs_off_t offset,
                         const void *buffer,lfs_size_t size)
{
    (void)c;
    uint8_t *dest=flash+block*SECTOR+offset;
    const uint8_t *src=buffer;
    assert(block<partition.size/SECTOR && offset<=SECTOR && size<=SECTOR-offset);
    for (lfs_size_t i=0;i<size;++i) {
        assert((dest[i]&src[i])==src[i]);
        dest[i]=src[i];
    }
    return 0;
}

static int erase_block(const struct lfs_config *c,lfs_block_t block)
{
    (void)c;
    assert(block<partition.size/SECTOR);
    memset(flash+block*SECTOR,0xff,SECTOR);
    return 0;
}

static int sync_blocks(const struct lfs_config *c) { (void)c; return 0; }

static struct lfs_config config={
    .read=read_block,.prog=program_block,.erase=erase_block,.sync=sync_blocks,
    .block_size=SECTOR,.read_size=128,.prog_size=128,.cache_size=512,
    .lookahead_size=128,.block_cycles=512,
};

esp_err_t esp_vfs_littlefs_register(const esp_vfs_littlefs_conf_t *vfs)
{
    assert(!strcmp(vfs->base_path,"/apps") && !strcmp(vfs->partition_label,"app_store"));
    assert(!vfs->format_if_mount_failed);
    ++mounts;
    if (mounts==1 && first_error!=ESP_OK) return first_error;
    if (mounts>1 && registration_failure) return ESP_FAIL;
    return lfs_mount(&fs,&config)==LFS_ERR_OK ? ESP_OK : ESP_FAIL;
}

esp_err_t esp_littlefs_format_partition(const esp_partition_t *part)
{
    assert(part==&partition);
    ++formats;
    if (format_failure) return ESP_FAIL;
    lfs_t temporary;
    return lfs_format(&temporary,&config)==LFS_ERR_OK ? ESP_OK : ESP_FAIL;
}

static void reset(size_t address,size_t size,uint8_t fill)
{
    partition=(esp_partition_t){.address=address,.size=size};
    config.block_count=size/SECTOR;
    memset(flash,fill,size);
    mounts=formats=0;
    io_failure=format_failure=registration_failure=false;
    first_error=ESP_OK;
}

int main(void)
{
    reset(0x610000,0x8f0000,0xff);
    assert(app_storage_mount()==ESP_OK && formats==1 && mounts==2);
    assert(lfs_unmount(&fs)==0);

    reset(0x710000,0x7f0000,0x62);
    assert(app_storage_mount()==ESP_OK && formats==1 && mounts==2);
    lfs_file_t recording;
    assert(lfs_file_open(&fs,&recording,"recording.wav",LFS_O_WRONLY|LFS_O_CREAT)==0);
    assert(lfs_file_write(&fs,&recording,"preserved",9)==9 && lfs_file_close(&fs,&recording)==0);
    assert(lfs_unmount(&fs)==0);
    assert(app_storage_mount()==ESP_OK && formats==1);
    assert(lfs_file_open(&fs,&recording,"recording.wav",LFS_O_RDONLY)==0);
    char contents[9];
    assert(lfs_file_read(&fs,&recording,contents,sizeof(contents))==9);
    assert(!memcmp(contents,"preserved",sizeof(contents)));
    assert(lfs_file_close(&fs,&recording)==0 && lfs_unmount(&fs)==0);
    mounts=0;
    first_error=ESP_FAIL;
    assert(app_storage_mount()==ESP_OK && mounts==2 && formats==1);
    assert(lfs_unmount(&fs)==0);

    reset(0x710000,0x7f0000,0x62);
    io_failure=true;
    assert(app_storage_mount()==ESP_FAIL && mounts==1 && formats==0);
    reset(0x710000,0x7f0000,0x62);
    first_error=ESP_ERR_NO_MEM;
    assert(app_storage_mount()==ESP_ERR_NO_MEM && mounts==1 && formats==0);
    reset(0x600000,0x7f0000,0x62);
    assert(app_storage_mount()==ESP_ERR_INVALID_STATE && mounts==0 && formats==0);
    reset(0x710000,0x7f0000,0x62);
    format_failure=true;
    assert(app_storage_mount()==ESP_FAIL && mounts==1 && formats==1);
    reset(0x710000,0x7f0000,0x62);
    registration_failure=true;
    assert(app_storage_mount()==ESP_FAIL && mounts==2 && formats==1);
    puts("Storage: blank, unknown corrupt, existing files, transient mount, failed read/format/remount, and wrong layout passed");
    return 0;
}
