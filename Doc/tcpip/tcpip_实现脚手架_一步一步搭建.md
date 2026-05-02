# TcpIp 实现脚手架：一步一步搭建

这份文档不追求一次讲完所有细节，而是按“如果我要自己实现一个最小 TcpIp 协议栈，该先写什么、后写什么”的顺序讲解当前工程的实现脚手架。

对应代码主要在：

- [MY_LTTIT/TcpIp/include/buf.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/buf.h)
- [MY_LTTIT/TcpIp/include/tcpip_port.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/tcpip_port.h)
- [MY_LTTIT/TcpIp/include/litterTCP.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/include/litterTCP.h)
- [MY_LTTIT/TcpIp/source/buf.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/buf.c)
- [MY_LTTIT/TcpIp/source/litterTCP.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/source/litterTCP.c)
- [MY_LTTIT/TcpIp/port/tcpip_loopif.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/TcpIp/port/tcpip_loopif.c)

## 0. 先明确目标

当前工程的 TcpIp 不是完整 Linux 协议栈，而是一个教学型、轻量级协议栈雏形。它要解决的问题是：

1. 有一个统一的网络包载体。
2. 有一个端口层，可以换成 loopback 或真实网卡。
3. 能封装和解析 Ethernet 帧。
4. 能用 ARP 把 IP 地址解析成 MAC 地址。
5. 能封装和解析 IPv4 包。
6. 能处理 ICMP Echo。
7. 能搭出 UDP 和 TCP 的基本接口。
8. 给应用提供类似 socket 的 API。

所以它的骨架是：

```text
应用 API
  _socket / _bind / _connect / _sendto / _recvfrom / _close
    |
TCP / UDP / ICMP
    |
IPv4
    |
ARP + Ethernet
    |
ifnet_class 端口层
    |
buf 缓冲区
```

## 1. 第一步：先实现包缓冲区 buf

### 1.1 为什么第一步是 buf

协议栈里所有层都要传递“一个网络包”。如果每一层都重新分配内存、复制数据，实现会很复杂。

当前工程用 `struct buf` 作为统一包对象。

### 1.2 最小结构体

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

先只理解三个字段：

- `data`：当前协议层看到的数据起点。
- `data_len`：从 `data` 开始还有多少字节。
- `node`：这个包要进入队列时使用。

### 1.3 发送时怎么用

发送数据时，先分配 payload：

```text
buf_get(payload_len)
```

此时：

```text
sk->data -> payload 起点
sk->data_len = payload_len
```

如果要加 TCP 头：

```text
sk->data -= sizeof(tcp_header)
sk->data_len += sizeof(tcp_header)
```

如果要加 IP 头：

```text
sk->data -= sizeof(ip_header)
sk->data_len += sizeof(ip_header)
```

如果要加 Ethernet 头：

```text
sk->data -= sizeof(eth_header)
sk->data_len += sizeof(eth_header)
```

这就是当前实现最重要的设计：发送时 `data` 指针向前移动，一层层把头加上去。

### 1.4 接收时怎么用

接收时正好反过来。

刚收到 Ethernet 帧：

```text
sk->data -> Ethernet 头
```

解析完 Ethernet：

```text
sk->data += sizeof(eth_header)
sk->data -> IP 头
```

解析完 IP：

```text
sk->data += ip_header_len
sk->data -> TCP/UDP/ICMP 头
```

所以接收时 `data` 指针向后移动，一层层剥掉协议头。

### 1.5 本步骤需要实现的函数

```c
struct buf *buf_get(uint16_t size);
void buf_free(void *sk);
```

实现重点：

1. 分配 `struct buf + 预留头部空间 + payload`。
2. 让 `data` 指向 payload 起点。
3. 预留一段头部空间，方便后面向前插入协议头。

当前代码中预留空间是 `MAX_HDR_LEN = 128`。

## 2. 第二步：实现端口层 ifnet_class

### 2.1 为什么需要端口层

协议栈不应该直接依赖某一种网卡驱动。否则换硬件就要重写协议栈。

所以当前工程定义了一个端口抽象：

```c
class(ifnet) {
    struct ifnet_class *if_next;
    struct _in_addr ipaddr;
    struct _in_addr netmask;
    struct _in_addr gw;
    uint8_t hwaddr[6];
    uint16_t mtu;

    int  (*init)(char *ip, char *mac, uint16_t mtu);
    struct buf* (*input)();
    int  (*output)(struct buf *sk);
};
```

先只看三个函数指针：

