# 设计文档：PJRFS（Packed Just-Read Filesystem）

## 概述

PJRFS 是一种面向嵌入式 RTOS 的紧凑型只读文件系统，由两个独立组件构成：

- **mkPJRFS**：Python 3 命令行工具，将宿主机目录打包为单一二进制镜像，或将镜像解包还原为目录。
- **Runtime**：C99 嵌入式运行时库，通过用户提供的 Flash 读回调挂载镜像，提供 POSIX 风格只读接口，支持多实例挂载与多任务并发访问。

设计核心原则：
1. **紧凑**：目录区与数据区紧密排列，无冗余填充，元数据开销最小化。
2. **快速查找**：镜像内嵌哈希索引，O(1) 平均定位文件。
3. **零拷贝友好**：文件数据连续存储，Runtime 通过回调直接读取，无需整体加载到 RAM。
4. **可移植**：C99 标准，无动态内存硬依赖，互斥锁与内存分配均通过适配层配置。
5. **多实例**：支持同一 RTOS 上挂载多个独立 PJRFS 实例。

---

## 架构

```
┌─────────────────────────────────────────────────────────┐
│                    应用层 / RTOS 任务                    │
│  pjrfs_open / pjrfs_read / pjrfs_lseek / pjrfs_close   │
│  pjrfs_stat / pjrfs_opendir / pjrfs_readdir             │
└────────────────────────┬────────────────────────────────┘
                         │
┌────────────────────────▼────────────────────────────────┐
│                   PJRFS Runtime                         │
│  ┌──────────────┐  ┌──────────────┐  ┌───────────────┐ │
│  │  挂载管理器   │  │  文件描述符池 │  │  目录遍历引擎  │ │
│  │ (mount table)│  │  (fd pool)   │  │ (dir iterator)│ │
│  └──────┬───────┘  └──────┬───────┘  └───────┬───────┘ │
│         │                 │                  │          │
│  ┌──────▼─────────────────▼──────────────────▼───────┐  │
│  │              镜像解析器 (image parser)             │  │
│  │   超级块解析 │ 哈希索引查找 │ 目录项读取           │  │
│  └──────────────────────────┬──────────────────────┘  │
│                             │                          │
│  ┌──────────────────────────▼──────────────────────┐  │
│  │           HAL 适配层 (hal.h)                    │  │
│  │   flash_read_cb │ mutex_lock/unlock │ malloc/free│  │
│  └─────────────────────────────────────────────────┘  │
└─────────────────────────────────────────────────────────┘
                         │ flash_read(offset, buf, size)
┌────────────────────────▼────────────────────────────────┐
│              Flash 存储 / 用户提供的读接口               │
└─────────────────────────────────────────────────────────┘
```

```
PC 端：
┌──────────────┐    mkPJRFS pack    ┌──────────────────┐
│  源文件目录   │ ─────────────────► │  PJRFS 镜像.bin  │
│  src/        │                    │  [超级块]         │
│  ├─ a.txt    │    mkPJRFS unpack  │  [哈希索引]       │
│  └─ b/c.cfg  │ ◄───────────────── │  [目录项数组]     │
└──────────────┘                    │  [文件数据区]     │
                                    └──────────────────┘
```

---

## 组件与接口

### mkPJRFS（Python 3）

命令行接口：

```
# 打包
python mkPJRFS.py pack <src_dir> <output.bin>

# 解包
python mkPJRFS.py unpack <input.bin> <output_dir>
```

内部模块：

| 模块 | 职责 |
|------|------|
| `packer.py` | 递归扫描目录，收集文件列表，计算偏移，序列化镜像 |
| `unpacker.py` | 解析镜像，还原文件到目标目录 |
| `image_format.py` | 定义镜像格式常量、struct 打包/解包函数 |
| `mkPJRFS.py` | CLI 入口，参数解析，调用 packer/unpacker |

### Runtime C API

**挂载/卸载**：

