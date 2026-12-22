#include <loadcore.h>
#include <iomanX.h>
#include <errno.h>
#include <string.h>
#include <stdint.h>
#include <bdm.h>
#include <usbhdfsd-common.h>
#include "mprintf.h"

#define MODNAME "hdlfs"
IRX_ID(MODNAME, 1, 1);

typedef struct // size = 1024
{
    u32 checksum; // HDL uses 0xdeadfeed magic here
    u32 magic;
    char gamename[160];
    u8 hdl_compat_flags;
    u8 ops2l_compat_flags;
    u8 dma_type;
    u8 dma_mode;
    char startup[60];
    u32 layer1_start;
    u32 discType;
    int num_partitions;
    struct
    {
        u32 part_offset; // in 2048b sectors
        u32 data_start;  // in 512b sectors
        u32 part_size;   // in bytes
    } part_specs[65];
} hdl_apa_header;

#define HDL_GAME_DATA_OFFSET 0x100000 // Sector 0x800 in the extended attribute area.
#define HDL_FS_MAGIC         0x1337
#define APA_MAGIC            0x00415041 // "APA\0"
#define APA_FLAG_SUB         0x0001
#define APA_MAX_PARTITIONS   0x10000
#define HDL_MAX_PARTITIONS   65

typedef struct
{
    u32 checksum;
    u32 magic;
    u32 next;
    u32 prev;
    char id[32];
    char rpwd[8];
    char fpwd[8];
    u32 start;
    u32 length;
    u16 type;
    u16 flags;
} apa_header_t;

static struct block_device *bd = NULL;
static hdl_apa_header file_hdl __attribute__((aligned(16)));
static u8 sector_buffer[512] __attribute__((aligned(16)));
static uint64_t file_offset = 0;
static uint64_t file_size = 0;

static struct block_device *find_apa_bd(void)
{
    struct block_device *pbd[10] = {0};
    int i;

    bdm_get_bd(pbd, 10);
    for (i = 0; i < 10; i++) {
        const apa_header_t *hdr = (const apa_header_t *)sector_buffer;

        if (pbd[i] == NULL)
            continue;
        if (pbd[i]->parNr != 0 || pbd[i]->sectorOffset != 0 || pbd[i]->sectorSize != 512)
            continue;
        if (pbd[i]->read(pbd[i], 0, sector_buffer, 1) != 1)
            continue;
        if (hdr->magic == APA_MAGIC && hdr->start == 0)
            return pbd[i];
    }

    return NULL;
}

