# FS 结构体与内存分布详解

## 1. 文档目标

本文档结合当前工程代码，系统说明文件系统中每一个结构体的功能、字段语义、生命周期，以及它们在块设备和 RAM 中的分布方式。

分析范围包括：

- [MY_LTTIT/fs/include/fs.h](../../MY_LTTIT/fs/include/fs.h) 中对外可见的结构体
- [MY_LTTIT/fs/source/fs.c](../../MY_LTTIT/fs/source/fs.c) 中的关键全局数据区
- [MY_LTTIT/fs/source/fs_port.c](../../MY_LTTIT/fs/source/fs_port.c) 中端口层使用的结构体

本文的目标不是只说明“这个结构体里有什么字段”，而是回答更关键的问题：

- 这个结构体为什么存在
- 它在系统里扮演什么角色
- 它在什么时候被创建、修改、销毁
- 它在 RAM 里是什么样
- 它在块设备上又是什么样

---

## 2. 先建立整体认知：哪些数据在块设备上，哪些数据在 RAM 中

当前工程中的文件系统有两层存储视图：

1. 块设备视图
2. 运行时内存视图

### 2.1 块设备视图

块设备来自 `fs_port.c` 中的 RAM 模拟盘：

```c
typedef struct {
    uint8_t storage[FS_BLOCK_COUNT][FS_BLOCK_SIZE];
} FsRamCtx;
```

也就是说，块设备本体是一片二维字节数组。

结合配置：

- `FS_BLOCK_COUNT = 32`
- `FS_BLOCK_SIZE = 1024`

得到总容量：

```text
32 * 1024 = 32768 bytes = 32 KB
```

在这 32 KB 中，前几个块被固定作为元数据区：

```text
block 0 : superblock
block 1 : inode bitmap
block 2 : block bitmap
block 3 : dinode array
block 4+ : 数据块 / 目录块
```

### 2.2 运行时内存视图

挂载完成后，文件系统并不是每次操作都直接读写块设备，而是把关键元数据读到 RAM 中：

- `BlockBitmap[]`
- `InodeBitmap[]`
- `DInodeArray[]`
- `g_root`

另外，为了处理目录和路径，还会使用：

- `ents[]`
- `path_copy[]`
- `parent_path[]`
- `filename[]`

因此，当前实现本质上是：

- 数据块本体仍在块设备中
- 元数据被整体缓存到 RAM 中
- 运行时优先改内存，再在 `fs_close()` / `fs_sync()` 时写回

---

## 3. 结构体总览

当前工程中与文件系统直接相关的结构体有：

1. `struct superblock`
2. `struct dinode`
3. `struct inode`
4. `struct dirent`
5. `struct fs_blkdev`
6. `FsRamCtx`

其中可按用途分成三类：

### 3.1 磁盘格式结构

这些结构描述“落在块设备上的内容格式”：

- `struct superblock`
- `struct dinode`
- `struct dirent`

### 3.2 运行时内存结构

这些结构服务于文件系统运行期：

- `struct inode`
- `struct fs_blkdev`

### 3.3 端口层私有结构

这些结构用于适配底层存储：

- `FsRamCtx`

---

## 4. `struct superblock`

定义位置：

- [fs.h:30](../../MY_LTTIT/fs/include/fs.h)

定义如下：

```c
struct superblock {
    uint32_t magic;
    uint32_t block_size;
    uint32_t total_blocks;
    uint32_t inode_start;
    uint32_t data_start;
    uint32_t inode_count;
};
```

### 4.1 核心作用

`superblock` 是整个文件系统的“总说明书”。

它负责描述：

- 这是不是一个合法文件系统
- 文件系统采用什么块大小
- 总共有多少块
- inode 区从哪里开始
- 数据区从哪里开始
- inode 有多少个

它的角色类似卷头信息或文件系统头部元数据。

### 4.2 每个字段的意义

- `magic`
  - 魔数，用于判断当前块设备上是否已经存在合法文件系统。
  - 当前实现用 `0x12345678U`。

- `block_size`
  - 每个块的大小，当前配置为 `1024` 字节。

