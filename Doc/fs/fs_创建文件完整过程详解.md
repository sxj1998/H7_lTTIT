# FS 创建文件完整过程详解

## 1. 文档目标

本文档结合当前工程源码，详细说明“创建一个文件”时系统内部到底发生了什么。

这里的“创建文件”以最典型的调用为例：

```c
fs_open("/dir1/test.txt", O_CREAT | O_RDWR, &ino);
```

或者从 shell 入口看，对应命令是：

```text
touch /dir1/test.txt
```

本文重点解释：

- 从 shell 到 `fs_open()` 的完整调用链路。
- 每一步涉及哪些函数。
- 每一步哪些变量发生变化。
- inode、dirent、位图、目录块、`DInodeArray` 在过程中的状态如何变化。
- 文件“被创建出来”到底意味着哪几个动作已经完成。

---

## 2. 先明确：创建一个文件，本质上要完成什么

从文件系统原理看，“创建文件”不是只做一件事，而是至少要同时完成下面四件事：

1. 选择一个空闲 inode 编号。
2. 初始化这个 inode，让它表示一个普通文件。
3. 让父目录中出现一个目录项，把文件名映射到该 inode。
4. 如有需要，为文件分配首个数据块。

如果只做前两步，不把它挂进父目录，这个文件就无法通过路径访问。  
如果只在目录里写了名字，但没有 inode，这个文件也不完整。

所以当前工程中的“创建成功”实际上意味着：

- 已经分配 inode
- 已经更新内存中的 `DInodeArray`
- 已经把目录项写入父目录的数据块
- 后续在 `fs_close()` 时把元数据块刷回块设备

---

## 3. 相关源码位置

本次分析涉及的关键代码：

- shell 入口：[MY_LTTIT/shell/source/shell.c](../../MY_LTTIT/shell/source/shell.c)
- 文件系统接口定义：[MY_LTTIT/fs/include/fs.h](../../MY_LTTIT/fs/include/fs.h)
- 文件系统主体实现：[MY_LTTIT/fs/source/fs.c](../../MY_LTTIT/fs/source/fs.c)

重点函数：

- `cmd_touch()`
- `make_abs_path()`
- `fs_open()`
- `split_path()`
- `fs_mkdir()`
- `dir_is_exist()`
- `inode_alloc()`
- `block_alloc()`
- `dir_add_entry()`
- `fs_close()`

---

## 3.1 创建文件之前，系统必须先完成哪些初始化

`touch /dir1/test.txt` 这条链路并不是开机后立刻就能工作。  
在它之前，文件系统必须先完成一次完整的初始化和挂载。

在 [main.c](../../MY_LTTIT/Src/main.c) 中，相关启动顺序是：

```c
fs_port_init();
fs_port_mount(&fs_sb);
```

也就是说，创建文件之前，系统至少已经完成了两层初始化：

1. 端口层初始化：把底层块设备对象搭起来。
2. 文件系统挂载：把块设备中的文件系统结构恢复到 RAM。

如果块设备里还没有合法文件系统，还会额外经过一次格式化。

完整启动时序可以概括为：

```text
main
    ->
fs_port_init()
    ->
准备 RAM 模拟盘和块设备对象 fs_dev
    ->
fs_port_mount(&fs_sb)
    ->
fs_mount()
    ->
如果失败，则 fs_format()
    ->
再次 fs_mount()
    ->
g_bdev / g_root / Bitmap / DInodeArray 就绪
```

所以本文后面所有“创建文件”的动作，都是建立在这套初始化已经完成的前提之上的。

---

## 3.2 第 0 步：`fs_port_init()` 如何建立底层块设备

源码位置：

- [fs_port.c](../../MY_LTTIT/fs/source/fs_port.c)

### 3.2.1 端口层里的关键对象

`fs_port.c` 中有两个最关键的静态对象：

```c
static FsRamCtx g_fs_ram;
static struct fs_blkdev fs_dev;
```

其中：

- `g_fs_ram` 是真正存放“磁盘内容”的 RAM 数组
- `fs_dev` 是文件系统可见的块设备抽象对象

`FsRamCtx` 的定义是：

```c
typedef struct {
    uint8_t storage[FS_BLOCK_COUNT][FS_BLOCK_SIZE];
} FsRamCtx;
```

结合配置：

- `FS_BLOCK_COUNT = 32`
- `FS_BLOCK_SIZE = 1024`

所以：

```text
g_fs_ram.storage 总大小 = 32 * 1024 = 32768 bytes
```

这 32 KB 就是当前文件系统的底层“磁盘”。

### 3.2.2 `fs_port_init()` 做了什么

`fs_port_init()` 的主要动作有两类：

1. 初始化底层存储空间
2. 初始化块设备接口对象

先看第一部分：

```c
memset(&fs_dev, 0, sizeof(fs_dev));
for (i = 0; i < FS_BLOCK_COUNT; i++) {
    memset(&g_fs_ram.storage[i][0], 0xFF, FS_BLOCK_SIZE);
}
```

执行完之后：

- `fs_dev` 的所有字段先清零
- `g_fs_ram.storage[0..31][0..1023]` 全部变成 `0xFF`

这一步的含义是：

- 整个块设备初始状态是“擦除态”
- 对当前实现来说，`0xFF` 就表示一块尚未被格式化或尚未写入的空间

### 3.2.3 `fs_dev` 的关键字段如何赋值

接着代码会设置：

```c
fs_dev.ctx = &g_fs_ram;
fs_dev.read = fs_bd_read;
fs_dev.write = fs_bd_write;
fs_dev.erase = fs_bd_erase;
fs_dev.sync = fs_bd_sync;
fs_dev.read_size = FS_READ_SIZE;
fs_dev.prog_size = FS_PROG_SIZE;
fs_dev.block_size = FS_BLOCK_SIZE;
fs_dev.block_count = FS_BLOCK_COUNT;
g_bdev = &fs_dev;
```

