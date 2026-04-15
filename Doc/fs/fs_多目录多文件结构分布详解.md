# FS 多目录多文件结构分布详解

本文专门说明当前工程中，多个目录、多个文件同时存在时，下面这些结构体是如何分布和关联的：

- `struct dirent`
- `struct dinode`
- `struct inode`
- `DInodeArray[]`
- 文件数据块
- 目录数据块

同时额外说明：

- 一个 `txt` 文件如果有 `200` 字节数据，这 `200` 字节究竟放在哪里

分析基于当前工程源码：

- [fs.h](../../MY_LTTIT/fs/include/fs.h)
- [fs.c](../../MY_LTTIT/fs/source/fs.c)

---

## 1. 先看结论

在当前这个文件系统里，一个路径最终会落到三层结构上：

```text
第1层：目录块中的 dirent
name -> ino

第2层：DInodeArray[ino]
ino -> mode / size / direct[]

第3层：数据块
direct[] -> 实际块内容
```

其中：

- `dirent` 负责“名字到 inode 编号的映射”
- `DInodeArray[ino]` 负责“这个 inode 的元数据”
- `direct[]` 指向真正的数据块

如果 inode 是目录：

- `direct[0]` 指向目录块
- 目录块里放的是多个 `dirent`

如果 inode 是普通文件：

- `direct[0..]` 指向文件数据块
- 文件数据块里放的是文件真实内容

---

## 2. 关键结构体的职责

### 2.1 `struct dirent`

定义见 [fs.h](../../MY_LTTIT/fs/include/fs.h)：

```c
struct dirent {
    uint8_t type;
    uint32_t ino;
    char name[NAME_MAX];
};
```

作用：

- 存放在目录块里
- 表示一个目录项
- 记录某个名字对应哪个 inode 号

它只关心：

- 叫什么名字
- 对应哪个 inode
- 是普通文件还是目录

它不关心：

- 文件大小
- 文件数据块号
- 文件实际内容

---

### 2.2 `struct dinode`

定义见 [fs.h](../../MY_LTTIT/fs/include/fs.h)：

```c
struct dinode {
    uint16_t mode;
    uint32_t size;
    uint32_t direct[NDIRECT];
};
```

作用：

- 表示磁盘 inode 的核心元数据
- 最终统一保存在 `DInodeArray[]` 里

字段含义：

- `mode`
  - 表示 inode 类型
  - 可能是 `S_IFDIR` 或 `S_IFREG`
- `size`
  - 对普通文件表示文件长度
  - 对目录当前实现里通常是 `FS_BLOCK_SIZE`
- `direct[NDIRECT]`
  - 记录这个 inode 指向的数据块号

注意：

- `direct[]` 不表示“目录里最多几个文件”
- `direct[]` 表示“这个 inode 最多直接引用多少个数据块”

---

### 2.3 `struct inode`

定义见 [fs.h](../../MY_LTTIT/fs/include/fs.h)：

```c
struct inode {
    uint32_t ino;
    struct dinode din;
    uint16_t refcnt;
};
```

作用：

- 这是运行时 inode 对象
- 是 `fs_open()` 返回给上层的内存对象

特点：

- `ino` 是 inode 编号
- `din` 是从 `DInodeArray[ino]` 拷出来的元数据副本
- `refcnt` 是引用计数

所以：

- `DInodeArray[]` 是“总表”
- `struct inode *` 是“打开时的工作副本”

---

## 3. `DInodeArray[]` 是什么

在 [fs.c](../../MY_LTTIT/fs/source/fs.c) 中有：

```c
static struct dinode DInodeArray[DINODE_COUNT];
```

它表示：

- 整个文件系统的 inode 表在 RAM 中的镜像

可以理解成：

```text
DInodeArray[0]  = inode 0 的元数据
DInodeArray[1]  = inode 1 的元数据
DInodeArray[2]  = inode 2 的元数据
...
```

如果目录项里有：

```text
name = "a.txt"
ino  = 3
```

那么真正的元数据要去看：

```text
DInodeArray[3]
```

也就是说：

```text
dirent 负责“名字 -> inode号”
DInodeArray 负责“inode号 -> inode元数据”
```

---

## 4. 多个目录多个文件时的整体分布

下面用一个具体例子说明。

假设目录树如下：

```text
/
|-- dir1
|   |-- a.txt
|   `-- b.txt
`-- dir2
    |-- c.txt
    `-- sub
        `-- d.txt
```

假设 inode 分配如下：

```text
inode 0 : /
inode 1 : dir1
inode 2 : dir2
inode 3 : a.txt
inode 4 : b.txt
inode 5 : c.txt
inode 6 : sub
inode 7 : d.txt
```

假设块号分配如下：

