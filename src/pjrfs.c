/**
 * pjrfs.c
 * PJRFS runtime implementation.
 */

#include "pjrfs.h"
#include "pjrfs_format.h"
#include "pjrfs_crc.h"
#include "pjrfs_hash.h"
#include "pjrfs_hal.h"
#include <string.h>

/* --------------------------------------------------------------------------
 * Internal constants
 * -------------------------------------------------------------------------- */

#define PJRFS_SEEK_SET  0
#define PJRFS_SEEK_CUR  1
#define PJRFS_SEEK_END  2

/* Error codes used internally */
#define PJRFS_ERR_INVALID    (-100)
#define PJRFS_ERR_CORRUPT    (-101)

/* --------------------------------------------------------------------------
 * Internal data structures
 * -------------------------------------------------------------------------- */

/**
 * Mount instance context.
 */
typedef struct pjrfs_instance {
    bool                 in_use;
    char                 mount_point[PJRFS_MAX_MOUNT_POINT_LEN];
    pjrfs_flash_read_t   flash_read;
    uint32_t             image_base;      /* Flash offset where image starts */
    pjrfs_superblock_t   sb;              /* Cached superblock */
    pjrfs_mutex_t        fd_mutex;        /* Protects fd_pool */
#ifdef PJRFS_ENABLE_HASH_CACHE
    pjrfs_hash_entry_t  *hash_cache;      /* Hash index cache (RAM) */
#endif
} pjrfs_instance_t;

/**
 * File descriptor entry.
 */
typedef struct {
    bool      in_use;
    uint8_t   instance_idx;   /* Index into g_instances[] */
    uint32_t  dirent_off;     /* Offset of dirent in image */
    uint32_t  file_size;
    uint32_t  data_offset;    /* Absolute offset of file data in image */
    uint32_t  pos;            /* Current read position (relative to file start) */
} pjrfs_fd_t;

/**
 * Directory iterator.
 */
struct pjrfs_dir {
    uint8_t   instance_idx;
    char      dir_prefix[PJRFS_MAX_PATH_LEN];
    uint32_t  scan_dirent_off;   /* Next dirent offset to examine */
    uint32_t  scan_index;        /* Number of dirents already examined */
    uint32_t  file_count;        /* Total files in instance (cached) */
    uint32_t  dirent_offset;     /* Start of dirent array */
    char      last_child[PJRFS_MAX_PATH_LEN]; /* Last returned child name (for deduplication) */
};

/* --------------------------------------------------------------------------
 * Global tables (statically allocated)
 * -------------------------------------------------------------------------- */

static pjrfs_instance_t g_instances[PJRFS_MAX_INSTANCES];
static pjrfs_fd_t       g_fd_pool[PJRFS_MAX_FD];

/* --------------------------------------------------------------------------
 * Static function prototypes
 * -------------------------------------------------------------------------- */

static pjrfs_instance_t *find_instance_by_path(const char *path);
static int read_hash_entry(pjrfs_instance_t *inst, uint32_t bucket_idx,
                           pjrfs_hash_entry_t *entry);
static int read_dirent_header(pjrfs_instance_t *inst, uint32_t offset,
                              pjrfs_raw_dirent_t *dirent, char *name_buf);
static int verify_dirent_crc(pjrfs_raw_dirent_t *dirent);
static int find_file(pjrfs_instance_t *inst, const char *path,
                     uint32_t *dirent_off, uint32_t *data_offset,
                     uint32_t *file_size);
static int is_directory(pjrfs_instance_t *inst, const char *path);
static int allocate_fd(pjrfs_instance_t *inst, uint32_t dirent_off,
                       uint32_t data_offset, uint32_t file_size);
static void free_fd(int fd);
static pjrfs_fd_t *get_fd(int fd);

/* --------------------------------------------------------------------------
 * Helper functions
 * -------------------------------------------------------------------------- */

static int flash_read_instance(pjrfs_instance_t *inst, uint32_t offset,
                               void *buf, uint32_t size)
{
    uint32_t abs_offset = inst->image_base + offset;
    return inst->flash_read(abs_offset, buf, size);
}