执行后，关键结构体值如下：

### `fs_dev`

- `ctx = &g_fs_ram`
- `read = fs_bd_read`
- `write = fs_bd_write`
- `erase = fs_bd_erase`
- `sync = fs_bd_sync`
- `read_size = 2`
- `prog_size = 2`
- `block_size = 1024`
- `block_count = 32`

### `g_bdev`

- `g_bdev = &fs_dev`

这意味着从这一刻起，`fs.c` 就已经有能力通过 `g_bdev` 去访问底层 32 KB RAM 盘。

### 3.2.4 此时的内存分布

```text
RAM
├─ g_fs_ram
│  ├─ block 00 : FF FF FF FF FF FF FF FF ...
│  ├─ block 01 : FF FF FF FF FF FF FF FF ...
│  ├─ block 02 : FF FF FF FF FF FF FF FF ...
│  ├─ ...
│  └─ block 31 : FF FF FF FF FF FF FF FF ...
├─ fs_dev
│  ├─ ctx         -> &g_fs_ram
│  ├─ read        -> fs_bd_read
│  ├─ write       -> fs_bd_write
│  ├─ erase       -> fs_bd_erase
│  ├─ sync        -> fs_bd_sync
│  ├─ block_size  = 1024
│  └─ block_count = 32
└─ fs 核心全局
   ├─ g_bdev  -> &fs_dev
   ├─ g_root  -> NULL
   ├─ BlockBitmap  = 未建立有效值
   ├─ InodeBitmap  = 未建立有效值
   └─ DInodeArray  = 未建立有效值
```

在 `fs_port_init()` 刚执行完、但 `fs_port_mount()` 还没开始之前，文件系统相关 RAM 大致是下面这个状态：

```text
端口层:
    g_fs_ram.storage[32][1024] = 全 0xFF
    fs_dev = 已填好函数指针和块参数

fs 核心层:
    g_bdev = &fs_dev
    g_root = NULL
    BlockBitmap / InodeBitmap / DInodeArray = 还未从块设备恢复
```

也就是说：

- 块设备对象已就绪
- 但文件系统本身还没挂载
- 根目录还不存在于运行时内存中

---

## 3.3 第 1 步：`fs_port_mount()` 为什么会先挂载再格式化

`fs_port_mount()` 的逻辑是：

```c
err = fs_mount(sb, &fs_dev);
if (err != 0) {
    err = fs_format(sb);
    ...
    err = fs_mount(sb, &fs_dev);
}
```

这说明它遵循的策略是：

```text
先尝试恢复旧文件系统
如果恢复失败，再创建一个新的文件系统
```

这个设计很适合当前工程，因为：

- 第一次开机时，RAM 盘全是 `0xFF`，一定挂载失败
- 系统会自动格式化
- 格式化后再重新挂载，最终得到一个可用文件系统

因此，对“第一次启动”的完整初始化来说，实际上会经历两次 `fs_mount()`：

1. 第一次 `fs_mount()`：失败
2. `fs_format()`：创建文件系统
3. 第二次 `fs_mount()`：成功

---

## 3.4 第 2 步：第一次 `fs_mount()` 失败时，关键结构体值是什么

`fs_mount()` 一开始会执行：

```c
g_bdev = bdev;
g_bdev->read(g_bdev->ctx, 0U, 0U, sb, sizeof(*sb));
```

因为此时 block 0 仍然全是 `0xFF`，所以读出来的 `superblock` 大致是：

```text
sb->magic        = 0xFFFFFFFF
sb->block_size   = 0xFFFFFFFF
sb->total_blocks = 0xFFFFFFFF
...
```

随后代码检查：

```c
if (sb->magic != 0x12345678U) {
    return -2;
}
```

因此第一次挂载失败。

### 3.4.1 失败时的状态

在这一步结束后：

- `g_bdev` 已经指向 `fs_dev`
- `sb` 中是无意义的全 `0xFF` 数据
- `g_root` 仍然没有被构造
- `BlockBitmap / InodeBitmap / DInodeArray` 也还未加载成有效内容

这一步的意义是：

- 系统确认“底层还没有合法文件系统”
- 因而进入 `fs_format()`

---

## 3.5 第 3 步：`fs_format()` 如何把一块空白 RAM 盘变成文件系统

`fs_format()` 是整个初始化过程中最关键的一步，因为它真正建立了文件系统最小可用骨架。

### 3.5.1 初始化位图和 inode 表

代码首先执行：

```c
bitmap_init(BlockBitmap, BLOCK_BITMAP_COUNT);
bitmap_init(InodeBitmap, INODE_BITMAP_WORDS);
memset(DInodeArray, 0xFF, sizeof(DInodeArray));
```

在当前配置下：

- `BLOCK_BITMAP_COUNT = FS_BLOCK_COUNT / 32 = 1`
- `DINODE_COUNT = FS_BLOCK_SIZE / sizeof(struct dinode)`
- 若按当前 32 位 ABI 估算，`sizeof(struct dinode) ≈ 40`
- 则 `DINODE_COUNT ≈ 25`
- `INODE_BITMAP_WORDS = 1`

所以此时 RAM 中大致变为：

### `BlockBitmap`

- 只有 1 个 `uint32_t`
- 初始值 `0xFFFFFFFF`
- 含义：32 个 block 全部标记为空闲

### `InodeBitmap`

- 只有 1 个 `uint32_t`
- 初始值 `0xFFFFFFFF`
- 含义：inode 编号位全部标记为空闲

### `DInodeArray`

- 整个数组全部填成 `0xFF`
- 含义：所有磁盘 inode 先处于未初始化态

### 3.5.2 填写 `superblock`

接着写入：

```c
sb->magic = 0x12345678U;
sb->block_size = g_bdev->block_size;
sb->total_blocks = g_bdev->block_count;
sb->inode_start = 1U;
sb->inode_count = sb->block_size / sizeof(struct inode);
sb->data_start = sb->inode_start + 1U;
```