- `total_blocks`
  - 块总数，当前配置为 `32`。

- `inode_start`
  - inode 相关元数据区起点。
  - 当前格式化代码写入 `1U`。

- `data_start`
  - 数据区起点。
  - 当前写入 `inode_start + 1U`，即 `2`，但从实际块布局看真正的数据块通常从 block 4 开始使用。
  - 这说明这个字段目前更偏占位性设计，未被完整用于布局计算。

- `inode_count`
  - inode 数量。
  - 当前代码中写为 `sb->block_size / sizeof(struct inode)`。
  - 注意：这和实际 `DInodeArray` 的大小计算并不完全一致，后者基于 `struct dinode`。

### 4.3 生命周期

- 格式化时在 `fs_format()` 中填充
- 写入块设备 block 0
- 挂载时在 `fs_mount()` 中从 block 0 读取
- 运行期通常只读不改

### 4.4 内存与块设备分布

它在块设备上固定位于：

```text
block 0, offset 0
```

其大小在当前 32 位 MCU ABI 下可视为：

```text
6 * 4 = 24 bytes
```

因此：

- block 0 并未被完全占满
- 只有前 24 字节真正用于 `superblock`

---

## 5. `struct dinode`

定义位置：

- [fs.h:40](../../MY_LTTIT/fs/include/fs.h)

定义如下：

```c
struct dinode {
    uint16_t mode;
    uint32_t size;
    uint32_t direct[NDIRECT];
};
```

其中：

- `NDIRECT = 8`

### 5.1 核心作用

`dinode` 是磁盘 inode，也就是“文件或目录在块设备上的本体描述结构”。

它描述的是对象本身，而不是对象名字。

也就是说：

- 文件名在目录项中
- 文件内容和元数据在 inode 中

### 5.2 每个字段的意义

- `mode`
  - 对象类型。
  - `S_IFREG` 表示普通文件
  - `S_IFDIR` 表示目录

- `size`
  - 文件大小
  - 对目录而言，当前实现通常写成一个块大小 `FS_BLOCK_SIZE`

- `direct[8]`
  - 8 个直接块指针
  - 每项保存一个块号
  - 若某项为 `0xFFFFFFFF`，表示该直接块未分配

### 5.3 为什么只保留 `dinode`

因为文件系统必须能把 inode 持久化到块设备中。`dinode` 就是这种“可落盘格式”。

它不包含引用计数、锁等运行时信息，因为这些不需要持久化。

### 5.4 `direct[8]` 带来的限制

由于只支持 8 个直接块：

- 单个文件最大容量约为 `8 * 1024 = 8192 bytes`
- 目录理论上也最多只能拥有 8 个块

但当前目录实现实际上只使用 `direct[0]`，所以目录容量比这个上限更小。

### 5.5 典型生命周期

- `fs_format()` 中为根目录构造一个 `dinode`
- `fs_mkdir()` 中为新目录构造 `dinode`
- `fs_open(..., O_CREAT...)` 中为新文件构造 `dinode`
- `fs_write()` 中更新 `size` 和 `direct[]`
- 最终都存放在 `DInodeArray[]` 中，并刷回块设备

### 5.6 内存布局估算

在当前 32 位 ABI 下，字段排列通常为：

```text
offset 0  : uint16_t mode
offset 2  : padding 2 bytes
offset 4  : uint32_t size
offset 8  : uint32_t direct[8]
```

总大小约为：

```text
2 + 2(padding) + 4 + 8*4 = 40 bytes
```

### 5.7 在块设备中的分布

所有 `dinode` 不单独逐个存放，而是集中存放在 `DInodeArray[]` 对应的区域。

当前代码中：

```c
static struct dinode DInodeArray[DINODE_COUNT];
```

而：

```c
DINODE_COUNT = FS_BLOCK_SIZE / sizeof(struct dinode)
```

若 `sizeof(struct dinode) = 40`，则：

```text
DINODE_COUNT = 1024 / 40 = 25
```

因此 `DInodeArray` 在 RAM 中大约占：

```text
25 * 40 = 1000 bytes
```

并整体写入块设备：

```text
block 3, offset 0
```

