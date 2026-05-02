# TcpIp 运行时工作流程与结构体变化详解

本文从程序运行时角度说明当前 `TcpIp` 模块如何工作，重点不是重复列结构体定义，而是说明每个关键函数执行时，`struct buf`、`ifnet_class`、`arp_cache`、`ip_struct`、`inpcb`、`tcpcb`、`socket` 等结构体字段如何变化。

对应源码：

- [MY_LTTIT/TcpIp/source/litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c)
- [MY_LTTIT/TcpIp/source/buf.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/buf.c)
- [MY_LTTIT/TcpIp/port/tcpip_loopif.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port/tcpip_loopif.c)
- [MY_LTTIT/Src/tcpip_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/tcpip_demo.c)

## 1. 运行时核心对象

TcpIp 运行时主要围绕几类对象变化。

### 1.1 struct buf

`struct buf` 是每个网络包的载体。

运行时最重要的字段：

- `node`：包进入各种队列时使用，例如 `EthOutQue`、`EthReadyQue`、`ArpInQue`、`IpInQue`、loopback `rx_queue`。
- `data`：当前协议层看到的数据起点。
- `data_len`：从 `data` 起始位置开始的剩余长度。
- `data_mes_len`：应用层数据长度，TCP 发送和接收时会用到。
- `type`：下行时表示 IP 协议号，例如 `IPPROTO_TCP`、`IPPROTO_UDP`、`IPPROTO_ICMP`。

`data` 指针的变化规律：

```text
发送方向：
payload
  data 前移，插入 TCP/UDP/ICMP 头
  data 前移，插入 IP 头
  data 前移，插入 Ethernet 头

接收方向：
Ethernet 帧
  data 后移，跳过 Ethernet 头
  data 后移，跳过 IP 头
  data 后移，跳过 TCP/UDP/ICMP 头
  剩余部分交给应用
```

### 1.2 ifnet_class

`ifnet_class` 表示一个网卡端口。

运行时主要字段：

- `ipaddr`：本机 IP。
- `netmask`：子网掩码。
- `gw`：网关。
- `hwaddr`：本机 MAC。
- `mtu`：MTU。
- `private`：端口私有数据，loopback 下指向 `g_loop_priv`。
- `init/input/output`：端口层函数指针。

协议栈上层不关心底层是真实网卡还是 loopback，只调用 `ifp->input()` 和 `ifp->output()`。

### 1.3 struct arp_cache

ARP 缓存运行时挂在全局 `AcHead` 链表下。

每个缓存项保存：

- `ipaddr`：某个 IPv4 地址。
- `hwaddr`：该 IP 对应的 MAC。
- `node`：链入 `AcHead`。

发送 IP 包时，如果 ARP 命中，Ethernet 头可直接填目的 MAC；如果未命中，包会先进入 `EthReadyQue` 等待 ARP Reply。

### 1.4 struct inpcb

`inpcb` 是 socket 的 IP 层控制块。

运行时主要保存：

- `inp_laddr` / `inp_lport`：本地 IP 和端口。
- `inp_faddr` / `inp_fport`：远端 IP 和端口。
- `inp_protocol`：TCP 或 UDP。
- `inp_ppcb`：TCP 时指向 `tcpcb`。
- `sem_connected`：TCP 连接建立完成信号。
- `recv_sem`：应用可接收数据信号。
- `send_sem`：发送数据被 ACK 确认的信号。
- `recv_data` / `recv_len`：TCP 接收数据缓存。
- `send_data` / `send_len`：应用待发送数据状态。

### 1.5 struct tcpcb

`tcpcb` 是 TCP 状态机控制块。

运行时主要变化字段：

- `t_state`：TCP 状态。
- `iss`：初始发送序列号。
- `snd_una`：最早未确认的发送序列号。
- `snd_nxt`：下一个发送序列号。
- `rcv_nxt`：下一个期望接收序列号。
- `snd_cwnd`：当前发送分段大小依据。

TCP 收到报文时，`tcp_input()` 会根据 `t_state`、报文 `seq/ack/flags` 修改这些字段。

### 1.6 struct socket

`socket` 是给应用层使用的对象。

运行时主要变化字段：

- `so_pcb`：指向 `inpcb`。
- `so_q0` / `so_q`：监听 socket 的连接队列。
- `so_rcv` / `so_snd`：接收/发送缓冲描述，当前实现使用较少。

当前客户端路径比服务端路径完整；服务端 `_accept()` 依赖 `so_q`，但 TCP SYN 处理还没有完整创建子 socket 并入队。

## 2. 系统初始化时结构体如何变化

### 2.1 tcpip_demo_init

调用位置：[tcpip_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/tcpip_demo.c:82)

运行步骤：

```text
tcpip_demo_init
  -> eth_init
  -> arp_init
  -> ip_init
  -> tcp_init
  -> socket_init
  -> new_ifnet_class
  -> g_ifp->init
  -> ifnet_register
  -> route_add
  -> route_add
  -> tcpip_seed_self_arp
```

结构体变化：

1. `EthOutQue`、`EthReadyQue` 被初始化为空双向链表。
2. `AcHead.node` 被初始化为空 ARP 缓存链表头。
3. `ArpInQue` 被初始化为空 ARP 输入队列。
4. `IpInQue` 被初始化为空 IP 输入队列。
5. `TcpInpcb` 被初始化为空 TCP PCB 链表。
6. `InpQue` 被初始化为空 UDP PCB 链表。
7. `g_loop_ifp` 被创建并清零。
8. `g_loop_ifp->init/input/output/private` 被绑定到 loopback 端口函数。
9. `g_ifp->ipaddr/netmask/gw/hwaddr/mtu/fd` 被填入本机网络配置。
10. `g_ifp` 被挂入全局 `if_que`。
11. `routing_table[]` 增加直连路由和默认路由，`route_count` 增加。
12. `AcHead` 下新增一个本机 IP 到本机 MAC 的 ARP 缓存项。
13. `g_tcpip_snapshot.initialized` 和 `server_ready` 置 1。

### 2.2 eth_init

执行前：

- `EthOutQue` 和 `EthReadyQue` 内容不可靠，可能是未初始化状态。

执行后：

- `EthOutQue.next == &EthOutQue`
- `EthOutQue.prev == &EthOutQue`
- `EthReadyQue.next == &EthReadyQue`
- `EthReadyQue.prev == &EthReadyQue`

含义：