所以此时 `superblock` 的关键值是：

- `magic = 0x12345678`
- `block_size = 1024`
- `total_blocks = 32`
- `inode_start = 1`
- `data_start = 2`
- `inode_count = 1024 / sizeof(struct inode)`

若按 32 位 ABI 粗略估算：

- `sizeof(struct inode) ≈ 48`
- 则 `inode_count ≈ 21`

这里要特别注意：

- `inode_count` 的计算基于 `struct inode`
- `DInodeArray` 的实际长度基于 `struct dinode`

所以这个字段和实际 inode 表容量并不是完全一致的。  
当前实现里，这个字段更多是布局描述信息，真正的 inode 表容量还是由 `DINODE_COUNT` 决定。

### 3.5.3 擦除前几个保留块

接着执行：

```c
for (i = 0; i < 8U; i++) {
    g_bdev->erase(g_bdev->ctx, i);
}
```

因此 block 0 到 block 7 都会被重置为全 `0xFF`。

这一步相当于把文件系统头部区域和前几个可能使用到的数据块清理干净。

### 3.5.4 预留元数据块

```text
block id : 31............................7 6 5 4 3 2 1 0
bit val  : 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 0 0 0 0

含义:
1 = 空闲
0 = 已占用
```

然后代码执行：

```c
for (i = 0; i < 4U; i++) {
    bitmap_set_used(BlockBitmap, i);
}
```

这表示：

- block 0 被占用：superblock
- block 1 被占用：inode bitmap
- block 2 被占用：block bitmap
- block 3 被占用：dinode array

执行后，`BlockBitmap` 的低 4 bit 都被清零，表示已占用。

如果从 bit 语义看：

- bit = 1 表示空闲
- bit = 0 表示已使用

则此时 `BlockBitmap` 大致表示：

```text
block 0..3 = used
block 4..31 = free
```

### 3.5.5 分配根目录 inode

然后执行：

```c
inode_alloc(&g_root);
g_root->din.mode = S_IFDIR;
g_root->din.size = sb->block_size;
g_root->din.direct[0] = (uint32_t)block_alloc();
DInodeArray[g_root->ino] = g_root->din;
```

这里是初始化过程中最关键的一组值变化。

#### 第一步：`inode_alloc(&g_root)`

由于 `InodeBitmap` 当前全空闲，所以会分配到第一个 inode：

- `g_root->ino = 0`
- `g_root->refcnt = 1`
- `InodeBitmap` 的 bit 0 被清零，表示 inode 0 已使用
- `g_root->din.direct[0..7]` 先被置为 `0xFFFFFFFF`

#### 第二步：把根 inode 设置成目录

执行后：

- `g_root->din.mode = S_IFDIR`
- `g_root->din.size = 1024`

这表示：

- inode 0 是根目录
- 它的目录内容块大小按一个 block 计算

#### 第三步：给根目录分配数据块

因为 block 0..3 已被预留，所以 `block_alloc()` 会拿到第一个空闲块：

- `g_root->din.direct[0] = 4`

同时：

- `BlockBitmap` 中 block 4 对应 bit 也会被清零

所以格式化后，块占用情况大致变成：

```text
block 0 = superblock
block 1 = inode bitmap
block 2 = block bitmap
block 3 = dinode array
block 4 = 根目录目录块
block 5..31 = 空闲
```

#### 第四步：同步到 `DInodeArray[0]`

执行：

```c
DInodeArray[g_root->ino] = g_root->din;
```

因为 `g_root->ino = 0`，所以：

- `DInodeArray[0]` 保存根目录的磁盘 inode

此时 `DInodeArray[0]` 的关键值大致是：

```text
mode      = S_IFDIR
size      = 1024
direct[0] = 4
direct[1..7] = 0xFFFFFFFF
```

### 3.5.6 初始化根目录块内容

后续代码：

```c
memset(ents, 0xFF, sizeof(ents));
g_bdev->erase(g_bdev->ctx, g_root->din.direct[0]);
g_bdev->write(g_bdev->ctx, g_root->din.direct[0], 0U, ents, sizeof(ents));
```

此时：

- `ents[]` 整个目录项缓冲区被填成 `0xFF`
- 然后整块写入 block 4

这意味着根目录块 block 4 的内容是：

- 一个全为空槽的 `dirent` 数组

换句话说，此时根目录已经存在，但里面没有任何文件和子目录。

### 3.5.7 格式化完成后的关键结构体值

```text
+---------+---------+---------+---------+---------+---------+-----+
| block 0 | block 1 | block 2 | block 3 | block 4 | block 5 | ... |
|   SB    | IBitmap | BBitmap | DInodes | RootDir |  Free   |     |
+---------+---------+---------+---------+---------+---------+-----+
                                                    ^
                                                    g_root->din.direct[0]
```

```text
g_root
├─ ino    = 0
├─ refcnt = 1
└─ din
   ├─ mode      = S_IFDIR
   ├─ size      = 1024
   ├─ direct[0] = 4
   └─ direct[1..7] = 0xFFFFFFFF

InodeBitmap[0] = ...11111110b
BlockBitmap[0] = ...11100000b
DInodeArray[0] = g_root->din 的磁盘镜像
```

到 `fs_format()` 结束时，RAM 中最关键的数据应理解为：

### `g_root`

```text
ino = 0
refcnt = 1
din.mode = S_IFDIR
din.size = 1024
din.direct[0] = 4
din.direct[1..7] = 0xFFFFFFFF
```

### `InodeBitmap`

```text
inode 0 = used
inode 1.. = free
```

### `BlockBitmap`

```text
block 0..4 = used
block 5..31 = free
```

### `DInodeArray[0]`

```text
根目录 inode 镜像，内容与 g_root->din 一致
```