static int read_superblock(pjrfs_instance_t *inst)
{
    uint8_t buf[sizeof(pjrfs_superblock_t)];
    int ret = flash_read_instance(inst, 0, buf, sizeof(buf));
    if (ret != 0) {
        return PJRFS_ERRNO_EIO;
    }
    memcpy(&inst->sb, buf, sizeof(inst->sb));
    return 0;
}

static int verify_superblock(pjrfs_instance_t *inst)
{
    pjrfs_superblock_t *sb = &inst->sb;
    uint8_t *bytes = (uint8_t *)sb;
    uint32_t crc;

    /* Check magic */
    if (bytes[0] != PJRFS_MAGIC_0 || bytes[1] != PJRFS_MAGIC_1 ||
        bytes[2] != PJRFS_MAGIC_2 || bytes[3] != PJRFS_MAGIC_3) {
        return PJRFS_ERR_BADMAGIC;
    }
    /* Check version */
    if (sb->version_major != PJRFS_VERSION_MAJOR ||
        sb->version_minor != PJRFS_VERSION_MINOR) {
        return PJRFS_ERR_BADMAGIC;
    }
    /* Verify CRC32 */
    crc = pjrfs_crc32(bytes, 28);  /* first 28 bytes */
    if (crc != sb->crc32) {
        return PJRFS_ERR_BADMAGIC;
    }
    /* Validate offsets */
    if (sb->hash_offset != sizeof(pjrfs_superblock_t)) {
        return PJRFS_ERRNO_EIO;
    }
    if (sb->hash_offset % 32 != 0 ||
        sb->dirent_offset % 32 != 0 ||
        sb->data_offset % 32 != 0) {
        return PJRFS_ERRNO_EIO;
    }
    return 0;
}



/* --------------------------------------------------------------------------
 * Public API implementation
 * -------------------------------------------------------------------------- */

int pjrfs_mount(const pjrfs_mount_cfg_t *cfg, pjrfs_handle_t **handle)
{
    int ret;
    uint8_t i;
    pjrfs_instance_t *inst = NULL;

    if (cfg == NULL || handle == NULL) {
        return PJRFS_ERRNO_EINVAL;
    }
    if (cfg->mount_point == NULL || cfg->flash_read == NULL) {
        return PJRFS_ERRNO_EINVAL;
    }

    /* Find free instance slot */
    for (i = 0; i < PJRFS_MAX_INSTANCES; i++) {
        if (!g_instances[i].in_use) {
            inst = &g_instances[i];
            break;
        }
    }
    if (inst == NULL) {
        return PJRFS_ERR_NOMOUNT;
    }

    /* Check mount point uniqueness (simple string comparison) */
    for (i = 0; i < PJRFS_MAX_INSTANCES; i++) {
        if (g_instances[i].in_use &&
            strcmp(g_instances[i].mount_point, cfg->mount_point) == 0) {
            return PJRFS_ERR_BUSY;
        }
    }

    /* Initialize instance */
    memset(inst, 0, sizeof(*inst));
    inst->in_use = true;
    strncpy(inst->mount_point, cfg->mount_point, PJRFS_MAX_MOUNT_POINT_LEN - 1);
    inst->mount_point[PJRFS_MAX_MOUNT_POINT_LEN - 1] = '\0';
    inst->flash_read = cfg->flash_read;
    inst->image_base = cfg->image_base_offset;

    /* Create mutex for this instance's fd pool */
#ifndef PJRFS_NO_THREAD_SAFE
    pjrfs_mutex_create(&inst->fd_mutex);
#endif

    /* Read and verify superblock */
    ret = read_superblock(inst);
    if (ret != 0) {
        goto fail;
    }
    ret = verify_superblock(inst);
    if (ret != 0) {
        goto fail;
    }

    /* Load hash cache if enabled */
#ifdef PJRFS_ENABLE_HASH_CACHE
    {
        uint32_t hash_size = inst->sb.hash_bucket_cnt * sizeof(pjrfs_hash_entry_t);
        inst->hash_cache = pjrfs_malloc(hash_size);
        if (inst->hash_cache == NULL) {
            ret = PJRFS_ERRNO_ENOMEM;
            goto fail;
        }
        ret = flash_read_instance(inst, inst->sb.hash_offset,
                                  inst->hash_cache, hash_size);
        if (ret != 0) {
            pjrfs_free(inst->hash_cache);
            inst->hash_cache = NULL;
            ret = PJRFS_ERRNO_EIO;
            goto fail;
        }
    }
#endif

    *handle = (pjrfs_handle_t *)inst;
    return 0;

fail:
    inst->in_use = false;
#ifndef PJRFS_NO_THREAD_SAFE
    pjrfs_mutex_destroy(&inst->fd_mutex);
#endif
    return ret;
}

