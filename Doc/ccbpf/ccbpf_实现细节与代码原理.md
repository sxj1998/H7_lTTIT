# ccBPF 实现细节与代码原理

## 1. 文档目的

这份文档只讲当前工程里的 `ccBPF` 实现和你现在实际在用的运行方式，也就是：

- C 源码在 PC 上编辑
- 通过串口传到板子文件系统
- 板上编译成 BPF image
- 挂到指定 hook
- 运行时改变逻辑，不重新烧录主固件

相关入口代码：

- [ccbpf.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\ccBPF\vm\bpf\source\ccbpf.c)
- [shell.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c)
- [main.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\main.c)
- [csc_bpf_demo.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c)
- [push_ccbpf.ps1](F:\CODE_STUDY\MCU\my_lttit\tools\push_ccbpf.ps1)
- [led_rule.cc](F:\CODE_STUDY\MCU\my_lttit\tools\examples\led_rule.cc)

## 2. 当前工程里的 ccBPF 是怎么工作的

当前工程里的 `ccBPF` 不是 Linux eBPF，也不是 MCU 直接执行文本 C 源码。

它的实际运行链路是：

```text
cc 源码
  -> 词法/语法分析
  -> IR
  -> IR lowering
  -> BPF 指令
  -> 打包成 CCBPF image
  -> hook_attach
  -> hook_run
  -> VM 执行
```

也就是说，板上运行的是编译后的 BPF image，不是原始 `.cc` 文本。

## 3. Hook 系统怎么组织

### 3.1 hook 表

hook 管理在 [ccbpf.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\ccBPF\vm\bpf\source\ccbpf.c)。

当前静态 hook 表是：

- `hook_udp_input`
- `hook_tcp_input`
- `hook_sched`