```c
/* 挂载配置 */
typedef struct {
    const char     *mount_point;          /* 挂载点路径，如 "/rom" */
    pjrfs_flash_read_t flash_read;        /* Flash 读回调 */
    uint32_t        image_base_offset;    /* 镜像在 Flash 中的起始偏移 */
} pjrfs_mount_cfg_t;

int  pjrfs_mount(const pjrfs_mount_cfg_t *cfg, pjrfs_handle_t *handle);
int  pjrfs_umount(pjrfs_handle_t handle);
```

**Flash 读回调原型**：

```c
typedef int (*pjrfs_flash_read_t)(uint32_t offset, void *buf, uint32_t size);
```

**文件操作**：

```c
int     pjrfs_open  (const char *path, int flags);
int     pjrfs_read  (int fd, void *buf, uint32_t size);
int32_t pjrfs_lseek (int fd, int32_t offset, int whence);
int     pjrfs_close (int fd);
int     pjrfs_stat  (const char *path, pjrfs_stat_t *st);
```

**目录操作**：

```c
pjrfs_dir_t *pjrfs_opendir  (const char *path);
pjrfs_dirent_t *pjrfs_readdir(pjrfs_dir_t *dir);
int          pjrfs_closedir (pjrfs_dir_t *dir);
```

**HAL 适配层**（`pjrfs_hal.h`，用户实现）：

```c
/* 互斥锁适配 */
typedef void* pjrfs_mutex_t;
void pjrfs_mutex_create (pjrfs_mutex_t *m);
void pjrfs_mutex_lock   (pjrfs_mutex_t *m);
void pjrfs_mutex_unlock (pjrfs_mutex_t *m);
void pjrfs_mutex_destroy(pjrfs_mutex_t *m);

/* 内存分配适配 */
void *pjrfs_malloc(uint32_t size);
void  pjrfs_free  (void *ptr);
```

---

## 数据模型

### 镜像二进制布局

```
偏移 0x0000  ┌─────────────────────────────┐
             │       超级块 (32 字节)       │  含 CRC32（覆盖前28字节）
偏移 0x0020  ├─────────────────────────────┤  ← 32字节对齐
             │    哈希索引区 (N×8 字节)     │
             │  N = 下一个2的幂 ≥ 文件数×2  │
             │  填充至32字节对齐            │
偏移 hash_end├─────────────────────────────┤  ← 32字节对齐
             │    目录项数组               │
             │  每项：固定头(32字节)        │  含 CRC16
             │        + 文件名(变长,≤128B)  │
             │        + 填充至32字节对齐    │
偏移 data_off├─────────────────────────────┤  ← 32字节对齐
             │    文件数据区               │
             │  各文件数据连续排列          │
             │  每个文件起始地址32字节对齐  │
             └─────────────────────────────┘
```

### 超级块（32 字节，小端序）

```c
typedef struct __attribute__((packed)) {
    uint8_t  magic[4];       /* "PJRF" = 0x50 0x4A 0x52 0x46 */
    uint8_t  version_major;  /* 主版本号，当前 1 */
    uint8_t  version_minor;  /* 次版本号，当前 0 */
    uint16_t flags;          /* 保留，当前为 0 */
    uint32_t file_count;     /* 文件总数（不含目录） */
    uint32_t hash_offset;    /* 哈希索引区起始偏移（相对镜像头，32字节对齐） */
    uint32_t hash_bucket_cnt;/* 哈希桶数量 */
    uint32_t dirent_offset;  /* 目录项数组起始偏移（32字节对齐） */
    uint32_t data_offset;    /* 文件数据区起始偏移（32字节对齐） */
    uint32_t image_size;     /* 镜像总字节数 */
    uint32_t crc32;          /* CRC32，覆盖本结构前28字节 */
} pjrfs_superblock_t;        /* 共 32 字节 */
```

### 哈希索引项（8 字节，小端序）

```c
typedef struct __attribute__((packed)) {
    uint32_t dirent_offset;  /* 对应目录项在镜像中的偏移；0 表示空桶 */
    uint32_t next_offset;    /* 链式冲突：下一个同哈希目录项偏移；0 表示链尾 */
} pjrfs_hash_entry_t;
```

