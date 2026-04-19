# vim 实现与交互说明

## 1. 目标与定位

本工程中的 `vim` 不是完整 Linux Vim，而是一个**面向串口终端的轻量级文本编辑器**。  
它的目标很明确：

- 在 MCU 设备上通过串口直接编辑 VFS/FS 中的文本文件
- 依赖现有 `comm`、`fs`、`heap` 模块，不引入复杂终端解析器
- 提供最小可用的编辑能力：打开、插入、换行、退格、删除字符、保存、退出

当前实现对应文件：

- 头文件：[MY_LTTIT/vim/include/vim.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\vim\include\vim.h)
- 源文件：[MY_LTTIT/vim/source/vim.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\vim\source\vim.c)
- Shell 集成入口：[MY_LTTIT/shell/source/shell.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c)

---

## 2. 模块整体调用链

用户在串口里输入：

```text
> vim /test.txt
```

运行路径如下：

1. `shell_poll()` 持续接收串口字符
2. 用户按回车后，shell 将整行命令放入 `linebuf`
3. `shell_parse()` 把命令拆成 `argv`
4. `shell_exec()` 在 `cmd_table` 中找到 `vim`
5. `cmd_vim()` 调用 `vim_main(shell_path)`
6. `vim_main()` 负责：
   - 从文件系统加载文件到内存缓冲区
   - 进入编辑循环
   - 按键驱动内容修改
   - 执行 `:w`、`:q`、`:wq`、`:x`
   - 退出时释放内存并返回 shell

也就是说，`vim` 本质上是：

```text
shell 命令层
    -> vim_main()
        -> buf_load()
        -> 编辑循环
        -> buf_save()
        -> buf_free()
```

---

## 3. 关键数据结构

### 3.1 `struct line`

定义：

```c
struct line {
    char *data;
    int len;
};
```

作用：

- 表示一行文本
- `data` 指向这一行的字符串内容
- `len` 表示这一行当前有效长度，不含结尾 `\0`

例如文件内容为：

```text
111
222
333
```

加载到内存后可理解为：

```text
lines[0] -> "111", len=3
lines[1] -> "222", len=3
lines[2] -> "333", len=3
```

### 3.2 `struct buffer`

定义：

```c
struct buffer {
    struct line *lines;
    int line_count;
    int cursor_x;
    int cursor_y;
};
```

作用：

- `lines`：整个文件的“行数组”
- `line_count`：当前文件共有多少行
- `cursor_x`：光标位于当前行的第几个字符
- `cursor_y`：光标位于第几行

这就是 `vim` 的核心运行态。  
所有编辑动作，最终都是在修改这个结构体内部的字段。

例如刚打开一个空文件时：

```text
lines[0] = ""
line_count = 1
cursor_x = 0
cursor_y = 0
```

### 3.3 `empty_line` 与 `empty_buf`

定义：

```c
static struct line empty_line = { .data = "", .len = 0 };
static struct buffer empty_buf = {
    .lines = &empty_line,
    .line_count = 1,
    .cursor_x = 0,
    .cursor_y = 0,
};
```

作用：

- 不是实际编辑区
- 退出时用于快速绘制一个“空屏状态”
- 避免退出前还在屏幕上残留旧文件内容

### 3.4 `g_vim_status`

定义：

```c
static char g_vim_status[VIM_SCREEN_BUF];
```

作用：

- 保存状态栏消息
- 例如 `"written"`、`"write failed"`、`"unknown command"`
- `screen_draw()` 会在非插入模式下把它显示到底部状态行

---

## 4. 头文件参数的作用

[MY_LTTIT/vim/include/vim.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\vim\include\vim.h) 中定义了几个关键宏：

```c
#define VIM_SMALL_LOAD_BUF   64
#define VIM_SMALL_SAVE_BUF   64
#define VIM_INITIAL_LINES    4
#define VIM_CMD_BUF_SIZE     32
#define VIM_SCREEN_BUF       64
```