- 没有等待发送的 Ethernet 包。
- 没有等待 ARP 解析的包。

### 2.3 arp_init

执行后：

- `AcHead.node` 成为空 ARP cache 链表头。
- `ArpInQue` 成为空 ARP 输入队列。

后续 `arp_input()` 收到包后，会把新的 `struct arp_cache` 加到 `AcHead.node`。

### 2.4 ip_init

执行后：

- `IpInQue` 成为空 IP 输入队列。

`ether_input()` 收到 IPv4 帧后会把 `buf->node` 挂进这个队列。

### 2.5 tcp_init

执行后：

- `TcpInpcb` 成为空 TCP PCB 链表。

后续 `_socket(..., IPPROTO_TCP)` 会分配 `inpcb`，并把 `inp->node` 挂到 `TcpInpcb`。

### 2.6 socket_init

执行后：

- `InpQue` 成为空 UDP PCB 链表。

后续 `_socket(..., IPPROTO_UDP)` 会把 UDP `inpcb` 挂到 `InpQue`。

### 2.7 new_ifnet_class

执行前：

- `g_loop_ifp` 可能为 `NULL`。

执行时：

1. 如果 `g_loop_ifp == NULL`，通过 `heap_malloc(sizeof(*g_loop_ifp))` 分配网卡对象。
2. 使用 `memset` 清零整个 `ifnet_class`。
3. 填函数指针：
   - `init = loopif_init`
   - `input = loopif_input`
   - `output = loopif_output`
4. `private = &g_loop_priv`。

执行后：

- 返回的 `ifnet_class *` 是协议栈后续收发的端口对象。
- 此时 IP、MAC、MTU 还没有填，必须继续调用 `ifp->init()`。

### 2.8 loopif_init

执行前：

- `g_loop_ifp` 已存在，但网络参数为空。
- `g_loop_priv.rx_queue` 未准备好或需要重新初始化。

执行时结构体变化：

1. `tcpip_parse_ipv4(ip)` 把字符串 IP 转为 `uint32_t`。
2. `tcpip_parse_mac(mac, g_loop_ifp->hwaddr)` 填写网卡 MAC。
3. `list_node_init(&g_loop_priv.rx_queue)` 清空 loopback 接收队列。
4. 如果 `rx_sem == NULL`，创建接收信号量。
5. 清零统计：
   - `rx_frames = 0`
   - `tx_frames = 0`
   - `rx_bytes = 0`
   - `tx_bytes = 0`
6. 填 `g_loop_ifp`：
   - `ipaddr.addr = 本机 IP`
   - `netmask.addr = 255.255.255.0`
   - `gw.addr = 0.0.0.0`
   - `mtu = 参数 mtu`
   - `fd = 0`

执行后：

- `ifnet_class` 已经能被协议栈用于收发。
- loopback 接收队列为空。

### 2.9 ifnet_register

执行前：

- `ifp` 是已初始化的网卡。
- `if_que` 可能为空，也可能已有网卡。

执行时：

1. `ifp->if_next = NULL`。
2. 如果 `if_que == NULL`，直接 `if_que = ifp`。
3. 否则遍历到链表尾，把 `ifp` 接到尾部。

执行后：

- IP 层可以通过 `if_que` 遍历所有网卡。
- `is_local_ip()` 会使用这个链表判断目的地址是否属于本机处理范围。

### 2.10 route_add

执行前：

- `routing_table[route_count]` 是下一个可用表项。

执行后：

新表项被写入：

```text
routing_table[route_count].dest    = dest
routing_table[route_count].netmask = netmask
routing_table[route_count].gateway = gateway
routing_table[route_count].ifp     = ifp
route_count++
```

运行时 `ip_output()` 和 `ip_forward()` 会通过 `rtlookup()` 查这些表项。

### 2.11 tcpip_seed_self_arp

执行时：

1. 分配 `struct arp_cache`。
2. `entry->ipaddr = g_ifp->ipaddr.addr`。
3. `entry->hwaddr = g_ifp->hwaddr`。
4. `entry->node` 加入 `AcHead.node`。

执行后：

- ARP 缓存里有本机 IP 到本机 MAC 的映射。
- loopback 自测或发往本机 IP 的包可以不等待 ARP 学习。

## 3. buf 生命周期

### 3.1 buf_get

执行前：

- 调用方给出 payload 大小 `size`。

执行时：

1. 计算总分配长度：

```text
sizeof(struct buf) + MAX_HDR_LEN + size
```

2. 从工程堆 `heap_malloc` 分配。
3. 初始化字段：

```text
sk->data_len     = size
sk->data_mes_len = size
sk->data         = sk->data_buf + MAX_HDR_LEN
sk->type         = BUF_DATA
```

4. 初始化 `sk->node`。

执行后内存布局：

```text
struct buf
  data_buf[0 ... MAX_HDR_LEN-1]       预留协议头空间
  data_buf[MAX_HDR_LEN ... end]       payload 区
           ^
           sk->data
```

### 3.2 buf_free

执行时：

- 直接 `heap_free(sk)`。

执行后：

- `sk` 指向的整个包内存不可再访问。
- 如果 `sk->node` 仍在某个队列里，释放后会形成悬空链表节点。因此正常流程必须先出队或不再使用队列节点。

## 4. loopback 端口运行流程

### 4.1 loopif_output

执行前：

- 输入 `sk` 是上层准备发送的包。
- `sk->data` 指向当前完整帧起始位置。
- `sk->data_len` 是完整帧长度。

执行时：

1. `copy = buf_get(sk->data_len)` 分配副本。
2. `memcpy(copy->data, sk->data, sk->data_len)` 复制帧内容。
3. 同步元数据：

```text
copy->data_len     = sk->data_len
copy->data_mes_len = sk->data_len
copy->type         = sk->type
```

4. 加调度锁。
5. `copy->node` 入 `g_loop_priv.rx_queue`。
6. 解调度锁。
7. 更新统计：

```text
tx_frames++
tx_bytes += sk->data_len
rx_bytes += copy->data_len
```

8. `semaphore_release(g_loop_priv.rx_sem)`。

执行后：

- 原 `sk` 仍由调用方负责释放。
- 副本 `copy` 等待 `loopif_input()` 取走。
- loopback 的效果是“发出的帧又变成可接收帧”。

### 4.2 loopif_input

执行前：

- `g_loop_priv.rx_queue` 可能为空，也可能有 `loopif_output()` 放入的包。

