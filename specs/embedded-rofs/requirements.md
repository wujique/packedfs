# 需求文档

## 简介

嵌入式只读打包文件系统（Packed Just-Read Filesystem，简称 PJRFS）是一种专为嵌入式 RTOS 环境设计的紧凑型只读文件系统。其核心目标是解决传统读写文件系统（如 FAT、LittleFS 等）在 Flash 存储上开销过大的问题——例如 100 个文件共 100KB 内容，打包为读写文件系统后可能占用 400KB 甚至更多。PJRFS 通过紧凑的二进制打包格式，将文件内容与元数据以最小冗余存储，并在嵌入式端提供标准 POSIX 风格的只读接口，同时支持多任务并发读取。

系统由两部分组成：
1. **PC 端打包工具（mkPJRFS）**：将宿主机目录下的文件按照 PJRFS 格式打包为单一 `.bin` 镜像文件。
2. **嵌入式端运行时库**：以 C 语言实现，挂载 `.bin` 镜像（通常烧录至 Flash），提供 POSIX 只读文件接口，支持多任务并发访问。

---

## 术语表

- **PJRFS**：嵌入式只读打包文件系统（Packed Just-Read Filesystem）。
- **镜像文件（Image）**：由 mkPJRFS 生成的二进制文件，包含文件系统的全部元数据与文件内容。
- **超级块（Superblock）**：镜像文件头部的固定结构，记录文件系统的全局元数据（魔数、版本、文件数量、目录树偏移等）。
- **目录项（Directory Entry）**：描述单个文件或目录的元数据结构，包含名称、类型、大小、数据偏移等字段。
- **文件描述符（File Descriptor）**：运行时库分配给已打开文件的句柄，记录当前读取位置。
- **挂载点（Mount Point）**：PJRFS 镜像在嵌入式系统中被访问的根路径前缀。
- **mkPJRFS**：PC 端打包工具程序。
- **Runtime**：嵌入式端运行时库。
- **POSIX 只读接口**：open / read / close / lseek / stat / opendir / readdir / closedir 等标准接口的只读子集。
- **长文件名（Long Filename）**：镜像内部以完整相对路径字符串（如 `data/config/app.cfg`）作为文件标识，最大长度为 128 字节（含终止符），不使用树形目录结构存储。
- **Flash 读回调（Flash Read Callback）**：用户提供的函数指针，Runtime 通过该回调从 Flash 读取镜像数据，不直接依赖内存映射或标准文件 I/O。

---

## 需求

### 需求 1：镜像格式紧凑性

**用户故事：** 作为嵌入式开发者，我希望 PJRFS 镜像尽可能紧凑，以便在 Flash 空间有限的设备上存储更多文件内容。

#### 验收标准

1. THE mkPJRFS SHALL 将所有文件内容连续紧密排列，每个文件数据起始地址按 32 字节对齐，对齐填充字节为 0x00。
2. THE mkPJRFS SHALL 将每个文件的元数据（名称、大小、数据偏移、类型）存储于目录区，目录区与数据区分离，目录区起始地址按 32 字节对齐。
3. THE mkPJRFS SHALL 生成的镜像文件总大小不超过所有源文件内容之和加上元数据开销，元数据开销不超过每文件 64 字节加文件名长度（含对齐填充）。
4. THE mkPJRFS SHALL 在镜像头部写入超级块，超级块固定为 32 字节，含 CRC32 校验字段（覆盖前 28 字节）。
5. THE mkPJRFS SHALL 保证每个文件的数据在镜像中连续存储，不得将单个文件的内容分散到多个不连续区域。
6. THE mkPJRFS SHALL 在每个目录项固定头（32 字节）中包含 CRC16 校验字段，覆盖固定头前 30 字节。

---

### 需求 2：PC 端打包与解包工具