- `init`：初始化网卡。
- `input`：收一个包。
- `output`：发一个包。

### 2.2 当前工程的端口实现

当前不是接真实 Ethernet PHY，而是实现了一个 loopback 端口：

- `loopif_output()`：把发出的包复制一份，放入接收队列。
- `loopif_input()`：从接收队列取包。

这样不用真实网卡，也可以先验证协议栈的包流转。

### 2.3 本步骤要实现的函数

```c
ifnet_class *new_ifnet_class(void);
static int loopif_init(char *ip, char *mac, uint16_t mtu);
static struct buf *loopif_input(void);
static int loopif_output(struct buf *sk);
void ifnet_register(ifnet_class *ifp);
```

### 2.4 实现顺序

先写 `new_ifnet_class()`：

```text
分配 ifnet_class
清零
绑定 init/input/output
返回 ifnet_class*
```

再写 `loopif_init()`：

```text
解析 IP
解析 MAC
初始化接收队列
创建接收信号量
保存 ipaddr/netmask/gw/hwaddr/mtu
```

再写 `loopif_output()`：

```text
复制 sk
把 copy->node 放入 rx_queue
释放 rx_sem
```

再写 `loopif_input()`：

```text
等待或尝试获取 rx_sem
从 rx_queue 取 node
container_of 得到 struct buf
返回 buf
```

最后写 `ifnet_register()`：

```text
把 ifp 加到全局 if_que 链表
```

完成这一步后，你已经有了一个“虚拟网卡”。

## 3. 第三步：实现 Ethernet 层

### 3.1 Ethernet 层做什么

Ethernet 层只关心三件事：

1. 目的 MAC 是不是给我的。
2. 这个帧里面装的是 ARP、IPv4，还是别的协议。
3. 发送时填好源 MAC、目的 MAC、协议类型。

### 3.2 需要的结构体

```c
struct eth_hdr {
    unsigned char ether_dhost[6];
    unsigned char ether_shost[6];
    unsigned short ether_type;
};
```

字段：

- `ether_dhost`：目的 MAC。
- `ether_shost`：源 MAC。
- `ether_type`：上层协议类型。

### 3.3 接收函数 ether_input

接收流程：

```text
ifp->input()
  -> 得到 sk
  -> sk->data 指向 Ethernet 头
  -> 检查目的 MAC
  -> 跳过 Ethernet 头
  -> 按 ether_type 分发
```

结构体变化：

```text
进入 ether_input:
  sk->data -> Ethernet 头
  sk->data_len = Ethernet + payload

检查通过后:
  sk->data += sizeof(struct eth_hdr)
  sk->data_len -= sizeof(struct eth_hdr)

此时:
  sk->data -> ARP 头 或 IP 头
```

分发：

```text
ETH_P_ARP -> ArpInQue -> arp_input()
ETH_P_IP  -> IpInQue  -> ip_input()
```

### 3.4 发送函数 ether_output

发送流程：

```text
上层给 sk
  -> sk->data 指向 IP/ARP 头
  -> data 前移，留出 Ethernet 头
  -> 填源 MAC
  -> 找目的 MAC
  -> 入 EthOutQue
  -> ether_send()
```

结构体变化：

```text
进入 ether_output:
  sk->data -> IP 头 或 ARP 头

插入 Ethernet 后:
  sk->data -= sizeof(struct eth_hdr)
  sk->data -> Ethernet 头
```

如果发送 IPv4，需要 ARP 查目的 MAC：

```text
arp_resolve() 成功:
  填 eh->ether_dhost
  sk 入 EthOutQue

arp_resolve() 失败:
  sk 入 EthReadyQue
  先发送 ARP Request
```

### 3.5 本步骤要实现的函数

```c
void eth_init(void);
void ether_input(ifnet_class *ifp);
void ether_output(ifnet_class *ifp, struct buf *sk, struct _sockaddr *dst);
void ether_send(ifnet_class *ifp);
```

### 3.6 到这一步能验证什么

如果只实现到 Ethernet + loopback，你可以验证：

```text
构造一个 Ethernet 帧
  -> ifp->output()
  -> ifp->input()
  -> ether_input()
```

但还不能真正 ping，也不能发 IP 包，因为还没有 ARP 和 IP。

## 4. 第四步：实现 ARP

### 4.1 为什么需要 ARP

IP 层只知道目标 IP，但 Ethernet 层必须知道目标 MAC。

ARP 的作用：

```text
目标 IP -> 目标 MAC
```

