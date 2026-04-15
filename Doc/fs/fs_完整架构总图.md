# FS 完整架构总图

本文把当前工程里的 FS 用一张总图表达清楚，目标是把下面几类信息放到同一个图像里：

- 分层架构
- 关键结构体
- 运行时对象关系
- 块设备布局
- 以 `fsdemo -> fs_open("/demo/run1.txt") -> fs_write()` 为例的关键变化

相关源码：

- [fs.h](../../MY_LTTIT/fs/include/fs.h)
- [fs.c](../../MY_LTTIT/fs/source/fs.c)
- [fs_port.c](../../MY_LTTIT/fs/source/fs_port.c)
- [shell.c](../../MY_LTTIT/shell/source/shell.c)

---

## 一图总览

```mermaid
flowchart TB
    subgraph U["用户与命令层"]
        U1["UART / COM3"]
        U2["shell.c\nhelp / ls / touch / fsstat / fsdemo / fsblk"]
        U3["案例命令\nfsdemo"]
        U1 --> U2
        U2 --> U3
    end

    subgraph API["FS 接口层 fs.h"]
        A1["fs_mount(sb, bdev)"]
        A2["fs_format(sb)"]
        A3["fs_mkdir(path, &ino)"]
        A4["fs_open(path, flags, &ino)"]
        A5["fs_write(ino, off, buf, len)"]
        A6["fs_read(ino, off, buf, len)"]
        A7["fs_close(ino)"]
        A8["fs_sync()"]
        A9["fs_debug_dump_state()\nfs_debug_dump_layout()\nfs_debug_dump_path()\nfs_debug_dump_block()"]
    end

    subgraph CORE["FS 核心实现层 fs.c"]
        C1["全局运行时对象"]
        C11["g_bdev : struct fs_blkdev*"]
        C12["g_root : struct inode*"]
        C13["BlockBitmap[1]\n块位图"]
        C14["InodeBitmap[1]\ninode 位图"]
        C15["DInodeArray[25]\n磁盘 inode 表缓存"]
        C16["ents[]\n目录项缓冲"]
        C17["path_copy[] / parent_path[] / filename[]"]

        C2["关键内部函数"]
        C21["block_alloc()\n分配数据块"]
        C22["inode_alloc()\n分配新磁盘 inode"]
        C23["inode_open_existing()\n打开已有 inode 句柄"]
        C24["dir_is_exist() / dir_lookup()"]
        C25["dir_add_entry()"]
        C26["fs_lookup_path()"]
        C27["split_path()"]
    end

    subgraph STRUCT["关键结构体视图"]
        S1["struct superblock\nmagic\nblock_size\ntotal_blocks\ninode_start\ndata_start\ninode_count"]
        S2["struct dinode\nmode\nsize\ndirect[8]"]
        S3["struct inode\nino\ndin\nrefcnt"]
        S4["struct dirent\ntype\nino\nname[32]"]
        S5["struct fs_blkdev\nctx\nread/write/erase/sync\nblock_size/block_count"]
        S6["FsRamCtx\nstorage[32][1024]"]
    end

    subgraph PORT["端口层 fs_port.c"]
        P1["fs_port_init()"]
        P2["fs_port_mount(&sb)"]
        P3["fs_port_dump_memory()"]
        P4["fs_dev : struct fs_blkdev"]
        P5["g_fs_ram : FsRamCtx"]
        P6["fs_bd_read() / write() / erase() / sync()"]
    end

    subgraph DISK["块设备 / RAM Disk 视图"]
        D0["blk0\nsuperblock"]
        D1["blk1\ninode bitmap"]
        D2["blk2\nblock bitmap"]
        D3["blk3\ndinode array"]
        D4["blk4\nroot dir data"]
        D5["blk5\n/demo dir data"]
        D6["blk6\n/demo/run1.txt data"]
        D7["blk7..31\nfree / future data"]
    end

    subgraph CASE["案例：fsdemo 创建并写入 /demo/run1.txt"]
        K1["1. shell 执行 fsdemo"]
        K2["2. fs_open('/demo/run1.txt', O_CREAT|O_RDWR|O_EXCL)"]
        K3["3. split_path()\nparent='/demo'\nname='run1.txt'"]
        K4["4. fs_mkdir('/demo')\n若不存在则创建目录 inode[1] + blk5"]
        K5["5. inode_alloc()\n创建文件 inode[2]"]
        K6["6. block_alloc()\n给文件分配 blk6"]
        K7["7. dir_add_entry()\n把 'run1.txt' 挂到 /demo 目录块"]
        K8["8. fs_write()\n写入 'fsdemo payload #1'"]
        K9["9. 更新 inode[2].size = 17"]
        K10["10. fs_close()\n把位图和 DInodeArray 刷回 blk1/blk2/blk3"]
    end

    subgraph RESULT["案例结束后的稳定状态"]
        R1["superblock\nmagic=0x12345678\nblock_size=1024\ntotal_blocks=32\ninode_start=1\ndata_start=4\ninode_count=25"]
        R2["inode bitmap = 0xFFFFFFF8\n已用 inode: 0,1,2"]
        R3["block bitmap = 0xFFFFFF80\n已用 block: 0..6"]
        R4["inode[0]\nroot dir\ndirect[0]=4"]
        R5["inode[1]\n/demo dir\ndirect[0]=5"]
        R6["inode[2]\nrun1.txt\nsize=17\ndirect[0]=6"]
        R7["blk5 dirent\nname='run1.txt'\nino=2\ntype=FILE_TYPE_REG"]
        R8["blk6 data\n'fsdemo payload #1'"]
    end

    U3 --> A4
    U2 --> A9

    A1 --> C11
    A1 --> C13
    A1 --> C14
    A1 --> C15
    A1 --> C12

    A2 --> C13
    A2 --> C14
    A2 --> C15

    A3 --> C24
    A3 --> C22
    A3 --> C21
    A3 --> C25

    A4 --> C27
    A4 --> A3
    A4 --> C24
    A4 --> C22
    A4 --> C21
    A4 --> C25

    A5 --> C21
    A5 --> C15
    A6 --> C15
    A7 --> C14
    A7 --> C13
    A7 --> C15
    A9 --> C12
    A9 --> C13
    A9 --> C14
    A9 --> C15

    C11 --> S5
    C12 --> S3
    C15 --> S2
    C16 --> S4

    P1 --> P5
    P1 --> P4
    P4 --> P6
    P4 --> P5
    P2 --> A1
    P2 --> A2
    P3 --> P4
    P3 --> P5

    P4 --> S5
    P5 --> S6
    A1 --> S1
    A2 --> S1

    P5 --> D0
    P5 --> D1
    P5 --> D2
    P5 --> D3
    P5 --> D4
    P5 --> D5
    P5 --> D6
    P5 --> D7

    K1 --> K2 --> K3 --> K4 --> K5 --> K6 --> K7 --> K8 --> K9 --> K10
    U3 -.触发案例链路.-> K1

    K4 -.创建目录.-> R5
    K5 -.创建文件 inode.-> R6
    K6 -.分配数据块.-> R8
    K7 -.写目录项.-> R7
    K10 -.落盘后状态.-> R1
    K10 -.落盘后状态.-> R2
    K10 -.落盘后状态.-> R3
    K10 -.落盘后状态.-> R4
    K10 -.落盘后状态.-> R5
    K10 -.落盘后状态.-> R6

    R1 --> D0
    R2 --> D1
    R3 --> D2
    R4 --> D3
    R5 --> D3
    R6 --> D3
    R7 --> D5
    R8 --> D6
```