**用户故事：** 作为嵌入式开发者，我希望有一个 PC 端 Python 命令行工具（mkPJRFS），能将指定目录下的文件递归打包为 PJRFS 镜像，也能将镜像解包还原为文件，以便集成到构建流程和调试工作中。

#### 验收标准

1. WHEN 用户提供源目录路径和输出镜像路径时，THE mkPJRFS SHALL 递归遍历源目录下的所有文件和子目录，并将其打包为单一镜像文件。
2. THE mkPJRFS SHALL 将每个文件以其相对于源目录的完整路径（如 `data/config/app.cfg`）作为镜像内的文件名，路径长度（含终止符）不超过 128 字节。
3. IF 任意文件的相对路径长度（含终止符）超过 128 字节，THEN THE mkPJRFS SHALL 返回非零退出码并输出包含该路径的错误信息。
4. WHEN 源目录中存在符号链接时，THE mkPJRFS SHALL 跳过符号链接并输出警告信息。
5. WHEN 源目录为空时，THE mkPJRFS SHALL 生成一个仅含超级块和空目录区的合法镜像文件。
6. WHEN 输出路径已存在文件时，THE mkPJRFS SHALL 覆盖该文件并输出提示信息。
7. WHEN 打包成功时，THE mkPJRFS SHALL 在标准输出打印镜像文件大小、文件数量的统计信息。
8. IF 源目录路径不存在，THEN THE mkPJRFS SHALL 返回非零退出码并输出描述性错误信息。
9. IF 任意源文件无法读取，THEN THE mkPJRFS SHALL 返回非零退出码并输出包含文件路径的错误信息。
10. WHEN 用户提供镜像文件路径和输出目录路径时，THE mkPJRFS SHALL 解析镜像并将所有文件还原到输出目录，保留原始相对路径结构。
11. WHEN 解包时输出目录不存在，THE mkPJRFS SHALL 递归创建输出目录。
12. WHEN 解包成功时，THE mkPJRFS SHALL 在标准输出打印解包的文件数量和输出目录路径。
13. IF 解包时镜像文件的魔数或版本号不匹配，THEN THE mkPJRFS SHALL 返回非零退出码并输出描述性错误信息。

---

### 需求 3：镜像格式解析

**用户故事：** 作为嵌入式开发者，我希望 Runtime 能正确解析 PJRFS 镜像，以便在设备上访问文件内容。

#### 验收标准

1. WHEN Runtime 挂载一个合法的 PJRFS 镜像时，THE Runtime SHALL 解析超级块并验证魔数、版本号和 CRC32 校验值。
2. IF 镜像的魔数、版本号或超级块 CRC32 不匹配，THEN THE Runtime SHALL 返回挂载错误码并拒绝挂载。
3. THE Runtime SHALL 通过用户提供的 Flash 读回调函数访问镜像数据，不直接依赖内存映射或标准文件 I/O。
4. THE Runtime SHALL 在挂载时接受用户注册的 Flash 读回调函数指针，回调原型为 `int (*flash_read)(uint32_t offset, void *buf, uint32_t size)`。
5. WHEN Runtime 解析目录项时，THE Runtime SHALL 验证目录项固定头的 CRC16 校验值，若校验失败则返回 EIO。
6. WHEN Runtime 解析目录项时，THE Runtime SHALL 正确还原文件完整路径、大小和数据偏移量。
7. THE mkPJRFS 生成的镜像 SHALL 满足：对任意合法镜像执行打包再解析操作后，所有文件的路径、大小和内容与原始文件一致（往返一致性）。

---

### 需求 4：POSIX 只读文件接口

**用户故事：** 作为嵌入式开发者，我希望 Runtime 提供标准 POSIX 风格的只读文件接口，以便现有代码无需大幅修改即可访问 PJRFS 中的文件。

#### 验收标准