int pjrfs_umount(pjrfs_handle_t *handle)
{
    pjrfs_instance_t *inst = (pjrfs_instance_t *)handle;
    if (inst == NULL || !inst->in_use) {
        return PJRFS_ERRNO_EINVAL;
    }

    /* Invalidate all open fds belonging to this instance */
    for (int i = 0; i < PJRFS_MAX_FD; i++) {
        if (g_fd_pool[i].in_use && g_fd_pool[i].instance_idx == (inst - g_instances)) {
            g_fd_pool[i].in_use = false;
        }
    }

#ifdef PJRFS_ENABLE_HASH_CACHE
    if (inst->hash_cache != NULL) {
        pjrfs_free(inst->hash_cache);
        inst->hash_cache = NULL;
    }
#endif

#ifndef PJRFS_NO_THREAD_SAFE
    pjrfs_mutex_destroy(&inst->fd_mutex);
#endif

    inst->in_use = false;
    return 0;
}

int pjrfs_open(const char *path, int flags)
{
    if (path == NULL) {
        return PJRFS_ERRNO_EINVAL;
    }
    /* Reject any write-mode flags */
    if (flags & 0x03) {   /* O_WRONLY=1, O_RDWR=2; bits 0-1 != 0 → write intent */
        return PJRFS_ERRNO_EROFS;
    }
    
    pjrfs_instance_t *inst = find_instance_by_path(path);
    if (inst == NULL) {
        return PJRFS_ERRNO_ENOENT;
    }
    
    uint32_t dirent_off, data_offset, file_size;
    int ret = find_file(inst, path, &dirent_off, &data_offset, &file_size);
    if (ret != 0) {
        return ret;
    }
    
    return allocate_fd(inst, dirent_off, data_offset, file_size);
}

int pjrfs_read(int fd, void *buf, uint32_t size)
{
    if (buf == NULL) {
        return PJRFS_ERRNO_EINVAL;
    }
    
    pjrfs_fd_t *fdp = get_fd(fd);
    if (fdp == NULL) {
        return PJRFS_ERRNO_EBADF;
    }
    
    pjrfs_instance_t *inst = &g_instances[fdp->instance_idx];
    
    /* Check EOF */
    if (fdp->pos >= fdp->file_size) {
        return 0;
    }
    
    uint32_t remain = fdp->file_size - fdp->pos;
    uint32_t to_read = size < remain ? size : remain;
    
    if (to_read > 0) {
        uint32_t abs_offset = fdp->data_offset + fdp->pos;
        int ret = flash_read_instance(inst, abs_offset, buf, to_read);
        if (ret != 0) {
            return PJRFS_ERRNO_EIO;
        }
        fdp->pos += to_read;
    }
    
    return to_read;
}

int32_t pjrfs_lseek(int fd, int32_t offset, int whence)
{
    pjrfs_fd_t *fdp = get_fd(fd);
    if (fdp == NULL) {
        return PJRFS_ERRNO_EBADF;
    }
    
    int32_t new_pos;
    switch (whence) {
        case PJRFS_SEEK_SET:
            new_pos = offset;
            break;
        case PJRFS_SEEK_CUR:
            new_pos = fdp->pos + offset;
            break;
        case PJRFS_SEEK_END:
            new_pos = fdp->file_size + offset;
            break;
        default:
            return PJRFS_ERRNO_EINVAL;
    }
    
    if (new_pos < 0 || new_pos > (int32_t)fdp->file_size) {
        return PJRFS_ERRNO_EINVAL;
    }
    
    fdp->pos = new_pos;
    return new_pos;
}