哈希函数采用 FNV-1a 32 位，桶数量取不小于 `file_count * 2` 的最小 2 的幂次，负载因子 ≤ 0.5。哈希索引区末尾填充至 32 字节对齐。

### 目录项（固定头 32 字节 + 变长文件名，整体填充至 32 字节对齐）

```c
typedef struct __attribute__((packed)) {
    uint32_t data_offset;    /* 文件数据在镜像中的绝对偏移（32字节对齐） */
    uint32_t file_size;      /* 文件字节数 */
    uint32_t name_hash;      /* 文件名 FNV-1a 哈希值（用于快速比较） */
    uint16_t name_len;       /* 文件名长度（含终止符，≤128） */
    uint8_t  type;           /* PJRFS_TYPE_FILE=1 */
    uint8_t  reserved;       /* 保留，填 0 */
    uint32_t next_collision; /* 哈希冲突链：下一个同哈希目录项偏移；0=链尾 */
    uint16_t crc16;          /* CRC16，覆盖本固定头前30字节 */
    uint16_t reserved2;      /* 保留，填 0，使固定头达到 32 字节 */
    /* 紧随其后：name_len 字节的文件名（含 '\0'），再填充至 32 字节对齐 */
} pjrfs_dirent_t;            /* 固定头 32 字节 */
```

**对齐规则**：
- 超级块：固定从偏移 0 开始，32 字节
- 哈希索引区：从偏移 32 开始（已对齐），末尾填充至 32 字节对齐
- 目录项数组：从 32 字节对齐偏移开始，每个目录项（固定头+文件名+填充）整体对齐到 32 字节
- 文件数据区：从 32 字节对齐偏移开始，每个文件数据起始地址 32 字节对齐，文件间填充字节为 0x00

### 运行时数据结构

**挂载实例上下文**：

```c
typedef struct {
    bool                 in_use;
    char                 mount_point[PJRFS_MAX_MOUNT_POINT_LEN]; /* 挂载点路径 */
    pjrfs_flash_read_t   flash_read;
    uint32_t             image_base;
    pjrfs_superblock_t   sb;           /* 缓存的超级块 */
    pjrfs_mutex_t        fd_mutex;     /* 保护 fd_pool */
#ifdef PJRFS_ENABLE_HASH_CACHE
    pjrfs_hash_entry_t  *hash_cache;   /* 哈希索引缓存（动态分配，大小 = sb.hash_bucket_cnt × 8） */
#endif
} pjrfs_instance_t;

/* 全局挂载表，静态分配 */
static pjrfs_instance_t g_instances[PJRFS_MAX_INSTANCES]; /* 默认 4 */
```

**哈希索引缓存说明**：

当 `PJRFS_ENABLE_HASH_CACHE` 宏被定义时，Runtime 在挂载时通过 `pjrfs_malloc` 将整个哈希索引区一次性读入 RAM 并缓存。后续所有文件查找直接访问缓存，无需再通过 Flash 读回调读取哈希桶，显著降低查找延迟。

- 缓存大小 = `hash_bucket_cnt × 8` 字节（例如 256 个文件时约 4KB）
- 卸载时通过 `pjrfs_free` 释放缓存
- 未启用缓存时，每次查找通过 Flash 读回调按需读取哈希桶（节省 RAM）
- 目录项数据仍按需从 Flash 读取（不缓存），以控制内存占用

**文件描述符**：

```c
typedef struct {
    bool      in_use;
    uint8_t   instance_idx;  /* 所属挂载实例索引 */
    uint32_t  dirent_off;    /* 目录项在镜像中的偏移 */
    uint32_t  file_size;
    uint32_t  data_offset;   /* 文件数据在镜像中的偏移 */
    uint32_t  pos;           /* 当前读取位置（相对文件头） */
} pjrfs_fd_t;

/* 全局 fd 池，静态分配 */
static pjrfs_fd_t g_fd_pool[PJRFS_MAX_FD]; /* 默认 16 */
```

**目录句柄**：

