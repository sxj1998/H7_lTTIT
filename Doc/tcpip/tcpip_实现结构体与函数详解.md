# TcpIp 实现结构体与函数详解

本文说明当前工程中 `TcpIp` 模块的真实实现。范围包括：

- [MY_LTTIT/TcpIp/include/buf.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/buf.h)
- [MY_LTTIT/TcpIp/include/litterTCP.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/litterTCP.h)
- [MY_LTTIT/TcpIp/include/tcpip_macro.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/tcpip_macro.h)
- [MY_LTTIT/TcpIp/include/tcpip_port.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/tcpip_port.h)
- [MY_LTTIT/TcpIp/include/ipc.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/ipc.h)
- [MY_LTTIT/TcpIp/source/buf.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/buf.c)
- [MY_LTTIT/TcpIp/source/litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c)
- [MY_LTTIT/TcpIp/port/tcpip_loopif.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port/tcpip_loopif.c)
- [MY_LTTIT/Src/tcpip_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/tcpip_demo.c)

当前实现是一个轻量级 IPv4 协议栈，主要覆盖 Ethernet、ARP、IPv4、ICMP Echo、UDP、简化 TCP 状态机，以及一层类 socket API。它已经接入当前 MCU 工程，但端口层目前使用 loopback 虚拟网卡验证收发路径，不是真实 PHY/MAC 驱动。

## 1. 总体分层

代码按协议层可以分成以下几层：

```text
应用测试层
  tcpip_demo.c
    |
Socket 风格接口
  _socket / _bind / _connect / _sendto / _recvfrom / _close
    |
传输层
  UDP: udp_input / udp_output
  TCP: tcp_input / tcp_respond / tcp_send_syn / tcp_send_fin
    |
网络层
  IP: ip_input / ip_output / ip_forward / route_add / rtlookup
  ICMP: icmp_input / icmp_reflect / icmp_send
    |
链路层
  Ethernet: ether_input / ether_output / ether_send
  ARP: arp_input / arp_request / arp_reply / arp_resolve
    |
端口适配层
  ifnet_class
  tcpip_loopif.c
    |
缓冲区与内存
  struct buf / buf_get / buf_free / heap_malloc / heap_free
```

核心设计是：所有协议层都围绕 `struct buf` 传递数据包。上行时 `data` 指针不断向后移动，跳过已经解析的协议头；下行时 `data` 指针不断向前回退，给新协议头预留空间。

## 2. 关键宏与基础类型

### 2.1 字节序函数

`tcpip_macro.h` 内定义了：

- `htons`
- `ntohs`
- `htonl`
- `ntohl`

这些函数用于主机字节序和网络字节序转换。STM32H7 是小端，网络协议字段使用大端，因此 16 位和 32 位字段在写入报文前需要转换，解析报文时也需要转换。

典型使用：

- Ethernet `ether_type` 使用 `htons` / `ntohs`。
- IPv4 `ip_len`、`ip_id` 使用 `htons`。
- UDP `uh_ulen` 使用 `htons` / `ntohs`。
- TCP `th_seq`、`th_ack` 使用 `htonl` / `ntohl`。

### 2.2 地址族、协议号和 socket 类型

当前代码补齐了最小可用的网络常量：

- `AF_UNSPEC`：链路层直接指定 Ethernet 头。
- `AF_INET`：IPv4 地址族。
- `SOCK_STREAM`：流式套接字，对应 TCP。
- `SOCK_DGRAM`：数据报套接字，对应 UDP。
- `IPPROTO_ICMP`、`IPPROTO_TCP`、`IPPROTO_UDP`、`IPPROTO_IPV6`：IP 层协议号。
- `INADDR_ANY`：本地地址通配。
- `SHUT_WR`：关闭写方向。

### 2.3 TCP 序列号比较宏

TCP 序列号会回绕，不能直接用普通整数比较。代码定义了：

- `SEQ_GT(a, b)`
- `SEQ_GEQ(a, b)`
- `SEQ_EQ(a, b)`
- `SEQ_LT(a, b)`
- `SEQ_LEQ(a, b)`

这些宏将差值转成 `int32_t` 后判断正负，用于 TCP ACK 和 SEQ 的合法性判断。

### 2.4 container_of

`container_of(ptr, type, member)` 用于从结构体成员指针反推出结构体地址。队列中保存的是 `struct list_node`，协议栈取出队列节点后通过 `container_of(node, struct buf, node)` 找回 `struct buf`。

## 3. 缓冲区结构

### 3.1 struct buf

定义位置：[buf.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/buf.h:14)

```c
struct buf {
    struct list_node node;
    uint16_t data_mes_len;
    uint16_t data_len;
    uint8_t *data;
    uint8_t type;
    struct _sockaddr *sin;
    uint8_t data_buf[0];
};
```

字段说明：

- `node`：把 `buf` 挂入各种队列的链表节点，例如 `EthOutQue`、`ArpInQue`、`IpInQue`。
- `data_mes_len`：应用层有效载荷长度。TCP 收发时用于区分协议头长度和应用数据长度。
- `data_len`：当前 `data` 指针开始的剩余报文长度。解析一层协议头后会减小，下行添加一层协议头后会增大。
- `data`：当前协议层看到的数据起始位置。上行解析时向后移动，下行封装时向前移动。
- `type`：当前报文协议类型。IP 输出时用作 `ip_p`，常见值是 `IPPROTO_ICMP`、`IPPROTO_TCP`、`IPPROTO_UDP`。
- `sin`：预留的 socket 地址指针，当前代码中使用很少。
- `data_buf[0]`：柔性数组起点，实际分配时后面追加 `MAX_HDR_LEN + payload` 空间。

### 3.2 MAX_HDR_LEN 与 MLEN