## 字符图总览

```text
+----------------------------------------------------------------------------------------------+
|                                FS 完整架构 / 结构体 / 关系图                                 |
+----------------------------------------------------------------------------------------------+

  [UART / COM3]
         |
         v
  +-----------------------------+
  | shell.c                     |
  | help ls touch fsstat        |
  | fsmem fsnode fsdemo fsblk   |
  +-----------------------------+
         |                               \
         |                                \ 调试观察
         v                                 \
  +------------------------------------+    +-----------------------------------------------+
  | FS 接口层 fs.h                     |    | 调试接口                                      |
  | fs_mount / fs_format               |    | fs_debug_dump_state()                        |
  | fs_mkdir / fs_open                 |    | fs_debug_dump_layout()                       |
  | fs_write / fs_read / fs_close      |    | fs_debug_dump_path() / fs_debug_dump_block() |
  | fs_sync                            |    +-----------------------------------------------+
  +------------------------------------+
         |
         v
  +----------------------------------------------------------------------------------------+
  | FS 核心层 fs.c                                                                         |
  |                                                                                        |
  |  运行时全局对象                                                                        |
  |  +-------------------+   +-------------------+   +-------------------+                 |
  |  | g_bdev            |   | g_root            |   | ents[]            |                 |
  |  | struct fs_blkdev* |   | struct inode*     |   | 目录项缓冲        |                 |
  |  +-------------------+   +-------------------+   +-------------------+                 |
  |                                                                                        |
  |  +-------------------+   +-------------------+   +-------------------+                 |
  |  | BlockBitmap[1]    |   | InodeBitmap[1]    |   | DInodeArray[25]   |                 |
  |  | 块位图            |   | inode 位图        |   | 磁盘 inode 缓存   |                 |
  |  +-------------------+   +-------------------+   +-------------------+                 |
  |                                                                                        |
  |  关键内部函数                                                                          |
  |  block_alloc()            分配数据块                                                   |
  |  inode_alloc()            分配新磁盘 inode                                             |
  |  inode_open_existing()    打开已有 inode 句柄                                          |
  |  dir_is_exist()/lookup()  目录查找                                                     |
  |  dir_add_entry()          写目录项                                                     |
  |  fs_lookup_path()         路径解析                                                     |
  |  split_path()             拆父路径和文件名                                             |
  +----------------------------------------------------------------------------------------+
         |
         v
  +------------------------------------+         +--------------------------------------+
  | 端口层 fs_port.c                   |         | 关键结构体                           |
  | fs_port_init()                     |<------->| superblock                           |
  | fs_port_mount()                    |         | dinode / inode / dirent / fs_blkdev |
  | fs_port_dump_memory()              |         | FsRamCtx                            |
  | fs_dev : struct fs_blkdev          |         +--------------------------------------+
  | g_fs_ram : FsRamCtx                |
  | fs_bd_read/write/erase/sync        |
  +------------------------------------+
         |
         v
  +----------------------------------------------------------------------------------------+
  | FsRamCtx.storage[32][1024]   RAM Disk / 块设备                                          |
  |                                                                                        |
  |  blk0  : superblock                                                                    |
  |  blk1  : inode bitmap                                                                  |
  |  blk2  : block bitmap                                                                  |
  |  blk3  : dinode array                                                                  |
  |  blk4  : root dir data                                                                 |
  |  blk5  : /demo dir data                                                                |
  |  blk6  : /demo/run1.txt data                                                           |
  |  blk7+ : free / future data                                                            |
  +----------------------------------------------------------------------------------------+


+----------------------------------------------------------------------------------------------+
|                               案例链路: fsdemo -> /demo/run1.txt                             |
+----------------------------------------------------------------------------------------------+

  fsdemo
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
    |      +--> 若 /demo 不存在:
    |             inode_alloc()  -> 分配 inode[1]
    |             block_alloc()  -> 分配 blk5
    |             dir_add_entry()-> 把 "demo" 挂到 root 目录
    |
    +--> inode_alloc()          -> 分配文件 inode[2]
    |
    +--> block_alloc()          -> 分配文件数据块 blk6
    |
    +--> dir_add_entry()        -> 把 "run1.txt" 挂到 /demo 目录
    |
    +--> fs_write()
    |      |
    |      +--> 把 "fsdemo payload #1" 写入 blk6
    |      +--> inode[2].size = 17
    |
    +--> fs_close()
           |
           +--> 把 InodeBitmap 刷回 blk1
           +--> 把 BlockBitmap 刷回 blk2
           +--> 把 DInodeArray 刷回 blk3


+----------------------------------------------------------------------------------------------+
|                                      案例最终状态                                            |
+----------------------------------------------------------------------------------------------+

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

## 图怎么读

1. 从上往下看，是“用户命令 -> FS 接口 -> FS 核心 -> 端口层 -> RAM Disk”。
2. 从左往右看，是“接口/结构体/块布局/案例结果”的对照关系。
3. 中间 `CASE` 子图给了 `fsdemo` 的实际调用链。
4. 最右侧 `RESULT` 子图给了你现在板子上已经验证过的稳定结果。

---

## 这张图表达的核心事实

- `fs_port.c` 提供底层 RAM 块设备，`FsRamCtx.storage[32][1024]` 就是整个“磁盘”。
- `fs.c` 在挂载后把 `blk1/blk2/blk3` 读入到 `InodeBitmap / BlockBitmap / DInodeArray` 这些 RAM 缓存里。
- `struct dinode` 是落盘 inode；`struct inode` 是运行时句柄。
- 创建新文件时真正消耗磁盘资源的是：
  - `inode_alloc()` 分配新磁盘 inode
  - `block_alloc()` 分配目录块/数据块
  - `dir_add_entry()` 建立名字到 inode 的映射
- 查询已有路径时只应创建运行时句柄，因此要走 `inode_open_existing()`，不应再改 `InodeBitmap`。
- 当前工程经过修复后，`fsdemo` 的稳定结果是：
  - 已用 inode：`0,1,2`
  - 已用 block：`0..6`
  - `/demo/run1.txt` 大小：`17`
  - 文件数据位于 `blk6`

---

## 建议配合查看的命令

```text
fsdemo
fsstat
fsmem
fsnode /demo/run1.txt
fsblk 0 32
fsblk 1 32
fsblk 2 32
fsblk 3 96
fsblk 5 64
fsblk 6 64
```

这样你可以把：

- 图里的结构关系
- `fsstat` 的结构体打印
- `fsblk` 的原始块内容

三者一一对上。

---

## 拆分图 1: 分层架构图

```text
+----------------------+
| UART / COM3          |
+----------------------+
           |
           v