### 4.2 需要的结构体

```c
struct arp_cache {
    struct list_node node;
    unsigned int ipaddr;
    unsigned char hwaddr[6];
};
```

这是本地 ARP 缓存。

再看 ARP 包：

```c
struct arp_ether {
    struct arp_hdr ea_hdr;
    unsigned char arp_sha[6];
    unsigned int arp_spa;
    unsigned char arp_tha[6];
    unsigned int arp_tpa;
};
```

字段含义：

- `arp_sha`：发送方 MAC。
- `arp_spa`：发送方 IP。
- `arp_tha`：目标 MAC。
- `arp_tpa`：目标 IP。

### 4.3 ARP 缓存初始化

`arp_init()` 做两件事：

```text
初始化 AcHead
初始化 ArpInQue
```

`AcHead` 是 ARP 缓存链表头。

### 4.4 发送 IP 包时查 ARP

`arp_resolve()` 的逻辑：

```text
遍历 AcHead
  找到目标 IP:
    把 MAC 填进 Ethernet 头
    返回 1

  没找到:
    把当前 IP 包放入 EthReadyQue
    发送 ARP Request
    返回 0
```

这里的结构体变化很关键：

```text
ARP 命中:
  sk 继续发送

ARP 未命中:
  sk 暂停发送，进入 EthReadyQue
```

### 4.5 构造 ARP Request

`arp_request()` 新建一个 `buf`，内容是：

```text
Ethernet:
  dhost = ff:ff:ff:ff:ff:ff
  shost = 本机 MAC
  type  = ARP

ARP:
  sender mac = 本机 MAC
  sender ip  = 本机 IP
  target mac = 00:00:00:00:00:00
  target ip  = 要查询的 IP
```

### 4.6 收到 ARP 包

`arp_input()` 做三件事：

1. 学习发送方 IP/MAC：

```text
ap->arp_spa -> ap->arp_sha
```

加入 `AcHead`。

2. 检查 `EthReadyQue`：

```text
有没有包正在等这个 IP 的 MAC
```

如果有，就把 MAC 填进去，然后发送。

3. 如果收到的是 ARP Request，就回 ARP Reply。

### 4.7 本步骤要实现的函数

```c
void arp_init(void);
int arp_resolve(ifnet_class *ifp, struct buf *sk, struct _sockaddr *dst);
void arp_request(ifnet_class *ifp, unsigned int *sip, unsigned int *tip);
void arp_input(ifnet_class *ifp);
static void arp_reply(ifnet_class *ifp, struct buf *sk);
void arp_eth_ready_que_cpy_mac(ifnet_class *ifp, struct arp_ether *ap);
```

### 4.8 到这一步能验证什么

现在可以验证：

```text
发 IP 包
  -> ARP 缓存命中则直接发
  -> ARP 缓存未命中则先发 ARP Request
  -> 收到 ARP Reply 后补 MAC 再发原 IP 包
```

## 5. 第五步：实现 IPv4

### 5.1 IP 层做什么

IP 层负责：

1. 接收时检查 IPv4 头。
2. 判断是不是发给本机。
3. 按协议号分发给 ICMP、UDP、TCP。
4. 发送时填 IPv4 头。
5. 根据路由表选择出接口和下一跳。

### 5.2 需要的结构体

```c
struct ip_struct {
    unsigned char ip_hl:4;
    unsigned char ip_v:4;
    unsigned char ip_tos;
    short ip_len;
    unsigned short ip_id;
    short ip_off;
    unsigned char ip_ttl;
    unsigned char ip_p;
    unsigned short ip_sum;
    struct _in_addr ip_src;
    struct _in_addr ip_dst;
};
```

先只看：

- `ip_v`：版本，必须是 4。
- `ip_hl`：头长度。
- `ip_len`：总长度。
- `ip_p`：上层协议。
- `ip_src`：源 IP。
- `ip_dst`：目的 IP。
- `ip_sum`：校验和。

### 5.3 路由表

```c
struct rtentry {
    uint32_t dest;
    uint32_t netmask;
    uint32_t gateway;
    struct ifnet_class *ifp;
};
```

发送 IP 包时：

```text
目的 IP -> rtlookup -> 出接口 ifp + 下一跳 nexthop
```

### 5.4 IP 接收函数 ip_input

流程：

```text
sk->data -> IP 头
  -> 检查版本
  -> 检查 checksum
  -> 判断是否本机
  -> 跳过 IP 头
  -> 按 ip_p 分发
```

