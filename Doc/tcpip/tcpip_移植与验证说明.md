# TcpIp 移植与验证说明

## 1. 文档目的

本文档记录将外部工程中的 `TcpIp` 模块移植到当前 `MY_LTTIT` 工程的过程、实际改动点、当前可运行边界，以及烧录验证、`COM3` 串口调试和压力测试结果。

外部来源目录：

```text
F:\CODE_STUDY\MCU\lttit-main\lttit-main\demo\demo1\nodeA\lttit\TcpIp
```

当前工程目录：

```text
F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT
```

本次目标不是简单复制源码，而是完成以下闭环：

1. 将 `TcpIp` 源码接入当前 Keil 工程并通过编译。
2. 烧录到 STM32H750 板卡后正常启动。
3. 通过 `COM3` 串口可见启动日志，并可通过 shell 触发测试。
4. 完成板上可重复压力测试并记录结果。

---

## 2. 当前移植边界

这次移植完成的是：

1. `TcpIp` 协议栈源码接入工程。
2. MCU 侧端口层适配。
3. Shell 命令入口接入。
4. 板上烧录运行。
5. `COM3` 串口测试。
6. 基于环回端口层的压力测试。

这次没有完成的是“真实以太网 PHY 联网验证”。

原因很明确：

1. 当前 `.ioc` 没有启用 `ETH` 外设。
2. 没有 `RMII/MII` 引脚配置。
3. 没有 PHY 型号与驱动信息。
4. 没有现成的 MAC/PHY 收发路径可供 `TcpIp` 直接对接。

因此本次采取的是：

```text
协议栈接入
    ->
MCU 侧 loopback 端口层
    ->
板上真实运行
    ->
串口命令触发功能验证和压力测试
```

这保证了：

1. `TcpIp` 代码确实进入固件并运行在板上。
2. 验证不是 PC 端仿真，而是目标 MCU 实机执行。
3. 后续如果补齐 PHY 信息，可以在现有框架上替换端口层继续扩展。

---

## 3. 新增与修改的目录

### 3.1 新增目录

本次新增的主要目录：

- [MY_LTTIT/TcpIp](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp)
- [Doc/tcpip](/f:/CODE_STUDY/MCU/my_lttit/Doc/tcpip)

### 3.2 新增文件

新增的关键文件包括：

- [MY_LTTIT/TcpIp/include/buf.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/buf.h)
- [MY_LTTIT/TcpIp/include/ipc.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/ipc.h)
- [MY_LTTIT/TcpIp/include/litterTCP.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/litterTCP.h)
- [MY_LTTIT/TcpIp/include/tcpip_macro.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/tcpip_macro.h)
- [MY_LTTIT/TcpIp/include/tcpip_port.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/tcpip_port.h)
- [MY_LTTIT/TcpIp/source/buf.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/buf.c)
- [MY_LTTIT/TcpIp/source/litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c)
- [MY_LTTIT/TcpIp/port/tcpip_loopif.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port/tcpip_loopif.c)
- [MY_LTTIT/Inc/tcpip_demo.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Inc/tcpip_demo.h)
- [MY_LTTIT/Src/tcpip_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/tcpip_demo.c)

### 3.3 修改文件

本次直接修改的主要文件：

- [MY_LTTIT/MDK-ARM/MY_LTTIT.uvprojx](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/MDK-ARM/MY_LTTIT.uvprojx)
- [MY_LTTIT/Src/main.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/main.c)
- [MY_LTTIT/shell/source/shell.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/shell/source/shell.c)

---

## 4. 工程接入方式

## 4.1 导入源码

将外部 `TcpIp` 的核心源码拷贝到当前工程：

1. `buf.h / buf.c`
2. `litterTCP.h / litterTCP.c`
3. 端口头文件与宏头文件

为了避免与工程现有通用头文件重名，做了两个重命名：

1. `macro.h` 改为 `tcpip_macro.h`
2. `port.h` 改为 `tcpip_port.h`

这样可以避免与现有 `RTOS/port/port.h`、`lib/include/macro.h` 发生冲突。

## 4.2 Keil 工程配置

在 [MY_LTTIT.uvprojx](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/MDK-ARM/MY_LTTIT.uvprojx:1) 中完成两类修改：

1. 给 `IncludePath` 增加 `../TcpIp/include`
2. 新增 `lttit/TcpIp` 分组并加入：
   - `buf.c`
   - `litterTCP.c`
   - `tcpip_loopif.c`
3. 将 `tcpip_demo.c` 加入 `Application/User`

这样 `TcpIp` 模块才会真正参与编译和链接，而不是只停留在目录中。

---

## 5. 适配层修改说明

## 5.1 `tcpip_macro.h`

原始版本依赖 Linux 用户态头文件和网络接口定义，例如：

1. `arpa/inet.h`
2. `sys/select.h`
3. `unistd.h`
4. `memory.h`