int pjrfs_close(int fd)
{
    pjrfs_fd_t *fdp = get_fd(fd);
    if (fdp == NULL) {
        return PJRFS_ERRNO_EBADF;
    }
    free_fd(fd);
    return 0;
}

int pjrfs_stat(const char *path, pjrfs_stat_t *st)
{
    if (path == NULL || st == NULL) {
        return PJRFS_ERRNO_EINVAL;
    }
    
    pjrfs_instance_t *inst = find_instance_by_path(path);
    if (inst == NULL) {
        return PJRFS_ERRNO_ENOENT;
    }
    
    uint32_t dirent_off, data_offset, file_size;
    int ret = find_file(inst, path, &dirent_off, &data_offset, &file_size);
    if (ret == 0) {
        /* It's a file */
        st->size = file_size;
        st->type = PJRFS_TYPE_FILE;
        return 0;
    }
    
    /* Check if it's a directory */
    if (is_directory(inst, path) == 0) {
        st->size = 0;
        st->type = PJRFS_TYPE_DIR;
        return 0;
    }
    
    /* Neither file nor directory */
    return PJRFS_ERRNO_ENOENT;
}

pjrfs_dir_t *pjrfs_opendir(const char *path)
{
    if (path == NULL) {
        return NULL;
    }
    
    pjrfs_instance_t *inst = find_instance_by_path(path);
    if (inst == NULL) {
        return NULL;
    }
    
    /* Check if path corresponds to a file (not a directory) */
    uint32_t dirent_off, data_offset, file_size;
    if (find_file(inst, path, &dirent_off, &data_offset, &file_size) == 0) {
        /* Path exists as a file, not a directory */
        return NULL;
    }
    
    /* Verify that at least one file exists under this directory */
    if (is_directory(inst, path) != 0) {
        return NULL;
    }
    
    /* Allocate directory handle */
    pjrfs_dir_t *dir = pjrfs_malloc(sizeof(pjrfs_dir_t));
    if (dir == NULL) {
        return NULL;
    }
    
    dir->instance_idx = inst - g_instances;
    /* Compute relative directory path within instance */
    const char *rel_path = path + strlen(inst->mount_point);
    if (*rel_path == '/') rel_path++;
    strncpy(dir->dir_prefix, rel_path, PJRFS_MAX_PATH_LEN - 1);
    dir->dir_prefix[PJRFS_MAX_PATH_LEN - 1] = '\0';
    /* Ensure non-empty prefix ends with '/' for easy matching.
     * Empty prefix means root: all entries match. */
    size_t len = strlen(dir->dir_prefix);
    if (len > 0 && dir->dir_prefix[len - 1] != '/') {
        if (len + 1 < PJRFS_MAX_PATH_LEN) {
            dir->dir_prefix[len] = '/';
            dir->dir_prefix[len + 1] = '\0';
        }
    }
    dir->scan_dirent_off = inst->sb.dirent_offset;
    dir->scan_index = 0;
    dir->file_count = inst->sb.file_count;
    dir->dirent_offset = inst->sb.dirent_offset;
    dir->last_child[0] = '\0';
    
    return dir;
}