定义位置在 [ccbpf.c:16](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\ccBPF\vm\bpf\source\ccbpf.c#L16) 的 `g_hooks[]`。

这意味着：不是任意字符串都能挂，必须是代码里预置好的 hook 名称。

### 3.2 hook attach / detach / run

核心函数：

- `hook_attach()`: [ccbpf.c:32](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\ccBPF\vm\bpf\source\ccbpf.c#L32)
- `hook_detach()`: [ccbpf.c:56](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\ccBPF\vm\bpf\source\ccbpf.c#L56)
- `hook_run()`: [ccbpf.c:75](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\ccBPF\vm\bpf\source\ccbpf.c#L75)

运行逻辑很直接：

1. `hook_attach()` 找到指定 hook
2. 把 image 通过 `ccbpf_load_from_memory()` 解析成程序对象
3. 挂到 hook 对应的链表头部
4. `hook_run()` 运行该 hook 上挂着的所有程序
5. 返回最后一个程序的返回值

这里有一个重要细节：`hook_run()` 会遍历链表，但最终只返回 `last_ret`。所以如果一个 hook 上挂了多个程序，最后一个程序的返回值会覆盖前面的返回值。

## 4. image 是怎么加载的

### 4.1 加载入口

image 加载入口是 `ccbpf_load_from_memory()`，位于 [ccbpf.c:90](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\ccBPF\vm\bpf\source\ccbpf.c#L90)。

它主要做四件事：

1. 检查 `magic`
2. 检查 `code_offset/code_size` 是否越界
3. 把 BPF 指令复制到 `prog->insns`
4. 解析 data 区和字符串表

因此 `hook_attach()` 并不是简单保存一个字节数组，而是把 image 解释成 `struct ccbpf_program`。

### 4.2 运行入口

真正执行时走的是 `ccbpf_run_frame()`，位于 [ccbpf.c:201](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\ccBPF\vm\bpf\source\ccbpf.c#L201)。

它会调用：

```c
ccbpf_vm_exec(prog, prog->insns, frame, frame_size, frame_size);
```

也就是说，hook 函数看到的 `ctx`，本质上就是调用者传进来的 `frame`。

## 5. shell 侧的运行时加载链路

### 5.1 为什么你可以“运行时改逻辑”

你现在采用的方式，不是改 MCU 主程序再整包烧录，而是：

1. 在 PC 上修改 `tools/examples/led_rule.cc`
2. 通过串口传到板子文件系统
3. 在板上执行 `bpf_hook hook_sched /bpf/led_rule.cc`
4. shell 读取源码文件
5. shell 在板上编译
6. 编译结果 attach 到 hook

所以改的是“可加载逻辑”，不是主固件。

### 5.2 shell 里的关键函数

[shell.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c) 里核心函数有三个：

- `shell_load_text_file()`: [shell.c:68](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c#L68)
- `shell_compile_ccbpf()`: [shell.c:122](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c#L122)
- `cmd_bpf_hook()`: [shell.c:685](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c#L685)

`cmd_bpf_hook()` 的流程是：

```text
bpf_hook <hook_name> [src_path]
  -> 如果给了 src_path，就从 FS 读文本
  -> 否则使用内置 g_default_sched_src
  -> shell_compile_ccbpf()
  -> hook_detach(hook_name)
  -> hook_attach(hook_name, image, image_len)
```

所以 `bpf_hook` 命令本身已经包含“重新编译并替换 hook”的语义。

### 5.3 bpf_put 做了什么

`cmd_bpf_put()` 位于 [shell.c:773](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c#L773)。

它的作用不是编译，而是把原始文本文件写进板上的文件系统：

```text
bpf_put <remote_path> <size>
  -> shell_read_exact()
  -> fs_open()
  -> fs_write()
```

所以链路实际上分成两步：

- `bpf_put`：传文件
- `bpf_hook`：编译并挂载

## 6. 板上编译器是怎么串起来的

`shell_compile_ccbpf()` 里把整个编译链串起来了：

1. `compiler_init(...)`
2. `ir_init()`
3. `lexer_set_input_buffer(src, src_len)`
4. `lexer_init(&lex)`
5. `parser_new(&lex)`
6. `parser_program(parser)`
7. `ir_mes_get(&im)`
8. `bpf_builder_init(&builder, ...)`
9. `ir_lower_program(im.ir_head, im.label_count, &builder)`
10. `ccbpf_pack_memory(...)`

这说明你传到板上的 `.cc` 文件不是被 shell 直接解释执行，而是完整经过了：

```text
源码 -> 前端 -> IR -> BPF builder -> image
```

## 7. 当前 screen hook 是怎么接到 LCD 的

### 7.1 main.c 的 hook 上下文

当前 `hook_sched` 已经接到了屏幕刷新逻辑。相关代码在 [main.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\main.c)。

关键位置：

- `struct screen_hook_frame`: [main.c:26](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\main.c#L26)
- `kScreenLines[]`: [main.c:31](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\main.c#L31)
- `ScreenTask()`: [main.c:292](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\main.c#L292)

上下文字段是：

- `tick`
- `page`

当前任务循环里会构造 `frame`，然后执行：

```c
hook_ret = hook_run("hook_sched", (uint8_t *)&frame, sizeof(frame));
page = hook_ret & 1U;
```

也就是说，你的 hook 返回值并不是直接去画屏，而是先被主程序解释成“屏幕页号”。

### 7.2 为什么现在能切换 HELLO WORLD / TEST

主程序定义了：

- `kScreenLines[0] = "HELLO WORLD"`
- `kScreenLines[1] = "TEST"`

然后 `ScreenTask()` 里根据：

```c
page = hook_ret & 1U;
```

来决定 LCD 第 112 行显示哪一个字符串。

因此你在 `led_rule.cc` 里真正要改的是：

- 返回 0，显示 `HELLO WORLD`
- 返回 1，显示 `TEST`
- 返回别的值，也会被 `& 1U` 折叠成 0 或 1

## 8. 当前示例源码是什么意思

当前示例文件是 [led_rule.cc](F:\CODE_STUDY\MCU\my_lttit\tools\examples\led_rule.cc)。

直观理解如下：

```c
struct screen_hook_frame {
    unsigned int tick;
    unsigned int page;
};

int hook(void *ctx)
{
    struct screen_hook_frame *f;

    f = (struct screen_hook_frame *)&ctx[0];
    return f->tick;
}
```

因为主程序里用 `hook_ret & 1U` 取最低位，所以这段代码等价于：

```text
tick 偶数 -> 返回偶数 -> page=0 -> HELLO WORLD
tick 奇数 -> 返回奇数 -> page=1 -> TEST
```

这就是现在屏幕来回切换的根本原因。

## 9. ccbpf test 实际验证了什么

除了 `hook_sched` 的运行时加载，工程里还有一个自测入口 `ccbpf_demo_self_test()`，位于 [csc_bpf_demo.c:333](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c#L333)。

它做了两层验证。

### 9.1 先验证“编译后程序对象能直接运行”

它会：

1. 用内置源码生成 IR 和 BPF 指令
2. 打包成 image
3. `ccbpf_load_from_memory()`
4. `ccbpf_run_frame()`
5. 检查结果是否等于 `30000`

这验证的是 VM 本身可用。

### 9.2 再验证“hook 机制可用”

然后它再：

1. `hook_detach("hook_udp_input")`
2. `hook_attach("hook_udp_input", image, image_len)`
3. `hook_run("hook_udp_input", ...)`
4. 再次检查结果是否等于 `30000`

这验证的是：

- hook 表查找正常
- attach/detach 正常
- hook_run 调度正常

## 10. 你实际使用时的完整链路

你当前最常用的工作流可以写成：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\push_ccbpf.ps1 `
  -LocalPath .\tools\examples\led_rule.cc `
  -RemotePath /bpf/led_rule.cc `
  -HookName hook_sched
```

脚本内部做的是：

1. 打开 `COM3`
2. 发送 `bpf_put /bpf/led_rule.cc <size>`
3. 发送原始源码文本
4. 等板子返回 `bpf_put ok`
5. 发送 `bpf_hook hook_sched /bpf/led_rule.cc`
6. 等板子返回 `bpf_hook ok`

这套流程的关键点不是“串口发了一段命令”，而是：

- 板上有文件系统
- 板上 shell 能读文件
- 板上编译器能编译 `.cc`
- 板上 hook 系统能热替换逻辑

## 11. 为什么之前会出现串口 shell 失效

前面已经验证过一个关键问题：串口工具如果打开 `COM3` 时把 `DTR/RTS` 拉高，板子可能被复位。

复位后会发生三件事：

1. shell 会暂时中断
2. 运行时 attach 的 hook 会消失
3. 如果文件系统不保留该文件，`/bpf/led_rule.cc` 也可能不存在

因此我们已经把 [push_ccbpf.ps1](F:\CODE_STUDY\MCU\my_lttit\tools\push_ccbpf.ps1) 调整为禁用 `DTR/RTS`，这是运行时加载稳定生效的必要条件之一。

## 12. 你修改自己逻辑时该怎么写

你现在应该把 `hook(void *ctx)` 当成“一个根据输入 frame 计算返回值的函数”。

对当前 `hook_sched` 来说，最实用的写法就是围绕 `tick` 决定页号。

例如每 8 次切一次：

```c
struct screen_hook_frame {
    unsigned int tick;
    unsigned int page;
};

int hook(void *ctx)
{
    struct screen_hook_frame *f;
    unsigned int group;

    f = (struct screen_hook_frame *)&ctx[0];
    group = f->tick / 8U;
    return group & 1U;
}
```

这段逻辑含义是：

- 连续 8 个 tick 返回 0
- 再连续 8 个 tick 返回 1
- 屏幕会以更慢的节奏切换 `HELLO WORLD` / `TEST`

## 13. 当前能力边界

你现在已经具备的是：

- 运行时替换 hook 逻辑
- 不重烧主固件
- 用串口把源码传到板子
- 让屏幕行为跟随 hook 返回值变化

你现在还没有的是：

- 直接在 MCU shell 里在线编辑并增量编译复杂工程源码
- 修改主固件 C 函数后立即热替换任意函数体
- 任意地址 patch 原生机器码

所以更准确的说法应该是：

```text
当前项目支持的是“可控范围内的运行时逻辑注入”，不是“完整 C 固件热更新”。
```