int hdl_init(iomanX_iop_device_t *d)
{
    (void)d;
    M_DEBUG("%s()\n", __FUNCTION__);
    return 0;
}
int hdl_deinit(iomanX_iop_device_t *d)
{
    (void)d;
    M_DEBUG("%s()\n", __FUNCTION__);
    return 0;
}
int hdl_format(iomanX_iop_file_t *f, const char *unk1, const char *unk2, void *unk3, int unk4)
{
    (void)f;
    (void)unk1;
    (void)unk2;
    (void)unk3;
    (void)unk4;
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
int hdl_open(iomanX_iop_file_t *f, const char *name, int mode, int unk)
{
    char target[161];
    char part_id[33];
    u32 lba = 0;
    int n;

    (void)f;
    (void)unk;
    M_DEBUG("%s(%s, 0x%x)\n", __FUNCTION__, name, mode);

    bd = find_apa_bd();
    if (bd == NULL) {
        M_DEBUG("ERROR: unable to find APA block device\n");
        return -ENODEV;
    }

    while (name[0] == '/' || name[0] == '\\') {
        M_DEBUG("ignoring leading '/'\n");
        name++;
    }

    strncpy(target, name, sizeof(target) - 1);
    target[sizeof(target) - 1] = '\0';
    char *iso_ext = strstr(target, ".iso");
    if (iso_ext != NULL) {
        M_DEBUG("ignoring .iso extension\n");
        *iso_ext = '\0'; // Terminate the string
    }

    for (n = 0; n < APA_MAX_PARTITIONS; n++) {
        const apa_header_t *hdr = (const apa_header_t *)sector_buffer;
        u32 next;
        u16 type;
        u16 flags;

        if (bd->read(bd, lba, sector_buffer, 1) != 1) {
            bd = NULL;
            return -EIO;
        }
        if (hdr->magic != APA_MAGIC || hdr->start != lba)
            break;

        next = hdr->next;
        type = hdr->type;
        flags = hdr->flags;
        memcpy(part_id, hdr->id, 32);
        part_id[32] = '\0';

        M_DEBUG("  %s, type=0x%x, flags=0x%x, start=0x%x\n", part_id, type, flags, lba);
        if (type == HDL_FS_MAGIC && (flags & APA_FLAG_SUB) == 0) {
            int i;
            // Note: The APA specification states that there is a 4KB area used for storing the partition's information, before the extended attribute area.
            u32 hdl_lba = lba + (HDL_GAME_DATA_OFFSET + 4096) / 512;

            if (bd->read(bd, hdl_lba, &file_hdl, 2) != 2) {
                bd = NULL;
                return -EIO;
            }

            if (file_hdl.checksum != 0xdeadfeed) {
                M_DEBUG("- HDL checksum invalid (0x%X, start=0x%X)\n", file_hdl.checksum, lba);
                goto next_part;
            }
            if (file_hdl.num_partitions <= 0 || file_hdl.num_partitions > HDL_MAX_PARTITIONS) {
                M_DEBUG("- HDL invalid num_partitions (%d)\n", file_hdl.num_partitions);
                goto next_part;
            }

            file_hdl.gamename[sizeof(file_hdl.gamename) - 1] = '\0';
            M_DEBUG("- name = %s\n", file_hdl.gamename);
            M_DEBUG("- partitions:\n");
            // Get game fragments
            for (i = 0; i < file_hdl.num_partitions; i++) {
                M_DEBUG("  - part[%d] dstart=%04uMiB, poffset=%04uMiB, psize=%04uMiB\n", i, file_hdl.part_specs[i].data_start / 2048, file_hdl.part_specs[i].part_offset / 512, file_hdl.part_specs[i].part_size / (1024*1024));
            }

            if ((strcmp(file_hdl.gamename, target) == 0) || (strcmp(part_id, target) == 0)) {
                // "open" the file
                file_offset = 0;
                file_size = 0;

                // Get file size
                for (i = 0; i < file_hdl.num_partitions; i++) {
                    file_size += file_hdl.part_specs[i].part_size;
                }

                M_DEBUG("\n\n!!! Game found (%dMiB / %uB) !!!\n\n\n", (uint32_t)(file_size / (1024*1024)), (uint32_t)file_size);

                return 1; // the 1 and only file descriptor, for now...
            }
        }

next_part:
        if (next == 0)
            break;
        lba = next;
    }

    bd = NULL;
    return -EIO;
}
int hdl_close(iomanX_iop_file_t *f)
{
    M_DEBUG("%s()\n", __FUNCTION__);
    return 0;
}
unsigned int get_part(u32 sector)
{
    unsigned int i;
    u32 lsn = sector / 4;

    for (i = 0; i < file_hdl.num_partitions; i++) {
        if ((lsn >= file_hdl.part_specs[i].part_offset) && (lsn < (file_hdl.part_specs[i].part_offset + (file_hdl.part_specs[i].part_size / 2048)))) {
            return i;
        }
    }

    return 0;
}
int hdl_read(iomanX_iop_file_t *f, void *buffer, int size)
{
    int size_left = size;

    (void)f;
    M_DEBUG("%s(0x%x, %d)\n", __FUNCTION__, buffer, size);

    if (bd == NULL)
        return -ENODEV;

    while (size_left > 0) {
        unsigned int file_sector = file_offset / 512;
        unsigned int file_sector_offset = file_offset & 511;
        unsigned int part = get_part(file_sector);
        unsigned int part_sector = file_sector - (file_hdl.part_specs[part].part_offset * 4);
        unsigned int hdd_sector = file_hdl.part_specs[part].data_start + part_sector;
        int size_read = size_left;

        if (size_read > (512 - file_sector_offset))
            size_read = 512 - file_sector_offset;

        M_DEBUG("reading %d bytes from lba %d, offset %d\n", size_read, hdd_sector, file_sector_offset);

        if (size_read == 512) {
            // Read whole sector
            if (bd->read(bd, hdd_sector, buffer, 1) != 1)
                return -EIO;
        }
        else {
            // Read part of sector via bounce buffer
            if (bd->read(bd, hdd_sector, sector_buffer, 1) != 1)
                return -EIO;
            memcpy(buffer, sector_buffer + file_sector_offset, size_read);
        }

        buffer += size_read;
        size_left -= size_read;
        file_offset += size_read;
    }
    return size;
}
int hdl_write(iomanX_iop_file_t *f, void *buffer, int size)
{
    M_DEBUG("%s(0x%x, %d) - not supported\n", __FUNCTION__, buffer, size);
    return -EIO;
}
s64	hdl_lseek64(iomanX_iop_file_t *, s64 offset, int whence);
int hdl_lseek(iomanX_iop_file_t *f, int offset, int whence)
{
    M_DEBUG("%s(%d, %d)\n", __FUNCTION__, offset, whence);
    return hdl_lseek64(f, offset, whence);
}
int hdl_ioctl(iomanX_iop_file_t *f, int, void *)
{
    M_DEBUG("%s()\n", __FUNCTION__);
    return -EIO;
}
int hdl_remove(iomanX_iop_file_t *f, const char *)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
int hdl_mkdir(iomanX_iop_file_t *f, const char *path, int unk)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
int hdl_rmdir(iomanX_iop_file_t *f, const char *path)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
int hdl_dopen(iomanX_iop_file_t *f, const char *path)
{
    M_DEBUG("%s()\n", __FUNCTION__);
    return -EIO;
}
int hdl_dclose(iomanX_iop_file_t *f)
{
    M_DEBUG("%s()\n", __FUNCTION__);
    return -EIO;
}
int hdl_dread(iomanX_iop_file_t *f, iox_dirent_t *dirent)
{
    M_DEBUG("%s()\n", __FUNCTION__);
    return -EIO;
}
int hdl_getstat(iomanX_iop_file_t *f, const char *name, iox_stat_t *stat)
{
    M_DEBUG("%s()\n", __FUNCTION__);
    return -EIO;
}
int hdl_chstat(iomanX_iop_file_t *f, const char *name, iox_stat_t *stat, unsigned int)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
/* Extended ops start here.  */
int	hdl_rename(iomanX_iop_file_t *, const char *, const char *)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
int	hdl_chdir(iomanX_iop_file_t *, const char *)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
int	hdl_sync(iomanX_iop_file_t *, const char *, int)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
int	hdl_mount(iomanX_iop_file_t *, const char *, const char *, int, void *, int)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
int	hdl_umount(iomanX_iop_file_t *, const char *)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
s64	hdl_lseek64(iomanX_iop_file_t *, s64 offset, int whence)
{
    M_DEBUG("%s(%d, %d)\n", __FUNCTION__, offset, whence);

    switch (whence) {
        case SEEK_SET: file_offset  = offset; break;
        case SEEK_CUR: file_offset += offset; break;
        case SEEK_END: file_offset  = file_size + offset; break;
        default:
            return -1;
    }

    return file_offset;
}
int	hdl_devctl(iomanX_iop_file_t *, const char *, int, void *, unsigned int, void *, unsigned int)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
int	hdl_symlink(iomanX_iop_file_t *, const char *, const char *)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
int	hdl_readlink(iomanX_iop_file_t *, const char *, char *, unsigned int)
{
    M_DEBUG("%s() - not supported\n", __FUNCTION__);
    return -EIO;
}
static int get_frag_list(void *rdata, unsigned int rdatalen)
{
    bd_fragment_t *f = (bd_fragment_t*)rdata;
    int iMaxFragments = rdatalen / sizeof(bd_fragment_t);
    int i;

    if (iMaxFragments < file_hdl.num_partitions) {
        return -EINVAL;
    }

    for (i = 0; i < file_hdl.num_partitions; i++) {
        f[i].sector = file_hdl.part_specs[i].data_start;
        f[i].count  = file_hdl.part_specs[i].part_size / 512;
    }

    return file_hdl.num_partitions;
}
int	hdl_ioctl2(iomanX_iop_file_t *, int cmd, void *data, unsigned int datalen, void *rdata, unsigned int rdatalen)
{
    int ret = -EINVAL;

    M_DEBUG("%s(%d)\n", __FUNCTION__, cmd);

    switch (cmd) {
        case USBMASS_IOCTL_GET_DRIVERNAME:
            if (bd == NULL) {
                ret = -ENODEV;
                break;
            }
            ret = *(int *)bd->name;
            break;
        case USBMASS_IOCTL_GET_FRAGLIST:
            ret = get_frag_list(rdata, rdatalen);
            break;
        case USBMASS_IOCTL_GET_DEVICE_NUMBER:
        {
            // Check for a return buffer and copy the device number. If no buffer is provided return an error.
            if (bd == NULL) {
                ret = -ENODEV;
                break;
            }
            if (rdata == NULL || rdatalen < sizeof(u32))
            {
                ret = -EINVAL;
                break;
            }
            *(u32*)rdata = bd->devNr;
            ret = 0;
            break;
        }
    }

    return ret;
}

iomanX_iop_device_ops_t hdl_device_ops = {
    hdl_init,
    hdl_deinit,
    hdl_format,
    hdl_open,
    hdl_close,
    hdl_read,
    hdl_write,
    hdl_lseek,
    hdl_ioctl,
    hdl_remove,
    hdl_mkdir,
    hdl_rmdir,
    hdl_dopen,
    hdl_dclose,
    hdl_dread,
    hdl_getstat,
    hdl_chstat,
    hdl_rename,
    hdl_chdir,
    hdl_sync,
    hdl_mount,
    hdl_umount,
    hdl_lseek64,
    hdl_devctl,
    hdl_symlink,
    hdl_readlink,
    hdl_ioctl2
};

const char hdl_fs_name[] = "hdl";
iomanX_iop_device_t hdl_device = {
    hdl_fs_name,
    IOP_DT_FSEXT | IOP_DT_FS,
    1,
    hdl_fs_name,
    &hdl_device_ops};

int _start(int argc, char *argv[])
{
    M_DEBUG("HDLoader read-only filesystem driver\n");

    if(AddDrv(&hdl_device) != 0) { return MODULE_NO_RESIDENT_END; }
    return MODULE_RESIDENT_END;
}