### 底层块设备布局

```text
block 0 : superblock
block 1 : inode bitmap
block 2 : block bitmap
block 3 : dinode array
block 4 : 空根目录块
block 5..31 : 空闲
```

---

## 3.6 第 4 步：格式化结束后，为什么还要再执行一次 `fs_mount()`

`fs_port_mount()` 在格式化成功后会再次调用：

```c
fs_mount(sb, &fs_dev);
```

这么做的原因是：

- `fs_format()` 的职责是“创建文件系统”
- `fs_mount()` 的职责是“按挂载流程重新建立运行时状态”

因此第二次 `fs_mount()` 会：

1. 从 block 0 读出合法 `superblock`
2. 从 block 1 恢复 `InodeBitmap`
3. 从 block 2 恢复 `BlockBitmap`
4. 从 block 3 恢复 `DInodeArray`
5. 重新在堆上创建 `g_root`

### 3.6.1 第二次挂载成功后的关键状态

此时系统进入真正稳定的运行态：

- `g_bdev` 指向 `fs_dev`
- `g_root` 是一个合法的根目录 inode
- `BlockBitmap` 反映块使用情况
- `InodeBitmap` 反映 inode 使用情况
- `DInodeArray` 中至少 `DInodeArray[0]` 已是合法目录 inode

也就是说，创建文件前的运行时“起点状态”已经准备完成。

---

## 3.7 创建文件开始前，最终的初始化状态总结

在第一次启动、完成 `fs_port_init() + fs_port_mount()` 之后，如果还没有创建任何用户文件，系统大致处于如下状态。

### 3.7.1 RAM 中的关键对象

#### 块设备层

- `g_fs_ram.storage`：32 KB RAM 盘
- `fs_dev`：块设备接口对象
- `g_bdev = &fs_dev`

#### 文件系统核心层

- `g_root`：根目录 inode
- `BlockBitmap`：block 0..4 已用，其余空闲
- `InodeBitmap`：inode 0 已用，其余空闲
- `DInodeArray[0]`：根目录 inode
- `DInodeArray[1..]`：未使用态或尚未初始化
- `ents[]`：仅是工作缓冲，不保证长期保持某个目录内容

### 3.7.2 块设备上的内容

```text
/
└─ (空)

inode 0 (root)
└─ direct[0] -> block 4

block 4 (root dir block)
└─ dirent[0..N] = 全部空槽(0xFF)
```

```text
block 0 : 已写入 superblock
block 1 : 已写入 inode bitmap
block 2 : 已写入 block bitmap
block 3 : 已写入 dinode array
block 4 : 根目录块，内部全是空 dirent
block 5..31 : 仍然是 0xFF，空闲
```

### 3.7.3 这意味着什么

这意味着当系统第一次执行：

```c
fs_open("/dir1/test.txt", O_CREAT | O_RDWR, &ino);
```

时，它不是从“完全空白”的状态开始，而是从下面这个稳定起点开始：

- 根目录已经存在
- 根目录有自己的 inode 和目录块
- inode 位图和 block 位图都已建立
- 文件系统已经知道哪些资源可分配

所以后续创建文件实际上是：

- 在已有的根目录树基础上继续分配目录和文件资源

---

## 4. 先看入口：shell 是如何触发创建文件的

### 4.1 shell 层入口

在 [shell.c](../../MY_LTTIT/shell/source/shell.c) 中：

- `cmd_touch()` 负责处理 `touch` 命令
- `make_abs_path()` 负责把用户输入转成绝对路径

关键逻辑等价于：

```c
make_abs_path(shell_path, argv[1]);
fs_open(shell_path, O_CREAT | O_RDWR, &ino);
fs_close(ino);
```

### 4.2 变量变化

假设当前 shell 中输入：

```text
touch /dir1/test.txt
```

则：

- `argv[1] = "/dir1/test.txt"`
- `shell_path = "/dir1/test.txt"`

如果输入的是相对路径，例如：

```text
touch test.txt
```

并且当前 `cwd = "/dir1"`，那么 `make_abs_path()` 会把它转成：

- `shell_path = "/dir1/test.txt"`

因此，在进入 `fs_open()` 之前，文件系统层总是尽量拿到一个绝对路径。

---

## 5. 创建文件前，系统里已经有哪些关键全局状态

在 `fs_open()` 被调用前，系统通常已经完成了上面 3.1 到 3.7 所述的初始化和挂载。此时 [fs.c](../../MY_LTTIT/fs/source/fs.c) 中几个全局对象已经可用：

- `g_bdev`：当前块设备
- `g_root`：根目录 inode
- `InodeBitmap[]`：inode 分配位图
- `BlockBitmap[]`：块分配位图
- `DInodeArray[]`：磁盘 inode 数组在内存中的镜像
- `ents[]`：目录缓冲区
- `parent_path[]`：拆路径时暂存父路径
- `filename[]`：拆路径时暂存文件名
- `path_copy[]`：`fs_mkdir()` 做路径分词时使用

这些对象的职责分别是：

- `g_root` 提供路径解析起点
- 两个位图决定哪些资源还可分配
- `DInodeArray` 保存所有 inode 的持久化内容
- `ents` 作为目录块读写时的临时缓冲
- `parent_path` / `filename` / `path_copy` 负责路径处理

---

## 6. 用一个具体例子来分析：`touch /dir1/test.txt`

下面假设当前文件系统中：

- 根目录 `/` 已存在
- `/dir1` 已存在
- `/dir1/test.txt` 还不存在

我们分析从 `cmd_touch()` 到返回成功的全过程。

---

## 7. 第一步：进入 `fs_open(path, flags, out)`

源码位置：

- [fs.c:473](../../MY_LTTIT/fs/source/fs.c)

函数原型：

```c
int fs_open(const char *path, int flags, struct inode **out)
```

调用时参数为：

