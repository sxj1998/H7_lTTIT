# CSC 实现细节与代码原理

## 1. 文档目的

这份文档只讲当前工程里的 `CSC`，不讲抽象概念。重点回答四个问题：

1. `CSC` 在这个项目里由哪些模块组成
2. 数据从哪里进，从哪里出
3. `shell` 命令最终会调用到哪些函数
4. 当前实现为什么能在单板上做验证

相关入口代码：

- [csc_bpf_demo.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c)
- [scp.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c)
- [rpc.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c)
- [shell.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c)

## 2. 当前工程里的 CSC 是什么

这里的 `CSC` 不是一个单文件模块，而是一条分层通信链：

```text
ccnet -> scp -> rpc -> demo method
```

每层职责是分开的：

- `ccnet`：节点编号、包头封装、路由选择
- `scp`：可靠收发、确认、重传、接收窗口
- `rpc`：方法名、参数编码、请求/响应匹配

在当前工程里，这三层不是跑在真实双机网络上，而是通过 loopback 方式在一块板子内部闭环验证。

## 3. 代码放在哪里

### 3.1 demo 装配入口

`CSC` 的板级演示入口在 [csc_bpf_demo.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c)。

关键函数：

- `csc_demo_init()`: [csc_bpf_demo.c:166](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c#L166)
- `csc_demo_self_test()`: [csc_bpf_demo.c:218](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c#L218)

### 3.2 SCP 可靠流

`scp` 的核心实现位于 [scp.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c)。

关键函数：

- `scp_init()`: [scp.c:125](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L125)
- `scp_stream_alloc()`: [scp.c:80](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L80)
- `scp_send()`: [scp.c:550](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L550)
- `scp_input()`: [scp.c:583](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L583)
- `scp_recv()`: [scp.c:652](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L652)

### 3.3 RPC 方法层

`rpc` 的核心实现位于 [rpc.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c)。

关键函数：

- `rpc_init()`: [rpc.c:494](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c#L494)
- `rpc_trans_class_create()`: [rpc.c:228](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c#L228)
- `rpc_bind_transport()`: [rpc.c:501](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c#L501)
- `rpc_call_with_tlv()`: [rpc.c:529](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c#L529)
- `rpc_on_data()`: [rpc.c:444](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c#L444)
- `rpc_register_method()`: [rpc.c:593](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c#L593)

## 4. 初始化链路

`shell` 执行 `csc test` 或 `csc stat` 时，会先走到 [shell.c:501](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c#L501) 的 `cmd_csc()`，再调用 `csc_demo_init()`。

`csc_demo_init()` 的顺序很重要：

1. `ccnet_init(CSC_NODE_ID_LOCAL, CSC_NODE_COUNT)`
2. `ccnet_register_node_link(CSC_NODE_ID_PEER, csc_capture_link)`
3. `ccnet_graph_set_edge(...)`
4. `ccnet_build_routing_table()`
5. `scp_init(4U)`
6. 配置 `scp_transport.send/recv/close`
7. `scp_stream_alloc(&scp_transport, CSC_SCP_FD, CSC_SCP_FD)`
8. `rpc_init(4U, 4U, 4U)`
9. `rpc_trans_class_create(...)`
10. `rpc_register_method("demo.add", ...)`
11. `rpc_bind_transport("demo.add", g_rpc_transport)`

这条链路说明一件事：当前工程不是把 `ccnet/scp/rpc` 分开做孤立测试，而是把它们组装成一条能实际跑通的调用路径。

## 5. 单板闭环是怎么做出来的

### 5.1 ccnet 环节

`csc_capture_link()` 在 [csc_bpf_demo.c:53](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c#L53)。

它不真正把包发到外部网卡，而是：

- 把原始 `ccnet` 包复制到 `g_ccnet_raw`
- 记录 `g_ccnet_raw_len`
- 累加 `g_csc_snapshot.ccnet_packets`

所以 `ccnet_output()` 是否正确，可以通过检查包头字段和校验和来验证，而不依赖真实网络。

### 5.2 scp 环节

`csc_scp_loop_send()` 在 [csc_bpf_demo.c:67](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c#L67)。

它的核心做法是：

```c
rc = scp_input(NULL, (void *)buf, len);
```

意思不是“发出去”，而是把 `scp` 刚刚要发送的数据，立刻重新喂回 `scp_input()`。这就形成了一个内环：

```text
scp_send -> scp_output -> transport.send -> csc_scp_loop_send -> scp_input
```

因此可以在单板上验证：

- 包是否正确分片
- ACK 是否生成
- 重组后数据是否能被 `scp_recv()` 读到

### 5.3 rpc 环节

`csc_rpc_loop_send()` 在 [csc_bpf_demo.c:97](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c#L97)。

它把 transport 的发送内容直接回灌给：

```c
rpc_on_data(transport, buf, len);
```

因此 `rpc_call_with_tlv()` 发出的请求，不需要第二台设备，也可以在本机完成：

```text
rpc_call_with_tlv
  -> transport.send
  -> csc_rpc_loop_send
  -> rpc_on_data
  -> method handler
  -> encode result
  -> 响应回到 pending_call
```

## 6. SCP 的实现原理

### 6.1 核心状态

[scp.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c) 里维护了几类全局和流状态：

- `scp_clock`
- `scp_stream_map`
- `scp_stream_queue`

单个 `scp_stream` 则维护：

- `snd_nxt` / `snd_una`
- `rcv_nxt`
- `rcv_wnd` / `snd_wnd`
- `rto`
- `timer[]`
- `snd_q`
- `rcv_buf_q`
- `rcv_data_q`

这说明它不是“发一个包等一个包”的阻塞模型，而是典型的带窗口和超时控制的可靠流。

### 6.2 发送路径

发送主入口是 `scp_send()`，位于 [scp.c:550](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L550)。

发送链路可以概括为：

```text
scp_send
  -> 生成 scp_buf
  -> 放入 snd_q
  -> scp_output
  -> transport.send
```

其中 `scp_output()` 位于 [scp.c:478](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L478)，负责决定本次发：

- CONNECT
- DATA
- ACK
- PING

如果窗口为 0，还会触发探测逻辑。

### 6.3 接收路径

接收主入口是 `scp_input()`，位于 [scp.c:583](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L583)。

它会先解析头部，再根据标志位分派：

- 数据包走 `scp_process_data()`: [scp.c:274](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L274)
- ACK 包走 `scp_process_ack()`: [scp.c:367](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L367)

收到顺序正确的数据后，数据会进入接收队列，`scp_recv()` 再从队列里拷贝给上层。

### 6.4 定时器

SCP 的时间推进在 `scp_timer_process()`，位于 [scp.c:227](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L227)。

它负责三件关键事：

- 重传超时后调用 `scp_retransmit()`
- keepalive 超时后调用 `scp_keeplive()`
- 零窗口时调用 `scp_send_window_probe()`

对应函数位置：

- `scp_retransmit()`: [scp.c:195](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L195)
- `scp_keeplive()`: [scp.c:180](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L180)
- `scp_send_window_probe()`: [scp.c:162](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\scp\source\scp.c#L162)

这部分决定了 `scp` 不是一次性 demo，而是具备持续通信所需的恢复能力。

## 7. RPC 的实现原理

### 7.1 关键对象

[rpc.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c) 里有三类核心对象：

- `pending_call`
- `rpc_method_entry`
- `rpc_transport_entry`

分别对应：

- 正在等待响应的请求
- 方法名与处理函数的映射
- 方法名与传输通道的映射

全局表包括：

- `g_methods`
- `g_pending`
- `g_transport_map`

### 7.2 为什么能把分包流重新拼起来

RPC 有一套 reassembly 机制，核心函数是：

- `rpc_reasm_append()`: [rpc.c:135](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c#L135)
- `rpc_reasm_peek_header()`: [rpc.c:154](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c#L154)
- `rpc_reasm_consume()`: [rpc.c:188](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\CSC\ccrpc\source\rpc.c#L188)

`rpc_on_data()` 会不断往 `reasm` 队列里追加数据，然后尝试：

1. 先看头够不够
2. 再看整包够不够
3. 包够了就提取完整消息
4. 分发到请求响应或本地方法处理

所以 RPC 层并不要求下层一次送来一整包。

### 7.3 方法调用流程

当前 demo 注册了一个方法：

- 名称：`demo.add`
- 解析函数：`demo_add_parse()`
- 处理函数：`demo_add_handler()`
- 结果编码：`demo_add_encode()`

对应位置：

- [csc_bpf_demo.c:120](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c#L120)
- [csc_bpf_demo.c:140](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c#L140)
- [csc_bpf_demo.c:151](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c#L151)

逻辑很直接：

- 请求参数是两个 `u32`
- handler 计算 `a + b`
- 返回值再编码成 TLV

请求发送时，`rpc_call_with_tlv()` 会：

1. 调 `rpc_next_seq()` 分配请求号
2. 建立 `pending_call`
3. 打包请求头和 TLV
4. 通过绑定 transport 发出
5. 等待响应填回 `pending_call`

## 8. csc test 实际验证了什么

`csc_demo_self_test()` 位于 [csc_bpf_demo.c:218](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\csc_bpf_demo.c#L218)。

它每一轮会连续做三件事：

### 8.1 验证 ccnet

调用 `ccnet_output()` 后检查：

- `src`
- `dst`
- `len`
- `checksum`

如果失败，记录 `last_error = 11` 或 `12`。

### 8.2 验证 scp

调用：

```text
scp_send -> scp_recv
```

然后比对发出的 `payload` 和收到的 `rx_buf` 是否完全一致。

如果失败，记录 `21/22/23`。

### 8.3 验证 rpc

调用：

```text
rpc_call_with_tlv("demo.add", ...)
```

再检查返回的 `sum` 是否等于 `index + payload_len`。

如果失败，记录 `31/32`。

所以 `csc test` 不是只测一个接口，而是把 `ccnet + scp + rpc` 三层串起来一起测。

## 9. shell 怎么接进来

入口命令在 [shell.c:501](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c#L501) 的 `cmd_csc()`。

支持两种形式：

- `csc stat`
- `csc test [loops] [len]`

实际行为：

- `csc stat`：读取 `g_csc_snapshot`
- `csc test`：调用 `csc_demo_self_test(loops, payload_len)`

常用验证命令：

```powershell
csc stat
csc test 1 24
csc test 100 32
```

## 10. 当前实现的边界

这套 `CSC` 已经能验证通信栈内部链路，但它现在的边界也很明确：

- `ccnet` 还不是外部网络互联
- `scp` 目前是 loopback transport
- `rpc` 当前只注册了 demo 方法

因此它更准确的定位是：

```text
单板内通信栈联调平台
```

而不是“已经完成了多节点实网部署”。

## 11. 你后续继续扩展时怎么改

如果你下一步要把 `CSC` 往真实场景推进，建议按这个顺序：

1. 保留当前 loopback 验证链路不动
2. 把 `scp_transport.send/recv` 替换为真实链路
3. 让 `rpc_bind_transport()` 绑定更多方法
4. 最后再把 `ccnet` 对接真实节点发现或真实路由

这样做的原因很简单：一旦真实链路接进来，问题会同时混入驱动、时序、缓存、一致性几类因素。先保留单板闭环，定位问题会容易很多。