其中真正参与当前实现的主要是：

- `VIM_SMALL_LOAD_BUF`
  - 小文件读取时优先走栈缓冲区，减少堆分配
- `VIM_SMALL_SAVE_BUF`
  - 小文件保存时优先走栈缓冲区
- `VIM_CMD_BUF_SIZE`
  - `:wq`、`:q` 等命令缓冲区长度
- `VIM_SCREEN_BUF`
  - 屏幕控制序列和状态消息缓冲区大小

`VIM_INITIAL_LINES` 在当前版本里还没有真正使用，可以看成是预留参数。

---

## 5. 内存辅助函数

### 5.1 `dup_str(const char *s)`

作用：

- 在堆上复制一份字符串
- 常用于把文件中的一行内容复制成 `line.data`

结构体变化：

- 不直接改 `buffer`
- 但它返回的新地址通常会赋给 `b->lines[i].data`

例如：

```c
b->lines[0].data = dup_str("111");
b->lines[0].len = 3;
```

### 5.2 `grow_line(char *old, int old_len, int new_len)`

作用：

- 为一行文本重新申请更大的空间
- 拷贝旧内容
- 释放旧内存

典型用途：

- 插入字符后，当前行需要变长
- 合并两行时，前一行需要扩大容量

结构体变化：

- 会让某个 `line.data` 指向新的堆内存地址
- `line.len` 一般在调用者里再更新

### 5.3 `grow_lines(struct line *old, int old_count, int new_count)`

作用：

- 扩容“行数组”
- 常见于插入新行时，从 `N` 行扩为 `N+1` 行

结构体变化：

- `b->lines` 可能换成新的数组地址
- `b->line_count` 由调用者更新

---

## 6. 文件加载流程

### 6.1 `buf_load(struct buffer *b, const char *path)`

这是 `vim` 启动时最关键的初始化函数。

它做了两类事情：

1. 如果文件不存在，创建一个“空缓冲区”
2. 如果文件存在，把文件内容按行拆开，装入 `buffer`

### 6.2 文件不存在时的结构体变化

假设执行：

```text
vim /new.txt
```

而 `/new.txt` 还不存在。

`buf_load()` 内部检测到 `fs_open(path, 0, &ino) < 0`，就会创建一个单行空缓冲区：

```text
初始前：
b->lines = NULL
b->line_count = 0

完成后：
b->lines[0].data = ""
b->lines[0].len  = 0
b->line_count    = 1
b->cursor_x      = 0
b->cursor_y      = 0
```

此时屏幕上看起来像是一个空文件，但实际上内存里已经有一行空串。

### 6.3 文件存在时的结构体变化

假设 `/test.txt` 文件内容为：

```text
111
222
333
```

`buf_load()` 执行步骤：

1. `fs_open()` 打开文件
2. `fs_get_size()` 获取文件总长度
3. 小文件走 `small[64]` 栈缓冲区，大文件走 `heap_malloc`
4. `fs_read()` 把文件读入内存
5. `strtok_r(buf, "\n", &save_ptr)` 按 `\n` 切分
6. 每切出一行，就：
   - `grow_lines()` 扩大行数组
   - `dup_str(p)` 为这一行复制字符串
   - 写入 `b->lines[b->line_count]`
7. 最后光标归位到 `(0, 0)`

加载后的 `buffer` 变化为：

```text
lines[0].data = "111", len=3
lines[1].data = "222", len=3
lines[2].data = "333", len=3
line_count    = 3
cursor_x      = 0
cursor_y      = 0
```

### 6.4 一个重要细节

当前切分只按 `\n` 处理，不主动去掉 `\r`。  
这意味着如果文件本身是 Windows 风格 `\r\n`，而底层文件里真的存了 `\r`，那么某些行尾可能会把 `\r` 一起保留在字符串里。

当前系统中，`vim` 保存时统一写入的是 `\n`，因此本工程内通过 `vim` 反复编辑的文件通常不会再积累这个问题。

