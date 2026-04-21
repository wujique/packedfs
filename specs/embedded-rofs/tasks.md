# 实现计划：PJRFS（Packed Just-Read Filesystem）

## 概述

按照设计文档，分阶段实现 mkPJRFS 打包工具（Python 3）和 PJRFS Runtime（C99）。每个阶段结束时确保已实现的功能可独立验证。

## 任务

- [x] 1. 定义镜像格式常量与数据结构
  - 创建 `pjrfs_format.h`，定义超级块、目录项、哈希索引项的 C 结构体（packed，小端序）
  - 定义魔数 `PJRFS_MAGIC`、版本号、类型常量 `PJRFS_TYPE_FILE`
  - 定义 32 字节对齐宏 `PJRFS_ALIGN32(x)`
  - 创建 `image_format.py`，用 Python `struct` 模块定义相同的格式常量和打包/解包函数
  - _Requirements: 1.1, 1.2, 1.4, 1.6_

  - [-]* 1.1 验证超级块大小为 32 字节
    - **Property: 超级块 sizeof == 32**
    - **Validates: Requirements 1.4**

- [x] 2. 实现 CRC 工具函数
  - 在 `pjrfs_crc.h` / `pjrfs_crc.c` 中实现 CRC32（IEEE 多项式）和 CRC16（CCITT）
  - 在 `image_format.py` 中实现相同的 CRC32 和 CRC16 函数
  - 确保 C 和 Python 实现对相同输入产生相同结果
  - _Requirements: 1.4, 1.6, 3.1, 3.5_

  - [x]* 2.1 验证 C 与 Python CRC 实现一致性
    - 对随机字节序列，C 和 Python 的 CRC32/CRC16 结果应相同
    - **Validates: Requirements 1.4, 1.6**

- [x] 3. 实现 FNV-1a 哈希函数
  - 在 `pjrfs_hash.h` / `pjrfs_hash.c` 中实现 FNV-1a 32 位哈希
  - 在 `image_format.py` 中实现相同的 FNV-1a 函数
  - 实现哈希桶数量计算函数（不小于 file_count×2 的最小 2 的幂）
  - _Requirements: 10.1, 10.4_

  - [x]* 3.1 验证 C 与 Python FNV-1a 实现一致性
    - 对随机字符串，C 和 Python 的哈希结果应相同
    - **Validates: Requirements 10.1**

- [x] 4. 实现 mkPJRFS 打包功能
  - 创建 `packer.py`：递归扫描源目录，收集文件列表，计算各区域偏移（32字节对齐），序列化超级块、哈希索引、目录项数组、文件数据区
  - 创建 `mkPJRFS.py`：CLI 入口，`pack` 子命令，参数解析，错误处理，统计输出
  - 处理符号链接跳过、路径超长错误、源目录不存在、文件不可读等异常情况
  - _Requirements: 2.1, 2.2, 2.3, 2.4, 2.5, 2.6, 2.7, 2.8, 2.9_

  - [ ]* 4.1 验证打包往返一致性（属性 1）
    - **Property 1: 打包往返一致性**
    - 生成随机文件树，打包后解析镜像，验证所有文件路径、大小、内容一致
    - **Validates: Requirements 3.7, 1.1, 1.2, 1.5, 2.1**

  - [ ]* 4.2 验证元数据开销上限（属性 2）
    - **Property 2: 元数据开销上限**
    - 随机文件集合打包后，验证元数据开销 ≤ 每文件 64B + 文件名长度
    - **Validates: Requirements 1.3**

  - [ ]* 4.3 验证文件名长度约束（属性 2 边界）
    - 路径长度恰好 127 字节（含终止符）时打包成功；128 字节时返回非零退出码
    - **Validates: Requirements 2.3**

