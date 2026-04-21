# PJRFS — Packed Just-Read Filesystem

PJRFS is a compact, read-only filesystem designed for embedded RTOS environments. It consists of two independent components:

- **mkPJRFS** — Python 3 command-line tool to pack a host directory into a single binary image, or unpack an image back to a directory.
- **Runtime** — C99 embedded library that mounts a PJRFS image via a user-supplied flash-read callback and exposes a POSIX-style read-only API.

## Design Principles

- **Compact**: metadata overhead is minimal; directory entries and file data are tightly packed.
- **Fast lookup**: the image embeds a hash index for O(1) average-case file lookup.
- **Zero-copy friendly**: file data is read directly from flash via callback, no full-image RAM load required.
- **Portable**: C99 standard, no hard dependency on dynamic memory or OS primitives (all abstracted via HAL).
- **Multi-instance**: multiple independent PJRFS instances can be mounted simultaneously on the same RTOS.

---

## Image Format

```
┌──────────────────────┐  offset 0
│   Superblock (32 B)  │
├──────────────────────┤  32-byte aligned
│   Hash Index         │  hash_bucket_cnt × 8 bytes
│   (hash_entry[])     │
├──────────────────────┤  32-byte aligned
│   Directory Entries  │  file_count × (32-byte header + name + padding)
│   (raw_dirent[])     │
├──────────────────────┤  32-byte aligned
│   File Data          │  each file 32-byte aligned
└──────────────────────┘
```

### Superblock (32 bytes, little-endian)

| Offset | Size | Field              | Description                             |
|--------|------|--------------------|-----------------------------------------|
| 0      | 4    | `magic`            | `"PJRF"` (0x50 0x4A 0x52 0x46)         |
| 4      | 1    | `version_major`    | 1                                       |
| 5      | 1    | `version_minor`    | 0                                       |
| 6      | 2    | `flags`            | Reserved, 0                             |
| 8      | 4    | `file_count`       | Total number of files                   |
| 12     | 4    | `hash_offset`      | Offset of hash index area               |
| 16     | 4    | `hash_bucket_cnt`  | Number of hash buckets (power of 2)     |
| 20     | 4    | `dirent_offset`    | Offset of directory entry array         |
| 24     | 4    | `data_offset`      | Offset of file data area                |
| 28     | 4    | `crc32`            | CRC32 of bytes [0..27]                  |

### Hash Entry (8 bytes)

| Offset | Size | Field            | Description                                  |
|--------|------|------------------|----------------------------------------------|
| 0      | 4    | `dirent_offset`  | Offset of first dirent in bucket; 0 = empty  |
| 4      | 4    | `next_offset`    | Next dirent in collision chain; 0 = end      |

### Directory Entry Header (32 bytes, followed by filename)

| Offset | Size | Field             | Description                                    |
|--------|------|-------------------|------------------------------------------------|
| 0      | 4    | `data_offset`     | Absolute offset of file data                   |
| 4      | 4    | `file_size`       | File size in bytes                             |
| 8      | 4    | `name_hash`       | FNV-1a 32-bit hash of filename                 |
| 12     | 2    | `name_len`        | Filename length including `\0`, max 128        |
| 14     | 1    | `type`            | `1` = file, `2` = dir                         |
| 15     | 1    | `reserved`        | 0                                              |
| 16     | 4    | `next_collision`  | Next dirent offset in collision chain; 0 = end |
| 20     | 2    | `crc16`           | CRC16 of bytes [0..29] of this header          |
| 22     | 2    | `reserved2`       | 0                                              |
| 24     | 8    | `pad`             | Padding to 32 bytes                            |

After the 32-byte header: `name_len` bytes of filename (null-terminated), then padding to the next 32-byte boundary.

File names are stored as relative paths (e.g., `a.txt`, `sub/c.txt`). Directories are virtual — they are inferred from the path prefixes of file entries.

---

## Python Tool: mkPJRFS

**Requirements**: Python 3, no third-party dependencies.

### Pack a directory

```sh
python tools/mkPJRFS.py pack <src_dir> <output.bin>
```

Recursively scans `<src_dir>`, sorts files lexicographically, and writes a PJRFS image to `<output.bin>`.

### Unpack an image

```sh
python tools/mkPJRFS.py unpack <input.bin> <output_dir>
```

Parses the image and restores all files under `<output_dir>`.

### Modules

| Module           | Description                                               |
|------------------|-----------------------------------------------------------|
| `mkPJRFS.py`     | CLI entry point                                           |
| `packer.py`      | Directory scan, offset calculation, image serialisation   |
| `unpacker.py`    | Image parsing, file extraction                            |
| `image_format.py`| Format constants, struct pack/unpack helpers, CRC/hash    |

---

## C Runtime API