```text
blk 4  : / 的目录块
blk 5  : dir1 的目录块
blk 6  : dir2 的目录块
blk 7  : a.txt 的数据块
blk 8  : b.txt 的第1个数据块
blk 9  : b.txt 的第2个数据块
blk 10 : sub 的目录块
blk 11 : c.txt 的数据块
blk 12 : d.txt 的数据块
```

---

## 5. 各目录块中的 `dirent` 分布

### 5.1 根目录 `/`

根目录的 inode 可以写成：

```text
DInodeArray[0]
mode = DIR
size = 1024
direct[0] = 4
```

这表示：

- inode 0 是目录
- 它的目录项块在 `blk 4`

于是 `blk 4` 中的内容大致是：

```text
blk 4

+---------------------------------------------------+
| dirent: name="dir1", ino=1, type=DIR              |
| dirent: name="dir2", ino=2, type=DIR              |
| empty                                              |
| empty                                              |
| ...                                                |
+---------------------------------------------------+
```

---

### 5.2 目录 `/dir1`

`/dir1` 的 inode：

```text
DInodeArray[1]
mode = DIR
size = 1024
direct[0] = 5
```

`blk 5` 是它的目录块：

```text
blk 5

+---------------------------------------------------+
| dirent: name="a.txt", ino=3, type=REG             |
| dirent: name="b.txt", ino=4, type=REG             |
| empty                                              |
| ...                                                |
+---------------------------------------------------+
```

这表示：

- `/dir1/a.txt` 对应 inode 3
- `/dir1/b.txt` 对应 inode 4

---

### 5.3 目录 `/dir2`

`/dir2` 的 inode：

```text
DInodeArray[2]
mode = DIR
size = 1024
direct[0] = 6
```

`blk 6` 的目录项：

```text
blk 6

+---------------------------------------------------+
| dirent: name="c.txt", ino=5, type=REG             |
| dirent: name="sub",   ino=6, type=DIR             |
| empty                                              |
| ...                                                |
+---------------------------------------------------+
```

---

### 5.4 目录 `/dir2/sub`

`/dir2/sub` 的 inode：

```text
DInodeArray[6]
mode = DIR
size = 1024
direct[0] = 10
```

`blk 10` 的目录项：

```text
blk 10

+---------------------------------------------------+
| dirent: name="d.txt", ino=7, type=REG             |
| empty                                              |
| ...                                                |
+---------------------------------------------------+
```

---

## 6. 各文件在 `DInodeArray[]` 中的分布

多个目录多个文件同时存在时，`DInodeArray[]` 大致可以看成：

```text
DInodeArray
|
|-- [0]  mode=DIR  size=1024  direct[0]=4
|-- [1]  mode=DIR  size=1024  direct[0]=5
|-- [2]  mode=DIR  size=1024  direct[0]=6
|-- [3]  mode=REG  size=200   direct[0]=7
|-- [4]  mode=REG  size=1500  direct[0]=8  direct[1]=9
|-- [5]  mode=REG  size=80    direct[0]=11
|-- [6]  mode=DIR  size=1024  direct[0]=10
|-- [7]  mode=REG  size=0     direct[0]=12
|-- [8]  unused
|-- [9]  unused
`-- ...
```

这里的含义是：

- `DInodeArray[3]` 表示 `a.txt`
- `DInodeArray[4]` 表示 `b.txt`
- `DInodeArray[5]` 表示 `c.txt`
- `DInodeArray[7]` 表示 `d.txt`

---

## 7. 一个 `txt` 文件的 200 字节数据放在哪里

这是最关键的问题。

假设：

- `/dir1/a.txt` 对应 inode 3
- 文件大小是 `200` 字节
- 该文件的 `direct[0] = 7`

那么它的 inode 元数据就是：

```text
DInodeArray[3]
mode = REG
size = 200
direct[0] = 7
direct[1] = 0xFFFFFFFF
...
```

这说明：

- `a.txt` 是普通文件
- 它的有效长度是 `200`
- 它的数据放在 `blk 7`

因此：

```text
a.txt 的 200 字节真实内容，放在 blk 7 的前 200 字节里
```

图示如下：

```text
blk 7  (a.txt 的文件数据块，块大小 1024 字节)

+------------------------------------------------------+
| 0 ~ 199     : a.txt 的 200 字节真实内容              |
| 200 ~ 1023  : 当前文件未使用区域                     |
+------------------------------------------------------+
```

重要结论：

- 文件内容不在 `dirent` 里
- 文件内容不直接放在 `DInodeArray[3]` 结构体本体里
- 文件内容放在 `direct[0]` 指向的数据块里

`dirent` 只负责：

```text
"a.txt" -> ino = 3
```

`DInodeArray[3]` 只负责：

```text
mode = REG
size = 200
direct[0] = 7
```

真正的 200 字节正文在：

```text
blk 7
```

---

## 8. 如果文件超过一个块会怎样

再看 `/dir1/b.txt`，假设它有 `1500` 字节。

那么 inode 元数据可以是：

```text
DInodeArray[4]
mode = REG
size = 1500
direct[0] = 8
direct[1] = 9
direct[2..] = 0xFFFFFFFF
```

这表示：

- 前 `1024` 字节在 `blk 8`
- 剩余 `476` 字节在 `blk 9`

图示如下：

```text
blk 8
+--------------------------------------+
| b.txt 第 0 ~ 1023 字节               |
+--------------------------------------+