---

## 7. 编辑期的核心函数

### 7.1 `buf_insert_char(struct buffer *b, char c)`

作用：

- 在当前光标位置插入一个字符
- 光标右移一位

假设当前行为 `"1234"`，光标在 `2` 后面，即：

```text
12|34
```

内部动作：

1. 找到当前行 `ln = &b->lines[b->cursor_y]`
2. `grow_line()` 扩容这一行
3. `memmove()` 把光标后的内容整体后移一格
4. 把新字符写到 `cursor_x`
5. `ln->len++`
6. `b->cursor_x++`

结构体变化示例：

```text
插入前：
lines[0].data = "1234"
lines[0].len  = 4
cursor_x      = 2
cursor_y      = 0

插入字符 'A' 后：
lines[0].data = "12A34"
lines[0].len  = 5
cursor_x      = 3
cursor_y      = 0
```

### 7.2 `buf_backspace(struct buffer *b)`

作用：

- 处理退格键
- 分两种情况：
  - 光标不在行首：删除前一个字符
  - 光标在行首：与上一行合并

#### 情况 A：行内退格

例如：

```text
12|34
```

退格后：

```text
1|34
```

结构体变化：

```text
删除前：
data = "1234", len=4, cursor_x=2

删除后：
data = "134",  len=3, cursor_x=1
```

#### 情况 B：行首退格，触发行合并

例如当前内容：

```text
111
|222
333
```

这里光标位于第 2 行行首，也就是：

```text
cursor_y = 1
cursor_x = 0
```

退格后的过程：

1. 找到上一行 `pl = &b->lines[prev]`
2. 扩容上一行，容量足以容纳两行拼接
3. 把当前行内容 `"222"` 接到上一行 `"111"` 后面
4. 释放当前行 `ln->data`
5. 用 `memmove()` 把下面的行整体上移
6. `line_count--`
7. 光标跳到合并后的连接处

变化结果：

```text
操作前：
lines[0] = "111"
lines[1] = "222"
lines[2] = "333"
line_count = 3
cursor_x = 0
cursor_y = 1

操作后：
lines[0] = "111222"
lines[1] = "333"
line_count = 2
cursor_x = 3
cursor_y = 0
```

这里 `cursor_x = 3`，正好落在原来上一行的末尾。

### 7.3 `buf_newline(struct buffer *b)`

作用：

- 在光标处断开当前行
- 把右侧内容移动到新的一行

例如当前行为：

```text
123|456
```

按回车后会变成：

```text
123
|456
```

内部动作：

1. 取出当前行 `ln`
2. 把光标右边的内容复制成 `right`
3. 当前行在光标处截断：
   - `ln->data[b->cursor_x] = '\0'`
   - `ln->len = b->cursor_x`
4. `grow_lines()` 扩展行数组
5. 通过 `memmove()` 给新行腾位置
6. 新行写入 `right`
7. `line_count++`
8. 光标移到下一行开头

结构体变化示例：

```text
操作前：
lines[0] = "123456", len=6
line_count = 1
cursor_x = 3
cursor_y = 0

操作后：
lines[0] = "123", len=3
lines[1] = "456", len=3
line_count = 2
cursor_x = 0
cursor_y = 1
```

### 7.4 `buf_delete_char(struct buffer *b)`

作用：

- 对应普通模式中的 `x`
- 删除光标当前位置的字符
- 不会改变行数

例如：

```text
12|34
```

按 `x` 后：

```text
12|4
```

结构体变化：

```text
删除前：
data = "1234", len=4, cursor_x=2

删除后：
data = "124", len=3, cursor_x=2
```

这里要注意：`cursor_x` 不会自动右移。

---

## 8. 保存流程

### 8.1 `buf_save(struct buffer *b, const char *path)`

作用：

- 将当前 `buffer` 中的所有行重新拼接成文件内容
- 每行后面补一个 `\n`
- 写回文件系统