```c
typedef struct {
    uint8_t   instance_idx;
    char      dir_prefix[PJRFS_MAX_PATH_LEN]; /* 目录路径前缀 */
    uint32_t  scan_dirent_off;  /* 当前扫描位置（目录项偏移） */
    uint32_t  scan_index;       /* 当前扫描的目录项序号 */
} pjrfs_dir_t;
```

**stat 结构**：

```c
typedef struct {
    uint32_t size;   /* 文件字节数；目录为 0 */
    uint8_t  type;   /* PJRFS_TYPE_FILE=1, PJRFS_TYPE_DIR=2 */
} pjrfs_stat_t;
```

### 编译期配置（`pjrfs_config.h`）

```c
#ifndef PJRFS_MAX_INSTANCES
#define PJRFS_MAX_INSTANCES     4
#endif

#ifndef PJRFS_MAX_FD
#define PJRFS_MAX_FD            16
#endif

#ifndef PJRFS_MAX_PATH_LEN
#define PJRFS_MAX_PATH_LEN      128
#endif

#ifndef PJRFS_MAX_MOUNT_POINT_LEN
#define PJRFS_MAX_MOUNT_POINT_LEN 32
#endif

/* 启用哈希索引 RAM 缓存（挂载时将哈希表整体读入内存，加速查找） */
/* #define PJRFS_ENABLE_HASH_CACHE */

/* 禁用互斥锁（单任务环境） */
/* #define PJRFS_NO_THREAD_SAFE */
```

---

## 正确性属性

*属性（Property）是在系统所有合法执行中都应成立的特征或行为——本质上是对系统应做什么的形式化陈述。属性是人类可读规范与机器可验证正确性保证之间的桥梁。*


### 属性 1：打包往返一致性

*对任意* 文件集合（任意数量、任意内容、任意路径深度），将其打包为 PJRFS 镜像后，通过 Runtime 挂载并逐一读取每个文件，所得到的路径、大小和字节内容应与原始文件完全一致。

**Validates: Requirements 3.6, 1.1, 1.2, 1.5, 2.1, 10.1, 10.3**

---

### 属性 2：元数据开销上限

*对任意* 文件集合，mkPJRFS 生成的镜像中，(镜像总大小 - 所有文件内容之和 - 超级块大小 - 哈希索引大小) 除以文件数量，结果应不超过 64 + 该文件的文件名长度（字节）。

**Validates: Requirements 1.3**

---

### 属性 3：read 正确性（含 EOF 边界）

*对任意* 已打开的文件和任意读取大小 `n`，`pjrfs_read` 返回的字节数应等于 `min(n, file_size - current_pos)`，且读取的内容应与文件在该偏移处的原始数据完全一致；当 `current_pos >= file_size` 时，返回值应为 0。

**Validates: Requirements 4.3, 4.4**

---

### 属性 4：lseek 后 read 一致性

*对任意* 文件、任意合法的 lseek 参数（SEEK_SET/SEEK_CUR/SEEK_END 及合法偏移），lseek 后调用 read 所得内容应与从该绝对位置直接读取的内容一致。

**Validates: Requirements 4.5**

---

### 属性 5：close 后 fd 失效

*对任意* 已成功打开并关闭的文件描述符，关闭后对该 fd 调用 `pjrfs_read`、`pjrfs_lseek` 或 `pjrfs_close` 应返回 EBADF。

**Validates: Requirements 4.6, 7.1**

---

### 属性 6：stat 正确性

*对任意* 存在于镜像中的文件路径，`pjrfs_stat` 返回的 `size` 应等于该文件的实际字节数，`type` 应为 `PJRFS_TYPE_FILE`；对不存在的路径，应返回 ENOENT。

**Validates: Requirements 4.7, 4.8**

---

### 属性 7：目录遍历完整性

*对任意* 镜像和任意合法目录路径，通过 `pjrfs_opendir` + `pjrfs_readdir` 枚举得到的直接子条目集合，应与该目录下实际存在的直接子条目集合完全一致（不重复、不遗漏）。

