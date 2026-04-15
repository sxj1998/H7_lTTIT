# FS 关键结构体、关键函数与完整案例总解

本文按三个层次说明当前工程中的文件系统：

1. 关键结构体
2. 关键函数
3. 完整案例

分析基于当前工程中的实现：

- [fs.h](../../MY_LTTIT/fs/include/fs.h)
- [fs.c](../../MY_LTTIT/fs/source/fs.c)
- [fs_port.h](../../MY_LTTIT/fs/include/fs_port.h)
- [fs_port.c](../../MY_LTTIT/fs/source/fs_port.c)
- [shell.c](../../MY_LTTIT/shell/source/shell.c)

---

## 1. FS 的整体视角

这个 FS 的核心特征是：

- 底层存储不是 Flash，而是 `fs_port.c` 中的 RAM Disk
- 磁盘上的元数据主要放在前 4 个 block
- 挂载后，位图和 inode 表会整体读到 RAM 中缓存
- 运行时对文件和目录的修改，先改 RAM 中的结构，再在 `fs_close()` 或 `fs_sync()` 时刷回块设备

当前块布局是：

```text
blk0  = superblock
blk1  = inode bitmap
blk2  = block bitmap
blk3  = dinode array
blk4+ = 数据块 / 目录块
```

---

## 2. 关键结构体

### 2.1 `struct superblock`

定义位置：

- [fs.h](../../MY_LTTIT/fs/include/fs.h)

作用：

- 描述整个文件系统的全局布局
- 存在于磁盘 `blk0`
- 挂载时从 `blk0` 读入到局部变量 `sb`

字段说明：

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

字段含义：

- `magic`
  - 文件系统魔数
  - 用来判断块设备上是否已经存在一个合法 FS
  - 当前值固定为 `0x12345678`
- `block_size`
  - 单个块大小
  - 当前为 `1024`
- `total_blocks`
  - 块总数
  - 当前为 `32`
- `inode_start`
  - inode 元数据起始块
  - 当前为 `1`
- `data_start`
  - 数据区起始块
  - 当前为 `4`
- `inode_count`
  - 当前 FS 可容纳的 `dinode` 数量
  - 当前为 `25`

它在什么时候变化：

- `fs_format()` 中被初始化
- `fs_mount()` 中被读出验证
- 正常运行中通常不再变化

当前稳定值：

```text
magic       = 0x12345678
block_size  = 1024
total_blocks= 32
inode_start = 1
data_start  = 4
inode_count = 25
```

---

### 2.2 `struct dinode`

作用：

- 表示“落盘 inode”
- 是磁盘上的真实 inode 结构
- 所有文件和目录最终都靠它记录元数据
- 整个 `DInodeArray[]` 会刷回 `blk3`

定义：

```c
struct dinode {
    uint16_t mode;
    uint32_t size;
    uint32_t direct[NDIRECT];
};
```

字段含义：

- `mode`
  - 文件类型
  - `S_IFDIR` 表示目录
  - `S_IFREG` 表示普通文件
- `size`
  - 文件大小
  - 对目录来说当前实现里通常固定为一个块大小 `1024`
- `direct[8]`
  - 直接块数组
  - `direct[i]` 记录第 `i` 个数据块编号
  - 未分配时为 `0xFFFFFFFF`

它在什么时候变化：

- `fs_format()`
  - 根目录 `inode[0]` 初始化
- `fs_mkdir()`
  - 新建目录时，初始化一个新的 `dinode`
- `fs_open()`
  - 新建文件时，初始化一个新的 `dinode`
- `fs_write()`
  - 写文件时，可能更新：
    - `size`
    - `direct[]`

典型变化：

```text
创建目录:
  mode      = S_IFDIR
  size      = 1024
  direct[0] = 新分配目录块

创建文件:
  mode      = S_IFREG
  size      = 0
  direct[0] = 新分配数据块

写文件:
  size      = 实际写入后的长度
  direct[i] = 如需要新块则被填入
```

---

### 2.3 `struct inode`

作用：