- [ ] 5. 实现 mkPJRFS 解包功能
  - 创建 `unpacker.py`：解析镜像超级块（验证魔数、版本、CRC32），读取目录项数组，还原文件到目标目录（保留相对路径结构）
  - 在 `mkPJRFS.py` 中添加 `unpack` 子命令
  - _Requirements: 2.10, 2.11, 2.12, 2.13_

  - [ ]* 5.1 验证解包往返一致性
    - 随机文件树 → pack → unpack → 比较原始目录与解包目录内容完全一致
    - **Validates: Requirements 2.10**

- [ ] 6. 实现 Runtime HAL 适配层与配置
  - 创建 `pjrfs_config.h`：定义 `PJRFS_MAX_INSTANCES`、`PJRFS_MAX_FD`、`PJRFS_MAX_PATH_LEN`、`PJRFS_MAX_MOUNT_POINT_LEN`、`PJRFS_ENABLE_HASH_CACHE`、`PJRFS_NO_THREAD_SAFE` 等编译期宏
  - 创建 `pjrfs_hal.h`：声明 `pjrfs_mutex_t`、`pjrfs_mutex_create/lock/unlock/destroy`、`pjrfs_malloc`、`pjrfs_free` 接口
  - 创建 `pjrfs_hal_posix.c`：基于 pthread 的参考实现（用于 PC 端测试）
  - _Requirements: 6.4, 8.1, 8.2, 8.3, 8.4_

- [ ] 7. 实现 Runtime 挂载与卸载
  - 创建 `pjrfs.c` / `pjrfs.h`：定义 `pjrfs_instance_t`、`pjrfs_fd_t`、`pjrfs_dir_t` 运行时结构体
  - 实现 `pjrfs_mount`：验证超级块魔数、版本、CRC32；初始化实例上下文；若启用 `PJRFS_ENABLE_HASH_CACHE` 则分配并加载哈希缓存
  - 实现 `pjrfs_umount`：释放哈希缓存（若有），清零实例上下文，使已打开的 fd 失效
  - _Requirements: 3.1, 3.2, 3.3, 3.4, 9.1, 9.2, 9.4, 9.5_

  - [ ]* 7.1 验证挂载校验（示例测试）
    - 合法镜像挂载成功；魔数错误、版本不匹配、CRC32 错误时返回错误码
    - **Validates: Requirements 3.1, 3.2**

- [ ] 8. 实现文件查找（哈希索引查找）
  - 在 `pjrfs.c` 中实现内部函数 `pjrfs_find_file`：路由到实例 → 计算 FNV-1a 哈希 → 读哈希桶（或从缓存读）→ 读目录项固定头 → 验证 CRC16 → 比较哈希 → 读文件名 → 精确比较；处理冲突链
  - _Requirements: 3.5, 3.6, 10.1, 10.2, 10.3, 10.4_

  - [ ]* 8.1 验证文件查找正确性（属性 1 的子集）
    - 随机文件集合打包后，对每个文件调用 `pjrfs_find_file`，验证返回的 data_offset 和 file_size 正确
    - **Validates: Requirements 10.1, 10.3**