1. THE Runtime SHALL 提供 `pjrfs_open(path, flags)` 接口，当 flags 为只读模式时打开文件并返回文件描述符。
2. IF `pjrfs_open` 被以写入模式（O_WRONLY 或 O_RDWR）调用，THEN THE Runtime SHALL 返回错误码 EROFS。
3. WHEN 文件成功打开后，THE Runtime SHALL 提供 `pjrfs_read(fd, buf, size)` 接口，从当前位置读取最多 size 字节到 buf，并返回实际读取字节数。
4. WHEN 读取位置到达文件末尾时，THE Runtime SHALL 使 `pjrfs_read` 返回 0。
5. THE Runtime SHALL 提供 `pjrfs_lseek(fd, offset, whence)` 接口，支持 SEEK_SET、SEEK_CUR、SEEK_END 三种定位模式。
6. THE Runtime SHALL 提供 `pjrfs_close(fd)` 接口，释放文件描述符资源。
7. THE Runtime SHALL 提供 `pjrfs_stat(path, stat_buf)` 接口，返回文件大小、类型等元数据。
8. IF 访问路径不存在，THEN THE Runtime SHALL 返回错误码 ENOENT。

---

### 需求 5：POSIX 目录遍历接口

**用户故事：** 作为嵌入式开发者，我希望 Runtime 提供目录遍历接口，以便枚举 PJRFS 中的文件和子目录。

#### 验收标准

1. THE Runtime SHALL 提供 `pjrfs_opendir(path)` 接口，打开指定虚拟目录并返回目录句柄（虚拟目录由长文件名前缀推导得出）。
2. WHEN 目录句柄有效时，THE Runtime SHALL 提供 `pjrfs_readdir(dir)` 接口，依次返回该目录下的直接子条目（文件或虚拟子目录名称）。
3. WHEN 目录遍历到末尾时，THE Runtime SHALL 使 `pjrfs_readdir` 返回 NULL。
4. THE Runtime SHALL 提供 `pjrfs_closedir(dir)` 接口，释放目录句柄资源。
5. IF `pjrfs_opendir` 的路径与任何已知文件的路径前缀均不匹配，THEN THE Runtime SHALL 返回错误码 ENOENT。
6. IF `pjrfs_opendir` 的路径指向一个具体文件而非目录前缀，THEN THE Runtime SHALL 返回错误码 ENOTDIR。

---

### 需求 6：多任务并发读取（线程安全）

**用户故事：** 作为嵌入式开发者，我希望多个 RTOS 任务能同时读取 PJRFS 中的不同文件，以便在并发场景下安全使用文件系统。

#### 验收标准

1. THE Runtime SHALL 为每个 `pjrfs_open` 调用分配独立的文件描述符，各描述符维护独立的读取位置。
2. WHILE 多个任务并发调用 `pjrfs_read` 或 `pjrfs_lseek` 时，THE Runtime SHALL 保证各任务的读取位置互不干扰。
3. THE Runtime SHALL 使用互斥锁或等效同步原语保护文件描述符表的分配与释放操作。
4. WHERE RTOS 提供互斥锁原语时，THE Runtime SHALL 通过可配置的适配层（HAL）调用平台互斥锁，而非直接依赖特定 RTOS API。
5. THE Runtime SHALL 支持同时打开的文件描述符数量上限可通过编译期宏配置，无默认值，用户必须在 `pjrfs_config.h` 中显式定义。

---

### 需求 7：错误处理与健壮性

**用户故事：** 作为嵌入式开发者，我希望 Runtime 在遇到非法参数或损坏镜像时能返回明确的错误码，而不是崩溃，以便系统能够安全降级处理。

#### 验收标准

1. IF `pjrfs_read`、`pjrfs_lseek` 或 `pjrfs_close` 收到无效文件描述符，THEN THE Runtime SHALL 返回错误码 EBADF。
2. IF `pjrfs_read` 的 buf 参数为 NULL，THEN THE Runtime SHALL 返回错误码 EINVAL。
3. IF `pjrfs_lseek` 计算出的文件位置为负数，THEN THE Runtime SHALL 返回错误码 EINVAL 并保持原位置不变。
4. IF 镜像数据在运行时被检测为损坏（如目录项偏移超出镜像范围），THEN THE Runtime SHALL 返回错误码 EIO。
5. THE Runtime SHALL 在所有公共接口中检查指针参数是否为 NULL，若为 NULL 则返回 EINVAL。