- 表示“运行时 inode 句柄”
- 不是磁盘格式，而是 RAM 中供函数操作的对象
- `g_root` 和 `fs_open()` 返回的 `inode*` 都属于这一类

定义：

```c
struct inode {
    uint32_t ino;
    struct dinode din;
    uint16_t refcnt;
};
```

字段含义：

- `ino`
  - inode 编号
  - 对应 `DInodeArray[ino]`
- `din`
  - 该 inode 当前的元数据副本
- `refcnt`
  - 引用计数
  - `fs_close()` 会递减它

它在什么时候变化：

- `inode_alloc()`
  - 创建新磁盘 inode 时，同时构造一个运行时 inode
- `inode_open_existing()`
  - 打开已有 inode 时，创建运行时句柄
- `fs_write()`
  - 修改 `inode->din.size` / `inode->din.direct[]`
- `fs_close()`
  - `refcnt--`

注意：

- `struct inode` 是运行时对象
- `struct dinode` 是落盘对象
- 二者不能混为一谈

---

### 2.4 `struct dirent`

作用：

- 目录项
- 表示“名字 -> inode 编号”的映射
- 某个目录块里实际存的是多个 `dirent`

定义：

```c
struct dirent {
    uint8_t type;
    uint32_t ino;
    char name[NAME_MAX];
};
```

字段含义：

- `type`
  - 类型
  - `FILE_TYPE_DIR` 或 `FILE_TYPE_REG`
- `ino`
  - 指向的 inode 编号
- `name`
  - 文件名或目录名

它在什么时候变化：

- `dir_add_entry()`
  - 向目录中增加一个新名字时
- `fs_mkdir()`
  - 新建目录后，会把目录名挂入父目录
- `fs_open()`
  - 新建文件后，会把文件名挂入父目录

典型例子：

```text
/demo 目录块中的一个 dirent:
  type = FILE_TYPE_REG
  ino  = 2
  name = "run1.txt"
```

---

### 2.5 `struct fs_blkdev`

作用：

- 把底层存储抽象成统一块设备接口
- FS 核心层并不知道底下是 RAM、Flash 还是别的设备
- 只通过这个结构体访问底层块设备

定义：

```c
struct fs_blkdev {
    uint32_t block_size;
    uint32_t block_count;
    uint32_t prog_size;
    uint32_t read_size;
    void *ctx;

    int (*read)(...);
    int (*write)(...);
    int (*erase)(...);
    int (*sync)(...);
};
```

字段含义：

- `block_size`
  - 块大小
- `block_count`
  - 块总数
- `prog_size`
  - 最小编程粒度
- `read_size`
  - 最小读取粒度
- `ctx`
  - 指向底层设备上下文，这里是 `g_fs_ram`
- `read/write/erase/sync`
  - 底层块操作函数

它在什么时候变化：

- `fs_port_init()` 中一次性初始化
- 初始化后通常保持不变

---

### 2.6 `FsRamCtx`

作用：

- 当前工程里的“磁盘本体”
- 真正存储所有块内容的 RAM 数组

定义：

```c
typedef struct {
    uint8_t storage[FS_BLOCK_COUNT][FS_BLOCK_SIZE];
} FsRamCtx;
```

字段含义：

- `storage[block][offset]`
  - 第 `block` 个块中的第 `offset` 个字节

它在什么时候变化：

- `fs_port_init()`
  - 整体填充为 `0xFF`
- `fs_bd_write()`
  - 写块内容
- `fs_bd_erase()`
  - 擦除一个块，整块变成 `0xFF`

---

## 3. 关键运行时全局对象

这些对象虽然不是对外结构体定义，但它们是 FS 真正的核心状态。

### 3.1 `g_bdev`

- 类型：`struct fs_blkdev *`
- 含义：当前挂载使用的块设备
- 在 `fs_mount()` 和 `fs_port_init()` 后有效

变化时机：

- `fs_port_init()` 设置为 `&fs_dev`
- `fs_unmount()` 置空

### 3.2 `g_root`