执行时：

1. 尝试获取 `rx_sem`。
2. 如果没有包，返回 `NULL`。
3. 加调度锁。
4. 从 `rx_queue` 出队一个 `list_node`。
5. 解调度锁。
6. `container_of(node, struct buf, node)` 得到 `buf`。
7. `rx_frames++`。

执行后：

- 返回的 `buf` 所有权交给上层。
- 上层最终需要 `buf_free()`。

## 5. Ethernet 接收路径

### 5.1 ether_input

执行前：

- `ifp` 指向一个已注册网卡。
- 端口层可能有待接收帧。

执行流程：

```text
sk = ifp->input()
  -> 解析 eth_hdr
  -> 检查目的 MAC
  -> sk->data 后移到 Ethernet payload
  -> 根据 ether_type 分发
```

结构体变化：

1. `sk = ifp->input()` 后，`sk->data` 指向 Ethernet 头。
2. `eh = (struct eth_hdr *)sk->data`。
3. 如果 `eh->ether_dhost` 既不是本机 MAC 也不是广播 MAC：
   - `buf_free(sk)`
   - 该包生命周期结束。
4. 如果目的 MAC 合法：

```text
sk->data     += sizeof(struct eth_hdr)
sk->data_len -= sizeof(struct eth_hdr)
```

此时 `sk->data` 从 Ethernet 头移动到 ARP 或 IP 头。

5. 如果 `ether_type == ETH_P_ARP`：
   - `sk->node` 入 `ArpInQue`
   - 调用 `arp_input(ifp)`
6. 如果 `ether_type == ETH_P_IP`：
   - `sk->node` 入 `IpInQue`
   - 调用 `ip_input(ifp)`

执行后：

- `ether_input()` 不再直接持有 `sk`。
- `sk` 的后续归属交给 ARP 或 IP 层。

## 6. Ethernet 发送路径

### 6.1 ether_output

执行前：

- `sk->data` 指向 IP 头或 ARP 头。
- `sk->data_len` 是 IP 包或 ARP 包长度。
- `dst` 描述下一跳地址。

执行时：

1. 为 Ethernet 头腾空间：

```text
sk->data     -= sizeof(struct eth_hdr)
sk->data_len += sizeof(struct eth_hdr)
```

2. `eh = (struct eth_hdr *)sk->data`。
3. 填源 MAC：

```text
eh->ether_shost = ifp->hwaddr
```

4. 如果 `dst->sa_family == AF_INET`：
   - `eh->ether_type = htons(ETHERTYPE_IP)`
   - 调用 `arp_resolve(ifp, sk, dst)`
   - ARP 命中：`eh->ether_dhost` 被填入，`sk->node` 入 `EthOutQue`
   - ARP 未命中：`sk->node` 入 `EthReadyQue`，并额外发 ARP Request
5. 如果 `dst->sa_family == AF_UNSPEC`：
   - 从 `dst->sa_data` 取出目的 MAC 和 `ether_type`
   - `sk->node` 入 `EthOutQue`
6. 调用 `ether_send(ifp)`。

执行后：

- 如果进入 `EthOutQue`，`ether_send()` 会调用端口 `output` 并释放原 `sk`。
- 如果进入 `EthReadyQue`，原 `sk` 暂时不释放，等待 ARP Reply 补 MAC 后再发送。

### 6.2 ether_send

执行前：

- `EthOutQue` 中可能有一个或多个完整 Ethernet 帧。

执行时：

1. 循环 `queue_dequeue(&EthOutQue)`。
2. 对每个节点取回 `struct buf *sk`。
3. 调用 `ifp->output(sk)`。
4. `buf_free(sk)` 释放原包。

执行后：

- `EthOutQue` 变空。
- 对 loopback 来说，`ifp->output()` 已经复制了一份包到 `rx_queue`，所以释放原包不影响后续接收。

## 7. ARP 运行流程

### 7.1 arp_resolve

执行前：

- `sk` 已经带 Ethernet 头空间。
- `dst` 是下一跳 IPv4 地址。
- `AcHead` 中可能已有 ARP 缓存。

执行时：

1. 从 `dst` 转成 `_sockaddr_in *sa`。
2. 取 `ipaddr = sa->sin_addr.addr`。
3. 遍历 `AcHead.node`。
4. 如果找到 `acc->ipaddr == ipaddr`：
   - 把 `acc->hwaddr` 复制到 Ethernet 目的 MAC。
   - 返回 1。
5. 如果没找到：
   - `sk->node` 入 `EthReadyQue`
   - 调用 `arp_request(ifp, &ifp->ipaddr.addr, &ipaddr)`
   - 返回 0。

结构体变化：

- 命中：`struct eth_hdr.ether_dhost` 从未知变成目标 MAC。
- 未命中：`sk` 从当前调用链转移到 `EthReadyQue`，等待后续 ARP 响应。

### 7.2 arp_request

执行前：

- 需要解析 `tip` 对应的 MAC。

执行时：

1. `sk = buf_get(0)` 创建空包。
2. 插入 ARP 载荷：

```text
sk->data     -= sizeof(struct arp_ether)
sk->data_len += sizeof(struct arp_ether)
```

3. 填 `arp_ether`：

```text
ar_hrd = Ethernet
ar_pro = IPv4
ar_hln = 6
ar_pln = 4
ar_op  = Request
arp_sha = ifp->hwaddr
arp_spa = sip
arp_tha = 00:00:00:00:00:00
arp_tpa = tip
```

4. 构造 `AF_UNSPEC` 地址，把 Ethernet 目的 MAC 设为广播。
5. 调用 `ether_output()`。

执行后：

- ARP Request 通过 Ethernet 广播发出。
- 这个 ARP Request 自己会经过 `ether_send()` 释放。

### 7.3 arp_input

执行前：

- `ArpInQue` 中有一个或多个 ARP 包。
- 每个包的 `sk->data` 指向 `struct arp_ether`。

执行时：

1. 从 `ArpInQue` 出队一个 `sk`。
2. `ap = (struct arp_ether *)sk->data`。
3. 遍历 `AcHead` 查 `ap->arp_spa`。
4. 如果缓存不存在：
   - 分配 `struct arp_cache`
   - `ac->ipaddr = ap->arp_spa`
   - `ac->hwaddr = ap->arp_sha`
   - `ac->node` 加入 `AcHead`