这些在当前 ARMCC + STM32H7 环境下不可直接使用，因此改为 MCU 可用版本，补齐：

1. `AF_INET`
2. `AF_UNSPEC`
3. `SOCK_STREAM`
4. `SOCK_DGRAM`
5. `IPPROTO_TCP`
6. `IPPROTO_UDP`
7. `IPPROTO_ICMP`
8. `SHUT_WR`
9. `socklen_t`
10. `pid_t`
11. `htons / ntohs / htonl / ntohl`
12. `container_of`

这样做的目的不是完全复刻 Linux socket 环境，而是先让协议栈内部依赖的最小语义成立。

## 5.2 `ipc.h`

外部 `TcpIp` 代码里使用了：

1. `ipc_sem_t`
2. `sem_init`
3. `sem_wait`
4. `sem_post`

但当前工程没有这套 POSIX 风格接口，已有的是 RTOS 自带信号量：

- `semaphore_create`
- `semaphore_take`
- `semaphore_release`

因此新建 [ipc.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/ipc.h:1)，将 `TcpIp` 所需的信号量接口桥接到现有 RTOS。

## 5.3 `tcpip_port.h`

原始端口层主要面向 Linux TAP 设备。

当前板级工程没有真实 ETH 设备接入，因此保留 `ifnet_class` 抽象，但将其作为 MCU 端口层统一入口。核心接口仍然是：

1. `init`
2. `input`
3. `output`

这样后续如果切换为真实 ETH，只需要替换端口层，不必重写上层协议逻辑。

---

## 6. 为什么使用 loopback 端口层

本次新增 [tcpip_loopif.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port/tcpip_loopif.c:1) 作为当前板子的默认端口层。

它的作用是：

1. `output()` 把发送出去的数据复制一份压入本地接收队列。
2. `input()` 从本地接收队列取出数据。
3. 用 RTOS 信号量驱动“有包可收”的同步。

这是一种板内回环机制，优点是：

1. 不依赖实际网卡和 PHY。
2. 可以在当前硬件条件下验证 `TcpIp` 模块接入是否成功。
3. 可以做批量压力测试。
4. 后续可替换成真实 ETH 驱动。

这个 loopback 端口层验证的是：

1. `buf` 分配与释放
2. 协议栈端口抽象接入
3. 发送路径与接收路径
4. RTOS 同步机制
5. 串口命令触发下的重复稳定性

它不验证的是：

1. 实际 ARP 广播
2. 实际网线物理收发
3. RMII/MII 配置
4. PHY 中断/协商/链路状态

---

## 7. `tcpip_demo` 的作用

[tcpip_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/tcpip_demo.c:1) 是这次移植的测试入口。

它负责三件事：

1. 初始化 `TcpIp` 模块和 loopback `ifnet`
2. 提供状态快照
3. 执行可重复的自测试与压力测试

当前自测试流程是：

1. 初始化 `eth_init / arp_init / ip_init / tcp_init / socket_init`
2. 创建 `ifnet`
3. 配置本地 IP 和 MAC
4. 建立默认路由与子网路由
5. 预置本机 ARP 项
6. 运行 loopback 数据一致性测试

实际压力测试并没有走真实 TCP 建链，而是走当前可用的端口层闭环路径，重点验证：

1. 连续 `buf_get / buf_free`
2. 内存复制正确性
3. 接收队列稳定性
4. 长时间重复执行无错误

---

## 8. shell 命令接入

在 [shell.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/shell/source/shell.c:1) 中新增了 `tcpip` 命令。

当前支持：

1. `tcpip stat`
2. `tcpip test [loops] [len]`
3. `tcpip stress [loops] [len]`

命令行为说明：

### 8.1 `tcpip stat`

显示当前快照：

1. `init`
2. `ready`
3. `loops`
4. `pass`
5. `fail`
6. `last_err`
7. `last_len`

### 8.2 `tcpip test 1 16`

执行一次长度为 `16` 字节的 loopback 自测。

### 8.3 `tcpip stress 200 64`

执行 `200` 次、每次 `64` 字节的压力测试。

---

## 9. 主程序启动路径

[main.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/main.c:1) 中没有在系统启动时直接执行 `tcpip_demo_init()`。

这样做是有意的，原因是：

1. 避免把 `TcpIp` 初始化强行塞进上电主路径。
2. 保证板子先稳定启动到 shell。
3. 再由串口命令按需触发 `TcpIp` 初始化和测试。

实际启动顺序变为：

```text
HAL / 时钟 / GPIO / UART 初始化
    ->
原有 demo / fs / vfs / shell 初始化
    ->
RTOS 启动
    ->
COM3 进入 shell
    ->
用户输入 tcpip 命令
    ->
TcpIp 初始化与测试
```

这个启动路径更安全，也更利于排查板上异常。

---

## 10. 编译结果

使用工具：

```text
C:\Keil_v5\UV4\UV4.exe
```

编译结果：

