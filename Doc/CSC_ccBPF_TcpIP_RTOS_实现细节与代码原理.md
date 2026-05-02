# CSC / ccBPF / TcpIp / RTOS 实现细节与代码原理

## 1. 文档目的

这份文档面向当前工程 `MY_LTTIT`，说明四个核心模块在本工程中的实际实现方式：

- `CSC`
- `ccBPF`
- `TcpIp`
- `RTOS`

重点不是抽象概念，而是回答下面几个问题：

1. 代码放在哪里
2. 模块之间怎么连起来
3. 运行时数据怎样流动
4. shell 命令最终会打到哪一层
5. 当前工程相对 `nodeA` 原始代码做了哪些工程化适配

相关代码主入口：

- [main.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/main.c)
- [shell.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/shell/source/shell.c)
- [csc_bpf_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/csc_bpf_demo.c)
- [tcpip_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/tcpip_demo.c)
- [schedule.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/source/schedule.c)

## 2. 系统整体结构

当前工程的主控制路径可以概括为：

```text
硬件初始化
  -> shell / FS / VFS 初始化
  -> LCD 初始化
  -> RTOS 调度器初始化
  -> 创建 ShellTask / ScreenTask
  -> scheduler_start()
  -> 用户通过 COM3 输入命令
  -> shell 命令分发到 TcpIp / CSC / ccBPF / screen / FS / stress 等模块
```

`main.c` 做的是系统级装配，不承担具体协议逻辑。具体模块测试入口分散在：

- `tcpip_demo_*`
- `csc_demo_*`
- `ccbpf_demo_*`
- `hook_run(...)`

它们再通过 shell 命令暴露出来。

## 3. 启动与装配路径

启动入口在 [main.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/main.c)。

当前顺序是：

1. 配置 MPU、Cache、时钟、GPIO、SPI、TIM、USART1
2. 初始化 `comm` 和 `shell`
3. 运行 `LTTIT_Demo_Run`
4. 初始化 `fs_port` 和 `vfs_port`
5. 初始化 LCD，并在屏幕上写入静态信息
6. 调用 `scheduler_init()`
7. 调用 `rtos_stress_init()`
8. 创建 `ShellTask`
9. 创建 `ScreenTask`
10. 调用 `scheduler_start()`

这里有两个关键点：

- `ShellTask` 把 shell 变成 RTOS 下的一个常规任务，而不是裸机轮询
- `ScreenTask` 把 ccBPF hook 接到实际可见的 LCD 行为上，用于运行时逻辑验证

## 4. RTOS 实现细节

### 4.1 代码位置

- [RTOS/include](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/include)
- [RTOS/port](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/port)
- [RTOS/source](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/source)

核心文件：

- [schedule.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/source/schedule.c)
- [port.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/port/port.c)
- [atomic.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/include/atomic.h)
- [mutex.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/source/mutex.c)
- [timer.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/source/timer.c)

### 4.2 调度器数据结构

`schedule.c` 里同时维护了多套运行队列：

- `ReadyRTTree`：实时任务红黑树
- `be_rq`：普通任务位图 + 链表运行队列
- `WakeTicksTree`：延时唤醒树
- `SuspendTree`：挂起任务树
- `DeleteTree`：待删除任务树
- `pid_map`：PID 到 TCB 的映射

这意味着当前 RTOS 不是单一链表轮转，而是带有：

- 实时任务优先
- 普通任务分优先级位图
- tick 驱动唤醒
- IPC 等待对象记录

`struct TCB_t` 里保留了任务切换所需的最关键字段：

- `pxTopOfStack`
- `pid`
- `respondLine`
- `deadline`
- `abs_deadline`
- `time_slice`
- `waiting_obj`

### 4.3 调度原理

调度核心分三层：

1. `SysTick` 驱动时间推进
2. `PendSV` 完成上下文切换
3. `schedule_currentTCB` 指向当前任务

运行原理是：

```text
SysTick 触发
  -> 更新 NowTickCount
  -> 检查延时任务 / 定时器 / 抢占条件
  -> 设置 need_resched
  -> 触发 PendSV
  -> PendSV 保存旧任务上下文
  -> 选择下一个任务
  -> 恢复新任务上下文
```

### 4.4 端口层适配

端口层在 [port.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/port/port.c)。

它解决的是 MCU 相关的三件事：

1. 初始任务栈帧构造
2. 第一个任务如何启动
3. `PendSV/SysTick/SVC` 如何接管上下文

这个文件是移植成败的关键，因为：

- 裸机工程原本没有任务上下文切换
- STM32H750 需要用 Cortex-M 的异常入口驱动 RTOS