---

### 需求 9：多实例挂载

**用户故事：** 作为嵌入式开发者，我希望在同一个 RTOS 系统上能同时挂载多个 PJRFS 实例，以便将不同的 Flash 分区或镜像文件分别挂载到不同的挂载点，独立访问。

#### 验收标准

1. THE Runtime SHALL 支持同时挂载的 PJRFS 实例数量上限可通过编译期宏配置，无默认值，用户必须在 `pjrfs_config.h` 中显式定义。
2. WHEN 挂载一个新实例时，THE Runtime SHALL 为该实例分配独立的上下文结构，包含独立的 Flash 读回调指针、镜像基地址偏移和文件描述符池。
3. THE Runtime SHALL 通过挂载点路径前缀区分不同实例，`pjrfs_open`、`pjrfs_stat`、`pjrfs_opendir` 等接口 SHALL 根据路径前缀自动路由到对应实例。
4. WHEN 一个实例被卸载时，THE Runtime SHALL 释放该实例的上下文资源，并使该实例上已打开的文件描述符返回 EBADF。
5. IF 挂载点路径已被另一个实例占用，THEN THE Runtime SHALL 返回挂载错误码并拒绝重复挂载。
6. WHILE 多个实例同时被访问时，THE Runtime SHALL 保证各实例的文件描述符和读取状态互不干扰。

---

### 需求 10：文件查找性能

**用户故事：** 作为嵌入式开发者，我希望在文件数量较多时，PJRFS 仍能快速定位文件，以便在大型镜像中保持可接受的访问延迟。

#### 验收标准

1. THE mkPJRFS SHALL 在镜像中生成基于文件名哈希的索引结构，使 Runtime 能在 O(1) 平均时间复杂度内定位文件目录项。
2. THE Runtime SHALL 在挂载时加载哈希索引，`pjrfs_open` 和 `pjrfs_stat` 的文件查找 SHALL 优先使用哈希索引而非线性扫描。
3. WHEN 哈希冲突发生时，THE Runtime SHALL 通过链式或开放寻址方式正确解决冲突，保证查找结果的正确性。
4. THE mkPJRFS SHALL 将哈希索引区的大小开销控制在不超过文件数量乘以 8 字节。

---

### 需求 8：可移植性与配置

**用户故事：** 作为嵌入式开发者，我希望 Runtime 能方便地移植到不同的 RTOS 和硬件平台，以便在多种项目中复用。

#### 验收标准

1. THE Runtime SHALL 仅使用 C99 标准语法，不依赖任何特定 RTOS 或标准库的非标准扩展。
2. THE Runtime SHALL 通过单一头文件 `pjrfs_config.h` 暴露所有编译期配置项（最大文件描述符数、互斥锁适配宏等）。
3. WHERE 目标平台不需要线程安全时，THE Runtime SHALL 支持通过编译期宏禁用互斥锁，以减少代码体积。
4. THE Runtime SHALL 不依赖固定的动态内存分配实现，所有 malloc/free 调用 SHALL 通过用户可配置的函数指针适配层进行，用户可在 `pjrfs_config.h` 中替换为自定义内存分配器或禁用动态分配（使用静态池）。
5. WHERE RAM 资源充足时，THE Runtime SHALL 支持通过编译期宏 `PJRFS_ENABLE_HASH_CACHE` 启用哈希索引 RAM 缓存，挂载时将哈希索引区整体读入内存以加速文件查找；未启用时哈希桶按需从 Flash 读取。
6. THE mkPJRFS SHALL 以 Python 3 实现，可在 Linux、macOS 和 Windows 上运行，不依赖第三方库。