- `path = "/dir1/test.txt"`
- `flags = O_CREAT | O_RDWR`
- `out = &ino`

函数内定义的局部变量：

- `struct inode *parent;`
- `struct dirent dir;`
- `int exist;`

此时它们的作用是：

- `parent`：最终指向父目录 inode，即 `/dir1`
- `dir`：如果目标名字已存在，用它承接查到的目录项
- `exist`：表示目标文件是否已存在

---

## 8. 第二步：拆分路径

### 8.1 清空全局路径缓冲

`fs_open()` 一开始执行：

```c
memset(parent_path, 0, sizeof(parent_path));
memset(filename, 0, sizeof(filename));
split_path(path, parent_path, filename);
```

这时相关变量变化为：

- `parent_path` 初始全 0
- `filename` 初始全 0

### 8.2 `split_path()` 如何工作

源码位置：

- [fs.c:451](../../MY_LTTIT/fs/source/fs.c)

逻辑是：

1. 从路径尾部向前找最后一个 `/`
2. `/` 后面的内容作为文件名
3. `/` 前面的内容作为父路径

对 `/dir1/test.txt` 来说：

- `parent_path = "/dir1"`
- `filename = "test.txt"`

这是后续创建文件最关键的一步，因为：

- 文件名需要写到父目录的目录项里
- 文件内容和元数据则需要放到新 inode 中

换句话说，路径拆分后，名字和父目录就分开处理了。

---

## 9. 第三步：确保父目录存在

### 9.1 调用 `fs_mkdir(parent_path, &parent)`

`fs_open()` 接着执行：

```c
if (fs_mkdir(parent_path, &parent) < 0) {
    return -1;
}
```

这里传入的是：

- `path = "/dir1"`
- `ino = &parent`

注意，这里并不是说“我要新建目录 `/dir1`”，而是说：

- 如果 `/dir1` 已存在，就把它对应的 inode 返回给我
- 如果 `/dir1` 不存在，就顺便创建出来

所以当前实现的 `fs_open()` 具备“自动补父目录”的语义。

### 9.2 `fs_mkdir()` 的局部变量

在 [fs.c:337](../../MY_LTTIT/fs/source/fs.c) 中，`fs_mkdir()` 内部关键变量有：

- `char *saveptr;`
- `char *token;`
- `struct inode cur;`
- `struct inode parent;`
- `struct dirent dir;`
- `struct inode *new_inode;`

它们的职责：

- `token`：当前处理的路径段，例如 `dir1`
- `cur`：当前遍历到的目录 inode
- `parent`：`cur` 的父目录快照
- `dir`：查到的目录项
- `new_inode`：新建目录时使用

### 9.3 `/dir1` 已存在时的过程

`fs_mkdir()` 对 `/dir1` 做的事情是：

1. `path_copy` 清零
2. 把 `/dir1` 拷入 `path_copy`
3. 使用 `strtok_r(path_copy, "/", &saveptr)` 取出第一个 token
4. `cur = *g_root`，从根目录开始
5. `parent = cur`
6. 调 `dir_is_exist(parent.din.direct[0], "dir1", &dir)`

此时变量含义变为：

- `path_copy = "/dir1"`
- `token = "dir1"`
- `cur = 根目录 inode 的副本`
- `parent = 根目录 inode 的副本`

### 9.4 `dir_is_exist()` 在查什么

源码位置：

- [fs.c:219](../../MY_LTTIT/fs/source/fs.c)

逻辑：

1. 读取父目录的数据块到全局缓冲 `ents[]`
2. 遍历每一个目录项
3. 比较 `ents[i].name` 是否等于 `token`
4. 如果命中，把目录项复制到 `dir`

假设根目录中已有：

```text
name="dir1", ino=1, type=FILE_TYPE_DIR
```

那么调用结束后：

- `exist = 1`
- `dir.name = "dir1"`
- `dir.ino = 1`
- `dir.type = FILE_TYPE_DIR`

### 9.5 `fs_mkdir()` 如何返回父目录 inode

```text
g_root (ino 0)
  |
  v
root dir block (block 4)
  |
  +-- "dir1" --> ino 1
                 |
                 v
            DInodeArray[1]
                 |
                 v
            parent (运行时 inode)
            ├─ ino = 1
            └─ din.direct[0] = 5   (假设 /dir1 目录块是 block 5)
```

既然 `/dir1` 已存在，`fs_mkdir()` 不再创建新目录，而是做：

```c
cur.din = DInodeArray[dir.ino];
cur.ino = dir.ino;
token = strtok_r(NULL, "/", &saveptr);
```

因为 `/dir1` 已经是最后一级，所以这一步后：

- `token = NULL`

随后执行：

```c
inode_alloc(&res);
res->ino = cur.ino;
res->din = cur.din;
*ino = res;
```

这意味着：

- `fs_mkdir()` 返回的 `parent` 不是直接返回全局 `g_root`
- 也不是返回 `DInodeArray` 中的地址
- 而是重新分配一个内存 inode `res`
- 然后把 `/dir1` 的 inode 内容拷进去

最终：

- `parent->ino = 1`
- `parent->din = DInodeArray[1]`
- `parent->refcnt = 1`

此时，`fs_open()` 已经拿到了父目录 `/dir1` 的内存 inode。

---

## 10. 第四步：检查目标文件是否已经存在

回到 `fs_open()`，接着执行：

```c
exist = dir_is_exist(parent->din.direct[0], filename, &dir);
```

这里传入：

- `parent->din.direct[0]`：`/dir1` 的目录块号
- `filename = "test.txt"`

此时 `dir_is_exist()` 的含义变成：

- 在 `/dir1` 目录中查找名字为 `test.txt` 的目录项

假设 `test.txt` 当前还不存在，则返回：

- `exist = 0`

这说明后续应该走创建新文件的分支。

如果这里返回 `1`，则说明目录里已经有同名文件或目录；如果还带了 `O_CREAT|O_EXCL`，则会直接失败。