5. 调用 `arp_eth_ready_que_cpy_mac(ifp, ap)`。
6. 根据 `ar_op`：
   - Request：调用 `arp_reply(ifp, sk)`
   - Reply：当前不额外处理，依赖前面的缓存更新和等待队列发送

结构体变化：

- `AcHead` 可能新增一项 ARP 缓存。
- `EthReadyQue` 中等待该 IP 的包可能被移动到 `EthOutQue`。
- 如果是 Request，输入的 `sk` 会被改写成 Reply 并发回。

### 7.4 arp_eth_ready_que_cpy_mac

执行前：

- `EthReadyQue` 中可能有等待 ARP 的 IP 包。
- `ap` 是刚收到的 ARP 包。

执行时：

1. 遍历 `EthReadyQue`。
2. 对每个 `sk`：
   - `ip = sk->data + sizeof(struct eth_hdr)`
   - `eh = sk->data`
3. 如果 `ip->ip_dst.addr == ap->arp_spa`：
   - `eh->ether_dhost = ap->arp_sha`
   - 从 `EthReadyQue` 移除
   - 加入 `EthOutQue`
4. 遍历完成后调用 `ether_send(ifp)`。

执行后：

- 等待 ARP 的包被补齐目的 MAC 并发出。

### 7.5 arp_reply

执行前：

- `sk->data` 指向收到的 ARP Request。

执行时：

1. 复用原 `struct arp_ether *pkt`。
2. 把操作码改成 Reply。
3. 原请求方地址变成目标：

```text
arp_tha = 原 arp_sha
arp_tpa = 原 arp_spa
```

4. 本机变成发送方：

```text
arp_sha = ifp->hwaddr
arp_spa = ifp->ipaddr.addr
```

5. 构造 `AF_UNSPEC` Ethernet 目标 MAC 为请求方 MAC。
6. 调用 `ether_output()`。

执行后：

- 原输入包 `sk` 变成输出包，由 Ethernet 发送路径释放。

## 8. IP 运行流程

### 8.1 ip_input

执行前：

- `IpInQue` 中有 IPv4 包。
- `sk->data` 指向 IP 头。

执行时：

1. 从 `IpInQue` 出队。
2. `ip = (struct ip_struct *)sk->data`。
3. 检查 `ip->ip_v == 4`。
4. 计算并检查 IP 头校验和。
5. `hlen = ip->ip_hl << 2`。
6. 调用 `is_local_ip(ip->ip_dst)`。
7. 如果不是本地：
   - 调用 `ip_forward(sk, ip)`
   - `sk` 转交转发路径
8. 如果是本地：

```text
sk->data     += hlen
sk->data_len -= hlen
```

此时 `sk->data` 指向 TCP/UDP/ICMP 头。

9. 根据 `ip->ip_p` 分发：
   - ICMP：`icmp_input(sk, hlen)`
   - UDP：`udp_input(sk, hlen)`
   - TCP：`tcp_input(sk, hlen)`

执行后：

- `sk` 归属交给上层协议。
- 不支持的协议会被释放。

### 8.2 is_local_ip

执行前：

- `if_que` 中有一个或多个网卡。

执行时：

对每个 `ifp` 判断：

- 目标 IP 是否等于 `ifp->ipaddr.addr`。
- 是否与本机 IP 在同一子网。
- 是否等于广播地址。
- 是否为 0。
- 是否为 127.0.0.0/8。

执行后：

- 返回 1 表示本机处理。
- 返回 0 表示需要转发。

注意：当前实现把同一子网地址也当作 local，这会影响真实网络环境下的转发/接收语义。

### 8.3 ip_forward

执行前：

- `sk->data` 指向 IP 头。
- `ip` 指向同一个 IP 头。
- 目的 IP 不是本地。

执行时：

1. 如果 `ip_ttl <= 1`：
   - 释放 `sk`
   - 返回
2. `ip_ttl--`。
3. `rt = rtlookup(ip->ip_dst.addr)`。
4. 找不到路由则释放 `sk`。
5. 找到路由后：
   - `ifp = rt->ifp`
   - `nexthop = rt->gateway != 0 ? rt->gateway : ip->ip_dst.addr`
6. 清零并重算 `ip_sum`。
7. 构造 `AF_INET` 下一跳地址。
8. 调用 `ether_output(ifp, sk, &dst)`。

结构体变化：

- `ip->ip_ttl` 减 1。
- `ip->ip_sum` 被更新。
- `sk` 重新进入 Ethernet 发送路径。

### 8.4 ip_output

执行前：

- `sk->data` 指向准备写 IP 头的位置。
- 对 TCP 来说，这个位置通常是 `tcpiphdr` 中的 IP 伪首部起始处。
- `sk->data_len` 是 IP 总长度。
- `sk->type` 已被上层设置成协议号。

执行时：

1. `rtlookup(sa->sin_addr.addr)` 查路由。
2. 取出出接口 `ifp` 和下一跳 `nexthop`。
3. `ip = (struct ip_struct *)sk->data`。
4. 写 IP 头字段：

```text
ip_hl  = sizeof(struct ip_struct) >> 2
ip_v   = 4
ip_tos = 0
ip_len = htons(sk->data_len)
ip_id  = htons(ip_id++)
ip_off = 0
ip_ttl = 64
ip_p   = sk->type
ip_src = ifp->ipaddr
ip_dst = sa->sin_addr
ip_sum = checksum(ip)
```

5. 构造下一跳 `_sockaddr`。
6. 调用 `ether_output(ifp, sk, &dst)`。

执行后：

- `sk` 交给 Ethernet 层。
- IP 头字段已经覆盖原伪首部位置。

## 9. ICMP 运行流程

### 9.1 icmp_input

执行前：

- `sk->data` 指向 ICMP 头。
- IP 头已经被 `ip_input()` 跳过。

执行时：

1. `icp = (struct icmp *)sk->data`。
2. 如果 `icp->icmp_type == ICMP_ECHO`，调用 `icmp_reflect(sk)`。

执行后：

- Echo Request 会被改写成 Echo Reply。
- 其他 ICMP 类型当前没有完整处理。

### 9.2 icmp_reflect

执行时：

1. `send_icp = (struct icmp *)sk->data`。
2. 修改：

```text
icmp_type  = ICMP_ECHOREPLY
icmp_cksum = 0
icmp_cksum = in_checksum(...)
```

3. 调用 `icmp_send(sk)`。

结构体变化：