+----------------------+
| shell.c              |
| ls touch fsdemo      |
| fsstat fsmem fsblk   |
+----------------------+
           |
           v
+----------------------+
| fs.h 接口层          |
| fs_mount             |
| fs_format            |
| fs_mkdir             |
| fs_open              |
| fs_write/fs_read     |
| fs_close/fs_sync     |
+----------------------+
           |
           v
+--------------------------------------------------+
| fs.c 核心层                                      |
| BlockBitmap / InodeBitmap / DInodeArray / g_root |
| block_alloc / inode_alloc / fs_lookup_path       |
| dir_lookup / dir_add_entry / split_path          |
+--------------------------------------------------+
           |
           v
+----------------------+
| fs_port.c 端口层     |
| fs_port_init         |
| fs_port_mount        |
| fs_dev               |
| fs_bd_read/write     |
+----------------------+
           |
           v
+----------------------+
| FsRamCtx.storage     |
| RAM Disk 32 x 1024   |
+----------------------+
```

---

## 拆分图 2: 结构体类图

```text
+---------------------------+
| struct fs_blkdev          |
|---------------------------|
| block_size                |
| block_count               |
| prog_size                 |
| read_size                 |
| ctx -------------------+  |
| read()                 |  |
| write()                |  |
| erase()                |  |
| sync()                 |  |
+------------------------|--+
                         |
                         v