- `MAX_HDR_LEN` 为 128，表示每个 `buf` 在 payload 前预留 128 字节头部空间。
- `MLEN` 为 1460，接近常见 Ethernet MTU 1500 减去 IP/TCP 头后的 TCP MSS。

这个设计使得发送路径不需要重新分配缓冲区，只要执行：

```c
sk->data -= sizeof(header);
sk->data_len += sizeof(header);
```

就能在当前 payload 前插入协议头。

### 3.3 buf_get

定义位置：[buf.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/buf.c:4)

`buf_get(size)` 做三件事：

1. 分配 `sizeof(struct buf) + MAX_HDR_LEN + size` 字节。
2. 将 `data` 指向 `data_buf + MAX_HDR_LEN`，也就是给前面留出协议头空间。
3. 初始化 `data_len`、`data_mes_len` 和链表节点。

返回的 `buf` 默认表示一个长度为 `size` 的应用数据区。

### 3.4 buf_free

定义位置：[buf.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/buf.c:18)

`buf_free(sk)` 直接调用 `heap_free` 释放缓冲区。代码还定义了 `auto_sk_free`，可以配合 GCC cleanup 属性自动释放，不过当前协议栈主体没有大量使用。

## 4. 端口适配结构

### 4.1 struct _in_addr

定义位置：[tcpip_port.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/tcpip_port.h:7)

```c
struct _in_addr {
    unsigned int addr;
};
```

这是 IPv4 地址容器。当前实现中 `addr` 多数保存为按点分十进制解析后的 32 位数，例如 `192.168.50.2` 被解析为 `0xC0A83202`。

### 4.2 ifnet_class

定义位置：[tcpip_port.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/tcpip_port.h:15)

```c
class(ifnet) {
    struct ifnet_class *if_next;
    struct list_node *if_addrlist;
    struct _in_addr ipaddr;
    struct _in_addr netmask;
    struct _in_addr gw;
    uint8_t hwaddr[6];
    uint16_t mtu;
    int fd;
    void *state;
    void *private;

    int (*init)(char *ip, char *mac, uint16_t mtu);
    struct buf* (*input)();
    int (*output)(struct buf *sk);
};
```

字段说明：

- `if_next`：所有网卡通过单向链表挂在全局 `if_que` 下。
- `if_addrlist`：地址列表预留字段，当前未完整使用。
- `ipaddr`：本接口 IPv4 地址。
- `netmask`：本接口子网掩码。
- `gw`：默认网关。
- `hwaddr`：MAC 地址。
- `mtu`：最大传输单元。
- `fd`：原始设计里可对应 Linux fd，当前 loopback 端口置为 0。
- `state` / `private`：端口私有状态。
- `init`：初始化网卡。
- `input`：从网卡取一个 `buf`。
- `output`：向网卡发送一个 `buf`。

协议栈只依赖这三个函数指针，因此后续替换真实 Ethernet MAC/PHY 驱动时，主要工作是在端口层实现 `init/input/output`。

### 4.3 tcpip_loopif_private_t

定义位置：[tcpip_loopif.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port/tcpip_loopif.c:13)

```c
typedef struct {
    struct list_node rx_queue;
    semaphore_handle rx_sem;
    uint32_t rx_frames;
    uint32_t tx_frames;
    uint32_t rx_bytes;
    uint32_t tx_bytes;
} tcpip_loopif_private_t;
```

这是当前 loopback 端口的私有数据：

- `rx_queue`：虚拟接收队列。
- `rx_sem`：接收队列信号量，有包时释放。
- `rx_frames` / `tx_frames`：收发帧计数。
- `rx_bytes` / `tx_bytes`：收发字节计数。

`loopif_output` 会复制发送包并塞回 `rx_queue`，`loopif_input` 再从这个队列取出，因此可在没有真实网卡时验证缓冲区、队列和端口层收发。

## 5. 网络协议结构体

### 5.1 struct _sockaddr 与 struct _sockaddr_in

定义位置：[litterTCP.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/litterTCP.h:7)

`struct _sockaddr` 是通用地址：

- `sa_len`：地址结构长度。
- `sa_family`：地址族。
- `sa_data[14]`：地址数据区。

`struct _sockaddr_in` 是 IPv4 地址：

- `sin_len`：结构长度。
- `sin_family`：必须为 `AF_INET`。
- `sin_port`：端口号。
- `sin_addr`：IPv4 地址。
- `sin_zero[8]`：填充字段。

代码里常把 `_sockaddr *` 强转成 `_sockaddr_in *` 来读取 IPv4 地址和端口。

### 5.2 struct rtentry

路由表项：

- `dest`：目标网络。
- `netmask`：掩码。
- `gateway`：下一跳网关，0 表示直连。
- `ifp`：出接口。

全局路由表是固定数组 `routing_table[MAX_ROUTES]`，最大 16 项。

### 5.3 Ethernet 结构

`struct eth_hdr` 表示 Ethernet II 头：

- `ether_dhost[6]`：目的 MAC。
- `ether_shost[6]`：源 MAC。
- `ether_type`：上层协议类型，例如 ARP、IPv4。

结构使用 `__attribute__((packed))`，避免编译器插入填充字节。

### 5.4 ARP 结构

`struct arp_hdr` 是 ARP 固定头：

- `ar_hrd`：硬件类型，Ethernet 为 `ARPHRD_ETHER`。
- `ar_pro`：协议类型，IPv4 为 `ETHERTYPE_IP`。
- `ar_hln`：硬件地址长度，MAC 为 6。
- `ar_pln`：协议地址长度，IPv4 为 4。
- `ar_op`：ARP 操作码，请求或响应。

`struct arp_ether` 是 Ethernet + IPv4 常见 ARP 载荷：