- 原 ICMP 请求包被原地改成响应包。
- payload 不重新分配，继续复用。

### 9.3 icmp_send

执行前：

- `sk->data` 指向 ICMP 头。
- 原 IP 头在 `sk->data - sizeof(struct ip_struct)`。

执行时：

1. 指针回退到 IP 头：

```text
sk->data     -= sizeof(struct ip_struct)
sk->data_len += sizeof(struct ip_struct)
```

2. `ip = (struct ip_struct *)sk->data`。
3. `sa.sin_addr = ip->ip_src`，即回复给原发送方。
4. `sk->type = ip->ip_p`。
5. 调用 `ip_output(sk, &sa)`。

执行后：

- 原包变成一个新的 IP 输出包。

## 10. Socket 创建和 PCB 变化

### 10.1 _socket

执行前：

- 应用请求创建 TCP 或 UDP socket。

执行时：

1. `ret = SocketFd++`。
2. 分配 `struct socket *so`。
3. `SocketHash[ret] = so`。
4. 根据协议分配 PCB：
   - TCP：`in_pcballoc(so, &TcpInpcb)`
   - UDP：`in_pcballoc(so, &InpQue)`
5. `inp = so->so_pcb`。
6. 初始化信号量：

```text
inp->recv_sem
inp->send_sem
inp->sem_connected
```

7. `inp->inp_protocol = protocol`。
8. 如果是 TCP：
   - 分配 `struct tcpcb`
   - `tp->t_state = TCP_CLOSED`
   - `tp->t_inpcb = inp`
   - `tp->snd_cwnd = CWND_SIZE`
   - `inp->inp_ppcb = tp`

执行后：

- `SocketHash[fd]` 指向 socket。
- `so->so_pcb` 指向 inpcb。
- TCP 的 `inp->inp_ppcb` 指向 tcpcb。
- TCP PCB 已挂入 `TcpInpcb`，UDP PCB 已挂入 `InpQue`。

### 10.2 in_pcballoc

执行时：

1. 分配 `struct inpcb`。
2. 初始化：

```text
inp->inp_socket = so
```

3. 初始化 `inp->node`。
4. `inp->node` 入 `head` 链表。
5. `so->so_pcb = inp`。

执行后：

- socket 和 PCB 建立双向关系：

```text
socket.so_pcb -> inpcb
inpcb.inp_socket -> socket
```

### 10.3 _bind

执行前：

- socket 已创建。
- 应用传入本地地址。

执行时：

```text
inp->inp_laddr = s_in->sin_addr
inp->inp_lport = s_in->sin_port
```

执行后：

- PCB 具备本地 IP/端口。
- 后续 TCP/UDP 输出会使用这些字段作为源地址和源端口。

### 10.4 _connect

执行前：

- TCP socket 已创建，通常已经 `_bind()`。
- 应用传入远端地址。

执行时：

1. 写远端地址：

```text
inp->inp_faddr = s_in->sin_addr
inp->inp_fport = s_in->sin_port
```

2. TCP 分支：
   - `sk = buf_get(0)`
   - `sk->type = IPPROTO_TCP`
   - `tcp_send_syn(inp->inp_ppcb, sk)`
3. 当前线程等待：

```text
sem_wait(&inp->sem_connected)
```

执行后：

- 如果握手完成，`tcp_input()` 会释放 `sem_connected`。
- `_connect()` 返回时，`tp->t_state` 应该已经是 `TCP_ESTABLISHED`。

## 11. TCP 主动连接时结构体变化

### 11.1 tcp_send_syn

执行前：

- `tp->t_state == TCP_CLOSED`。
- `sk` 是空 payload 包。
- `sk->data` 指向 payload 起点。

执行时：

1. 前移插入 `tcpiphdr`：

```text
sk->data     -= sizeof(struct tcpiphdr)
sk->data_len += sizeof(struct tcpiphdr)
```

2. TCP 控制块变化：

```text
tp->t_state = TCP_SYN_SENT
tp->iss     = ISS
tp->snd_una = ISS
tp->snd_nxt = ISS + 1
```

3. 调用：

```text
tcp_respond(tp, sk, tp->rcv_nxt, tp->iss, TH_SYN)
```

执行后：

- 发送 SYN。
- `snd_nxt` 已经预留掉 SYN 占用的一个序列号。
- 应用线程在 `_connect()` 中等待 `sem_connected`。

### 11.2 tcp_respond 发送 SYN 时

执行前：

- `sk->data` 指向 `tcpiphdr` 起始位置。
- `tp->t_inpcb` 保存了本地/远端地址端口。

执行时：

1. 写 TCP 伪首部：

```text
ti_i.ih_pr  = IPPROTO_TCP
ti_i.ih_dst = inp->inp_faddr
ti_i.ih_src = inp->inp_laddr
```

2. 写 TCP 头：

```text
th_dport = inp->inp_fport
th_sport = inp->inp_lport
th_seq   = htonl(tp->iss)
th_ack   = htonl(tp->rcv_nxt)
th_flags = TH_SYN
th_win   = 65535
th_sum   = checksum
```

3. `sk->type = IPPROTO_TCP`。
4. 调用 `ip_output()`。

执行后：

- `sk` 进入 IP 和 Ethernet 输出路径。

### 11.3 tcp_input 在 TCP_SYN_SENT 状态收到 SYN|ACK

执行前：

- `tp->t_state == TCP_SYN_SENT`。
- 收到的 TCP 包 flags 为 `TH_SYN | TH_ACK`。

执行时：

1. 解析：

```text
ack = ntohl(ti->ti_t.th_ack)
seq = ntohl(ti->ti_t.th_seq)
```

2. 如果 ACK 合法：

```text
tp->snd_una = ack
```

3. 设置接收序列：

```text
tp->rcv_nxt = seq + 1
```

4. 分配 ACK 包：

```text
sk_ack = buf_get(0)
sk_ack->data_len = sizeof(struct tcpiphdr)
tcp_respond(tp, sk_ack, tp->rcv_nxt, tp->snd_nxt, TH_ACK)
```

5. 状态变化：

```text
tp->t_state = TCP_ESTABLISHED
```

6. 释放连接信号：

```text
sem_post(&inp->sem_connected)
```

执行后：

- `_connect()` 被唤醒。
- 连接进入 ESTABLISHED。

## 12. TCP 被动监听时结构体变化

### 12.1 _listen

执行前：