- 类型：`struct inode *`
- 含义：根目录的运行时 inode

变化时机：

- `fs_format()` 首次创建根目录
- `fs_mount()` 挂载时恢复根目录句柄
- `fs_unmount()` 释放

### 3.3 `BlockBitmap[]`

- 含义：记录块是否被占用
- 某一 bit 为 `0` 表示已用
- 某一 bit 为 `1` 表示空闲

变化时机：

- `fs_format()` 初始化
- `block_alloc()` 分配新块时修改
- `fs_close()` / `fs_sync()` 刷回 `blk2`

### 3.4 `InodeBitmap[]`

- 含义：记录 inode 是否被占用
- bit 规则与 `BlockBitmap` 相同

变化时机：

- `fs_format()` 初始化
- `inode_alloc()` 分配新 inode 时修改
- `fs_close()` / `fs_sync()` 刷回 `blk1`

### 3.5 `DInodeArray[]`

- 含义：磁盘 inode 表的 RAM 缓存
- 所有文件、目录的最终元数据都在这里

变化时机：

- `fs_mount()` 从 `blk3` 读入
- `fs_format()` 初始化根 inode
- `fs_mkdir()` / `fs_open()` / `fs_write()` 修改
- `fs_close()` / `fs_sync()` 刷回 `blk3`

---

## 4. 关键函数

下面按功能链路来讲。

### 4.1 `fs_port_init()`

作用：

- 初始化 RAM Disk
- 初始化 `fs_dev`
- 把 `g_bdev` 指向这个块设备

关键结构变化：

```text
g_fs_ram.storage[*][*] = 0xFF
fs_dev.ctx             = &g_fs_ram
fs_dev.read/write/...  = fs_bd_xxx
g_bdev                 = &fs_dev
```

---

### 4.2 `fs_mount(struct superblock *sb, struct fs_blkdev *bdev)`

作用：

- 从块设备读出整个 FS 的元数据缓存
- 建立根目录运行时句柄

关键结构变化：

```text
g_bdev       = bdev
*sb          <- blk0
InodeBitmap  <- blk1
BlockBitmap  <- blk2
DInodeArray  <- blk3
g_root       <- DInodeArray[0]
```

失败条件：

- 读块失败
- `sb->magic` 不正确

---

### 4.3 `fs_format(struct superblock *sb)`

作用：

- 初始化一个全新的空文件系统

关键结构变化：

```text
BlockBitmap     = 全空闲
InodeBitmap     = 全空闲
DInodeArray     = 全 0xFF

sb.magic        = 0x12345678
sb.block_size   = 1024
sb.total_blocks = 32
sb.inode_start  = 1
sb.data_start   = 4
sb.inode_count  = 25

保留块: 0,1,2,3
创建 root inode[0]
为 root 分配目录块 blk4
把初始元数据写回 blk0~blk3
```

---

### 4.4 `block_alloc()`

作用：

- 从 `BlockBitmap` 中找一个空闲块并标记为已用

关键结构变化：

```text
BlockBitmap 某个 bit: 1 -> 0
返回块号
```

调用场景：

- 创建目录块
- 创建文件首块
- 将来扩展多块文件时继续分配新块

---

### 4.5 `inode_alloc()`

作用：

- 分配一个新的磁盘 inode
- 同时返回一个运行时 inode 句柄

关键结构变化：

```text
InodeBitmap 某个 bit: 1 -> 0
返回 inode 编号
返回 struct inode*
```

调用场景：

- `fs_format()` 创建根目录
- `fs_mkdir()` 创建新目录
- `fs_open()` 创建新文件

---

### 4.6 `inode_open_existing()`

作用：

- 为一个已存在 inode 创建运行时句柄
- 只开句柄，不分配新 inode

关键结构变化：

```text
heap_malloc(struct inode)
ino      = 现有 inode 编号
din      = DInodeArray[ino]
refcnt   = 1

InodeBitmap 不变化
```

调用场景：

- `fs_lookup_path()`
- `fs_mkdir()` 中“目录已经存在”的分支