pjrfs_dirent_t *pjrfs_readdir(pjrfs_dir_t *dir)
{
    if (dir == NULL) {
        return NULL;
    }
    
    static pjrfs_dirent_t result; /* static because returned pointer */
    static char name_buf[PJRFS_MAX_NAME_LEN];
    
    pjrfs_instance_t *inst = &g_instances[dir->instance_idx];
    
    while (dir->scan_index < dir->file_count) {
        uint32_t cur_off = dir->scan_dirent_off;
        
        /* Read dirent header and name */
        pjrfs_raw_dirent_t dirent;
        int ret = read_dirent_header(inst, cur_off, &dirent, name_buf);
        if (ret != 0) {
            /* Corrupted entry, skip */
            dir->scan_index++;
            /* Advance to next dirent (need to compute size) */
            uint32_t entry_size = PJRFS_ALIGN32(sizeof(pjrfs_raw_dirent_t) + dirent.name_len);
            dir->scan_dirent_off += entry_size;
            continue;
        }
        
        /* Verify CRC */
        if (verify_dirent_crc(&dirent) != 0) {
            dir->scan_index++;
            uint32_t entry_size = PJRFS_ALIGN32(sizeof(pjrfs_raw_dirent_t) + dirent.name_len);
            dir->scan_dirent_off += entry_size;
            continue;
        }
        
        dir->scan_index++;
        uint32_t entry_size = PJRFS_ALIGN32(sizeof(pjrfs_raw_dirent_t) + dirent.name_len);
        dir->scan_dirent_off += entry_size;
        
        /* Check if file name matches directory prefix */
        size_t prefix_len = strlen(dir->dir_prefix);
        if (strncmp(name_buf, dir->dir_prefix, prefix_len) != 0) {
            continue; /* not under this directory */
        }
        
        /* Extract relative path after prefix */
        const char *rel = name_buf + prefix_len;
        if (*rel == '\0') {
            continue; /* should not happen (file name equals prefix) */
        }
        
        /* Skip leading '/' if present */
        if (*rel == '/') {
            rel++;
        }
        
        /* Extract the first component after prefix */
        const char *slash = strchr(rel, '/');
        char component[PJRFS_MAX_PATH_LEN];
        uint8_t is_dir = 0;
        
        if (slash != NULL) {
            /* Path continues: this entry is in a subdirectory */
            size_t comp_len = slash - rel;
            if (comp_len >= PJRFS_MAX_PATH_LEN) {
                continue; /* component too long (should not happen) */
            }
            memcpy(component, rel, comp_len);
            component[comp_len] = '\0';
            is_dir = 1;
        } else {
            /* No further slashes: file directly in this directory */
            size_t comp_len = strlen(rel);
            if (comp_len >= PJRFS_MAX_PATH_LEN) {
                continue;
            }
            strcpy(component, rel);
            is_dir = 0;
        }
        
        /* Deduplicate: skip if same as last returned child */
        if (strcmp(component, dir->last_child) == 0) {
            continue;
        }
        
        /* Remember this child for next iteration */
        strncpy(dir->last_child, component, PJRFS_MAX_PATH_LEN - 1);
        dir->last_child[PJRFS_MAX_PATH_LEN - 1] = '\0';
        
        /* Fill result */
        strncpy(result.name, component, PJRFS_MAX_PATH_LEN - 1);
        result.name[PJRFS_MAX_PATH_LEN - 1] = '\0';
        result.type = is_dir ? PJRFS_TYPE_DIR : PJRFS_TYPE_FILE;
        return &result;
    }
    
    return NULL; /* end of directory */
}

int pjrfs_closedir(pjrfs_dir_t *dir)
{
    if (dir == NULL) {
        return PJRFS_ERRNO_EINVAL;
    }
    pjrfs_free(dir);
    return 0;
}

/* --------------------------------------------------------------------------
 * Static function implementations
 * -------------------------------------------------------------------------- */

static pjrfs_instance_t *find_instance_by_path(const char *path)
{
    pjrfs_instance_t *best = NULL;
    size_t best_len = 0;
    
    if (path == NULL || path[0] != '/') {
        return NULL;
    }
    
    for (int i = 0; i < PJRFS_MAX_INSTANCES; i++) {
        pjrfs_instance_t *inst = &g_instances[i];
        if (!inst->in_use) continue;
        
        size_t mount_len = strlen(inst->mount_point);
        if (strncmp(path, inst->mount_point, mount_len) == 0) {
            /* Mount point must match exactly up to '/' or end of path */
            if (path[mount_len] == '/' || path[mount_len] == '\0') {
                if (mount_len > best_len) {
                    best_len = mount_len;
                    best = inst;
                }
            }
        }
    }
    return best;
}