---

## 11. 第五步：确认允许创建

当 `exist == 0` 时，`fs_open()` 会检查：

```c
if ((flags & O_CREAT) == 0) {
    ...
    return -1;
}
```

因为当前 flags 是：

- `O_CREAT | O_RDWR`

所以允许创建，继续往下走。

这一步的意义很直接：

- 路径不存在且没有 `O_CREAT`，那只是“打开失败”
- 路径不存在但有 `O_CREAT`，才是“新建文件”

---

## 12. 第六步：分配一个新的 inode

### 12.1 调用 `inode_alloc(out)`

执行：

```c
if (inode_alloc(out) < 0) {
    ...
}
```

此时 `out` 就是调用者传进来的 `&ino`。

也就是说，`inode_alloc()` 成功后：

- `*out` 会直接指向新建文件的内存 inode

### 12.2 `inode_alloc()` 的内部过程

源码位置：

- [fs.c:70](../../MY_LTTIT/fs/source/fs.c)

内部关键步骤：

1. `bitmap_find_free(InodeBitmap, INODE_BITMAP_WORDS)` 找空闲 inode 编号
2. `bitmap_set_used(InodeBitmap, index)` 把该 inode 标记为已占用
3. `heap_malloc(sizeof(*ino))` 分配一个新的内存 inode
4. `ino->ino = index`
5. `ino->din = DInodeArray[index]`
6. 把 `ino->din.direct[]` 全部设成 `0xFFFFFFFF`
7. `ino->refcnt = 1`
8. `*out = ino`

### 12.3 变量如何变化

```text
创建前:
inode id : ... 5 4 3 2 1 0
bit val  : ... 1 1 1 1 0 0

说明:
inode 0 = root
inode 1 = /dir1

分配 inode 2 后:
inode id : ... 5 4 3 2 1 0
bit val  : ... 1 1 1 0 0 0
```

假设当前空闲 inode 编号是 `2`，则执行后：

- `index = 2`
- `InodeBitmap` 中第 2 号 bit 从“空闲”变为“已用”
- 新分配的内存 inode 内容为：

```text
(*out)->ino = 2
(*out)->refcnt = 1
(*out)->din.direct[0..7] = 0xFFFFFFFF
```

此时要注意：

- 新 inode 还只是“拿到了编号”
- 它还没有被设置成普通文件
- 也还没有被写回 `DInodeArray`
- 父目录里还没有指向它的目录项

换句话说，现在只是“资源预分配完成”，文件还没真正在目录树里出现。

---

## 13. 第七步：把新 inode 初始化成普通文件

`fs_open()` 紧接着执行：

```c
(*out)->din.mode = S_IFREG;
(*out)->din.size = 0U;
(*out)->din.direct[0] = (uint32_t)block_alloc();
DInodeArray[(*out)->ino] = (*out)->din;
```

这几行代码非常关键，逐条解释如下。

### 13.1 `mode = S_IFREG`

表示这个 inode 是普通文件，而不是目录：

- `S_IFREG`：regular file
- `S_IFDIR`：directory

此时：

- `(*out)->din.mode = 0x8000`

### 13.2 `size = 0`

新建文件内容为空，所以文件长度为 0。

此时：

- `(*out)->din.size = 0`

### 13.3 `direct[0] = block_alloc()`

```text
(*out)
├─ ino  = 2
└─ din
   ├─ mode      = S_IFREG
   ├─ size      = 0
   ├─ direct[0] = 6
   └─ direct[1..7] = 0xFFFFFFFF

inode 2
  |
  +------> block 6
            +----------------------+
            | test.txt 数据块      |
            | 当前尚无有效内容     |
            +----------------------+
```

当前实现会在文件创建时立刻给它分配第一个数据块，而不是等首次写入时再分配。

`block_alloc()` 的过程与 `inode_alloc()` 类似：

1. 在 `BlockBitmap[]` 中找一个空闲块
2. 把这个块标记为已用
3. 返回块号

假设当前分配到的数据块号是 `6`，则：

- `(*out)->din.direct[0] = 6`

其余 `direct[1..7]` 仍是 `0xFFFFFFFF`

这代表：

- 该文件已经拥有第一个物理数据块
- 但块内还没有写任何用户数据

### 13.4 更新 `DInodeArray`

执行：

```c
DInodeArray[(*out)->ino] = (*out)->din;
```

如果 `(*out)->ino = 2`，则：

- `DInodeArray[2]` 被写成新的磁盘 inode 内容

此时 `DInodeArray[2]` 大致表示：

```text
mode      = S_IFREG
size      = 0
direct[0] = 6
direct[1..7] = 0xFFFFFFFF
```

这一步的含义是：

- 新文件的“元数据镜像”已经在内存中的磁盘 inode 表里建立完成

但此时它仍然还没有被路径访问到，因为父目录里还没有名字映射。

---

## 14. 第八步：把文件挂到父目录下

执行：

```c
if (dir_add_entry(parent, filename, (*out)->ino, FILE_TYPE_REG) < 0) {
    ...
}
```

传入的是：

- `parent`：`/dir1` 的 inode
- `filename = "test.txt"`
- `ino = 2`
- `type = FILE_TYPE_REG`

### 14.1 `dir_add_entry()` 在做什么

源码位置：

- [fs.c:243](../../MY_LTTIT/fs/source/fs.c)

内部步骤：

1. 取父目录块号：

```c
blk = dir->din.direct[0];
```

2. 把整个父目录块读到 `ents[]`
3. 遍历 `ents[]` 找空槽
4. 找到空槽后写入：
   - `ents[i].name = "test.txt"`
   - `ents[i].ino = 2`
   - `ents[i].type = FILE_TYPE_REG`
5. 擦除父目录块
6. 将修改后的 `ents[]` 整块写回父目录块

### 14.2 目录项如何变化