- [ ] 9. 实现 POSIX 文件接口
  - 实现 `pjrfs_open`：调用 `pjrfs_find_file`，加锁分配 fd，初始化读取位置
  - 实现 `pjrfs_read`：参数校验（fd 有效性、buf 非 NULL），通过 Flash 读回调读取文件数据，更新 pos，处理 EOF
  - 实现 `pjrfs_lseek`：支持 SEEK_SET/SEEK_CUR/SEEK_END，校验结果非负
  - 实现 `pjrfs_close`：加锁，清零 fd 槽
  - 实现 `pjrfs_stat`：调用 `pjrfs_find_file`，填充 `pjrfs_stat_t`
  - _Requirements: 4.1, 4.2, 4.3, 4.4, 4.5, 4.6, 4.7, 4.8, 7.1, 7.2, 7.3, 7.5_

  - [ ]* 9.1 验证 read 正确性（属性 3）
    - **Property 3: read 正确性（含 EOF 边界）**
    - 随机文件 + 随机 read size，验证返回字节数和内容正确，EOF 时返回 0
    - **Validates: Requirements 4.3, 4.4**

  - [ ]* 9.2 验证 lseek + read 一致性（属性 4）
    - **Property 4: lseek 后 read 一致性**
    - 随机文件 + 随机 lseek 序列，验证 read 内容与直接从该偏移读取一致
    - **Validates: Requirements 4.5**

  - [ ]* 9.3 验证 close 后 fd 失效（属性 5）
    - **Property 5: close 后 fd 失效**
    - open → close → read/lseek/close 应返回 EBADF
    - **Validates: Requirements 4.6, 7.1**

  - [ ]* 9.4 验证 stat 正确性（属性 6）
    - **Property 6: stat 正确性**
    - 随机文件 stat，验证 size 和 type；不存在路径返回 ENOENT
    - **Validates: Requirements 4.7, 4.8**

  - [ ]* 9.5 验证错误处理（示例测试）
    - 写模式 open 返回 EROFS；buf=NULL 时 read 返回 EINVAL；lseek 结果为负返回 EINVAL 且位置不变
    - **Validates: Requirements 4.2, 7.2, 7.3**

- [ ] 10. 检查点 - 确保所有测试通过
  - 确保所有测试通过，如有问题请告知。

- [ ] 11. 实现 POSIX 目录遍历接口
  - 实现 `pjrfs_opendir`：通过 `pjrfs_malloc` 分配 `pjrfs_dir_t`，初始化目录前缀和扫描位置；验证路径是否为合法目录前缀（ENOENT/ENOTDIR）
  - 实现 `pjrfs_readdir`：顺序扫描目录项，返回与前缀匹配的直接子条目（去重虚拟子目录）
  - 实现 `pjrfs_closedir`：通过 `pjrfs_free` 释放 `pjrfs_dir_t`
  - _Requirements: 5.1, 5.2, 5.3, 5.4, 5.5, 5.6_

  - [ ]* 11.1 验证目录遍历完整性（属性 7）
    - **Property 7: 目录遍历完整性**
    - 随机目录树，opendir/readdir 枚举结果与预期直接子条目集合完全一致（不重复、不遗漏）
    - **Validates: Requirements 5.1, 5.2, 5.3, 5.4**

- [ ] 12. 验证多任务并发安全（属性 8）
  - 编写多线程测试：同一文件同时打开两个 fd，并发执行 read/lseek，验证各 fd 读取位置互不干扰
  - _Requirements: 6.1, 6.2, 6.3_

  - [ ]* 12.1 验证独立 fd 读取位置（属性 8）
    - **Property 8: 独立文件描述符读取位置**
    - 同文件两次 open，交叉 read/lseek，验证互不影响
    - **Validates: Requirements 6.1, 6.2**

- [ ] 13. 验证多实例挂载隔离（属性 9）
  - 编写测试：两个不同镜像挂载到不同挂载点，交叉访问，验证路由正确、fd 池独立
  - _Requirements: 9.1, 9.2, 9.3, 9.4, 9.5, 9.6_

  - [ ]* 13.1 验证多实例隔离（属性 9）
    - **Property 9: 多实例隔离**
    - 两实例挂载不同挂载点，交叉访问验证不混淆；重复挂载同一挂载点返回错误
    - **Validates: Requirements 9.3, 9.5, 9.6**

- [ ] 14. 最终检查点 - 确保所有测试通过
  - 确保所有测试通过，如有问题请告知。

## 备注

- 标有 `*` 的子任务为可选测试任务，可跳过以加快 MVP 进度
- 每个属性测试最少运行 100 次迭代（随机输入）
- Python 属性测试使用 `hypothesis` 库；C 属性测试使用 `greatest` + 自定义随机生成器
- 测试注释格式：`/* Feature: embedded-rofs, Property N: 属性名称 */`
- 所有 C 代码使用 C99 标准，不依赖特定 RTOS API