- `ea_hdr`：ARP 头。
- `arp_sha`：发送方 MAC。
- `arp_spa`：发送方 IP。
- `arp_tha`：目标 MAC。
- `arp_tpa`：目标 IP。

`struct arp_cache` 是协议栈本地 ARP 缓存：

- `node`：挂入 `AcHead` 链表。
- `ipaddr`：IPv4 地址。
- `hwaddr[6]`：对应 MAC 地址。

### 5.5 IPv4 结构

`struct ip_struct` 表示 IPv4 头。注意注释明确写了 little endian 位域：

- `ip_hl`：IP 头长度，以 4 字节为单位。
- `ip_v`：版本号，当前必须是 4。
- `ip_tos`：服务类型，输出时置 0。
- `ip_len`：IP 总长度。
- `ip_id`：分片标识。
- `ip_off`：分片偏移和标志，当前输出不做分片。
- `ip_ttl`：生存时间，输出为 64。
- `ip_p`：上层协议。
- `ip_sum`：IP 头校验和。
- `ip_src`：源地址。
- `ip_dst`：目的地址。

### 5.6 ICMP 结构

`struct icmp` 包含：

- `icmp_type`：类型，当前主要处理 `ICMP_ECHO`。
- `icmp_code`：代码。
- `icmp_cksum`：ICMP 校验和。
- `icmp_hun`：不同 ICMP 类型使用的联合字段。

当前 ICMP 只实现 Echo Request 到 Echo Reply 的反射。

### 5.7 UDP 结构

`struct ipovly` 是伪首部，用于 UDP/TCP 校验和：

- `ih_pr`：协议号。
- `ih_len`：传输层长度。
- `ih_src` / `ih_dst`：源/目的 IP。

`struct udphdr` 是 UDP 头：

- `uh_sport`：源端口。
- `uh_dport`：目的端口。
- `uh_ulen`：UDP 长度。
- `uh_sum`：UDP 校验和。

`struct udpiphdr` 将伪首部和 UDP 头组合，便于计算校验和和封装。

### 5.8 TCP 结构

`struct tcphdr` 是 TCP 头：

- `th_sport` / `th_dport`：源/目的端口。
- `th_seq`：序列号。
- `th_ack`：确认号。
- `th_x2`：保留位。
- `th_off`：TCP 头长度，以 4 字节为单位。
- `th_flags`：TCP 标志位。
- `th_win`：接收窗口。
- `th_sum`：TCP 校验和。
- `th_urp`：紧急指针。

支持的标志位包括：

- `TH_FIN`
- `TH_SYN`
- `TH_RST`
- `TH_PUSH`
- `TH_ACK`
- `TH_URG`

`struct tcpiphdr` 是 TCP 伪首部加 TCP 头，用于 TCP 校验和与发送封装。

## 6. 协议控制块和 socket 结构

### 6.1 struct inpcb

`inpcb` 是 Internet Protocol Control Block，负责保存一个 socket 的四元组、协议状态和同步对象：

- `node`：挂入 TCP 或 UDP PCB 链表。
- `inp_faddr` / `inp_fport`：远端 IP 和端口。
- `inp_laddr` / `inp_lport`：本地 IP 和端口。
- `sk`：当前收到的 `buf`。
- `sem_connected`：TCP 建连完成信号量。
- `recv_sem`：接收完成信号量。
- `recv_data` / `recv_len`：TCP 接收数据缓存和长度。
- `send_sem`：发送确认信号量，用于等待 ACK。
- `send_data` / `send_len`：发送数据指针和剩余长度。
- `inp_protocol`：协议号。
- `inp_ppcb`：协议私有控制块。TCP 时指向 `struct tcpcb`。
- `inp_socket`：反向指向 socket。
- `sa_dst`：目的地址缓存。
- `inp_flags`：标志位，当前使用较少。
- `inp_ip`：IP 头缓存，当前使用较少。
- `inp_moptions`：组播选项预留字段。

### 6.2 struct tcpcb

`tcpcb` 是 TCP Control Block，负责保存 TCP 状态机和收发序列号：

- `t_state`：TCP 状态，例如 `TCP_LISTEN`、`TCP_ESTABLISHED`。
- `t_flags`：TCP 控制标志预留。
- `t_inpcb`：反向指向所属 `inpcb`。
- `snd_una`：最早未确认发送序列号。
- `snd_nxt`：下一个发送序列号。
- `iss`：初始发送序列号。
- `snd_wnd`：发送窗口。
- `rcv_wnd`：接收窗口。
- `rcv_nxt`：下一个期望接收序列号。
- `snd_cwnd`：拥塞窗口，当前 `_sendto` 用它做分段大小。
- `snd_ssthresh`：慢启动阈值预留。

当前状态定义包括：

```text
TCP_CLOSED
TCP_LISTEN
TCP_SYN_SENT
TCP_SYN_RECEIVED
TCP_ESTABLISHED
TCP_FIN_WAIT_1
TCP_FIN_WAIT_2
TCP_CLOSE_WAIT
TCP_CLOSING
TCP_LAST_ACK
TCP_TIME_WAIT
```

实现覆盖了建连、数据收发 ACK、主动 FIN、被动 FIN 的部分路径，但不是完整 RFC TCP。

### 6.3 struct socket

`socket` 是类 BSD socket 的抽象：

- `so_list`：挂入监听队列的节点。
- `so_type`：socket 类型。
- `so_state`：socket 状态标志。
- `so_pcb`：协议控制块，指向 `inpcb`。
- `so_proto`：协议处理对象预留。
- `so_head`：accept socket 指回监听 socket。
- `so_q0`：半连接队列。
- `so_q`：已完成连接队列。
- `so_q0len` / `so_qlen` / `so_qlimit`：队列计数和限制。
- `so_timeo`：超时。
- `so_error`：错误码。
- `so_pgid`：信号相关字段，当前 MCU 环境未使用。
- `so_rcv` / `so_snd`：接收和发送缓冲区描述。