- TCP socket 已创建并绑定。

执行时：

1. 取 `tp = inp->inp_ppcb`。
2. `tp->t_state = TCP_LISTEN`。
3. 分配并初始化：

```text
so->so_q0
so->so_q
```

执行后：

- PCB 进入监听状态。
- socket 拥有半连接队列和完成连接队列。

当前限制：

- `backlog` 没有写入 `so_qlimit`。
- 后续 SYN 处理没有完整创建子 socket 入队。

### 12.2 tcp_input 在 TCP_LISTEN 状态收到 SYN

执行前：

- `tp->t_state == TCP_LISTEN`。
- 输入包带 `TH_SYN`。

执行时：

1. 分配临时远端地址 `sin`。
2. 从报文中取远端：

```text
sin->sin_addr = ti->ti_i.ih_src
sin->sin_port = ti->ti_t.th_sport
```

3. 如果本地地址是 `INADDR_ANY`：

```text
inp->inp_laddr = ti->ti_i.ih_dst
```

4. 调用 `in_pcbconnect(inp, sin)`：

```text
inp->inp_faddr = sin->sin_addr
inp->inp_fport = sin->sin_port
```

5. 设置 TCP 序列号：

```text
tp->iss     = ISS
tp->snd_una = ISS
tp->snd_nxt = ISS + 1
tp->rcv_nxt = remote_seq + 1
```

6. 状态变化：

```text
tp->t_state = TCP_SYN_RECEIVED
```

7. 发送 `SYN | ACK`。

执行后：

- 监听 PCB 自身被填入远端地址并进入 `SYN_RECEIVED`。
- 这不是标准 server accept 模型。标准模型应创建子 PCB，监听 PCB 继续保持 LISTEN。

### 12.3 tcp_input 在 TCP_SYN_RECEIVED 状态收到 ACK

执行前：

- `tp->t_state == TCP_SYN_RECEIVED`。
- 本端已经发送 SYN|ACK。

执行时：

1. 读取 ACK。
2. 如果 ACK 合法：

```text
tp->snd_una = ack
tp->t_state = TCP_ESTABLISHED
sem_post(&inp->sem_connected)
```

执行后：

- TCP 状态进入 ESTABLISHED。
- `_accept()` 如果正在等 `sem_connected`，会被唤醒。

当前限制：

- 没有把新连接 socket 放入 `so_q`，所以 `_accept()` 后续从队列取 socket 的路径不完整。

## 13. TCP 发送应用数据时结构体变化

### 13.1 _sendto TCP 分支

执行前：

- `tp->t_state` 应为 `TCP_ESTABLISHED`。
- 应用传入 `str` 和 `len`。

执行时：

1. 保存发送状态：

```text
inp->send_data = str
inp->send_len  = len
```

2. `cwnd_len = tp->snd_cwnd`。
3. 循环直到 `inp->send_len == 0`。
4. 每轮：
   - 分配一个 `buf`
   - 拷贝最多 `cwnd_len` 数据到 `sk->data`
   - 设置 `sk->type = IPPROTO_TCP`
   - 前移插入 `tcpiphdr`
   - `tp->t_state = TCP_ESTABLISHED`
   - 调用 `tcp_respond(..., TH_PUSH | TH_ACK)`
   - `tp->snd_nxt += the_len`
5. 如果还有数据没发完：

```text
sem_wait(&inp->send_sem)
```

执行后：

- `snd_nxt` 向前推进已发送 payload 长度。
- 如果发送多段，中间会等待对端 ACK。

结构体关键变化示例：

```text
发送前：
  tp->snd_nxt = 10087
  inp->send_len = 600
  snd_cwnd = 256

第一段发送后：
  payload = 256
  tp->snd_nxt = 10343
  inp->send_len = 344

第二段发送后：
  payload = 256
  tp->snd_nxt = 10599
  inp->send_len = 88

第三段发送后：
  payload = 88
  tp->snd_nxt = 10687
  inp->send_len = 0
```

### 13.2 tcp_respond 发送数据包时

执行前：

- `sk->data` 指向 `tcpiphdr` 起始位置。
- payload 已经在 TCP 头后面。
- `sk->data_mes_len` 是 payload 长度。

执行时：

1. 根据 `data_mes_len` 计算 TCP 头长：

```text
th_off = (sk->data_len - sizeof(struct ip_struct) - sk->data_mes_len) >> 2
```

2. flags 填 `TH_PUSH | TH_ACK`。
3. `th_seq = htonl(tp->snd_nxt)`。
4. `th_ack = htonl(tp->rcv_nxt)`。
5. 计算 checksum。
6. 调用 `ip_output()`。

执行后：

- 数据包进入 IP/Ethernet 发送路径。
- `tcp_respond()` 自己不推进 `snd_nxt`，推进发生在 `_sendto()`。

### 13.3 tcp_input 在 ESTABLISHED 状态收到纯 ACK

执行前：

- 本端已发送数据。
- `tp->snd_una` 是旧的最早未确认序号。

执行时：

1. 如果 `flags` 是纯 ACK。
2. 检查：

```text
SEQ_GT(ackno, tp->snd_una) && SEQ_LEQ(ackno, tp->snd_nxt)
```

3. 合法则：

```text
tp->snd_una = ackno
sem_post(&inp->send_sem)
```

执行后：

- 发送窗口确认点前移。
- 如果 `_sendto()` 正在等待分段 ACK，会被唤醒继续发送。

## 14. TCP 接收应用数据时结构体变化

### 14.1 tcp_input 在 ESTABLISHED 状态收到 PSH|ACK

执行前：

- `tp->t_state == TCP_ESTABLISHED`。
- `sk->data` 被 `tcp_input()` 回退到 IP 头位置。
- TCP 头和 payload 都在当前 `sk` 内。

执行时：

1. 读取：

```text
seqno = ntohl(ti->ti_t.th_seq)
ackno = ntohl(ti->ti_t.th_ack)
flags = ti->ti_t.th_flags
```

2. 判断是否 `TH_PUSH | TH_ACK`。
3. 如果 `seqno == tp->rcv_nxt`：
   - 计算应用数据长度：

```text
sk->data_mes_len = sk->data_len - iphlen - off
```

   - 保存远端端口：

```text
inp->inp_fport = ti->ti_t.th_sport
```

   - 保存原始包：

```text
inp->sk = sk
```

   - 计算 payload 指针：