static int read_hash_entry(pjrfs_instance_t *inst, uint32_t bucket_idx,
                           pjrfs_hash_entry_t *entry)
{
    if (bucket_idx >= inst->sb.hash_bucket_cnt) {
        return PJRFS_ERR_CORRUPT;
    }
#ifdef PJRFS_ENABLE_HASH_CACHE
    if (inst->hash_cache != NULL) {
        *entry = inst->hash_cache[bucket_idx];
        return 0;
    }
#endif
    uint32_t offset = inst->sb.hash_offset + bucket_idx * sizeof(pjrfs_hash_entry_t);
    int ret = flash_read_instance(inst, offset, entry, sizeof(*entry));
    if (ret != 0) {
        return PJRFS_ERRNO_EIO;
    }
    return 0;
}

static int read_dirent_header(pjrfs_instance_t *inst, uint32_t offset,
                              pjrfs_raw_dirent_t *dirent, char *name_buf)
{
    uint8_t buf[sizeof(pjrfs_raw_dirent_t)];
    int ret = flash_read_instance(inst, offset, buf, sizeof(buf));
    if (ret != 0) {
        return PJRFS_ERRNO_EIO;
    }
    memcpy(dirent, buf, sizeof(*dirent));
    
    /* Read filename if buffer provided */
    if (name_buf != NULL && dirent->name_len > 0) {
        uint32_t name_offset = offset + sizeof(pjrfs_raw_dirent_t);
        uint16_t name_len = dirent->name_len;
        if (name_len > PJRFS_MAX_NAME_LEN) {
            return PJRFS_ERR_CORRUPT;
        }
        ret = flash_read_instance(inst, name_offset, name_buf, name_len);
        if (ret != 0) {
            return PJRFS_ERRNO_EIO;
        }
        name_buf[name_len - 1] = '\0'; /* ensure null termination */
    }
    return 0;
}

static int verify_dirent_crc(pjrfs_raw_dirent_t *dirent)
{
    /* Temporarily zero the crc16 field */
    uint16_t saved_crc = dirent->crc16;
    dirent->crc16 = 0;
    uint16_t computed = pjrfs_crc16(dirent, 30);
    dirent->crc16 = saved_crc;
    if (computed != saved_crc) {
        return PJRFS_ERR_CORRUPT;
    }
    return 0;
}

static int find_file(pjrfs_instance_t *inst, const char *path,
                     uint32_t *dirent_off, uint32_t *data_offset,
                     uint32_t *file_size)
{
    /* Skip mount point prefix */
    const char *rel_path = path + strlen(inst->mount_point);
    if (*rel_path == '/') rel_path++;
    if (*rel_path == '\0') {
        /* Path is exactly the mount point (root directory) */
        return PJRFS_ERRNO_ENOENT;
    }
    
    /* Compute hash of relative path */
    uint32_t hash = pjrfs_fnv1a32(rel_path, strlen(rel_path));
    uint32_t bucket_idx = hash % inst->sb.hash_bucket_cnt;
    
    pjrfs_hash_entry_t entry;
    int ret = read_hash_entry(inst, bucket_idx, &entry);
    if (ret != 0) {
        return PJRFS_ERRNO_EIO;
    }
    
    uint32_t cur_offset = entry.dirent_offset;
    while (cur_offset != 0) {
        pjrfs_raw_dirent_t dirent;
        char name_buf[PJRFS_MAX_NAME_LEN];
        
        ret = read_dirent_header(inst, cur_offset, &dirent, name_buf);
        if (ret != 0) {
            return PJRFS_ERRNO_EIO;
        }
        
        /* Verify CRC */
        if (verify_dirent_crc(&dirent) != 0) {
            return PJRFS_ERRNO_EIO;
        }
        
        /* Compare hash first (quick check) */
        if (dirent.name_hash == hash) {
            /* Compare full name */
            if (strcmp(name_buf, rel_path) == 0) {
                /* Found */
                *dirent_off = cur_offset;
                *data_offset = dirent.data_offset;
                *file_size = dirent.file_size;
                return 0;
            }
        }
        
        /* Move to next entry in collision chain */
        cur_offset = dirent.next_collision;
    }
    
    return PJRFS_ERRNO_ENOENT;
}