Include `pjrfs.h` and link with `pjrfs.c`, `pjrfs_crc.c`, `pjrfs_hash.c`, and a HAL implementation.

### Mount / Unmount

```c
typedef int (*pjrfs_flash_read_t)(uint32_t offset, void *buf, uint32_t size);

typedef struct {
    const char           *mount_point;        /* e.g. "/rom" */
    pjrfs_flash_read_t    flash_read;         /* flash read callback */
    uint32_t              image_base_offset;  /* image start offset in flash */
} pjrfs_mount_cfg_t;

int pjrfs_mount(const pjrfs_mount_cfg_t *cfg, pjrfs_handle_t **handle);
int pjrfs_umount(pjrfs_handle_t *handle);
```

The `flash_read` callback must return `0` on success, `-1` on error.

### File Operations

```c
/* Open a file. flags == 0 for read-only.
 * Returns file descriptor (>= 0) or negative error code.
 * Returns PJRFS_ERRNO_EROFS if flags request write access. */
int pjrfs_open(const char *path, int flags);

/* Read up to size bytes. Returns bytes read, 0 at EOF, or negative error. */
int pjrfs_read(int fd, void *buf, uint32_t size);

/* Seek within file. whence: SEEK_SET=0, SEEK_CUR=1, SEEK_END=2.
 * Returns new offset or negative error. */
int pjrfs_lseek(int fd, int32_t offset, int whence);

int pjrfs_close(int fd);
```

### Directory Operations

```c
typedef struct {
    char     name[128];  /* entry name (not full path) */
    uint8_t  type;       /* PJRFS_TYPE_FILE=1 or PJRFS_TYPE_DIR=2 */
    uint32_t size;       /* file size (0 for directories) */
} pjrfs_dirent_t;

pjrfs_dir_t    *pjrfs_opendir(const char *path);
pjrfs_dirent_t *pjrfs_readdir(pjrfs_dir_t *dir);
int             pjrfs_closedir(pjrfs_dir_t *dir);
```

`pjrfs_readdir` returns direct children only (not recursive). Directories are virtual and derived from file path prefixes.

### File Info

```c
typedef struct {
    uint32_t size;   /* file size in bytes */
    uint8_t  type;   /* PJRFS_TYPE_FILE or PJRFS_TYPE_DIR */
} pjrfs_stat_t;

int pjrfs_stat(const char *path, pjrfs_stat_t *st);
```

### Error Codes

| Constant               | Value | Meaning                    |
|------------------------|-------|----------------------------|
| `PJRFS_ERRNO_ENOENT`   | -2    | No such file or directory  |
| `PJRFS_ERRNO_ENOTDIR`  | -20   | Not a directory            |
| `PJRFS_ERRNO_EISDIR`   | -21   | Is a directory             |
| `PJRFS_ERRNO_EBADF`    | -9    | Bad file descriptor        |
| `PJRFS_ERRNO_EINVAL`   | -22   | Invalid argument           |
| `PJRFS_ERRNO_EROFS`    | -30   | Read-only filesystem       |
| `PJRFS_ERRNO_ENOMEM`   | -12   | Out of memory              |
| `PJRFS_ERRNO_EMFILE`   | -24   | Too many open files        |
| `PJRFS_ERRNO_ECORRUPT` | -100  | Image corrupted            |

---

## Compile-Time Configuration

Edit `pjrfs_config.h` or define macros before including it:

| Macro                        | Default | Description                                    |
|------------------------------|---------|------------------------------------------------|
| `PJRFS_MAX_INSTANCES`        | 4       | Maximum number of mounted instances            |
| `PJRFS_MAX_OPEN_FILES`       | 16      | Maximum concurrently open file descriptors     |
| `PJRFS_MAX_OPEN_DIRS`        | 8       | Maximum concurrently open directory handles    |
| `PJRFS_MAX_MOUNT_POINT_LEN`  | 64      | Maximum mount point path length                |
| `PJRFS_ENABLE_HASH_CACHE`    | 0       | If `1`, cache entire hash index in RAM         |
| `PJRFS_NO_THREAD_SAFE`       | 0       | If `1`, disable mutex locking                  |

---

## HAL (Hardware Abstraction Layer)

To port to a new platform, implement the functions declared in `pjrfs_hal.h`:

```c
/* Mutex primitives — no-op if PJRFS_NO_THREAD_SAFE is defined */
pjrfs_mutex_t pjrfs_hal_mutex_create(void);
void          pjrfs_hal_mutex_lock(pjrfs_mutex_t m);
void          pjrfs_hal_mutex_unlock(pjrfs_mutex_t m);
void          pjrfs_hal_mutex_destroy(pjrfs_mutex_t m);

/* Memory allocation */
void *pjrfs_hal_malloc(size_t size);
void  pjrfs_hal_free(void *ptr);
```