**Validates: Requirements 5.1, 5.2, 5.3, 5.4**

---

### 属性 8：独立文件描述符读取位置

*对任意* 文件，同时打开两个文件描述符 fd1 和 fd2，对 fd1 执行任意 read/lseek 操作，不应影响 fd2 的读取位置；反之亦然。

**Validates: Requirements 6.1, 6.2**

---

### 属性 9：多实例隔离

*对任意* 两个挂载在不同挂载点的 PJRFS 实例，通过实例 A 的挂载点路径访问文件，不应返回实例 B 中的文件内容；各实例的文件描述符池互相独立，不会交叉分配。

**Validates: Requirements 9.2, 9.3, 9.6**

---

### 属性 10：无效 fd 返回 EBADF

*对任意* 未分配或已关闭的文件描述符值，调用 `pjrfs_read`、`pjrfs_lseek` 或 `pjrfs_close` 应返回 EBADF。

**Validates: Requirements 7.1**

---

## 错误处理

| 错误场景 | 返回值 |
|----------|--------|
| 路径不存在 | ENOENT |
| 以写模式打开 | EROFS |
| 无效文件描述符 | EBADF |
| NULL 指针参数 | EINVAL |
| lseek 结果为负 | EINVAL（位置不变） |
| 镜像魔数/版本不匹配 | PJRFS_ERR_BADMAGIC（自定义） |
| 目录项偏移越界 | EIO |
| opendir 路径指向文件 | ENOTDIR |
| opendir 路径不存在 | ENOENT |
| fd 池耗尽 | EMFILE |
| 挂载表已满 | PJRFS_ERR_NOMOUNT（自定义） |
| 挂载点已占用 | PJRFS_ERR_BUSY（自定义） |

所有公共接口在执行任何操作前先检查指针参数是否为 NULL，若为 NULL 返回 EINVAL。

---

## 测试策略

### 双轨测试方法

**单元测试**（具体示例与边界条件）：
- 超级块大小 == 32 字节（属性 1.4）
- 以写模式 open 返回 EROFS
- 空目录打包生成合法镜像（file_count == 0）
- 路径超长时 mkPJRFS 返回非零退出码
- 魔数不匹配时挂载返回错误
- buf == NULL 时 read 返回 EINVAL
- lseek 结果为负时返回 EINVAL 且位置不变
- fd 池耗尽时 open 返回 EMFILE
- opendir 路径指向文件返回 ENOTDIR

**属性测试**（普遍性质，随机输入）：
- 使用 Python `hypothesis` 库（mkPJRFS 测试）
- 使用 C `greatest` + 自定义随机生成器（Runtime 测试）
- 每个属性测试最少运行 100 次迭代

**属性测试标注格式**：

```
/* Feature: embedded-rofs, Property 1: 打包往返一致性 */
/* Feature: embedded-rofs, Property 3: read 正确性 */
```

### 属性测试实现要点

| 属性 | 测试方法 |
|------|----------|
| 属性 1：往返一致性 | 生成随机文件树 → mkPJRFS pack → Runtime mount + read all → 比较内容 |
| 属性 2：元数据开销 | 生成随机文件集合 → 打包 → 计算开销比 |
| 属性 3：read 正确性 | 随机文件 + 随机 read size → 验证返回值和内容 |
| 属性 4：lseek 一致性 | 随机文件 + 随机 lseek 序列 → 验证 read 内容 |
| 属性 5：close 后失效 | open → close → 再次操作 → 验证 EBADF |
| 属性 6：stat 正确性 | 随机文件 → stat → 比较 size |
| 属性 7：目录遍历完整性 | 随机目录树 → opendir/readdir → 比较条目集合 |
| 属性 8：独立 fd | 同文件两次 open → 交叉 read/lseek → 验证互不影响 |
| 属性 9：多实例隔离 | 两个不同镜像挂载不同挂载点 → 交叉访问 → 验证路由正确 |
| 属性 10：无效 fd | 随机无效 fd 值 → read/lseek/close → 验证 EBADF |