当前 `_accept` 代码会等待 `sem_connected`，然后从 `so_q` 取连接；但当前 TCP LISTEN 路径并没有完整创建并入队新 socket，因此服务端 accept 路径还不是完整可用实现。

## 7. 全局对象

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:6)

- `ifnet_class *if_que`：网卡链表头。
- `EthReadyQue`：等待 ARP 解析完成的 Ethernet 输出队列。
- `EthOutQue`：已经具备目的 MAC、等待发送的 Ethernet 队列。
- `AcHead`：ARP 缓存链表头。
- `ArpInQue`：ARP 输入队列。
- `broadcast_mac`：全 FF 广播 MAC。
- `IpInQue`：IP 输入队列。
- `ISS`：TCP 初始序列号，全局固定为 10086。
- `TcpInpcb`：TCP PCB 链表头。
- `InpQue`：UDP PCB 链表头。
- `SocketFd`：递增分配的 socket fd。
- `SocketHash[100]`：fd 到 `struct socket *` 的简单映射表。

这些对象构成协议栈的全局运行状态。当前实现没有多实例栈隔离，也没有 fd 越界保护。

## 8. 初始化流程

### 8.1 tcpip_demo_init

定义位置：[tcpip_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/tcpip_demo.c:82)

初始化顺序：

1. `eth_init()` 初始化 Ethernet 队列。
2. `arp_init()` 初始化 ARP 缓存和输入队列。
3. `ip_init()` 初始化 IP 输入队列。
4. `tcp_init()` 初始化 TCP PCB 链表。
5. `socket_init()` 初始化 UDP PCB 链表。
6. `new_ifnet_class()` 创建 loopback 网卡。
7. `g_ifp->init()` 设置本地 IP、MAC、MTU。
8. `ifnet_register(g_ifp)` 注册网卡。
9. `route_add()` 添加直连路由和默认路由。
10. `tcpip_seed_self_arp()` 把本机 IP/MAC 加入 ARP 缓存。
11. 设置 `g_tcpip_snapshot` 状态。

当前 demo 使用：

- IP：`192.168.50.2`
- MAC：`02:12:34:56:78:9a`
- MTU：`1460`
- 子网：`192.168.50.0/24`

### 8.2 eth_init / arp_init / ip_init / tcp_init / socket_init

这些初始化函数都比较直接：

- `eth_init` 初始化 `EthOutQue` 和 `EthReadyQue`。
- `arp_init` 初始化 `AcHead` 和 `ArpInQue`。
- `ip_init` 初始化 `IpInQue`。
- `tcp_init` 初始化 `TcpInpcb`。
- `socket_init` 初始化 `InpQue`。

注意：`SocketHash`、`route_count`、`ISS` 等全局变量没有在这些 init 中重置。

## 9. 端口层函数

### 9.1 new_ifnet_class

定义位置：[tcpip_loopif.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port/tcpip_loopif.c:192)

`new_ifnet_class()` 创建或复用全局 `g_loop_ifp`，清零后填入：

- `init = loopif_init`
- `input = loopif_input`
- `output = loopif_output`
- `private = &g_loop_priv`

它返回的是单例 loopback 网卡，不支持创建多个独立 loopback 接口。

### 9.2 loopif_init

定义位置：[tcpip_loopif.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port/tcpip_loopif.c:108)

`loopif_init(ip, mac, mtu)` 负责：

1. 解析点分十进制 IPv4。
2. 解析冒号分隔 MAC。
3. 初始化接收队列。
4. 创建接收信号量。
5. 清零统计计数。
6. 设置 `ipaddr`、`netmask`、`gw`、`mtu`、`fd`。

当前 netmask 固定为 `255.255.255.0`，gateway 固定为 `0.0.0.0`。

### 9.3 loopif_output

定义位置：[tcpip_loopif.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port/tcpip_loopif.c:163)

发送路径：

1. 为发送包分配一个同长度副本。
2. 复制 `data`、`data_len`、`data_mes_len`、`type`。
3. 加锁后把副本挂入 `rx_queue`。
4. 更新 TX/RX 统计。
5. 释放 `rx_sem`。

这是 loopback 的核心：输出即输入。

### 9.4 loopif_input

定义位置：[tcpip_loopif.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port/tcpip_loopif.c:143)

接收路径：

1. 尝试获取 `rx_sem`。
2. 加锁后从 `rx_queue` 出队。
3. 将链表节点转换回 `struct buf`。
4. 返回给上层。

如果没有包，会返回 `NULL`。

## 10. Ethernet 层

### 10.1 ifnet_register

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:71)

把 `ifnet_class` 追加到全局 `if_que` 单向链表末尾。IP 层判断本地地址时会遍历这个链表。

### 10.2 ether_input

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:106)

处理上行 Ethernet 帧：

1. 调用 `ifp->input()` 取包。
2. 判断目的 MAC 是否是本机 MAC 或广播 MAC。
3. 跳过 Ethernet 头：`sk->data += sizeof(struct eth_hdr)`。
4. 根据 `ether_type` 分发：
   - `ETH_P_ARP`：入 `ArpInQue`，调用 `arp_input(ifp)`。
   - `ETH_P_IP`：入 `IpInQue`，调用 `ip_input(ifp)`。
   - `ETH_P_IPV6`：只打印，未实现。
5. 非目标 MAC 或异常包释放。

### 10.3 ether_output

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:156)

处理下行 Ethernet 封装：