也就是说 block 3 中前 1000 字节用于存 inode 表，剩余字节未充分利用。

---

## 6. `struct inode`

定义位置：

- [fs.h:46](../../MY_LTTIT/fs/include/fs.h)

定义如下：

```c
struct inode {
    uint32_t ino;
    struct dinode din;
    uint16_t refcnt;
};
```

### 6.1 核心作用

`inode` 是运行时 inode，是对磁盘 inode 的一层内存包装。

它解决的问题是：

- `dinode` 适合落盘
- 但运行时还需要 inode 编号、引用计数等额外信息

所以 `struct inode` 相当于：

```text
运行时对象 = 磁盘 inode 内容 + 内存管理信息
```

### 6.2 每个字段的意义

- `ino`
  - inode 编号
  - 本质上是 `DInodeArray[]` 的索引

- `din`
  - 内嵌一个 `struct dinode`
  - 保存该对象的实际文件元数据

- `refcnt`
  - 引用计数
  - 当前实现中主要用于 `fs_close()` 时决定是否释放这份内存对象

### 6.3 为什么 `struct inode` 中直接嵌入 `struct dinode`

这样设计的好处是：

- 读写文件时直接使用 `inode->din`
- 修改完成后只需把 `inode->din` 回写到 `DInodeArray[inode->ino]`

这一点在 `fs_write()` 和 `fs_open()` 中都非常明显。

### 6.4 典型使用场景

- `g_root` 就是一个 `struct inode *`
- `fs_open()` 返回给调用者的是 `struct inode *`
- `fs_lookup_path()` 返回的是 `struct inode *`
- `fs_mkdir()` 也返回 `struct inode *`

这说明：

- 文件系统对上层暴露的是运行时 inode
- 而不是 `dinode`

### 6.5 生命周期

`struct inode` 主要活在堆中：

- `inode_alloc()` 通过 `heap_malloc()` 分配
- 返回给调用者使用
- `fs_close()` 中引用计数减到 0 后释放

根目录 `g_root` 则在挂载时创建，在卸载时释放。

### 6.6 内存布局估算

若 `sizeof(struct dinode) = 40`，则在 32 位 ABI 下通常为：

```text
offset 0  : uint32_t ino
offset 4  : struct dinode din
offset 44 : uint16_t refcnt
offset 46 : padding 2 bytes
```

总大小约：

```text
4 + 40 + 2 + 2(padding) = 48 bytes
```

### 6.7 与 `dinode` 的关系

这两者关系必须明确：

- `dinode`：持久化格式
- `inode`：运行时对象

可以理解成：

```text
inode = dinode + runtime metadata
```

---

## 7. `struct dirent`

定义位置：

- [fs.h:53](../../MY_LTTIT/fs/include/fs.h)

定义如下：

```c
struct dirent {
    uint8_t type;
    uint32_t ino;
    char name[NAME_MAX];
};
```

其中：

- `NAME_MAX = 32`

### 7.1 核心作用

`dirent` 是目录项，负责把“名字”映射到“inode 编号”。

这意味着：

- inode 决定对象本体
- dirent 决定对象在目录里叫什么名字

文件系统路径查找，本质上就是不断在目录块中查找 `dirent`。

### 7.2 每个字段的意义

- `type`
  - 条目类型
  - `FILE_TYPE_REG` 表示普通文件
  - `FILE_TYPE_DIR` 表示目录

- `ino`
  - 指向的 inode 编号
  - 最终对应 `DInodeArray[ino]`

- `name[32]`
  - 文件名或目录名
  - 不包含父目录路径，只是当前层级名字

### 7.3 为什么目录项必须同时有 `name` 和 `ino`

因为目录解析的核心就是：

```text
名字 -> inode 编号 -> inode 内容
```

没有 `name`，用户无法通过路径访问。  
没有 `ino`，名字无法映射到真实对象。

### 7.4 目录块如何使用 `dirent`

当前实现中，一个目录块里不是原始字符流，而是一整块 `dirent` 数组。

当系统执行：

- `dir_is_exist()`
- `dir_lookup()`
- `dir_add_entry()`
- `fs_readdir()`