```text
写入前: block 5 (/dir1 目录块)

+-------+-------+-------+-----+
| slot0 | slot1 | slot2 | ... |
+-------+-------+-------+-----+
|  FF   |  FF   |  FF   | ... |
+-------+-------+-------+-----+

写入后: block 5 (/dir1 目录块)

+--------------------------+-------+-------+-----+
| slot0                    | slot1 | slot2 | ... |
+--------------------------+-------+-------+-----+
| "test.txt" -> ino 2      |  FF   |  FF   | ... |
| type = FILE_TYPE_REG     |       |       |     |
+--------------------------+-------+-------+-----+
```

假设 `/dir1` 目录原来为空，那么写入后第一项大致变成：

```text
ents[0].name = "test.txt"
ents[0].ino  = 2
ents[0].type = FILE_TYPE_REG
```

这样一来，路径系统就建立了最关键的映射：

```text
/dir1 目录中，名字 "test.txt" -> inode 2
```

至此，“文件能被路径找到”这件事才真正成立。

### 14.3 为什么说这一步才是文件真正出现在目录树中

因为 inode 只是对象本体，目录项才是名字入口。

在 `dir_add_entry()` 成功之前：

- inode 2 虽然已经存在
- 数据块 6 虽然已经分配
- 但没人知道这个 inode 叫 `test.txt`

在 `dir_add_entry()` 成功之后：

- 父目录中出现名字
- 路径 `/dir1/test.txt` 才能查到 inode 2

这就是创建文件过程中最核心的一步。

---

## 15. 第九步：返回给调用者

如果前面的步骤都成功，`fs_open()` 会在最后：

```c
if (parent != g_root) {
    heap_free(parent);
}
return 0;
```

这时：

- `parent` 这个中间用的父目录内存 inode 被释放
- `*out` 仍然保留，交给调用者使用

于是 shell 层的变量：

- `ino` 现在指向新建文件的 inode

其内部状态大致为：

```text
ino->ino = 2
ino->refcnt = 1
ino->din.mode = S_IFREG
ino->din.size = 0
ino->din.direct[0] = 6
ino->din.direct[1..7] = 0xFFFFFFFF
```

---

## 16. 第十步：`fs_close()` 把元数据刷回块设备

在 `cmd_touch()` 中，`fs_open()` 成功后立即执行：

```c
fs_close(ino);
```

源码位置：

- [fs.c:692](../../MY_LTTIT/fs/source/fs.c)

### 16.1 `fs_close()` 先做引用计数处理

```c
if (--inode->refcnt == 0U) {
    heap_free(inode);
}
```

因为新建 inode 的 `refcnt = 1`，所以这里执行后：

- `refcnt` 变成 0
- 这份内存 inode 被释放

注意：

- 释放的是运行时内存对象
- 不是删除文件
- 文件的持久状态已经保存在 `DInodeArray` 和目录块中了

### 16.2 然后刷元数据块

```text
+---------+---------+---------+---------+---------+---------+---------+
| block 0 | block 1 | block 2 | block 3 | block 4 | block 5 | block 6 |
|   SB    | IBitmap | BBitmap | DInodes | RootDir | /dir1   | test.txt|
+---------+---------+---------+---------+---------+---------+---------+

block 1 : 已写回最新 inode 位图
block 2 : 已写回最新 block 位图
block 3 : 已写回最新 DInodeArray
block 5 : 已包含 "test.txt" -> ino 2
block 6 : 已归 inode 2 占用
```

`fs_close()` 接着：

1. 擦除 block 1、2、3
2. 分别写回：
   - `InodeBitmap`
   - `BlockBitmap`
   - `DInodeArray`

这意味着：

- inode 的占用状态被持久化
- 数据块的占用状态被持久化
- 新文件的 inode 元数据被持久化

而目录项本身在 `dir_add_entry()` 中已经直接写回父目录块，因此到这里为止，一个新文件的创建闭环已经完成。

---

## 17. 到这一步，哪些数据结构已经变了

还是以刚才的假设为例：

- 新 inode 编号 = 2
- 新数据块编号 = 6
- 父目录 = `/dir1`

那么创建完成后，各个关键数据结构的变化如下。

### 17.1 `InodeBitmap[]`

```text
inode id : ... 5 4 3 2 1 0
bit val  : ... 1 1 1 0 0 0

0 = 已使用
1 = 空闲
```

变化前：

- inode 2 对应 bit 为空闲

变化后：

- inode 2 对应 bit 变为已占用

含义：

- 这个 inode 编号以后不能再分配给别的文件

### 17.2 `BlockBitmap[]`

```text
block id : ... 8 7 6 5 4 3 2 1 0
bit val  : ... 1 1 0 0 0 0 0 0 0

其中:
0~3 = 元数据块
4   = 根目录块
5   = /dir1 目录块
6   = test.txt 数据块
```

变化前：

- block 6 对应 bit 为空闲

变化后：

- block 6 对应 bit 变为已占用

含义：

- 这个块已经归 `test.txt` 使用

### 17.3 `DInodeArray[2]`

变化前：

- 可能是 `0xFFFFFFFF` 初始化态，或未使用态

变化后：

```text
mode      = S_IFREG
size      = 0
direct[0] = 6
direct[1] ~ direct[7] = 0xFFFFFFFF
```

含义：

- inode 2 已经成为一个合法的普通文件 inode

### 17.4 `/dir1` 对应的目录块

```text
block 5 (/dir1 dir block)
└─ "test.txt" -> ino 2
                 |
                 v
            DInodeArray[2]
            ├─ mode = S_IFREG
            ├─ size = 0
            └─ direct[0] = 6
                           |
                           v
                        block 6
```

变化前：

- 不包含名字 `test.txt`

变化后：

至少新增一个目录项：

```text
name = "test.txt"
ino  = 2
type = FILE_TYPE_REG
```

含义：