+---------------------------+
| FsRamCtx                  |
|---------------------------|
| storage[32][1024]         |
+---------------------------+


+---------------------------+
| struct superblock         |
|---------------------------|
| magic                     |
| block_size                |
| total_blocks              |
| inode_start               |
| data_start                |
| inode_count               |
+---------------------------+


+---------------------------+        +---------------------------+
| struct inode              |        | struct dinode             |
|---------------------------|        |---------------------------|
| ino --------------------------->   | mode                      |
| din --------------------------->   | size                      |
| refcnt                    |        | direct[8]                 |
+---------------------------+        +---------------------------+


+---------------------------+
| struct dirent             |
|---------------------------|
| type                      |
| ino -------------------+  |
| name[32]               |  |
+------------------------|--+
                         |
                         v
                 +------------------+
                 | 对应 inode 编号  |
                 +------------------+


运行时缓存关系:

  g_bdev  ------> struct fs_blkdev
  g_root  ------> struct inode
  DInodeArray[] -> struct dinode 的 RAM 缓存
  ents[]        -> struct dirent 的临时缓冲
```

---

## 拆分图 3: 创建文件关系图

```text
命令:
  fsdemo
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
    |      +--> 若目录不存在:
    |             inode_alloc() -> inode[1]
    |             block_alloc() -> blk5
    |             dir_add_entry(root, "demo", 1, DIR)
    |
    +--> inode_alloc() -> inode[2]
    |
    +--> block_alloc() -> blk6
    |
    +--> dir_add_entry(/demo, "run1.txt", 2, REG)
    |
    +--> fs_write(inode[2], 0, "fsdemo payload #1", 17)
    |      |
    |      +--> 写 blk6
    |      +--> inode[2].size = 17
    |
    +--> fs_close(inode[2])
           |
           +--> blk1 <- InodeBitmap
           +--> blk2 <- BlockBitmap
           +--> blk3 <- DInodeArray