保存逻辑：

1. `fs_open(path, O_CREAT | O_RDWR, &ino)` 打开或创建文件
2. 计算总写入长度 `total`
3. 若 `total <= VIM_SMALL_SAVE_BUF`，走栈缓冲区 `tmp[64]`
4. 否则使用 `heap_malloc(total)`
5. 将每一行依次复制到输出缓冲区
6. 每一行后统一写入 `'\n'`
7. `fs_truncate(ino, 0U)` 清空旧文件
8. `fs_write(ino, 0U, mem, total)` 写入新内容
9. `fs_close(ino)`

### 8.2 保存后的文件格式

假设内存中：

```text
lines[0] = "111"
lines[1] = "222"
lines[2] = "333"
```

最终写回文件的是：

```text
111\n
222\n
333\n
```

也就是每行最后都有一个换行符，包括最后一行。

这也是为什么用 `cat` 查看时，文件会自然按行显示。

---

## 9. 退出与资源释放

### 9.1 `buf_free(struct buffer *b)`

作用：

- 释放整个编辑缓冲区占用的堆内存

执行内容：

1. 逐行 `heap_free(b->lines[i].data)`
2. 再 `heap_free(b->lines)`
3. 将：
   - `b->lines = NULL`
   - `b->line_count = 0`

这样可以避免退出编辑器后残留内存泄漏。

### 9.2 `vim_set_status(const char *msg)`

作用：

- 更新状态栏信息
- 传 `NULL` 就是清空状态

例如：

- 保存成功后设为 `"written"`
- 输入错误命令后设为 `"unknown command"`

---

## 10. 串口按键读取与 CR/LF 处理

### 10.1 `vim_read_key(int *skip_next_lf)`

这是串口场景里非常关键的一个函数。

很多终端在按一次回车时，实际发送的是：

```text
'\r' + '\n'
```

如果不处理，编辑器会把一次回车当成两次输入，导致：

- 多插入一个空行
- 命令模式读取异常
- `:wq` 看起来像“卡住”

当前实现通过 `skip_next_lf` 解决这个问题：

1. 收到 `'\r'` 时，不直接返回 `'\r'`
2. 转换成统一的 `'\n'`
3. 同时设置 `*skip_next_lf = 1`
4. 下一次如果读到的正好是 `'\n'`，就跳过

结果是：

- 无论终端发 `\r`、`\n` 还是 `\r\n`
- 上层编辑逻辑都统一只看到一个 `'\n'`

### 10.2 `vim_read_command(char *cmd, int cmd_len, int *skip_next_lf)`

作用：

- 读取 `:` 后面的命令字符串
- 直到用户按回车

支持：

- 正常字符输入
- 退格删除命令字符
- 过滤控制字符

例如输入：

```text
:wq
```

最终 `cmd` 中得到：

```text
"wq"
```

---

## 11. 屏幕刷新机制

### 11.1 `screen_draw(struct buffer *b, int insert_mode)`

作用：

- 每轮编辑循环重新绘制整个屏幕

核心 ANSI 控制序列：

- `\x1b[2J`
  - 清屏
- `\x1b[H`
  - 光标回到左上角
- `\x1b[%d;1H`
  - 把光标移动到某一行第 1 列
- `\x1b[2K`
  - 清除当前整行

绘制顺序：

1. 清屏
2. 从第一行开始打印所有文本行
3. 移动到底部状态行
4. 如果是插入模式，显示 `-- INSERT --`
5. 否则显示状态消息
6. 再把光标移动回真实编辑位置

例如 `buffer` 为：

```text
lines[0] = "111"
lines[1] = "222"
cursor_x = 1
cursor_y = 1
insert_mode = 1
```

屏幕大致会表现为：

```text
111
222

-- INSERT --
```

然后光标停在第二行第二列附近。

### 11.2 当前刷新方式的特点

当前实现是“全屏重绘”，优点和代价都很明显。

优点：