- 路径 `/dir1/test.txt` 已经能被解析到 inode 2

### 17.5 `ino` 这个调用者变量

变化前：

- 未初始化

在 `fs_open()` 返回成功时：

- 指向新建文件的内存 inode

在 `fs_close()` 后：

- 该内存 inode 已释放

但文件本身仍然存在，因为持久数据已经落在块设备中了。

---

## 18. 如果此时再打开这个文件，会发生什么

假设紧接着执行：

```c
fs_open("/dir1/test.txt", O_RDONLY, &ino);
```

此时流程会变成：

1. `split_path()` 仍然得到：
   - `parent_path = "/dir1"`
   - `filename = "test.txt"`
2. `fs_mkdir("/dir1", &parent)` 返回父目录 inode
3. `dir_is_exist(parent->din.direct[0], "test.txt", &dir)` 返回 `exist = 1`
4. `dir.ino = 2`
5. 直接 `heap_malloc()` 一个新的内存 inode
6. `node->din = DInodeArray[2]`
7. `node->ino = 2`
8. 返回给调用者

也就是说：

- 第二次打开时不会再次分配 inode
- 不会再次分配 block
- 只是在现有目录项和现有 inode 的基础上恢复一个运行时内存 inode

这正好验证了：文件创建后已经持久地存在于文件系统结构中。

---

## 19. 如果创建完再写入内容，会发生什么

创建文件本身只完成：

- inode 分配
- 首个块分配
- 目录项建立

但文件内容仍然为空，`size = 0`。

如果随后执行：

```c
fs_write(ino, 0, "abc", 3);
```

则 `fs_write()` 会：

1. 计算 `blk_index = 0`
2. 找到 `inode->din.direct[0] = 6`
3. 读出 block 6 或直接用缓存
4. 把 `"abc"` 拷到块内偏移 0
5. 擦除 block 6
6. 整块写回 block 6
7. 更新 `inode->din.size = 3`
8. 同步 `DInodeArray[2] = inode->din`

因此文件创建和文件写入是两个相邻但独立的阶段：

- 创建阶段建立“名字 + inode + 块”
- 写入阶段填充“块里的用户数据”

---

## 20. 文件创建成功的判定条件

在当前实现里，一个文件可以认为创建成功，至少要满足下面四个条件：

1. `inode_alloc()` 成功，拿到新 inode 编号。
2. `block_alloc()` 成功，拿到至少一个数据块。
3. `DInodeArray[new_ino]` 已写入合法普通文件元数据。
4. `dir_add_entry()` 成功，把名字挂进父目录。

如果只完成前 3 步，第 4 步失败，那么这个文件 inode 会变成“不可达对象”。  
当前实现在这种失败路径下没有回滚位图和块分配，这也是一个实现上的简化点和风险点。

---

## 21. 这个实现里创建文件链路的几个关键特征

### 21.1 特征一：`open` 同时承担“创建”

标准接口里这是常见做法，当前工程也采用：

- `fs_open(..., O_CREAT, ...)`

这样调用者只需要一个入口。

### 21.2 特征二：`fs_open()` 会自动补建父目录

因为它调用了：

```c
fs_mkdir(parent_path, &parent)
```

所以它语义上不是纯粹 POSIX `open`，而更像：

- `open + mkdir -p`

### 21.3 特征三：创建时就预分配首块

当前实现不是“写入时再分配首块”，而是在新建文件时立刻执行：

```c
(*out)->din.direct[0] = block_alloc();
```

这简化了后续逻辑，但会导致：

- 即使文件为空，也先占掉一个块

### 21.4 特征四：目录项是名字入口，inode 是文件本体

这条原则是整个流程的核心：

- inode 决定文件是什么
- dirent 决定文件叫什么、在哪里能找到

两者缺一不可。

---

## 22. 一次创建文件操作的时序总结

```text
[A] fs_port_init 后
g_fs_ram = 全 FF
g_bdev   = &fs_dev
g_root   = NULL

        |
        v

[B] fs_format + fs_mount 后
block 0 = SB
block 1 = IBitmap
block 2 = BBitmap
block 3 = DInodes
block 4 = root dir

        |
        v

[C] /dir1 已存在时
root dir block : "dir1" -> ino 1
inode 1        : direct[0] -> block 5

        |
        v

[D] test.txt 创建后
/dir1 dir block : "test.txt" -> ino 2
inode 2         : direct[0] -> block 6

        |
        v

[E] fs_close 后
block 1/2/3 已持久化最新位图和 inode 表
目录块和数据块也已在底层可见
```

以 `touch /dir1/test.txt` 为例，完整顺序可以概括为：

```text
shell cmd_touch
    ->
make_abs_path
    ->
fs_open("/dir1/test.txt", O_CREAT | O_RDWR, &ino)
    ->
split_path => parent_path="/dir1", filename="test.txt"
    ->
fs_mkdir("/dir1", &parent) 获取父目录 inode
    ->
dir_is_exist(parent_dir_block, "test.txt", &dir) 检查是否已存在
    ->
inode_alloc(&ino) 分配新 inode
    ->
block_alloc() 分配首个数据块
    ->
设置 ino->din.mode / size / direct[0]
    ->
DInodeArray[ino->ino] = ino->din
    ->
dir_add_entry(parent, "test.txt", ino->ino, FILE_TYPE_REG)
    ->
返回到 shell
    ->
fs_close(ino)
    ->
刷回 InodeBitmap / BlockBitmap / DInodeArray
```

到这里，文件创建流程完整结束。

---

## 23. 一句话总结

在当前工程里，创建一个文件的本质是：先把路径拆成“父目录 + 文件名”，再找到或创建父目录，随后分配一个新的 inode 和数据块，把 inode 初始化为普通文件，并在父目录的数据块里写入一条把文件名映射到该 inode 的目录项，最后在 `fs_close()` 中把位图和 inode 表刷回块设备。