结构体变化：

```text
进入 ip_input:
  sk->data -> IP 头

解析完成:
  sk->data += ip_header_len
  sk->data -> ICMP/UDP/TCP 头
```

分发：

```text
IPPROTO_ICMP -> icmp_input()
IPPROTO_UDP  -> udp_input()
IPPROTO_TCP  -> tcp_input()
```

### 5.5 IP 发送函数 ip_output

流程：

```text
查路由
  -> 找出 ifp
  -> 在 sk->data 当前位置写 IP 头
  -> 设置源 IP、目的 IP、协议号、TTL、长度、checksum
  -> ether_output()
```

结构体变化：

```text
进入 ip_output:
  sk->data -> IP 头位置

写完:
  sk->data 仍指向 IP 头
  sk->data_len = IP 总长度
```

然后交给 Ethernet：

```text
ether_output 会继续让 sk->data 前移，加 Ethernet 头
```

### 5.6 本步骤要实现的函数

```c
void ip_init(void);
int route_add(uint32_t dest, uint32_t netmask, uint32_t gateway, ifnet_class *ifp);
struct rtentry *rtlookup(uint32_t dst);
int is_local_ip(struct _in_addr ip);
void ip_input(void);
int ip_output(struct buf *sk, struct _sockaddr_in *sa);
void ip_forward(struct buf *sk, struct ip_struct *ip);
unsigned short in_checksum(void *b, int len);
```

### 5.7 到这一步能验证什么

此时可以验证：

```text
构造 IPv4 包
  -> Ethernet 收到
  -> ip_input 检查并分发

构造上层包
  -> ip_output 填 IP 头
  -> Ethernet 发送
```

还不能完整 ping，因为 ICMP 还没实现。

## 6. 第六步：实现 ICMP Echo

### 6.1 为什么先实现 ICMP

ICMP Echo 是最简单的端到端测试。

如果 ICMP 通了，说明：

```text
Ethernet 接收
ARP
IP 接收
ICMP 处理
IP 发送
Ethernet 发送
```

这些基础链路都跑通了。

### 6.2 ICMP 接收

`icmp_input()` 只需要先处理一种类型：

```text
ICMP_ECHO -> icmp_reflect()
```

### 6.3 ICMP 回复

`icmp_reflect()` 做：

```text
icmp_type = ICMP_ECHOREPLY
重算 checksum
icmp_send()
```

`icmp_send()` 做：

```text
sk->data 回退到 IP 头
目的地址 = 原 IP 源地址
ip_output()
```

### 6.4 本步骤要实现的函数

```c
void icmp_input(struct buf *sk, int hlen);
void icmp_reflect(struct buf *sk);
void icmp_send(struct buf *sk);
```

### 6.5 到这一步能验证什么

如果接真实网卡，这一步可以验证 ping。

当前工程使用 loopback，更多是验证函数链路，而不是外部 PC 真正 ping 通。

## 7. 第七步：实现 PCB 和 socket 骨架

### 7.1 为什么需要 PCB

IP、TCP、UDP 都是包级别协议，但应用想用的是“连接”或“端口”。

所以需要一个控制块保存：

```text
本地 IP + 本地端口 + 远端 IP + 远端端口 + 协议状态
```

这就是 `struct inpcb`。

### 7.2 inpcb 最小理解

```c
struct inpcb {
    struct list_node node;
    struct _in_addr inp_faddr;
    unsigned short inp_fport;
    struct _in_addr inp_laddr;
    unsigned short inp_lport;
    ipc_sem_t sem_connected;
    ipc_sem_t recv_sem;
    ipc_sem_t send_sem;
    int inp_protocol;
    void *inp_ppcb;
    struct socket *inp_socket;
};
```

核心字段：

- `inp_laddr/inp_lport`：本地地址。
- `inp_faddr/inp_fport`：远端地址。
- `inp_protocol`：TCP 或 UDP。
- `inp_ppcb`：TCP 私有控制块。
- `recv_sem/send_sem/sem_connected`：让应用等待网络事件。

### 7.3 socket 最小理解

```c
struct socket {
    void *so_pcb;
    struct list_node *so_q0;
    struct list_node *so_q;
};
```

先只理解：

```text
socket -> inpcb -> tcpcb
```

### 7.4 本步骤要实现的函数

```c
void socket_init(void);
int in_pcballoc(struct socket *so, struct list_node *head);
struct inpcb *in_pcblookup(...);
int _socket(int domain, int type, int protocol);
int _bind(int sockfd, const struct _sockaddr *addr, socklen_t addrlen);
```