- 实现简单
- 状态一致性高
- 不必维护复杂的局部更新逻辑

代价：

- 每按一次键都会整屏刷新
- 在低速串口或慢终端上可能出现闪烁

对于 MCU 调试环境，这是一个可以接受的工程折中。

---

## 12. `vim_main()` 主循环详解

### 12.1 启动阶段

`vim_main(const char *path)` 是整个模块入口。

启动时它会：

1. 清空局部 `struct buffer buf`
2. 清空状态栏
3. 调用 `buf_load(&buf, path)`
4. 设置：
   - `insert_mode = 0`
   - `skip_next_lf = 0`

因此刚进入编辑器时，默认是**普通模式**。

### 12.1.1 `vim` 的完整运行流程

如果从“用户输入命令”开始看，`vim` 的完整流程如下：

```text
串口输入 "vim test.txt"
    ->
shell_poll()
    ->
shell_parse()
    ->
shell_exec()
    ->
cmd_vim()
    ->
vim_main(path)
    ->
buf_load()
    ->
主循环:
    光标修正
    -> screen_draw()
    -> vim_read_key()
    -> 普通模式 / 插入模式 / 命令模式处理
    -> 修改 buffer
    -> 继续循环
    ->
执行 :w / :wq / :q / :x
    ->
buf_save()（如果需要）
    ->
buf_free()
    ->
返回 shell
```

也可以把它理解成 5 个阶段：

1. `shell` 接收到 `vim <path>` 命令
2. `cmd_vim()` 调用 `vim_main()` 进入编辑器
3. `buf_load()` 把文件内容加载成 `struct buffer`
4. `vim_main()` 进入“绘制屏幕 + 读按键 + 修改 buffer”的循环
5. 用户执行保存或退出命令后，释放内存并返回 `shell`

这也是整个 `vim` 模块的主干链路：

```text
shell -> vim_main -> load -> edit -> save/quit -> free -> shell
```

### 12.2 每轮循环前的边界修正

进入循环后，首先做光标合法性修正：

- `cursor_y >= line_count` 时拉回最后一行
- `cursor_y < 0` 时拉回第 0 行
- `cursor_x > 当前行长度` 时拉回行尾
- `cursor_x < 0` 时拉回 0

这样做的目的是保证：

- 上一轮操作即使引起了行数变化或行长变化
- 当前轮绘制和后续编辑仍然不会越界

### 12.3 普通模式行为

当 `insert_mode == 0` 时，按键解释如下：

- `i`
  - 进入插入模式
- `h`
  - 光标左移
- `l`
  - 光标右移
- `j`
  - 光标下移
- `k`
  - 光标上移
- `x`
  - 删除当前字符
- `:`
  - 进入命令输入
- `ESC`
  - 保持普通模式，并清空状态

### 12.4 插入模式行为

当 `insert_mode != 0` 时：

- 普通可打印字符 -> `buf_insert_char()`
- 回车 -> `buf_newline()`
- 退格 -> `buf_backspace()`
- `ESC` -> 退出插入模式
- 控制字符（小于 `0x20`）一般忽略

### 12.5 命令模式行为

当普通模式下输入 `:` 时，`vim_main()` 会：

1. 把光标移到底部状态行并显示 `:`
2. 调用 `vim_read_command()`
3. 根据字符串执行命令

当前支持的命令：

- `:w`
  - 调用 `buf_save()`
  - 成功则状态栏显示 `written`
- `:q`
  - 不保存，直接退出
- `:wq`
  - 保存并退出
- `:x`
  - 保存并退出

不支持的命令会显示：

```text
unknown command
```

### 12.6 用一个实际操作把 `vim_main()` 串起来

下面用一个真实编辑过程，把 `vim_main()` 在运行时做的事串起来。

假设用户在串口中输入：

```text
> vim note.txt
```

然后依次操作：

```text
i
111
222
ESC
:wq
```

对应的内部流程是：