最终对象关系:

  root inode[0] ----direct[0]----> blk4
         |
         +----dirent "demo"----> inode[1] ----direct[0]----> blk5
                                           |
                                           +----dirent "run1.txt"----> inode[2]
                                                                     |
                                                                     +----direct[0]----> blk6


最终块关系:

  blk0 = superblock
  blk1 = inode bitmap    = 0xFFFFFFF8
  blk2 = block bitmap    = 0xFFFFFF80
  blk3 = dinode array    = inode[0], inode[1], inode[2]
  blk4 = root dir data
  blk5 = /demo dir data
  blk6 = "fsdemo payload #1"
```

---

## 拆分图 4: `cmd_fsdemo()` 每行代码对应图

代码位置：

- [shell.c](../../MY_LTTIT/shell/source/shell.c) 中的 `cmd_fsdemo()`

```text
+------------------------------------------------------------------------------------------------------+
|                            cmd_fsdemo() 代码行 -> 结构变化 -> 落盘结果图                             |
+------------------------------------------------------------------------------------------------------+

  shell.c:307
    demo_seq++;
      |
      +--> 本次示例序号 +1

  shell.c:308
    demo_path = "/demo/run1.txt"
      |
      +--> 目标路径确定

  shell.c:309
    payload = "fsdemo payload #1"
      |
      +--> 未来写入 blk6 的文件内容确定


  shell.c:311~313
    [before]
    fs_debug_dump_state()
    fs_debug_dump_path("/demo")
      |
      +--> 创建前状态:
      |
      |   superblock:
      |     magic       = 0x12345678
      |     block_size  = 1024
      |     total_blocks= 32
      |     inode_start = 1
      |     data_start  = 4
      |     inode_count = 25
      |
      |   inode bitmap = 0xFFFFFFFE
      |     used inode  = 0
      |
      |   block bitmap = 0xFFFFFFE0
      |     used block  = 0, 1, 2, 3, 4
      |
      |   dinode array:
      |     inode[0] = root dir         size=1024 direct[0]=4
      |
      +--> /demo 还不存在


  shell.c:315
    fs_open("/demo/run1.txt", O_CREAT | O_RDWR | O_EXCL, &ino)
      |
      +--> 内部展开:
      |
      |   1. split_path()
      |      parent = "/demo"
      |      name   = "run1.txt"
      |
      |   2. fs_mkdir("/demo")
      |      |
      |      +--> inode_alloc()  -> 分配 inode[1]
      |      +--> block_alloc()  -> 分配 blk5
      |      +--> 在 root 目录块 blk4 中增加 dirent: "demo" -> ino 1
      |
      |   3. inode_alloc()       -> 分配文件 inode[2]
      |   4. block_alloc()       -> 分配文件数据块 blk6
      |   5. dir_add_entry()     -> 在 blk5 中增加 dirent: "run1.txt" -> ino 2
      |
      +--> 打开成功后内存状态:
      |
      |   inode bitmap = 0xFFFFFFF8
      |     used inode  = 0, 1, 2
      |
      |   block bitmap = 0xFFFFFF80
      |     used block  = 0, 1, 2, 3, 4, 5, 6
      |
      |   dinode array:
      |     inode[0] = root dir         size=1024 direct[0]=4
      |     inode[1] = /demo dir        size=1024 direct[0]=5
      |     inode[2] = run1.txt         size=0    direct[0]=6
      |
      +--> 这就是串口里的 [after create]


  shell.c:320~322
    [after create]
    fs_debug_dump_state()
    fs_debug_dump_path(demo_path)
      |
      +--> 只打印，不再分配新 inode
      +--> 证明修复后 inode_used 保持 3，不会再泄漏


  shell.c:324
    fs_write(ino, 0U, payload, strlen(payload))
      |
      +--> 把 "fsdemo payload #1" 写入 inode[2].direct[0] 指向的 blk6
      +--> 文件首块已在 fs_open() 阶段分配，所以这里不会新增 block
      +--> 更新:
      |
      |   inode[2].size: 0 -> 17
      |
      +--> 写入后的关键状态:
      |
      |   superblock:
      |     magic       = 0x12345678
      |     block_size  = 1024
      |     total_blocks= 32
      |     inode_start = 1
      |     data_start  = 4
      |     inode_count = 25
      |
      |   inode bitmap = 0xFFFFFFF8
      |     used inode  = 0, 1, 2
      |
      |   block bitmap = 0xFFFFFF80
      |     used block  = 0, 1, 2, 3, 4, 5, 6
      |
      |   dinode array:
      |     inode[0] = root dir         size=1024 direct[0]=4
      |     inode[1] = /demo dir        size=1024 direct[0]=5
      |     inode[2] = run1.txt         size=17   direct[0]=6
      |
      |   blk5 目录项:
      |     name = "run1.txt"
      |     ino  = 2
      |     type = FILE_TYPE_REG
      |
      |   blk6 文件数据:
      |     "fsdemo payload #1"
      |
      +--> 这就是串口里的 [after write]


  shell.c:331~333
    [after write]
    fs_debug_dump_state()
    fs_debug_dump_path(demo_path)
      |
      +--> 再次验证:
      |   inode_used 仍为 3
      |   block_used 仍为 7
      |   inode[2].size 已变为 17
      |
      +--> 说明写入只修改已有 inode 和 blk6 内容


  shell.c:335
    fs_close(ino)
      |
      +--> 将内存中的元数据刷回:
      |   blk1 <- InodeBitmap
      |   blk2 <- BlockBitmap
      |   blk3 <- DInodeArray
      |
      +--> 不新增 inode，不新增 block


  shell.c:336~338
    [after close]
    fs_debug_dump_state()
    fs_debug_dump_path(demo_path)
      |
      +--> close 后稳定状态:
      |
      |   superblock:
      |     magic       = 0x12345678
      |     block_size  = 1024
      |     total_blocks= 32
      |     inode_start = 1
      |     data_start  = 4
      |     inode_count = 25
      |
      |   inode bitmap = 0xFFFFFFF8
      |     used inode  = 0, 1, 2
      |
      |   block bitmap = 0xFFFFFF80
      |     used block  = 0, 1, 2, 3, 4, 5, 6
      |
      |   dinode array:
      |     inode[0] = root dir         size=1024 direct[0]=4
      |     inode[1] = /demo dir        size=1024 direct[0]=5
      |     inode[2] = run1.txt         size=17   direct[0]=6
      |
      |   blk5 目录项:
      |     name = "run1.txt"
      |     ino  = 2
      |     type = FILE_TYPE_REG
      |
      |   blk6 文件数据:
      |     "fsdemo payload #1"
      |
      +--> 这就是你最终看到的稳定结果


  一句话总结:

    fs_open() 负责:
      创建目录 /demo
      创建文件 inode[2]
      分配 blk6
      建立目录项映射

    fs_write() 负责:
      把 payload 写到 blk6
      把 inode[2].size 改成 17

    fs_close() 负责:
      把位图和 dinode 表刷回 blk1 / blk2 / blk3
```