### 7.5 _socket 做什么

```text
分配 fd
分配 socket
分配 inpcb
初始化信号量
如果是 TCP，再分配 tcpcb
```

执行后：

```text
SocketHash[fd] -> socket
socket->so_pcb -> inpcb
inpcb->inp_ppcb -> tcpcb
```

### 7.6 _bind 做什么

```text
inp->inp_laddr = 本地 IP
inp->inp_lport = 本地端口
```

完成这一步后，应用和协议栈之间有了最小 API。

## 8. 第八步：实现 UDP 骨架

### 8.1 UDP 为什么比 TCP 简单

UDP 不需要连接状态，不需要序列号，不需要 ACK。

只要：

```text
应用数据 + UDP 头 + IP 头 + Ethernet 头
```

就能发送。

接收时：

```text
Ethernet -> IP -> UDP -> 应用
```

### 8.2 UDP 输出

`udp_output()` 应做：

```text
sk->data 前移，加入 udpiphdr
填源端口
填目的端口
填长度
算 checksum
ip_output()
```

结构体变化：

```text
进入:
  sk->data -> payload

插入 UDP/IP 组合头:
  sk->data -> udpiphdr
```

### 8.3 UDP 输入

`udp_input()` 应做：

```text
检查 UDP 长度
检查 checksum
sk->data 跳过 UDP 头
找到对应 inpcb
通知 recv_sem
```

### 8.4 本步骤要实现的函数

```c
void udp_input(struct buf *sk, int iphlen);
int udp_output(struct inpcb *inp, struct buf *sk, struct _sockaddr *sa);
```

### 8.5 当前代码的注意点

当前 `_sendto()` 的 UDP 分支调用：

```c
udp_output(0, sk, addr);
```

这是不完整的，因为 `udp_output()` 需要 `inp` 提供本地/远端地址和端口。

正确脚手架应该是：

```text
_sendto
  -> 找到 inp
  -> 设置 inp->inp_faddr / inp->inp_fport
  -> udp_output(inp, sk, addr)
```

## 9. 第九步：实现 TCP 骨架

### 9.1 TCP 先不要追求完整

完整 TCP 很复杂。当前工程只实现一个基础骨架：

1. 三次握手。
2. 发送 `PSH|ACK` 数据。
3. 收到数据后 ACK。
4. FIN 关闭。

先不要考虑：

- 重传。
- 超时。
- 乱序。
- 滑动窗口。
- 拥塞控制完整算法。

### 9.2 TCP 控制块 tcpcb

```c
struct tcpcb {
    short t_state;
    struct inpcb *t_inpcb;
    tcp_seq snd_una;
    tcp_seq snd_nxt;
    tcp_seq iss;
    tcp_seq rcv_nxt;
    unsigned int snd_cwnd;
};
```

先只理解：

- `t_state`：当前 TCP 状态。
- `snd_nxt`：下一个要发送的序号。
- `snd_una`：还没确认的最早序号。
- `rcv_nxt`：下一个期待收到的序号。

### 9.3 主动连接

`_connect()` 做：

```text
填 inp->inp_faddr / inp->inp_fport
创建空 buf
tcp_send_syn()
等待 sem_connected
```

`tcp_send_syn()` 做：

```text
tp->t_state = TCP_SYN_SENT
tp->iss = ISS
tp->snd_una = ISS
tp->snd_nxt = ISS + 1
发送 SYN
```

收到 `SYN|ACK` 后，`tcp_input()` 做：

```text
tp->snd_una = ack
tp->rcv_nxt = seq + 1
发送 ACK
tp->t_state = TCP_ESTABLISHED
sem_post(sem_connected)
```

### 9.4 发送 TCP 数据

`_sendto()` 做：

```text
把应用数据分段
每段创建 buf
data 前移，插入 tcpiphdr
tcp_respond(..., TH_PUSH | TH_ACK)
tp->snd_nxt += payload_len
```

收到纯 ACK 后：

```text
tp->snd_una = ackno
sem_post(send_sem)
```

### 9.5 接收 TCP 数据

`tcp_input()` 在 `TCP_ESTABLISHED` 状态收到 `PSH|ACK`：

```text
检查 seqno == tp->rcv_nxt
复制 payload 到 inp->recv_data
inp->recv_len = payload_len
tp->rcv_nxt += payload_len
发送 ACK
sem_post(recv_sem)
```