本质上都是先把目录块读入 `ents[]`，再遍历 `dirent` 数组。

### 7.5 空目录项如何表示

当前实现中空目录项靠：

```c
ents[i].name[0] == 0xFF
```

来判断。

因此：

- 新目录块初始化时会整体填充 `0xFF`
- 后续只要发现名字首字节是 `0xFF`，就认为该槽位未使用

### 7.6 内存布局估算

在 32 位 ABI 下，通常布局为：

```text
offset 0  : uint8_t type
offset 1  : padding 3 bytes
offset 4  : uint32_t ino
offset 8  : char name[32]
```

总大小约：

```text
1 + 3(padding) + 4 + 32 = 40 bytes
```

### 7.7 一个目录能装多少 `dirent`

代码中：

```c
DIR_COUNT_MAX = FS_BLOCK_SIZE / sizeof(struct dirent)
```

若 `sizeof(struct dirent) = 40`，则：

```text
DIR_COUNT_MAX = 1024 / 40 = 25
```

也就是说：

- 一个目录块最多装 25 个目录项
- 当前目录只使用 `direct[0]`，因此单目录最多约 25 个条目

### 7.8 全局目录缓冲 `ents[]`

`fs.c` 中有：

```c
static struct dirent ents[DIR_COUNT_MAX];
```

这就是目录 I/O 缓冲区。

若 `DIR_COUNT_MAX = 25`，则 RAM 占用约：

```text
25 * 40 = 1000 bytes
```

它不是持久结构，而是运行时临时工作区。

---

## 8. `struct fs_blkdev`

定义位置：

- [fs.h:59](../../MY_LTTIT/fs/include/fs.h)

定义如下：

```c
struct fs_blkdev {
    uint32_t block_size;
    uint32_t block_count;
    uint32_t prog_size;
    uint32_t read_size;
    void *ctx;

    int (*read)(void *ctx, uint32_t blk, uint32_t off, void *buf, uint32_t len);
    int (*write)(void *ctx, uint32_t blk, uint32_t off, const void *buf, uint32_t len);
    int (*erase)(void *ctx, uint32_t blk);
    int (*sync)(void *ctx);
};
```

### 8.1 核心作用

`fs_blkdev` 是文件系统和底层存储之间的桥梁。

它负责把“文件系统想访问块设备”的需求抽象成一组统一接口。

这样 `fs.c` 可以完全不关心底层是：

- SRAM 模拟盘
- SPI Flash
- QSPI Flash
- EEPROM

只要底层实现了这些函数指针，文件系统主体就能工作。

### 8.2 每个字段的意义

- `block_size`
  - 每块大小

- `block_count`
  - 总块数

- `prog_size`
  - 最小写粒度

- `read_size`
  - 最小读粒度

- `ctx`
  - 底层设备上下文
  - 具体类型由端口层决定

- `read`
  - 从某块某偏移读取数据

- `write`
  - 向某块某偏移写数据

- `erase`
  - 擦除整个块

- `sync`
  - 将缓存或状态同步到底层设备

### 8.3 生命周期

在 `fs_port_init()` 中初始化 `fs_dev`：

- 填好 `ctx`
- 绑定函数指针
- 填好块参数

然后：

```c
g_bdev = &fs_dev;
```

挂载后 `fs.c` 就统一通过 `g_bdev` 操作底层。

### 8.4 为什么要把 `ctx` 和函数指针放在一起

这是典型的面向接口设计：

- `ctx` 保存具体设备状态
- 函数指针保存具体操作方法

两者合起来就构成一个“设备对象”。

### 8.5 内存布局说明

在 STM32H750 这类 32 位 MCU 上，通常可粗略估算：

- 4 个 `uint32_t` = 16 bytes
- `void *ctx` = 4 bytes
- 4 个函数指针 = 16 bytes

总计约：

```text
36 bytes
```

注意：

- 如果在 64 位主机环境下编译，指针和函数指针大小会不同
- 因此 `sizeof(struct fs_blkdev)` 依赖 ABI

---

## 9. `FsRamCtx`

定义位置：