```text
data = sk->data + iphlen + off
```

   - 分配并复制应用数据：

```text
inp->recv_data = heap_malloc(sk->data_mes_len)
inp->recv_len  = sk->data_mes_len
memcpy(inp->recv_data, data, inp->recv_len)
```

   - 推进接收序列号：

```text
tp->rcv_nxt = seqno + sk->data_mes_len
```

   - 发送 ACK：

```text
tcp_respond(tp, sk_ack, tp->rcv_nxt, tp->snd_nxt, TH_ACK)
```

   - 通知应用：

```text
sem_post(&inp->recv_sem)
```

执行后：

- `recv_data/recv_len` 中有可读数据。
- `rcv_nxt` 已推进到下一个期望序号。
- `_recvfrom()` 可以被唤醒。

### 14.2 _recvfrom

执行前：

- 应用调用 `_recvfrom()`。
- 如果尚无数据，`recv_sem` 为 0。

执行时：

1. `sem_wait(&inp->recv_sem)` 等待 TCP 输入释放。
2. 拷贝数据：

```text
memcpy(str, inp->recv_data, inp->recv_len)
```

3. 释放接收缓存：

```text
heap_free(inp->recv_data)
```

4. 填地址：

```text
socket->sin_addr = inp->inp_laddr
socket->sin_port = inp->inp_fport
```

5. 返回 `inp->recv_len`。

执行后：

- 应用缓冲区 `str` 得到 TCP payload。
- `inp->recv_data` 指向的堆内存已释放。

注意：

- 当前 `_recvfrom()` 更适合 TCP 路径。
- UDP 输入没有填 `recv_data`，所以 UDP 和 `_recvfrom()` 之间还不完整。

## 15. TCP 关闭时结构体变化

### 15.1 _shutdown / _close

执行前：

- TCP 已连接。

执行时：

1. 分配空包 `sk = buf_get(0)`。
2. `sk->type = IPPROTO_TCP`。
3. 前移插入 `tcpiphdr`。
4. 调用 `tcp_send_fin(inp->inp_ppcb, sk)`。

`_close()` 只是调用 `_shutdown(sockfd, SHUT_WR)`。

### 15.2 tcp_send_fin

执行时：

1. 调用：

```text
tcp_respond(tp, sk, tp->rcv_nxt, tp->snd_nxt, TH_FIN | TH_ACK)
```

2. FIN 占一个序列号：

```text
tp->snd_nxt++
```

3. 状态变化：

```text
tp->t_state = TCP_FIN_WAIT_1
```

执行后：

- 本端进入主动关闭等待状态。

### 15.3 tcp_input 在 FIN_WAIT_1 状态

收到 ACK：

```text
tp->snd_una = ackno
if ackno == tp->snd_nxt:
    tp->t_state = TCP_FIN_WAIT_2
```

收到 FIN：

```text
tp->rcv_nxt++
发送 ACK
tp->t_state = TCP_TIME_WAIT
```

### 15.4 tcp_input 在 FIN_WAIT_2 状态

收到 FIN：

```text
tp->rcv_nxt++
如 ACK 合法则更新 tp->snd_una
发送 ACK
tp->t_state = TCP_TIME_WAIT
```

### 15.5 tcp_input 在 ESTABLISHED 状态收到 FIN

执行时：

```text
tp->rcv_nxt++
发送 ACK
tp->t_state = TCP_CLOSE_WAIT
```

含义：

- 对端已经关闭发送方向。
- 本端应用后续应关闭连接，但当前代码没有完整应用通知和 linger 流程。

## 16. UDP 运行流程

### 16.1 _sendto UDP 分支

当前代码意图：

1. 分配 `buf`。
2. 拷贝应用 payload。
3. `sk->type = IPPROTO_UDP`。
4. 调用 `udp_output()`。

但当前实现实际调用：

```c
udp_output(0, sk, addr);
```

而 `udp_output()` 内部会访问 `inp->inp_laddr`、`inp->inp_faddr`、`inp->inp_lport`、`inp->inp_fport`。

因此运行时结构体变化的正确设计应是：

```text
inp->inp_faddr = addr->sin_addr
inp->inp_fport = addr->sin_port
udp_output(inp, sk, addr)
```

当前代码这里存在空指针风险。

### 16.2 udp_output

执行前，理想状态：

- `inp` 指向 UDP PCB。
- `inp->inp_laddr/inp_lport` 是本地地址端口。
- `inp->inp_faddr/inp_fport` 是远端地址端口。
- `sk->data` 指向 payload。

执行时：

1. `len = sk->data_len`。
2. `sk->data` 前移到 UDP/IP 组合头起始：

```text
sk->data     -= sizeof(struct udpiphdr)
sk->data_len += sizeof(struct udpiphdr)
```

3. 填伪首部：

```text
ui_i.ih_pr  = IPPROTO_UDP
ui_i.ih_len = htons(payload_len + sizeof(udphdr))
ui_i.ih_src = inp->inp_laddr
ui_i.ih_dst = inp->inp_faddr
```

4. 填 UDP 头：

```text
uh_sport = inp->inp_lport
uh_dport = inp->inp_fport
uh_ulen  = udp_len
uh_sum   = checksum
```

5. 调用 `ip_output()`。

执行后：

- `sk` 进入 IP/Ethernet 输出路径。

### 16.3 udp_input

执行前：

- `sk->data` 指向 UDP 头。
- `ip = sk->data - iphlen` 可找回 IP 头。

执行时：

1. 保存原 IP 头。
2. 读取 UDP 头和长度。
3. 检查长度合法性。
4. 如果 `uh_sum != 0`，构造伪首部计算 checksum。
5. 恢复 IP 头。
6. 跳过 UDP 头：

```text
sk->data     += sizeof(struct udphdr)
sk->data_len -= sizeof(struct udphdr)
```

7. 遍历 `InpQue`：

```text
inp->sk = sk
inp->inp_fport = uh->uh_sport
sem_post(&inp->recv_sem)
```

执行后：

- `sk->data` 指向 UDP payload。
- 当前所有 UDP PCB 都可能被通知，未按目的端口精确匹配。
- 当前没有填 `inp->recv_data/recv_len`，所以和 `_recvfrom()` 的数据复制逻辑没有接上。

## 17. 完整 TCP 客户端运行例子

假设应用执行：