这是本轮修复的关键点之一。

---

### 4.7 `fs_mkdir(const char *path, struct inode **ino)`

作用：

- 逐级确保目录存在
- 不存在则创建，存在则打开已有目录句柄

关键结构变化：

目录不存在时：

```text
inode_alloc()         -> 新目录 inode
block_alloc()         -> 新目录块
DInodeArray[new]      -> 填入 mode/size/direct[0]
dir_add_entry(parent) -> 在父目录挂接目录项
```

目录已存在时：

```text
inode_open_existing() -> 只返回运行时句柄
```

---

### 4.8 `fs_open(const char *path, int flags, struct inode **out)`

作用：

- 打开文件
- 如果指定 `O_CREAT` 且文件不存在，则创建文件

关键结构变化：

文件已存在时：

```text
找到 dirent
heap_malloc 一个运行时 inode
从 DInodeArray 恢复 din
```

文件不存在且允许创建时：

```text
fs_mkdir(parent_path) -> 确保父目录存在
inode_alloc()         -> 新文件 inode
block_alloc()         -> 文件首块
DInodeArray[new]      -> mode=S_IFREG, size=0, direct[0]=blk
dir_add_entry(parent) -> 在父目录增加文件名映射
```

---

### 4.9 `fs_write(struct inode *inode, uint32_t off, const void *buf, uint32_t len)`

作用：

- 把数据写入文件
- 必要时为文件分配新块

关键结构变化：

已有块时：

```text
读出该块到 block_cache
修改 block_cache
擦除块
写回块
```

缺少块时：

```text
block_alloc()              -> 分配新块
inode->din.direct[i]       -> 指向新块
块内容初始化后写回
```

写完后：

```text
inode->din.size            -> 更新为新文件大小
DInodeArray[inode->ino]    -> 同步为最新 din
```

---

### 4.10 `fs_close(struct inode *inode)`

作用：

- 关闭运行时 inode
- 把关键元数据块刷回块设备

关键结构变化：

```text
inode->refcnt--
refcnt == 0 时释放 heap 对象

blk1 <- InodeBitmap
blk2 <- BlockBitmap
blk3 <- DInodeArray
```

注意：

- `fs_close()` 是当前实现里非常关键的“元数据落盘点”

---

## 5. 函数与结构体成员变化对照表

```text
fs_port_init()
  改变:
    g_bdev
    fs_dev
    g_fs_ram.storage

fs_mount()
  改变:
    g_bdev
    g_root
    InodeBitmap
    BlockBitmap
    DInodeArray
    sb

fs_format()
  改变:
    sb
    InodeBitmap
    BlockBitmap
    DInodeArray
    g_root
    blk0~blk4

fs_mkdir()
  可能改变:
    InodeBitmap
    BlockBitmap
    DInodeArray
    父目录块内容

fs_open()
  可能改变:
    InodeBitmap
    BlockBitmap
    DInodeArray
    父目录块内容
    out->din

fs_write()
  改变:
    inode->din.size
    inode->din.direct[]
    DInodeArray[inode->ino]
    对应数据块内容

fs_close()
  改变:
    inode->refcnt
    blk1
    blk2
    blk3
```

---

## 6. 完整案例

这里用你已经实际验证过的案例：

```text
fsdemo
```

它对应的目标文件是：

```text
/demo/run1.txt
```

写入内容是：

```text
"fsdemo payload #1"
```

---

## 7. 完整案例的状态演化

### 7.1 初始状态

```text
superblock:
  magic       = 0x12345678
  block_size  = 1024
  total_blocks= 32
  inode_start = 1
  data_start  = 4
  inode_count = 25

inode bitmap = 0xFFFFFFFE
  used inode  = 0

block bitmap = 0xFFFFFFE0
  used block  = 0, 1, 2, 3, 4

dinode array:
  inode[0] = root dir         size=1024 direct[0]=4
```

### 7.2 `fs_open()` 之后