static int is_directory(pjrfs_instance_t *inst, const char *path)
{
    /* Build prefix: relative path with trailing '/' */
    const char *rel_path = path + strlen(inst->mount_point);
    if (*rel_path == '/') rel_path++;

    /* Mount root: always a valid directory if at least one file exists */
    if (*rel_path == '\0') {
        return (inst->sb.file_count > 0) ? 0 : PJRFS_ERRNO_ENOENT;
    }

    char prefix[PJRFS_MAX_PATH_LEN];
    size_t prefix_len = strlen(rel_path);
    if (prefix_len >= PJRFS_MAX_PATH_LEN) {
        return PJRFS_ERRNO_ENOENT; /* path too long */
    }
    strcpy(prefix, rel_path);
    /* Ensure prefix ends with '/' */
    if (prefix[prefix_len - 1] != '/') {
        if (prefix_len + 1 >= PJRFS_MAX_PATH_LEN) {
            return PJRFS_ERRNO_ENOENT;
        }
        prefix[prefix_len] = '/';
        prefix[prefix_len + 1] = '\0';
        prefix_len++;
    }
    
    /* Scan all directory entries */
    uint32_t cur_off = inst->sb.dirent_offset;
    for (uint32_t i = 0; i < inst->sb.file_count; i++) {
        pjrfs_raw_dirent_t dirent;
        char name_buf[PJRFS_MAX_NAME_LEN];
        
        int ret = read_dirent_header(inst, cur_off, &dirent, name_buf);
        if (ret != 0) {
            /* Corrupted entry, skip */
            uint32_t entry_size = PJRFS_ALIGN32(sizeof(pjrfs_raw_dirent_t) + dirent.name_len);
            cur_off += entry_size;
            continue;
        }
        
        if (verify_dirent_crc(&dirent) != 0) {
            uint32_t entry_size = PJRFS_ALIGN32(sizeof(pjrfs_raw_dirent_t) + dirent.name_len);
            cur_off += entry_size;
            continue;
        }
        
        /* Check if this entry starts with prefix */
        if (strncmp(name_buf, prefix, prefix_len) == 0) {
            /* Found a file under this directory */
            return 0;
        }
        
        uint32_t entry_size = PJRFS_ALIGN32(sizeof(pjrfs_raw_dirent_t) + dirent.name_len);
        cur_off += entry_size;
    }
    
    /* No child found */
    return PJRFS_ERRNO_ENOENT;
}

static int allocate_fd(pjrfs_instance_t *inst, uint32_t dirent_off,
                       uint32_t data_offset, uint32_t file_size)
{
    int fd = -1;
#ifndef PJRFS_NO_THREAD_SAFE
    pjrfs_mutex_lock(&inst->fd_mutex);
#endif
    for (int i = 0; i < PJRFS_MAX_FD; i++) {
        if (!g_fd_pool[i].in_use) {
            g_fd_pool[i].in_use = true;
            g_fd_pool[i].instance_idx = inst - g_instances;
            g_fd_pool[i].dirent_off = dirent_off;
            g_fd_pool[i].file_size = file_size;
            g_fd_pool[i].data_offset = data_offset;
            g_fd_pool[i].pos = 0;
            fd = i;
            break;
        }
    }
#ifndef PJRFS_NO_THREAD_SAFE
    pjrfs_mutex_unlock(&inst->fd_mutex);
#endif
    if (fd < 0) {
        return PJRFS_ERRNO_EMFILE;
    }
    return fd;
}

static void free_fd(int fd)
{
    if (fd < 0 || fd >= PJRFS_MAX_FD) {
        return;
    }
    pjrfs_fd_t *fdp = &g_fd_pool[fd];
#ifndef PJRFS_NO_THREAD_SAFE
    pjrfs_instance_t *inst = &g_instances[fdp->instance_idx];
    pjrfs_mutex_lock(&inst->fd_mutex);
#endif
    fdp->in_use = false;
#ifndef PJRFS_NO_THREAD_SAFE
    pjrfs_mutex_unlock(&inst->fd_mutex);
#endif
}

static pjrfs_fd_t *get_fd(int fd)
{
    if (fd < 0 || fd >= PJRFS_MAX_FD) {
        return NULL;
    }
    pjrfs_fd_t *fdp = &g_fd_pool[fd];
    if (!fdp->in_use) {
        return NULL;
    }
    return fdp;
}