1. `sk->data` 前移，为 Ethernet 头腾空间。
2. 填源 MAC 为 `ifp->hwaddr`。
3. 如果 `dst->sa_family == AF_INET`：
   - 设置 `ether_type = ETHERTYPE_IP`。
   - 调用 `arp_resolve` 获取目的 MAC。
   - 解析成功则入 `EthOutQue`。
4. 如果 `dst->sa_family == AF_UNSPEC`：
   - 从 `dst->sa_data` 直接取目的 MAC 和 Ethernet 类型。
   - 入 `EthOutQue`。
5. 调用 `ether_send(ifp)` 发送队列中的包。

### 10.4 ether_send

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:93)

循环从 `EthOutQue` 出队，调用 `ifp->output(sk)` 发送，再释放原始 `buf`。

在 loopback 端口中，`ifp->output` 会复制一份包到接收队列，所以 `ether_send` 释放原始包不会影响后续接收。

## 11. ARP 层

### 11.1 arp_resolve

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:199)

根据 IPv4 地址查找 ARP 缓存：

1. 从 `dst` 强转出 `_sockaddr_in`，读取目标 IP。
2. 遍历 `AcHead`。
3. 命中则把 MAC 写入临时 Ethernet 头区域并返回 1。
4. 未命中则把当前待发送包挂入 `EthReadyQue`。
5. 调用 `arp_request` 发送 ARP 请求。
6. 返回 0，表示当前包暂不能发。

### 11.2 arp_request

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:227)

构造 ARP Request：

1. 分配空 payload 的 `buf`。
2. 前移 `data`，插入 `struct arp_ether`。
3. 填 ARP 硬件类型、协议类型、地址长度和操作码。
4. 填发送方 MAC/IP。
5. 目标 MAC 填 0，目标 IP 填待解析地址。
6. 通过 `AF_UNSPEC` 指定 Ethernet 广播目的 MAC 和 ARP 类型。
7. 调用 `ether_output` 发送。

### 11.3 arp_reply

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:264)

收到 ARP Request 后复用输入 `buf` 改写成 Reply：

1. 操作码改成 `ARPOP_REPLY`。
2. 原发送方地址变成目标地址。
3. 本机 MAC/IP 写入发送方字段。
4. Ethernet 目的 MAC 设置为请求方 MAC。
5. 调用 `ether_output` 发回。

### 11.4 arp_input

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:317)

处理 `ArpInQue` 中的包：

1. 取出 ARP 包。
2. 如果发送方 IP 不在缓存中，创建 `arp_cache` 并加入 `AcHead`。
3. 调用 `arp_eth_ready_que_cpy_mac` 检查是否有等待该 IP 解析的包。
4. 根据操作码分支：
   - `ARPOP_REQUEST`：调用 `arp_reply`。
   - `ARPOP_REPLY`：当前只依赖前面的缓存更新，不额外处理。

### 11.5 arp_eth_ready_que_cpy_mac

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:291)

遍历 `EthReadyQue`，找到目的 IP 等于 ARP 发送方 IP 的待发送包：

1. 把解析到的 MAC 复制到 Ethernet 目的 MAC。
2. 从等待队列移除。
3. 放入 `EthOutQue`。
4. 最后调用 `ether_send` 发出。

## 12. IP 层

### 12.1 in_checksum

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:370)

计算 Internet checksum，用于 IP、ICMP、UDP、TCP。算法是 16 位累加、进位回卷、最后按位取反。

### 12.2 route_add

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:397)

向固定路由表追加一项。超过 `MAX_ROUTES` 返回 `-1`。当前没有删除或更新路由接口。

### 12.3 rtlookup

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:416)

根据目的 IP 查找最佳路由：

1. 遍历 `routing_table`。
2. 判断 `(dst & netmask) == dest`。
3. 选择掩码值更大的项作为更精确匹配。

因为 IPv4 掩码通常连续且数值越大前缀越长，这里在常见 `/24`、`/0` 场景可工作。

### 12.4 is_local_ip

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:445)

判断目标 IP 是否应由本机处理。条件包括：

- 等于接口 IP。
- 与接口 IP 在同一子网。
- 等于子网广播地址。
- 等于 0。
- 属于 `127.0.0.0/8` 回环范围。

注意：这里把同一子网地址都视为 local，这与标准 IP 主机行为不同。标准行为通常只接收本机 IP、广播、组播等，不能把整个子网都当成本机。

### 12.5 ip_input

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:506)

处理上行 IPv4 包：

1. 从 `IpInQue` 取包。
2. 检查 `ip_v` 是否为 4。
3. 计算 IP 头校验和。
4. 根据 `ip_hl` 得到头长。
5. 如果目的地址不是本地，调用 `ip_forward`。
6. 如果是本地，跳过 IP 头。
7. 根据 `ip_p` 分发：
   - `IPPROTO_ICMP`：`icmp_input`
   - `IPPROTO_UDP`：`udp_input`
   - `IPPROTO_TCP`：`tcp_input`
8. 不支持的协议释放。

### 12.6 ip_forward

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:474)

转发非本机 IP 包：

1. TTL 小于等于 1 则丢弃。
2. TTL 减 1。
3. 查路由。
4. 重新计算 IP 头校验和。
5. 选择下一跳，调用 `ether_output`。

当前未发送 ICMP Time Exceeded 或 Destination Unreachable。

### 12.7 ip_output

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:579)

处理下行 IPv4 封装：

1. 查找到目的地址的路由。
2. 选择出接口和下一跳。
3. 在 `sk->data` 当前位置写入 IP 头。
4. 设置版本、头长、总长、ID、TTL、协议、源地址、目的地址。
5. 计算 IP 头校验和。
6. 构造 `AF_INET` 目的地址，交给 `ether_output`。

调用者必须保证 `sk->data` 已经前移到 IP 头起始位置。例如 TCP/UDP 输出会使用 `struct tcpiphdr` / `struct udpiphdr`，其中前半部分会被 IP 层作为 IP 头覆盖使用。