```text
Program Size: Code=48388 RO-data=8328 RW-data=500 ZI-data=62772
0 Error(s), 32 Warning(s)
```

生成产物：

- [MY_LTTIT.axf](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/MDK-ARM/MY_LTTIT/MY_LTTIT.axf)
- [MY_LTTIT.hex](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/MDK-ARM/MY_LTTIT/MY_LTTIT.hex)

产物时间：

```text
2026-04-18 22:50:57
```

---

## 11. 烧录过程

烧录工具：

```text
C:\Program Files\SEGGER\JLink\JLink.exe
```

本次通过 J-Link Commander 烧录 `MY_LTTIT.hex`，目标器件：

```text
STM32H750VB
SWD
4000 kHz
```

实际烧录日志确认：

1. 成功连接目标板
2. 成功下载 Flash
3. 成功复位并运行

可确认本次固件已经真实写入板卡，不是仅本地编译成功。

---

## 12. `COM3` 串口验证结果

串口参数：

```text
COM3
115200
8N1
```

复位启动后抓到的关键日志如下：

```text
Hello World
LTTIT demo: ... result=PASS
Shell ready: help | mem | demo | ls | cat | touch | mkdir | cd | vfs | vim | stress | tcpip
RTOS init complete: shell=OK led=OK monitor=FAIL stress=OK
RTOS shell task started
>
```

这里可以得出几个结论：

1. 新固件已正常启动。
2. 基础 UART 输出工作正常。
3. Shell 已经进入可交互状态。
4. `tcpip` 命令已成功集成到 shell。

---

## 13. `TcpIp` 测试结果

### 13.1 状态查询

执行：

```text
tcpip stat
```

返回：

```text
TcpIp stack initialized: ip=192.168.50.2 mac=02:12:34:56:78:9a
tcpip init=1 ready=1 loops=0 pass=0 fail=0 last_err=0 last_len=0
```

说明：

1. `TcpIp` 初始化成功。
2. loopback 端口层进入 ready 状态。
3. 当前无历史失败记录。

### 13.2 单次功能测试

执行：

```text
tcpip test 1 16
```

返回：

```text
TcpIp loopback self-test pass: loops=1 payload=16
tcpip test rc=0 loops=1 len=16
```

说明：

1. 单次功能验证通过。
2. `16` 字节负载环回一致性正确。

### 13.3 压力测试

执行：

```text
tcpip stress 200 64
```

返回：

```text
TcpIp loopback self-test pass: loops=200 payload=64
tcpip stress rc=0 loops=200 len=64
```

测试后再次执行：

```text
tcpip stat
```

返回：

```text
tcpip init=1 ready=1 loops=201 pass=201 fail=0 last_err=0 last_len=64
```

结论：

1. 共执行 `201` 次测试。
2. 成功 `201` 次。
3. 失败 `0` 次。
4. 最后一次负载长度 `64` 字节。
5. 当前压力测试结果稳定。

---

## 14. 为什么没有做真实网口联调

当前工程里虽然芯片本身支持 ETH，但项目并未完成这部分板级使能。

缺失项包括：

1. CubeMX 中未开启 ETH。
2. 未启用 `HAL_ETH_MODULE_ENABLED`。
3. 没有 ETH GPIO 配置。
4. 没有 PHY 驱动。
5. 没有链路状态管理。

因此当前最合理的阶段目标是：

1. 先验证协议栈成功移植到 MCU 工程。
2. 先验证可烧录、可启动、可串口调试。
3. 先验证端口层抽象和数据闭环。
4. 再在后续版本接入真实以太网硬件。

---

## 15. 后续如果要继续做真实以太网移植，需要补什么

如果下一步要把本次 loopback 版本升级成真实 ETH 版本，需要补充：

1. 板卡原理图或网口部分连接图。
2. PHY 型号。
3. PHY 地址。
4. RMII 还是 MII。
5. 时钟来源。
6. 复位脚和中断脚信息。
7. 当前板卡网口是否已经焊接并连通。

然后需要做的开发工作是：

1. CubeMX/手工开启 ETH。
2. 编写真实 `ifnet->input/output`。
3. 做 DMA 描述符和缓存一致性处理。
4. 做链路检测。
5. 用真实网线和对端设备验证 `ARP/IP/TCP`。

---

## 16. 本次结论

本次 `TcpIp` 移植已经完成了“当前硬件条件下可以完成的部分”，并且闭环完整：

1. 模块已接入当前工程。
2. 工程已编译通过。
3. 固件已成功烧录到板卡。
4. `COM3` 串口已看到启动与 shell 输出。
5. `tcpip` 命令已可交互执行。
6. 单次测试通过。
7. `200` 次压力测试通过。

当前版本可以定义为：

```text
TcpIp MCU loopback validation version
```

它已经证明：

1. `TcpIp` 模块本身已完成工程级移植。
2. 当前代码可以在 STM32H750 板上稳定运行。
3. 后续只需要替换端口层，即可继续推进真实网卡联调。