A POSIX reference implementation is provided in `pjrfs_hal_posix.c`.

---

## Building and Testing

### Requirements

- C compiler with C99 support (gcc, clang, etc.)
- Python 3 (for mkPJRFS and Python tests)

### Build and run all tests

```sh
SRC=../src

cd test

# Format / struct layout
gcc -std=c99 -Wall -o _test_format test_pjrfs_format.c -I$SRC
./_test_format

# CRC unit tests
gcc -std=c99 -Wall -o _test_crc test_pjrfs_crc.c $SRC/pjrfs_crc.c -I$SRC
./_test_crc

# Hash unit tests
gcc -std=c99 -Wall -o _test_hash test_pjrfs_hash.c $SRC/pjrfs_hash.c -I$SRC
./_test_hash

# Runtime integration test
gcc -std=c99 -Wall -o _test_runtime \
    test_runtime.c $SRC/pjrfs.c $SRC/pjrfs_crc.c $SRC/pjrfs_hash.c $SRC/pjrfs_hal_posix.c \
    -I$SRC
./_test_runtime

# Multi-instance test
gcc -std=c99 -Wall -o _test_multi \
    test_multi.c $SRC/pjrfs.c $SRC/pjrfs_crc.c $SRC/pjrfs_hash.c $SRC/pjrfs_hal_posix.c \
    -I$SRC
./_test_multi

# Full image integration test
gcc -std=c99 -Wall -o _integration_test \
    integration_test.c $SRC/pjrfs.c $SRC/pjrfs_crc.c $SRC/pjrfs_hash.c $SRC/pjrfs_hal_posix.c \
    -I$SRC
./_integration_test fixtures/tree1.bin /test

# Python tests (run from test/)
python3 test_crc.py
python3 test_hash.py
python3 test_packer.py
```

---

## Usage Example

```c
#include "pjrfs.h"
#include "pjrfs_hal.h"
#include <string.h>

/* Implement flash_read for your platform */
static int my_flash_read(uint32_t offset, void *buf, uint32_t size) {
    /* read 'size' bytes at 'offset' from flash into 'buf' */
    return 0;  /* 0 on success, -1 on error */
}

void app_main(void) {
    pjrfs_mount_cfg_t cfg = {
        .mount_point        = "/rom",
        .flash_read         = my_flash_read,
        .image_base_offset  = 0x080000,  /* address of image in flash */
    };

    pjrfs_handle_t *handle;
    if (pjrfs_mount(&cfg, &handle) != 0) {
        /* handle error */
        return;
    }

    /* Open and read a file */
    int fd = pjrfs_open("/rom/config.txt", 0);
    if (fd >= 0) {
        char buf[256];
        int n = pjrfs_read(fd, buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[n] = '\0';
            /* use buf ... */
        }
        pjrfs_close(fd);
    }

    /* List a directory */
    pjrfs_dir_t *dir = pjrfs_opendir("/rom/data");
    if (dir) {
        pjrfs_dirent_t *ent;
        while ((ent = pjrfs_readdir(dir)) != NULL) {
            /* ent->name, ent->type, ent->size */
        }
        pjrfs_closedir(dir);
    }

    pjrfs_umount(handle);
}
```

---

## File Structure

```
packedfs/
├── README.md
├── src/                          C runtime library
│   ├── pjrfs.h                   Public API
│   ├── pjrfs.c                   Runtime implementation
│   ├── pjrfs_format.h            Image format structs and constants
│   ├── pjrfs_crc.h / .c          CRC32 and CRC16
│   ├── pjrfs_hash.h / .c         FNV-1a hash
│   ├── pjrfs_hal.h               HAL interface
│   ├── pjrfs_hal_posix.c         POSIX HAL implementation
│   └── pjrfs_config.h            Compile-time configuration
├── tools/                        Python packing tools
│   ├── mkPJRFS.py                CLI entry point
│   ├── packer.py                 Image packing
│   ├── unpacker.py               Image unpacking
│   └── image_format.py           Format constants and helpers
└── test/                         All tests
    ├── fixtures/                 Test data
    │   ├── tree1/                Multi-level source tree (4 files)
    │   ├── tree1.bin             Packed image of tree1
    │   ├── tree2/                Second instance source tree
    │   └── tree2.bin             Packed image of tree2
    ├── test_pjrfs_format.c       Struct layout tests
    ├── test_pjrfs_crc.c          CRC unit tests
    ├── test_pjrfs_hash.c         Hash unit tests
    ├── test_runtime.c            Runtime integration tests
    ├── test_multi.c              Multi-instance tests
    ├── integration_test.c        Full image integration test
    ├── test_crc.py               Python CRC cross-validation
    ├── test_hash.py              Python hash cross-validation
    └── test_packer.py            Packer unit tests
```