- [fs_port.c:5](../../MY_LTTIT/fs/source/fs_port.c)

定义如下：

```c
typedef struct {
    uint8_t storage[FS_BLOCK_COUNT][FS_BLOCK_SIZE];
} FsRamCtx;
```

### 9.1 核心作用

这是端口层私有结构，用来模拟一个真正的块设备。

对文件系统而言，它就像一块“磁盘”。  
对当前工程而言，它其实只是一个大数组。

### 9.2 字段意义

- `storage[block][offset]`
  - 第一个下标表示块号
  - 第二个下标表示块内偏移

例如：

```text
storage[0]  -> superblock 所在块
storage[1]  -> inode bitmap 所在块
storage[2]  -> block bitmap 所在块
storage[3]  -> dinode array 所在块
storage[4+] -> 数据块 / 目录块
```

### 9.3 生命周期

- 全局静态对象 `g_fs_ram`
- 在程序启动后一直存在
- `fs_port_init()` 中会把所有块初始化为 `0xFF`

### 9.4 内存占用

其总大小非常直接：

```text
FS_BLOCK_COUNT * FS_BLOCK_SIZE = 32 * 1024 = 32768 bytes
```

这就是当前文件系统底层“磁盘”的全部容量。

### 9.5 为什么适合教学和调试

因为它有几个优点：

- 简单，读写就是 `memcpy`
- 不需要真实 Flash 驱动
- 便于验证文件系统逻辑
- 能完整模拟“按块访问”的行为

缺点也很明显：

- 不持久
- 掉电即丢

---

## 10. `fs.c` 中的关键全局数据区

虽然它们不是结构体，但要讲清内存分布，必须一起说明。

定义位置：

- [fs.c:7-23](../../MY_LTTIT/fs/source/fs.c)

### 10.1 `struct fs_blkdev *g_bdev`

- 当前挂载的块设备指针
- 文件系统所有块操作都通过它完成

### 10.2 `struct inode *g_root`

- 根目录的运行时 inode
- 挂载时从 `DInodeArray[0]` 恢复

### 10.3 `static uint32_t BlockBitmap[BLOCK_BITMAP_COUNT]`

根据：

```c
BLOCK_BITMAP_COUNT = FS_BLOCK_COUNT / 32
```

当前配置下：

```text
32 / 32 = 1
```

所以它实际上只有：

```text
1 * 4 = 4 bytes
```

这 32 个 bit 正好对应 32 个 block。

### 10.4 `static uint32_t InodeBitmap[INODE_BITMAP_WORDS]`

若 `DINODE_COUNT = 25`，则：

```c
INODE_BITMAP_WORDS = ((25 - 1) / 32) + 1 = 1
```

因此：

```text
InodeBitmap 占 4 bytes
```

它最多可表示 32 个 inode 状态，当前实际只用到前 25 个。

### 10.5 `static struct dinode DInodeArray[DINODE_COUNT]`

若 `DINODE_COUNT = 25` 且 `sizeof(struct dinode)=40`，则：

```text
占用约 1000 bytes
```

这是内存中的“磁盘 inode 表镜像”。

### 10.6 `static struct dirent ents[DIR_COUNT_MAX]`

若 `DIR_COUNT_MAX = 25` 且 `sizeof(struct dirent)=40`，则：

```text
占用约 1000 bytes
```

这是目录操作的临时缓冲区。

### 10.7 `path_copy`, `parent_path`, `filename`

每个长度：

```text
PATH_LEN_MAX = 64
```

因此共占：

```text
64 * 3 = 192 bytes
```

用途分别是：

- `path_copy`
  - `fs_mkdir()` 路径分词工作区

- `parent_path`
  - `fs_open()` 中保存父目录路径

- `filename`
  - `fs_open()` 中保存目标文件名

### 10.8 这些全局数据的设计含义

当前实现采用了很典型的“单实例、非重入”文件系统风格：

- 元数据表全局唯一
- 工作缓冲区全局唯一
- 根 inode 全局唯一

这简化了实现，但意味着：

- 不支持并发访问
- 不支持可重入调用

---

## 11. 从内存分布角度看，整个文件系统占了哪些 RAM