### 4.5 同步与临界区

`atomic.h` 是这次移植里非常关键的一处适配。

当前版本不是保留 GCC 风格原子指令，而是使用 Cortex-M 单核环境下更稳妥的做法：

- 保存中断状态
- 关中断
- 完成读改写
- 恢复中断状态

这样做的目标不是“保留原工程写法”，而是保证：

- Keil 可编译
- 单核 MCU 上的调度与 IPC 语义正确

### 4.6 当前工程里 RTOS 的实际用途

在当前工程中，RTOS 并不是单独展示，而是承担了所有上层交互的任务运行基础：

- `ShellTask` 持续执行 shell
- `ScreenTask` 周期性执行屏幕刷新与 hook
- `rtos_stress` 提供调度压测
- `rpc_waiter_wait()` 通过 RTOS 等待对象实现同步等待

也就是说，`CSC` 和 `ccBPF` 的部分能力已经实际依赖 RTOS，而不是独立于 RTOS 之外。

## 5. TcpIp 实现细节

### 5.1 代码位置

- [TcpIp/include](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include)
- [TcpIp/port](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port)
- [tcpip_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/tcpip_demo.c)

当前工程的测试入口主要在 [tcpip_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/tcpip_demo.c)。

### 5.2 初始化链路

`tcpip_demo_init()` 的初始化顺序是：

1. `eth_init()`
2. `arp_init()`
3. `ip_init()`
4. `tcp_init()`
5. `socket_init()`
6. `new_ifnet_class()`
7. `g_ifp->init(ip, mac, mtu)`
8. `ifnet_register(g_ifp)`
9. `route_add(...)`
10. `tcpip_seed_self_arp()`

这条链路说明当前工程里的 `TcpIp` 不是只拷文件，而是已经在板端组装出了：

- 网卡对象
- 路由表
- ARP 表
- 简单回环验证能力

### 5.3 端口层原理

当前工程新增了端口层文件，例如：

- [tcpip_loopif.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port/tcpip_loopif.c)

它的作用不是提供真实 PHY 驱动，而是提供一个可控、可验证的 loopback 路径。这样做的工程价值很明确：

- 先验证协议栈本身可用
- 不把问题和真实网卡驱动耦合在一起
- 便于在 MCU 板上做重复性自测和压力测试

### 5.4 自测原理

`tcpip_demo_self_test()` 的路径非常直接：

1. 申请 `buf`
2. 按迭代序号填充 payload
3. `g_ifp->output(tx)` 发出去
4. `g_ifp->input()` 再读回来
5. 校验长度
6. 校验每个字节内容
7. 更新 `g_tcpip_snapshot`

本质上它测的是：

- buffer 分配与释放
- 端口层 output/input
- 回环数据一致性
- ARP / 路由初始化是否完整

### 5.5 shell 接入

shell 侧入口在 [shell.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/shell/source/shell.c) 的 `cmd_tcpip()`。

支持的命令形态是：

- `tcpip stat`
- `tcpip test [loops] [len]`
- `tcpip stress [loops] [len]`

`stat` 读快照，`test/stress` 实际调用 `tcpip_demo_self_test()`。

## 6. CSC 实现细节

### 6.1 代码位置

- [CSC/ccnet](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/CSC/ccnet)
- [CSC/scp](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/CSC/scp)
- [CSC/ccrpc](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/CSC/ccrpc)
- [csc_bpf_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/csc_bpf_demo.c)

### 6.2 模块分层

当前工程里 `CSC` 实际是三层叠加：

1. `ccnet`：节点寻址与基础包转发
2. `scp`：可靠流式传输
3. `rpc`：方法调用、应答、TLV 封装

这三层关系可以写成：

```text
RPC 方法调用
  -> TLV 编解码
  -> RPC transport
  -> SCP reliable stream
  -> CCNET packet
```

### 6.3 当前工程为什么能在单板上验证 CSC

`csc_bpf_demo.c` 里没有依赖真实双节点网络，而是搭了一个 loopback 环境：

- `csc_capture_link()` 模拟 `ccnet` 侧抓包
- `csc_scp_loop_send()` 直接把发送数据回灌给 `scp_input()`
- `csc_rpc_loop_send()` 直接把发送数据交给 `rpc_on_data()`

这意味着当前 CSC 验证的核心不是“跨设备联机”，而是“协议栈内部链路正确”。

### 6.4 CSC 初始化路径

`csc_demo_init()` 的步骤是：