blk 9
+--------------------------------------+
| b.txt 第 1024 ~ 1499 字节            |
| 剩余空间未使用                       |
+--------------------------------------+
```

所以 `direct[]` 真正限制的是：

- 一个 inode 最多能直接指向多少个数据块

在当前实现中：

- `FS_BLOCK_SIZE = 1024`
- `NDIRECT = 8`

因此普通文件最大直接容量大约是：

```text
8 * 1024 = 8192 字节
```

---

## 9. 当前目录为什么不是“最多 NDIRECT 个文件”

很多人第一次看到：

```c
uint32_t direct[NDIRECT];
```

会误以为：

- 一个目录最多只能有 `NDIRECT` 个文件

这在当前实现里是不对的。

原因是：

- `direct[]` 表示的是“块号数组”
- 不是“目录项数组”

而且当前目录逻辑只用了：

```text
dir->din.direct[0]
```

也就是说：

- 当前一个目录只使用一个目录块
- 所有目录项都放在这一个块里

目录能容纳多少项，取决于：

```c
DIR_COUNT_MAX = FS_BLOCK_SIZE / sizeof(struct dirent)
```

不是取决于 `NDIRECT`。

因此当前目录容量上限本质是：

```text
一个目录块里最多能放多少个 dirent
```

---

## 10. 运行时 `struct inode *` 在哪里

当上层调用：

```c
fs_open("/dir1/a.txt", O_RDONLY, &ia);
fs_open("/dir2/sub/d.txt", O_RDONLY, &id);
```

内存里会出现运行时 inode 对象：

```text
RAM
|
|-- ia -> struct inode
|        ino = 3
|        din = DInodeArray[3] 的副本
|        refcnt = 1
|
`-- id -> struct inode
         ino = 7
         din = DInodeArray[7] 的副本
         refcnt = 1
```

所以：

- `DInodeArray[3]` 是总表中的正式记录
- `ia` 是打开 `a.txt` 后在 RAM 里临时创建的工作副本

关系可以写成：

```text
dirent("a.txt", ino=3)
        |
        v
DInodeArray[3]
        |
        v
struct inode *ia
```

---

## 11. 最完整的一张总图

把目录项、inode 表和数据块全部连起来，可以画成：

```text
DInodeArray[0]   "/" 目录 inode
mode = DIR
direct[0] = 4
    |
    v
blk 4
    |-- dirent("dir1", ino=1, type=DIR)
    `-- dirent("dir2", ino=2, type=DIR)

dirent("dir1", ino=1)
    |
    v
DInodeArray[1]
mode = DIR
direct[0] = 5
    |
    v
blk 5
    |-- dirent("a.txt", ino=3, type=REG)
    `-- dirent("b.txt", ino=4, type=REG)

dirent("a.txt", ino=3)
    |
    v
DInodeArray[3]
mode = REG
size = 200
direct[0] = 7
    |
    v
blk 7
    `-- a.txt 的 200 字节真实内容

dirent("b.txt", ino=4)
    |
    v
DInodeArray[4]
mode = REG
size = 1500
direct[0] = 8
direct[1] = 9
    |
    +--> blk 8: b.txt 前 1024 字节
    `--> blk 9: b.txt 后 476 字节

dirent("dir2", ino=2)
    |
    v
DInodeArray[2]
mode = DIR
direct[0] = 6
    |
    v
blk 6
    |-- dirent("c.txt", ino=5, type=REG)
    `-- dirent("sub", ino=6, type=DIR)

dirent("sub", ino=6)
    |
    v
DInodeArray[6]
mode = DIR
direct[0] = 10
    |
    v
blk 10
    `-- dirent("d.txt", ino=7, type=REG)

dirent("d.txt", ino=7)
    |
    v
DInodeArray[7]
mode = REG
size = 0
direct[0] = 12
    |
    v
blk 12
    `-- 当前无有效内容
```

---

## 12. 一句话总结

在当前工程里：

- 目录块中的 `dirent` 保存“名字 -> inode号”
- `DInodeArray[ino]` 保存“inode号 -> 元数据”
- `direct[]` 保存“数据块号”
- 文件的真实内容放在数据块里

因此：

- 一个 `txt` 文件有 `200` 字节数据时
- 这 `200` 字节放在它自己的数据块中
- 准确地说，放在 `DInodeArray[该文件ino].direct[0]` 指向的块的前 200 字节