## 13. ICMP 层

### 13.1 icmp_input

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:654)

读取 `icmp_type`，当前只处理：

- `ICMP_ECHO`：调用 `icmp_reflect` 回复 Echo Reply。

其他类型不处理。

### 13.2 icmp_reflect

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:644)

把 Echo Request 改写成 Echo Reply：

1. `icmp_type` 改为 `ICMP_ECHOREPLY`。
2. 清零并重算 `icmp_cksum`。
3. 调用 `icmp_send`。

### 13.3 icmp_send

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:625)

把 `data` 指针回退到 IP 头位置，设置目的地址为原 IP 源地址，然后调用 `ip_output` 发回。

## 14. PCB 管理函数

### 14.1 in_pcballoc

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:672)

为 socket 分配 `inpcb`，初始化后挂入指定链表：

- TCP socket 挂入 `TcpInpcb`。
- UDP socket 挂入 `InpQue`。

同时把 `so->so_pcb` 指向新 PCB。

### 14.2 in_pcbfree

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:689)

从链表移除 PCB 并释放内存。当前函数声明返回 `int`，但实现没有返回值。

### 14.3 in_pcblookup

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:695)

根据本地/远端地址和端口查找最匹配 PCB：

1. 遍历指定 PCB 链表。
2. 本地端口、本地地址、远端端口、远端地址分别匹配则累计分数。
3. 返回分数最高的 PCB。

这不是严格的 BSD PCB lookup，但对当前简单场景可以找到对应 TCP/UDP 控制块。

### 14.4 in_pcbbind

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:737)

检查地址族为 `AF_INET` 后设置本地地址和端口。当前函数声明返回 `int`，正常路径没有返回值。

### 14.5 in_pcbconnect

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:748)

设置远端地址和端口。会检查：

- 地址族必须是 `AF_INET`。
- 远端端口不能为 0。

### 14.6 in_pcbdisconnect

清空远端地址和端口，把 PCB 恢复为未连接状态。

### 14.7 in_setsockaddr / in_setpeeraddr

分别把 PCB 中的本地地址、远端地址写回 `_sockaddr_in`。当前声明返回 `int`，实现没有返回值。

## 15. UDP 实现

### 15.1 udp_input

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:788)

处理 UDP 输入：

1. 根据 `iphlen` 找回 IP 头。
2. 保存原 IP 头。
3. 检查 IP 头长度。
4. 读取 UDP 头和 UDP 长度。
5. 检查 UDP 长度合法性。
6. 如果 UDP checksum 非 0，构造伪首部后校验。
7. 恢复 IP 头。
8. 跳过 UDP 头。
9. 遍历 `InpQue`，把包交给每个 UDP PCB，并释放 `recv_sem`。

当前实现没有严格按目的端口匹配 UDP PCB，而是遍历所有 UDP PCB 并通知，因此多 UDP socket 场景会有歧义。

### 15.2 udp_output

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:846)

处理 UDP 输出：

1. 取得 payload 长度。
2. 将 `data` 前移到 `udpiphdr` 起始处。
3. 填 UDP 伪首部。
4. 填 UDP 源端口、目的端口、长度。
5. 计算 UDP 校验和。
6. 调用 `ip_output`。

当前 `_sendto` 调 UDP 分支传入的是 `udp_output(0, sk, addr)`，但 `udp_output` 内部会访问 `inp->inp_laddr`、`inp->inp_faddr` 等字段。因此 UDP 发送路径在当前代码中存在空指针风险，需要后续修正为传入真实 `inp` 并设置远端地址。

## 16. TCP 实现

### 16.1 tcp_init

初始化 `TcpInpcb` 链表。

### 16.2 tcp_input

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:888)

TCP 输入流程：

1. `data` 回退到 IP 头起始位置。
2. 把 IP 头当成 TCP 伪首部的一部分。
3. 检查 IP 头长度。
4. 把 `ip_len` 转成主机序，得到 TCP 段长度。
5. 填伪首部字段，计算 TCP checksum。
6. 恢复 IP 头。
7. 根据 `th_off` 检查 TCP 头长度。
8. 通过 `in_pcblookup` 找到 TCP PCB。
9. 取出 `tcpcb`，读取 `ack`、`seq`、`flags`。
10. 根据 `tp->t_state` 进入状态机。

状态处理如下。

#### TCP_LISTEN

收到 SYN 时：

1. 分配临时远端地址。
2. 如果本地地址是 `INADDR_ANY`，使用报文目的地址作为本地地址。
3. 调用 `in_pcbconnect` 绑定远端。
4. 初始化 `iss`、`snd_una`、`snd_nxt`、`rcv_nxt`。
5. 状态进入 `TCP_SYN_RECEIVED`。
6. 发送 `SYN | ACK`。

收到 RST、ACK 或非 SYN 包会丢弃。

#### TCP_SYN_SENT

客户端主动连接后等待响应：

- 收到 `SYN | ACK`：
  - 校验 ACK 范围。
  - 更新 `snd_una` 和 `rcv_nxt`。
  - 发送 ACK。
  - 状态进入 `TCP_ESTABLISHED`。
  - 释放 `sem_connected`。
- 收到纯 SYN：
  - 处理同时打开的一部分逻辑。
  - 状态进入 `TCP_SYN_RECEIVED`。
  - 发送 `SYN | ACK`。

#### TCP_SYN_RECEIVED

收到 ACK 后：

1. 校验 ACK 是否在 `(snd_una, snd_nxt]`。
2. 更新 `snd_una`。
3. 状态进入 `TCP_ESTABLISHED`。
4. 释放 `sem_connected`。

#### TCP_ESTABLISHED