1. `ccnet_init(CSC_NODE_ID_LOCAL, CSC_NODE_COUNT)`
2. 注册 peer 链路 `ccnet_register_node_link(...)`
3. 构建简单双向图 `ccnet_graph_set_edge(...)`
4. `ccnet_build_routing_table()`
5. `scp_init(4U)`
6. 创建 `scp_stream`
7. `rpc_init(4U, 4U, 4U)`
8. 创建 `rpc_transport_class`
9. 注册方法 `demo.add`
10. `rpc_bind_transport("demo.add", g_rpc_transport)`

这条初始化链路的意义是：

- `ccnet` 负责知道“包该往哪走”
- `scp` 负责知道“数据块如何可靠送达”
- `rpc` 负责知道“这段数据代表哪个方法调用”

### 6.5 CCNET 原理

在当前 demo 里，`ccnet_output()` 被用于发一个普通 data 包。

`csc_demo_self_test()` 会检查：

- `src`
- `dst`
- `len`
- 校验和

也就是说，`ccnet` 在当前工程里主要承担：

- 节点地址封装
- 包头组织
- 路由表驱动输出

### 6.6 SCP 原理

SCP 代码主文件在 [scp.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/CSC/scp/source/scp.c)。

当前实现里最重要的对象是：

- `struct scp_stream`
- `snd_buf_q`
- `rcv_buf_q`
- `snd_una / snd_nxt / rcv_nxt`
- `rtt / rto / rcv_wnd`

核心流程是：

1. `scp_send()` 把用户 payload 封装成 `scp_buf`
2. `scp_output()` 根据窗口和 MTU 切片发包
3. 对端 `scp_input()` 收包后按类型分发
4. `scp_process_data()` 负责按序接收、重组、推进 `rcv_nxt`
5. `scp_process_ack()` 负责 RTT 更新、发送窗口回收、释放已确认发送块
6. `scp_recv()` 从接收队列取出纯 payload

SCP 在这套工程里本质上就是一个 MCU 侧的轻量可靠流。

### 6.7 RPC 原理

RPC 代码主文件在 [rpc.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/CSC/ccrpc/source/rpc.c)。

当前工程里 RPC 做了三件事：

1. 管理方法表
2. 管理 transport 表
3. 管理请求序号和同步等待

本工程 demo 中注册的是 `demo.add`：

- 参数：两个 `u32`
- 结果：一个 `u32 sum`

流程是：

```text
rpc_call_with_tlv("demo.add", ...)
  -> 打包请求
  -> 通过 transport 发出
  -> 对端 rpc_on_data() 收到
  -> 找到方法 demo.add
  -> parse_param
  -> handler
  -> encode_result
  -> 回送响应
  -> 调用方 waiter 被唤醒
```

### 6.8 自测原理

`csc_demo_self_test()` 每轮做三类验证：

1. `ccnet_output()` 包头合法性
2. `scp_send()/scp_recv()` 数据回环一致性
3. `rpc_call_with_tlv()` 的方法调用结果是否正确

所以这个函数本质上是在用一个测试入口同时覆盖三层协议。

### 6.9 shell 接入

shell 侧入口是 `cmd_csc()`，支持：

- `csc stat`
- `csc test [loops] [len]`

`stat` 读取 `g_csc_snapshot`，`test` 实际跑 `csc_demo_self_test()`。

## 7. ccBPF 实现细节

### 7.1 代码位置

- [ccBPF/compiler](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/ccBPF/compiler)
- [ccBPF/vm/bpf](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/ccBPF/vm/bpf)
- [csc_bpf_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/csc_bpf_demo.c)
- [shell.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/shell/source/shell.c)

### 7.2 当前工程里 ccBPF 的两种用法

当前工程实际有两条 ccBPF 使用路径：

1. `ccbpf_demo_self_test()`：板内编译、加载、运行、自测
2. `bpf_hook` / `bpf_put`：运行时从文件系统加载源码，再编译挂到 hook

这两条路径共用的是同一条编译和 VM 执行链。

### 7.3 编译链

从源码到可执行镜像的链路是：

```text
源码字符串
  -> lexer_set_input_buffer()
  -> parser_program()
  -> IR 生成
  -> ir_lower_program()
  -> BPF builder
  -> ccbpf_pack_memory()
  -> image
```

这条链在 [csc_bpf_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/csc_bpf_demo.c) 和 [shell.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/shell/source/shell.c) 里都能看到。

### 7.4 运行链

运行时入口在 [ccbpf.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/ccBPF/vm/bpf/source/ccbpf.c)。

核心对象：

- `struct ccbpf_program`
- `hook_attach()`
- `hook_detach()`
- `hook_run()`
- `ccbpf_run_frame()`

调用关系是：