1. `shell_exec()` 找到命令 `vim`
2. `cmd_vim()` 将路径整理成绝对路径后调用 `vim_main("/note.txt")`
3. `vim_main()` 调用 `buf_load()`
4. 如果文件不存在，`buf_load()` 创建一个只有一行空串的 `buffer`
5. `vim_main()` 设置：
   - `insert_mode = 0`
   - `skip_next_lf = 0`
6. 进入主循环，先 `screen_draw()` 把当前空文件画出来
7. 用户输入 `i`，普通模式切到插入模式
8. 用户输入 `111`
   - 每个字符都触发 `buf_insert_char()`
   - 当前行逐步变成 `"1"`、`"11"`、`"111"`
9. 用户按回车
   - `vim_read_key()` 将终端回车统一转换成 `\n`
   - `buf_newline()` 把当前行从光标处断开，新增下一行
10. 用户输入 `222`
   - 再次通过 `buf_insert_char()` 写入第二行
11. 用户按 `ESC`
   - `vim_main()` 退出插入模式，回到普通模式
12. 用户输入 `:wq`
   - `vim_read_command()` 读到命令字符串 `"wq"`
   - `buf_save()` 把 `buffer` 拼回文件内容并写入文件系统
   - `screen_draw(&empty_buf, 0)` 用空缓冲区清理屏幕显示
   - `buf_free()` 释放编辑期间申请的所有堆内存
13. `vim_main()` 返回
14. shell 重新显示提示符 `>`

最终保存到文件系统中的内容为：

```text
111\n
222\n
```

因此可以看到，`vim_main()` 并不直接“编辑文件本身”，而是：

1. 先把文件加载到内存
2. 在内存中修改 `buffer`
3. 最后再统一写回文件

---

## 13. 用具体例子看结构体如何变化

下面用一个完整过程说明 `buffer` 的变化。

### 13.1 场景：新建并编辑 `/note.txt`

用户输入：

```text
> vim /note.txt
```

#### 步骤 1：刚打开文件

如果文件不存在，`buf_load()` 后：

```text
lines[0] = ""
line_count = 1
cursor_x = 0
cursor_y = 0
insert_mode = 0
```

#### 步骤 2：按 `i` 进入插入模式

变化：

```text
insert_mode: 0 -> 1
```

`buffer` 内容不变。

#### 步骤 3：依次输入 `1` `1` `1`

每输入一次都执行 `buf_insert_char()`。

最终：

```text
lines[0] = "111"
line_count = 1
cursor_x = 3
cursor_y = 0
```

#### 步骤 4：按回车

执行 `buf_newline()`：

```text
操作前：
lines[0] = "111"
cursor_x = 3
cursor_y = 0

操作后：
lines[0] = "111"
lines[1] = ""
line_count = 2
cursor_x = 0
cursor_y = 1
```

#### 步骤 5：输入 `222`

结果：

```text
lines[0] = "111"
lines[1] = "222"
line_count = 2
cursor_x = 3
cursor_y = 1
```

#### 步骤 6：按 `ESC`

变化：

```text
insert_mode: 1 -> 0
```

文本缓冲区不变。

#### 步骤 7：输入 `:wq`

内部执行：

1. `vim_read_command()` 读到 `"wq"`
2. `buf_save()` 将内容写成：

```text
111\n
222\n
```

3. `screen_draw(&empty_buf, 0)` 清理显示
4. `buf_free(&buf)` 释放内存
5. 返回 shell

退出前最后一次有效 `buffer` 为：

```text
lines[0] = "111"
lines[1] = "222"
line_count = 2
cursor_x = 3
cursor_y = 1
```

退出后：

```text
buf.lines = NULL
buf.line_count = 0
```

---

## 14. 与 shell 的集成方式

### 14.1 命令表注册

在 [MY_LTTIT/shell/source/shell.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c) 中有：