```text
inode bitmap = 0xFFFFFFF8
  used inode  = 0, 1, 2

block bitmap = 0xFFFFFF80
  used block  = 0, 1, 2, 3, 4, 5, 6

dinode array:
  inode[0] = root dir         size=1024 direct[0]=4
  inode[1] = /demo dir        size=1024 direct[0]=5
  inode[2] = run1.txt         size=0    direct[0]=6
```

### 7.3 `fs_write()` 之后

```text
superblock:
  magic       = 0x12345678
  block_size  = 1024
  total_blocks= 32
  inode_start = 1
  data_start  = 4
  inode_count = 25

inode bitmap = 0xFFFFFFF8
  used inode  = 0, 1, 2

block bitmap = 0xFFFFFF80
  used block  = 0, 1, 2, 3, 4, 5, 6

dinode array:
  inode[0] = root dir         size=1024 direct[0]=4
  inode[1] = /demo dir        size=1024 direct[0]=5
  inode[2] = run1.txt         size=17   direct[0]=6

blk5 目录项:
  name = "run1.txt"
  ino  = 2
  type = FILE_TYPE_REG

blk6 文件数据:
  "fsdemo payload #1"
```

### 7.4 `fs_close()` 之后

```text
状态保持不变，只是元数据被刷回 blk1 / blk2 / blk3
```

---

## 8. 完整案例字符示意图

```text
+--------------------------------------------------------------------------------------------------+
|                                  案例: 创建并写入 /demo/run1.txt                                |
+--------------------------------------------------------------------------------------------------+

  shell: fsdemo
       |
       v
  fs_open("/demo/run1.txt", O_CREAT | O_RDWR | O_EXCL)
       |
       +--> split_path()
       |      parent = "/demo"
       |      name   = "run1.txt"
       |
       +--> fs_mkdir("/demo")
       |      |
       |      +--> inode_alloc() -> inode[1]
       |      +--> block_alloc() -> blk5
       |      +--> dir_add_entry(root, "demo", 1, DIR)
       |
       +--> inode_alloc() -> inode[2]
       +--> block_alloc() -> blk6
       +--> dir_add_entry(/demo, "run1.txt", 2, REG)
       |
       v
  fs_write(inode[2], 0, "fsdemo payload #1", 17)
       |
       +--> blk6 写入 "fsdemo payload #1"
       +--> inode[2].size = 17
       +--> DInodeArray[2] 同步更新
       |
       v
  fs_close(inode[2])
       |
       +--> blk1 <- InodeBitmap
       +--> blk2 <- BlockBitmap
       +--> blk3 <- DInodeArray
       |
       v
  稳定结果:

    superblock:
      magic       = 0x12345678
      block_size  = 1024
      total_blocks= 32
      inode_start = 1
      data_start  = 4
      inode_count = 25

    inode bitmap = 0xFFFFFFF8
      used inode  = 0, 1, 2

    block bitmap = 0xFFFFFF80
      used block  = 0, 1, 2, 3, 4, 5, 6

    dinode array:
      inode[0] = root dir         size=1024 direct[0]=4
      inode[1] = /demo dir        size=1024 direct[0]=5
      inode[2] = run1.txt         size=17   direct[0]=6

    blk5 目录项:
      name = "run1.txt"
      ino  = 2
      type = FILE_TYPE_REG

    blk6 文件数据:
      "fsdemo payload #1"
```

---

## 9. 最后总结

这个 FS 可以用一句话概括：

- `superblock` 描述整体布局
- `InodeBitmap` 和 `BlockBitmap` 负责资源分配
- `DInodeArray` 保存所有文件和目录的真实元数据
- `dirent` 负责把名字映射到 inode
- `fs_open()` 负责创建文件骨架
- `fs_write()` 负责写文件数据并更新 inode 大小
- `fs_close()` 负责把元数据刷回块设备

如果继续往下分析，最值得继续拆开的就是：

1. `fs_open()` 内部的完整逐行变化
2. `fs_write()` 跨块写入时 `direct[1]` 如何分配
3. `dirent / dinode / block bitmap` 三者如何在 `fsblk` 原始输出里一一对应