主要处理三类包：

- `PSH | ACK` 数据包：
  - 要求 `seqno == rcv_nxt`。
  - 计算 payload 长度。
  - 拷贝 payload 到 `inp->recv_data`。
  - 更新 `rcv_nxt`。
  - 发送 ACK。
  - 释放 `recv_sem`。
- 纯 ACK：
  - 如果 ACK 合法，更新 `snd_una`。
  - 释放 `send_sem`，用于发送方继续分段发送。
- FIN：
  - 如果序列号合法，`rcv_nxt++`。
  - 发送 ACK。
  - 状态进入 `TCP_CLOSE_WAIT`。

#### TCP_FIN_WAIT_1

主动关闭后等待对方 ACK/FIN：

- 收到对本端 FIN 的 ACK 后进入 `TCP_FIN_WAIT_2`。
- 收到 FIN 后发送 ACK 并进入 `TCP_TIME_WAIT`。

#### TCP_FIN_WAIT_2

等待对方 FIN。收到合法 FIN 后：

1. `rcv_nxt++`。
2. 如带 ACK，则更新 `snd_una`。
3. 发送 ACK。
4. 状态进入 `TCP_TIME_WAIT`。

#### TCP_CLOSE_WAIT

当前代码收到后直接打印并置为 `TCP_CLOSED`。

#### TCP_LAST_ACK

等待本端 FIN 被确认。ACK 合法则进入 `TCP_CLOSED`。否则重发 `FIN | ACK`。

### 16.3 tcp_respond

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:1186)

统一构造 TCP 输出包：

1. 把 `sk->data` 解释为 `struct tcpiphdr *`。
2. 填 TCP 伪首部：
   - 协议号 `IPPROTO_TCP`
   - 长度
   - 源/目的 IP
3. 填 TCP 头：
   - 源/目的端口
   - SEQ/ACK
   - 头长
   - flags
   - window
   - checksum
4. 设置目的 `_sockaddr_in`。
5. `sk->type = IPPROTO_TCP`。
6. 调用 `ip_output`。

`tcp_respond` 同时用于 SYN、ACK、数据 ACK、FIN 等场景。

### 16.4 tcp_send_syn

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:1231)

客户端主动连接：

1. `data` 前移，为 `tcpiphdr` 腾空间。
2. 状态改为 `TCP_SYN_SENT`。
3. 设置 `iss`、`snd_una`、`snd_nxt`。
4. 调用 `tcp_respond` 发送 SYN。

### 16.5 tcp_send_fin

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:1243)

主动关闭：

1. 发送 `FIN | ACK`。
2. `snd_nxt++`。
3. 状态进入 `TCP_FIN_WAIT_1`。

## 17. Socket 风格 API

### 17.1 _socket

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:1258)

创建 socket：

1. 使用 `SocketFd++` 分配 fd。
2. 分配 `struct socket` 并放入 `SocketHash[fd]`。
3. TCP 调 `in_pcballoc(so, &TcpInpcb)`。
4. UDP 调 `in_pcballoc(so, &InpQue)`。
5. 初始化 PCB 的三个信号量。
6. 保存协议号。
7. TCP 额外分配 `tcpcb`，初始状态 `TCP_CLOSED`，拥塞窗口 `CWND_SIZE`。

当前 `domain`、`type` 参数基本未使用，协议由 `protocol` 决定。

### 17.2 _bind

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:1293)

设置 PCB 本地地址和端口。当前没有检查 fd、地址族、端口冲突，也没有返回值。

### 17.3 _listen

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:1302)

把 TCP 状态设置为 `TCP_LISTEN`，并分配初始化 `so_q0` 和 `so_q`。当前没有使用 `backlog` 设置 `so_qlimit`。

### 17.4 _accept

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:1315)

逻辑上做：

1. 如果完成队列为空，等待监听 PCB 的 `sem_connected`。
2. 从 `so_q` 出队一个新 socket。
3. 分配新 fd。
4. 填远端地址。

但当前 TCP LISTEN 状态没有把新连接 socket 入 `so_q`，因此 `_accept` 路径还缺少关键连接队列实现。

### 17.5 _connect

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:1343)

客户端连接：

1. 设置远端地址和端口。
2. TCP 分配空 `buf`，设置 `type = IPPROTO_TCP`。
3. 调用 `tcp_send_syn` 发送 SYN。
4. 等待 `sem_connected`。
5. TCP 输入状态机收到 `SYN | ACK` 并发送 ACK 后释放该信号量。

### 17.6 _sendto

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:1379)

发送数据。根据 `inp_protocol` 分支：

- UDP：
  - 分配 `buf`。
  - 拷贝 payload。
  - 设置 `type = IPPROTO_UDP`。
  - 调用 `udp_output`。
- TCP：
  - 按 `tp->snd_cwnd` 分段。
  - 每段分配 `buf` 并拷贝 payload。
  - 前移 `data`，预留 `tcpiphdr`。
  - 调用 `tcp_respond` 发送 `PSH | ACK`。
  - 更新 `snd_nxt`。
  - 如果还有剩余数据，等待 `send_sem`。

注意：`inp->send_data` 是 `void *`，代码对它做指针加法；这依赖编译器扩展，不是标准 C。另一个问题是每轮都执行 `inp->send_data += cwnd_len`，即使最后一段长度小于 `cwnd_len`。

### 17.7 _recvfrom

定义位置：[litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c:1360)

接收数据：

1. 等待 `recv_sem`。
2. 从 `inp->recv_data` 拷贝到用户缓冲区。
3. 释放 `inp->recv_data`。
4. 填地址结构。
5. 返回 `inp->recv_len`。