```c
static const struct cmd_entry cmd_table[] = {
    {"help", cmd_help},
    {"mem", cmd_mem},
    {"demo", cmd_demo},
    {"ls", cmd_ls},
    {"cat", cmd_cat},
    {"touch", cmd_touch},
    {"mkdir", cmd_mkdir},
    {"cd", cmd_cd},
    {"vfs", cmd_vfs},
    {"vim", cmd_vim},
    {NULL, NULL}
};
```

这说明 `vim` 已经是 shell 一级命令。

### 14.2 `cmd_vim()`

逻辑很简单：

```c
static int cmd_vim(int argc, char **argv)
{
    if (argc < 2) {
        comm_write("usage: vim <path>\r\n", 19);
        return -1;
    }

    make_abs_path(shell_path, argv[1]);
    vim_main(shell_path);
    return 0;
}
```

作用：

1. 检查参数是否存在
2. 把相对路径转成绝对路径
3. 调用 `vim_main()`

例如当前目录为 `/demo`，用户输入：

```text
vim note.txt
```

则最终实际打开的是：

```text
/demo/note.txt
```

---

## 15. 为什么之前会出现 `:wq` 卡住和文本阶梯缩进

### 15.1 `:wq` 卡住的根因

串口终端通常发送的是 `\r\n`。  
如果编辑器把它当成两个回车：

- 第一个回车结束命令输入
- 第二个回车又会被下一轮循环读到

这会造成状态机错乱，看起来像“按了 `:wq` 没退出”。

现在通过 `vim_read_key()` 中的 `skip_next_lf` 已经修正。

### 15.2 `cat` 查看出现阶梯缩进的根因

之前文件里保存的是 `\n`，而某些串口终端显示新行时要求 `\r\n` 才会真正回到行首。  
如果只发 `\n`，光标会下移但不回到第 1 列，于是就会看到：

```text
111
   222
      333
```

这不是 `vim` 把空格写进了文件，而是**终端显示换行方式不一致**。

当前 shell 中 `cmd_cat()` 已经使用 `shell_write_text()`，把输出里的 `\n` 转为 `\r\n`，因此在 MobaXterm 上显示正常。

---

## 16. 当前版本支持与限制

### 16.1 已支持

- 打开已有文件
- 新建空文件后编辑
- 普通模式移动光标：`h j k l`
- 进入插入模式：`i`
- 插入字符
- 回车换行
- 退格删除
- 普通模式 `x` 删除字符
- `:w`
- `:q`
- `:wq`
- `:x`

### 16.2 当前限制

- 不支持方向键转义序列
- 不支持页滚动
- 不支持行号显示
- 不支持搜索、替换、撤销
- 不支持真正的命令历史
- 全屏重绘，串口较慢时可能闪烁
- 对超大文件不友好，整个文件会被一次性加载到内存

---

## 17. 推荐使用方式

串口中建议按下面流程操作：

1. 输入 `vim test.txt`
2. 按 `i` 进入插入模式
3. 输入文本内容
4. 需要换行时按回车
5. 输入完成后按 `ESC`
6. 输入 `:wq` 保存并退出
7. 用 `cat test.txt` 验证内容

示例：

```text
> vim test.txt
  i
  111
  222
  333
  ESC
  :wq
> cat test.txt
111
222
333
```

---

## 18. 总结

这个 `vim` 的实现可以概括为一句话：

**把文件内容加载成“行数组”，用一个 `buffer` 记录全文和光标位置，再通过串口按键驱动对这个 `buffer` 做增删改，最后重新拼接并写回文件。**

如果从工程角度看，最关键的设计点有三个：

1. 用 `struct buffer` 统一表示编辑中的整份文本
2. 用 `vim_read_key()` 统一终端回车差异
3. 用 `screen_draw()` 做简单可靠的整屏刷新

因此它虽然功能简化，但链路是完整的：

```text
shell -> vim_main -> load -> edit -> save -> free -> shell
```

对于 MCU 串口文件编辑场景，这是一套足够轻量、容易维护、已经实测可用的方案。