应用 `_recvfrom()`：

```text
等待 recv_sem
复制 inp->recv_data 到用户 buffer
释放 inp->recv_data
返回长度
```

### 9.6 关闭 TCP

`_close()` 调 `_shutdown()`。

`_shutdown()` 做：

```text
创建空 buf
tcp_send_fin()
```

`tcp_send_fin()` 做：

```text
发送 FIN|ACK
tp->snd_nxt++
tp->t_state = TCP_FIN_WAIT_1
```

后续 `tcp_input()` 根据 ACK 和 FIN 推进到：

```text
TCP_FIN_WAIT_2
TCP_TIME_WAIT
```

### 9.7 本步骤要实现的函数

```c
void tcp_init(void);
void tcp_input(struct buf *sk, int iphlen);
void tcp_respond(struct tcpcb *tp, struct buf *sk, tcp_seq ack, tcp_seq seq, int flags);
void tcp_send_syn(struct tcpcb *tp, struct buf *sk);
void tcp_send_fin(struct tcpcb *tp, struct buf *sk);
int _connect(int sockfd, struct _sockaddr *addr);
int _sendto(int sockfd, char *str, int len, struct _sockaddr *addr);
int _recvfrom(int sockfd, char *str, struct _sockaddr *addr);
int _shutdown(int sockfd, int how);
int _close(int sockfd);
```

## 10. 第十步：把所有初始化串起来

最终初始化顺序应该是：

```text
eth_init()
arp_init()
ip_init()
tcp_init()
socket_init()

ifp = new_ifnet_class()
ifp->init(ip, mac, mtu)
ifnet_register(ifp)

route_add(本地网段, 掩码, 0, ifp)
route_add(默认路由, 0, 网关, ifp)
```

当前工程在 `tcpip_demo_init()` 里做了这件事。

## 11. 从零实现时的推荐顺序

如果你要按当前工程复现一遍，建议按这个顺序：

1. 写 `buf_get()` / `buf_free()`。
2. 写 `ifnet_class` 和 loopback 端口。
3. 写 Ethernet 收发。
4. 写 ARP cache、ARP request、ARP reply。
5. 写 route table、IP input、IP output。
6. 写 ICMP Echo。
7. 写 socket、inpcb、tcpcb 的最小结构。
8. 写 UDP output/input。
9. 写 TCP connect。
10. 写 TCP send/recv。
11. 写 TCP close。
12. 最后再补错误处理、超时、重传、真实网卡驱动。

## 12. 一句话理解每一层

```text
buf:
  负责装一个包，并通过 data 指针移动实现封装/解封装。

ifnet_class:
  负责屏蔽底层网卡差异，只暴露 init/input/output。

Ethernet:
  负责 MAC 地址和 ether_type 分发。

ARP:
  负责 IP 到 MAC 的转换。

IP:
  负责源/目的 IP、路由、协议分发。

ICMP:
  负责最小 ping 回复。

UDP:
  负责无连接数据报。

TCP:
  负责连接状态、序列号、ACK、数据收发和关闭。

socket:
  负责给应用提供 fd 风格接口。
```

## 13. 当前工程里最值得先修的脚手架问题

学习实现时可以先不修，但如果要继续工程化，建议按顺序修：

1. `buf_get()` 增加 `heap_malloc` 失败判断。
2. 所有声明为 `int` 的函数补齐返回值。
3. `ip_forward()` 的 `struct ifnet *` 改成 `ifnet_class *`。
4. 统一 `ip_input()` 函数声明和调用参数。
5. 修正 UDP `_sendto()`，不要传 `udp_output(0, ...)`。
6. 让 UDP 接收填充 `_recvfrom()` 需要的数据。
7. TCP listen 收到 SYN 时创建子 socket/PCB，不要直接改监听 PCB。
8. 给 ARP cache 增加老化和等待队列超时。
9. 最后接真实 Ethernet MAC/PHY。

## 14. 最小实现闭环

最小可运行闭环不是 TCP，而是：

```text
buf
  -> loopback ifnet
  -> Ethernet
  -> ARP
  -> IP
  -> ICMP Echo
```

这个闭环跑通后，再加 UDP；UDP 跑通后，再加 TCP。

原因是 TCP 依赖最多，一开始直接写 TCP 容易把问题混在一起：

```text
可能是 buf 错
可能是 checksum 错
可能是 ARP 错
可能是 IP 头错
可能是 TCP 状态机错
```

按脚手架一步一步搭，调试边界会清楚很多。