这里只统计文件系统模块显式可见的重要 RAM 占用，不包含 `heap` 管理器本身和调用栈。

### 11.1 端口层 RAM 模拟盘

- `g_fs_ram`：32768 bytes

### 11.2 文件系统核心元数据缓存

- `BlockBitmap`：4 bytes
- `InodeBitmap`：4 bytes
- `DInodeArray`：约 1000 bytes
- `ents`：约 1000 bytes
- `path_copy`：64 bytes
- `parent_path`：64 bytes
- `filename`：64 bytes
- `g_bdev` 指针：4 bytes
- `g_root` 指针：4 bytes

### 11.3 固定静态 RAM 粗略总计

大致可估算为：

```text
32768 + 4 + 4 + 1000 + 1000 + 64 + 64 + 64 + 4 + 4
= 34976 bytes
```

也就是约：

```text
34.2 KB
```

这还不包括：

- `g_root` 所指向的堆对象
- 打开文件时分配的其它 `struct inode`
- `fs_write()` 中分配的 `block_cache`

### 11.4 运行时动态内存

运行时还会通过 `heap_malloc()` 动态申请：

- `struct inode` 对象，约 48 bytes 每个
- `fs_write()` 的 `block_cache`，大小 `FS_BLOCK_SIZE = 1024 bytes`

所以执行写文件时，瞬时还会额外占用至少 1 KB 缓冲。

---

## 12. 从块设备分布角度看，32 KB 是怎么被切开的

基于当前实现，可把底层 32 KB 近似画成：

```text
block 0   1024B : superblock（实际只用前 24B）
block 1   1024B : InodeBitmap（实际只用前 4B）
block 2   1024B : BlockBitmap（实际只用前 4B）
block 3   1024B : DInodeArray（实际约用前 1000B）
block 4   1024B : 根目录目录块
block 5+  1024B : 文件数据块 / 其他目录块
...
block 31  1024B
```

这里能看出一个很明显的特点：

- 结构简单
- 但空间利用率不高

例如：

- block 1 只用了 4 字节
- block 2 只用了 4 字节
- block 3 只用了约 1000 字节

这正是教学型简化实现的典型特征：优先降低实现复杂度，而不是追求极致空间效率。

---

## 13. 这些结构体之间的关系图

可以把它们的关系概括成下面这条链：

```text
路径字符串
    ->
dirent.name
    ->
dirent.ino
    ->
inode.ino
    ->
inode.din
    ->
dinode.direct[]
    ->
块设备 block
```

再从分层角度看：

```text
shell / fs API
    ->
struct inode
    ->
DInodeArray[] 中的 struct dinode
    ->
struct dirent 构成的目录块
    ->
struct fs_blkdev
    ->
FsRamCtx.storage[][]
```

这张关系链说明：

- `inode` 是运行时入口
- `dinode` 是持久化本体
- `dirent` 负责命名空间
- `fs_blkdev` 负责访问底层
- `FsRamCtx` 是当前具体底层实现

---

## 14. 每个结构体最关键的一句话总结

- `struct superblock`
  - 负责描述整个文件系统布局，是挂载入口。

- `struct dinode`
  - 负责描述一个文件或目录的持久化元数据，是对象本体。

- `struct inode`
  - 负责承载运行时 inode 状态，是上层 API 使用的文件对象。

- `struct dirent`
  - 负责把名字映射到 inode 编号，是路径查找的核心单元。

- `struct fs_blkdev`
  - 负责抽象底层块设备，是文件系统与存储介质之间的接口层。

- `FsRamCtx`
  - 负责模拟真实块设备，是当前工程中的 RAM 盘实现。

---

## 15. 一句话总结

当前工程中的文件系统结构设计，本质上是用 `superblock` 管全局布局、用 `dinode` 管文件本体、用 `inode` 管运行时对象、用 `dirent` 管目录命名空间、用 `fs_blkdev` 隔离底层设备，并通过 `FsRamCtx` 提供一个 32 KB 的 RAM 模拟块设备，再配合位图和全局元数据缓存形成完整可运行的最小文件系统。