当前 TCP 输入路径会给 `recv_data` 分配并拷贝 payload；UDP 输入路径则主要设置 `inp->sk`，没有填 `recv_data`，因此 `_recvfrom` 对 UDP 并不完整。

### 17.8 _shutdown / _close

`_shutdown` 分配空 TCP 包，前移预留 `tcpiphdr`，然后调用 `tcp_send_fin` 主动关闭。

`_close` 直接调用 `_shutdown(sockfd, SHUT_WR)`。

## 18. Demo 与自测

### 18.1 tcpip_demo_self_test

定义位置：[tcpip_demo.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/tcpip_demo.c:118)

这个自测不经过完整 Ethernet/IP/TCP 协议栈，而是直接验证 loopback 端口层：

1. 分配一个 `buf`。
2. 按固定模式填充 payload。
3. 调用 `g_ifp->output(tx)`。
4. 释放发送原包。
5. 调用 `g_ifp->input()` 取回 loopback 副本。
6. 校验长度和每个字节。
7. 更新 `g_tcpip_snapshot`。

它证明当前端口层、队列、信号量、buf 分配释放可以在 MCU 上运行，但不等价于完整 TCP/IP 协议互通测试。

### 18.2 tcpip_demo_get_snapshot

把 `g_tcpip_snapshot` 拷贝给调用者，用于 shell 或调试输出。

## 19. 典型数据流

### 19.1 TCP 主动连接发送 SYN

```text
_connect
  -> tcp_send_syn
    -> tcp_respond
      -> ip_output
        -> ether_output
          -> arp_resolve
          -> ether_send
            -> ifp->output
```

如果 ARP 缓存命中，包直接发送。如果未命中，原 TCP 包进入 `EthReadyQue`，同时发送 ARP Request。收到 ARP Reply 后，`arp_eth_ready_que_cpy_mac` 会补齐目的 MAC 并发送等待队列中的包。

### 19.2 收到 Ethernet IPv4 TCP 包

```text
ether_input
  -> IpInQue
  -> ip_input
    -> tcp_input
      -> in_pcblookup
      -> TCP state machine
      -> tcp_respond when ACK/SYN-ACK/FIN-ACK is needed
```

TCP 输入函数根据状态机决定是建立连接、交付数据、确认发送，还是关闭连接。

### 19.3 ICMP Echo 回复

```text
ether_input
  -> ip_input
    -> icmp_input
      -> icmp_reflect
        -> icmp_send
          -> ip_output
            -> ether_output
```

Echo Request 的 ICMP payload 被原地复用，只修改 type 和 checksum。

## 20. 当前实现边界和风险点

这部分是按当前代码实际状态总结，便于后续继续完善。

1. 真实网卡未接入。当前 `tcpip_loopif.c` 只是 loopback 虚拟端口。
2. `buf_get` 没有检查 `heap_malloc` 返回值，内存不足时会解引用空指针。
3. 多个函数声明返回 `int`，正常路径没有返回值，例如 `_bind`、`_listen`、`in_pcbbind`、`in_pcbfree`。
4. `SocketHash[100]` 没有 fd 上限检查，也没有释放 socket 的完整逻辑。
5. TCP listen/accept 队列未完整实现，`_accept` 依赖 `so_q`，但 SYN 处理没有创建新 socket 入队。
6. UDP `_sendto` 当前调用 `udp_output(0, ...)`，存在空指针风险。
7. UDP 输入没有按目的端口精确投递，也没有填充 `_recvfrom` 需要的 `recv_data`。
8. `is_local_ip` 把同一子网所有地址都认为是 local，行为偏离标准 IP 主机。
9. TCP 未实现重传、超时、滑动窗口、乱序接收、TIME_WAIT 定时、拥塞控制细节。
10. ARP 缓存没有老化、更新和并发保护。
11. IP 不支持分片重组，也不生成 ICMP 错误报文。
12. 校验和路径中存在一些需要复核的长度计算，例如 ICMP checksum 使用的长度包含了 IP/Ethernet 头长度的表达式。
13. 当前很多链表和全局状态没有统一锁保护，loopback 端口只保护了自身 RX 队列。
14. `ip_forward` 内部声明了 `struct ifnet *ifp`，但当前端口层实际类型是 `ifnet_class *`，这里应统一类型定义。

## 21. 后续完善建议

建议按优先级推进：

1. 先修正内存和返回值问题：`buf_get` 空指针检查、所有 `int` 函数返回值、fd 边界检查。
2. 修正 UDP 路径：`_sendto` 传入真实 `inp`，`udp_input` 按端口投递，`_recvfrom` 支持 UDP payload。
3. 完成 TCP server 路径：LISTEN 收到 SYN 时创建子 socket / 子 PCB，并在三次握手完成后入 `so_q`。
4. 明确 IP 地址判断语义，修正 `is_local_ip`。
5. 为 ARP 增加缓存更新、超时和等待队列清理。
6. 接入真实 Ethernet 端口层：把 `ifnet_class.init/input/output` 对接 STM32 ETH MAC、DMA 描述符和 PHY。
7. 增加端到端测试：ARP、ICMP ping、UDP echo、TCP client/server 分别验证。

## 22. 总结

当前 `TcpIp` 模块的核心思想是用 `struct buf` 和可移动 `data` 指针串联整个协议栈：发送时逐层向前封装，接收时逐层向后解析。`ifnet_class` 把协议栈和底层端口隔离，使当前工程可以先用 loopback 端口在 MCU 上跑通缓冲区、队列、信号量和基础收发，再替换为真实 Ethernet 驱动。

从实现完整度看，ARP、IPv4 输出输入、ICMP Echo、TCP 主动连接/数据/关闭的基础路径已经具备雏形；UDP 和 TCP 服务端 accept 路径仍需要补齐。本文档应作为后续调试、修复和真实网卡接入时的代码地图使用。