```text
fd = _socket(..., IPPROTO_TCP)
_bind(fd, local)
_connect(fd, remote)
_sendto(fd, data, len, remote)
_recvfrom(fd, buf, remote)
_close(fd)
```

关键结构体变化如下。

### 17.1 _socket 后

```text
SocketHash[fd] -> so
so->so_pcb -> inp
inp->inp_socket -> so
inp->inp_protocol = IPPROTO_TCP
inp->inp_ppcb -> tp
tp->t_state = TCP_CLOSED
tp->snd_cwnd = 256
inp->node 已挂入 TcpInpcb
```

### 17.2 _bind 后

```text
inp->inp_laddr = local.sin_addr
inp->inp_lport = local.sin_port
```

### 17.3 _connect 发 SYN 后

```text
inp->inp_faddr = remote.sin_addr
inp->inp_fport = remote.sin_port
tp->t_state = TCP_SYN_SENT
tp->iss     = ISS
tp->snd_una = ISS
tp->snd_nxt = ISS + 1
```

### 17.4 收到 SYN|ACK 后

```text
tp->snd_una = 对端 ACK
tp->rcv_nxt = 对端 SEQ + 1
tp->t_state = TCP_ESTABLISHED
sem_connected 被释放
```

### 17.5 _sendto 发送 payload 后

```text
inp->send_data = data
inp->send_len 逐段减少到 0
tp->snd_nxt 按已发送 payload 长度增加
```

收到 ACK 后：

```text
tp->snd_una = ackno
send_sem 被释放
```

### 17.6 收到对端数据后

```text
inp->recv_data = heap_malloc(payload_len)
inp->recv_len  = payload_len
tp->rcv_nxt    = seqno + payload_len
recv_sem 被释放
```

应用 `_recvfrom()` 后：

```text
payload 被复制到用户 buffer
inp->recv_data 被 heap_free
```

### 17.7 _close 后

```text
发送 FIN|ACK
tp->snd_nxt++
tp->t_state = TCP_FIN_WAIT_1
```

收到对端 ACK/FIN 后，状态继续进入：

```text
TCP_FIN_WAIT_2
TCP_TIME_WAIT
```

## 18. 完整接收一帧时 buf 的指针变化

假设收到一个 Ethernet + IPv4 + TCP + payload 包。

### 18.1 刚从端口取出

```text
sk->data -> Ethernet Header
sk->data_len = eth + ip + tcp + payload
```

### 18.2 ether_input 后

```text
sk->data += sizeof(eth_hdr)
sk->data -> IP Header
sk->data_len = ip + tcp + payload
```

### 18.3 ip_input 后

```text
hlen = ip->ip_hl << 2
sk->data += hlen
sk->data -> TCP Header
sk->data_len = tcp + payload
```

### 18.4 tcp_input 内部

TCP 校验和需要伪首部，因此代码先回退：

```text
sk->data -= iphlen
sk->data -> IP Header
sk->data_len = ip + tcp + payload
```

然后通过：

```text
off = th_off << 2
payload = sk->data + iphlen + off
```

找到应用数据。

接收成功后：

```text
inp->recv_data = payload 副本
inp->recv_len  = payload 长度
```

## 19. 完整发送一段 TCP 数据时 buf 的指针变化

### 19.1 buf_get 后

```text
sk->data -> payload 起点
sk->data_len = payload_len
```

### 19.2 拷贝应用数据后

```text
sk->data[0 ... payload_len-1] = 应用数据
sk->data_mes_len = payload_len
```

### 19.3 _sendto 前移插入 tcpiphdr

```text
sk->data -= sizeof(struct tcpiphdr)
sk->data -> tcpiphdr 起点
sk->data_len = sizeof(tcpiphdr) + payload_len
```

`tcpiphdr` 的前半部分是 IP 伪首部，后半部分是 TCP 头。

### 19.4 tcp_respond 后

```text
TCP 头字段写好
TCP checksum 写好
sk->type = IPPROTO_TCP
```

### 19.5 ip_output 后

```text
IP 头覆盖伪首部位置
sk->data -> IP Header
sk->data_len = ip + tcp + payload
```

### 19.6 ether_output 后

```text
sk->data -= sizeof(struct eth_hdr)
sk->data -> Ethernet Header
sk->data_len = eth + ip + tcp + payload
```

### 19.7 ether_send 后

```text
ifp->output(sk)
buf_free(sk)
```

loopback 情况下：

```text
loopif_output 复制一份 copy 到 rx_queue
原 sk 被释放
copy 等待 loopif_input
```

## 20. 当前运行时需要特别注意的点

1. `buf_get()` 没有检查 `heap_malloc()` 失败，内存不足时会空指针解引用。
2. `ether_input()` 中 `ip_input(ifp)` 的函数声明实际是 `void ip_input()`，当前 C 编译器可能只给警告或按旧式声明处理，接口应统一。
3. `ip_forward()` 内使用 `struct ifnet *ifp`，但真实类型是 `ifnet_class *`，需要修正。
4. TCP 服务端路径没有完整子 socket/子 PCB 入队逻辑，`_accept()` 当前不完整。
5. UDP 发送路径传入 `udp_output(0, ...)`，运行时会有空指针风险。
6. UDP 接收没有填 `recv_data/recv_len`，与 `_recvfrom()` 不匹配。
7. TCP 没有重传、超时、乱序、窗口收缩和 TIME_WAIT 定时。
8. ARP 缓存没有老化，没有等待队列超时清理。
9. 多处全局队列没有统一并发保护，真实网卡中断/任务并发接入时需要补锁。
10. 多个 `int` 函数正常路径没有返回值，调用方无法可靠判断成功失败。

## 21. 总结

当前 TcpIp 运行时的核心链路可以概括为：

```text
socket/inpcb/tcpcb 保存连接状态
buf 保存每个包的内存和当前解析位置
发送时 buf->data 向前移动，逐层添加 TCP/UDP/IP/Ethernet 头
接收时 buf->data 向后移动，逐层剥离 Ethernet/IP/TCP/UDP/ICMP 头
队列负责跨层传递包
信号量负责连接建立、数据接收、发送确认这些应用可见事件
```

因此理解运行时行为时，重点看三件事：

1. 当前 `buf->data` 指向哪一层协议头。
2. 当前 `buf->data_len` 还包含哪些层。
3. 当前 `inpcb/tcpcb` 的地址、端口、序列号和状态是否随报文推进。

这三点连起来，就是当前轻量 TcpIp 协议栈的主运行模型。