```text
hook_attach(name, image, len)
  -> ccbpf_load_from_memory()
  -> 挂到 hook 链表

hook_run(name, frame, frame_size)
  -> 找到同名 hook 下的 program
  -> ccbpf_run_frame()
  -> ccbpf_vm_exec()
  -> 返回最后一个程序的返回值
```

### 7.5 自测原理

`ccbpf_demo_self_test()` 做了两层校验：

1. 直接 `ccbpf_load_from_memory()` 然后 `ccbpf_run_frame()`
2. 把同一份 image 挂到 `hook_udp_input`，再通过 `hook_run()` 执行

输入 frame 里放的是：

- `sport = htons(10000)`
- `dport = htons(20000)`

期望结果是 `30000`。

这说明当前 demo 同时验证了：

- 编译器链正确
- VM 执行正确
- hook 挂载机制正确

### 7.6 shell 动态加载链路

当前 shell 里做了三件事：

- `bpf_put <remote_path> <size>`：通过串口把源码写入板上文件系统
- `bpf_hook <hook_name> [src_path]`：从板上文件读取源码并编译挂载
- `bpf_unhook <hook_name>`：卸载 hook

这里的关键不是“传 `.ccbpf` 二进制”，而是：

```text
x86 写 .cc 文本
  -> 串口上传到 MCU FS
  -> 板上读取文本
  -> 板上编译
  -> 挂到 hook
```

这是当前工程里最接近“运行时修改逻辑”的能力。

### 7.7 当前屏幕示例

当前工程已经把 `hook_sched` 接到了 LCD 刷新任务上：

- [main.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/main.c)
- [led_rule.cc](/f:/CODE_STUDY/MCU/my_lttit/tools/examples/led_rule.cc)

当前屏幕逻辑不是直接让 hook 写字符串，而是：

1. hook 返回一个整数
2. `ScreenTask` 取 `hook_ret & 1U`
3. 映射到：
   - `0 -> HELLO WORLD`
   - `1 -> TEST`

这是一种受限但稳定的运行时逻辑注入方式。

## 8. shell 与模块分发关系

shell 代码在 [shell.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/shell/source/shell.c)。

当前与四个模块直接相关的命令有：

- `tcpip`
- `csc`
- `ccbpf`
- `screen`
- `bpf_put`
- `bpf_hook`
- `bpf_unhook`
- `stress`

命令分发模式很简单：

1. shell 解析命令行
2. 在命令表里匹配 handler
3. handler 调用 demo 层或模块层函数
4. 结果通过 `comm_write()` 回到串口

因此 shell 在当前工程中扮演的是统一调试入口，而不是协议或调度的一部分。

## 9. 四个模块之间的关系

如果把四个模块放到一张图里，可以写成：

```text
RTOS
  -> 提供任务调度、tick、等待、同步基础
  -> ShellTask / ScreenTask / stress 等都运行在 RTOS 上

Shell
  -> 把串口命令分发到 TcpIp / CSC / ccBPF

TcpIp
  -> 提供协议栈 loopback 自测

CSC
  -> 提供 ccnet + scp + rpc 协议链路

ccBPF
  -> 提供运行时逻辑编译、加载、hook 执行

ScreenTask
  -> 把 ccBPF hook 的返回值转成 LCD 上可见内容
```

其中最强的组合关系是：

- `RTOS + shell`：提供稳定交互环境
- `RTOS + RPC`：提供同步等待能力
- `ccBPF + ScreenTask`：提供运行时逻辑验证
- `CSC + ccBPF`：为后续远程下发和执行策略代码打基础

## 10. 当前工程的工程化特点

相对原始 `nodeA` 源，这份工程的特点不是“把模块搬过来”，而是做了明显的工程化适配：

1. 所有模块都接到了当前 Keil 工程和 STM32H750 板卡启动链路
2. 通过 shell 暴露了统一交互命令
3. 通过 LCD 和串口做了板上可见验证
4. 通过 `*_demo_snapshot` 做状态观测
5. 通过 loopback 结构先验证协议栈自身，再考虑真实链路

这也是为什么当前文档应当从“代码原理”和“运行路径”去理解，而不是只看目录结构。

## 11. 相关文档

当前仓库里已经有两份相关文档，可和本文互补阅读：

- [tcpip_移植与验证说明.md](/f:/CODE_STUDY/MCU/my_lttit/Doc/tcpip/tcpip_移植与验证说明.md)
- [rtos_移植过程与关键修改说明.md](/f:/CODE_STUDY/MCU/my_lttit/Doc/rtos/rtos_移植过程与关键修改说明.md)

其中 `tcpip` 文档偏重移植与验证过程，本文更偏重模块之间的实现关系和代码执行原理。
