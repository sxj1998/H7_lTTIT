# TCP 从宏观到细节：关键函数与结构体变化详解

本文面向刚开始看 TCP 协议栈实现的读者。阅读顺序是：

1. 先从宏观上理解 TCP 在这个工程里负责什么。
2. 再看 TCP 和下层 IP、Ethernet、`buf` 的关系。
3. 最后进入关键函数，逐步说明每个函数执行时 `struct buf`、`struct inpcb`、`struct tcpcb`、`struct socket` 如何变化。

对应源码：

- `MY_LTTIT/TcpIp/include/litterTCP.h`
- `MY_LTTIT/TcpIp/include/buf.h`
- `MY_LTTIT/TcpIp/source/litterTCP.c`
- `MY_LTTIT/TcpIp/source/buf.c`
- `MY_LTTIT/TcpIp/port/tcpip_loopif.c`
- `MY_LTTIT/Src/tcpip_demo.c`

## 1. 先宽泛理解：TCP 在做什么

TCP 的目标不是“把字节直接发出去”这么简单。它主要负责四件事：

1. 建立连接：通过 SYN、SYN|ACK、ACK 三次握手，让两端确认彼此存在，并初始化序列号。
2. 可靠传输：发送数据时带上序列号，接收方用 ACK 告诉发送方“我已经收到哪里了”。
3. 顺序接收：接收方只接受自己期望的下一个 `seq`，并更新 `rcv_nxt`。
4. 关闭连接：通过 FIN 和 ACK 推进 TCP 状态机。

在本工程里，TCP 的核心状态保存在 `struct tcpcb` 中；IP 地址和端口保存在 `struct inpcb` 中；每个网络包的实际内存由 `struct buf` 承载。

宏观关系如下：

```text
应用层 API
  _socket / _bind / _connect / _sendto / _recvfrom / _close
        |
        v
socket 对象
  struct socket
        |
        v
IP 控制块
  struct inpcb
  - 本地 IP/端口
  - 远端 IP/端口
  - 信号量
  - 指向 TCP 控制块
        |
        v
TCP 控制块
  struct tcpcb
  - TCP 状态
  - 发送序列号
  - 接收序列号
        |
        v
包内存
  struct buf
  - data 指向当前协议头或 payload
  - data_len 表示当前 data 开始还剩多少字节
```

## 2. TCP 和下层协议的分工

TCP 不直接认识网卡。它只负责构造 TCP 头、维护连接状态，然后把包交给 IP 层。

发送方向：

```text
应用数据
  -> TCP 添加 TCP 头
  -> IP 添加 IP 头
  -> Ethernet 添加以太网头
  -> ifp->output() 发送
```

接收方向：

```text
ifp->input() 收到以太网帧
  -> Ethernet 去掉以太网头
  -> IP 去掉 IP 头
  -> TCP 解析 TCP 头
  -> 应用通过 _recvfrom() 取走 payload
```

本工程里这种“添加头”和“去掉头”主要靠移动 `buf->data` 指针完成。

## 3. 最重要的内存模型：struct buf

`buf_get(size)` 会分配一块连续内存：

```text
+----------------------+----------------------+----------------------+
| struct buf           | 预留协议头空间       | payload 空间         |
| 元数据               | MAX_HDR_LEN = 128    | size 字节            |
+----------------------+----------------------+----------------------+
                       ^
                       |
                 sk->data_buf

buf_get() 返回后：

+----------------------+----------------------+----------------------+
| struct buf           | 预留协议头空间       | payload 空间         |
+----------------------+----------------------+----------------------+
                                             ^
                                             |
                                          sk->data

sk->data_len     = size
sk->data_mes_len = size
sk->type         = BUF_DATA
```

为什么要预留 `MAX_HDR_LEN`？因为发送时要从 payload 前面不断“长出”TCP、IP、Ethernet 头。

发送 TCP 数据时，`buf` 变化如下：

```text
1. buf_get(payload_len)

预留头部空间                         payload
+------------------------------------+------------------+
|                                    | Hello            |
+------------------------------------+------------------+
                                     ^
                                  sk->data

2. _sendto() 前移 data，准备 tcpiphdr

预留剩余空间          tcpiphdr        payload
+---------------------+--------------+------------------+
|                     | TCP/IP pseudo | Hello            |
+---------------------+--------------+------------------+
                      ^
                   sk->data

3. ip_output() 写入真正 IP 头

预留剩余空间          IP + TCP        payload
+---------------------+--------------+------------------+
|                     | IP TCP       | Hello            |
+---------------------+--------------+------------------+
                      ^
                   sk->data

4. ether_output() 再前移 data，写入以太网头

Ethernet              IP + TCP        payload
+---------------------+--------------+------------------+
| ETH                 | IP TCP       | Hello            |
+---------------------+--------------+------------------+
^
sk->data
```

接收时正好反过来：

```text
刚从网卡取出：
sk->data -> Ethernet Header

ether_input() 后：
sk->data -> IP Header

ip_input() 后：
sk->data -> TCP Header

tcp_input() 中：
根据 iphlen 和 th_off 找到 payload
```

初学者看这个协议栈时，要一直问自己两个问题：

1. 当前 `sk->data` 指向哪一层？
2. 当前 `sk->data_len` 包含哪些内容？

这两个问题弄清楚，协议栈大部分逻辑都会清晰很多。

## 4. TCP 相关的三个核心结构体

### 4.1 struct socket：应用看到的对象

`struct socket` 是应用 API 使用的对象。当前工程通过 `SocketHash[fd]` 把整数 fd 映射到 `socket`。

关键字段：

```text
struct socket
  so_pcb  -> struct inpcb
  so_q0   -> 半连接队列，当前实现不完整
  so_q    -> 已完成连接队列，当前实现不完整
```

TCP 客户端路径中，`socket` 主要负责找到 `inpcb`。

### 4.2 struct inpcb：IP 地址、端口和应用等待事件

`inpcb` 可以理解为“传输层连接的地址控制块”。

关键字段：

```text
struct inpcb
  inp_laddr / inp_lport     本地 IP 和端口
  inp_faddr / inp_fport     远端 IP 和端口
  inp_protocol              IPPROTO_TCP 或 IPPROTO_UDP
  inp_ppcb                  TCP 时指向 struct tcpcb
  sem_connected             连接建立完成信号
  recv_sem                  有数据可读信号
  send_sem                  发送数据被 ACK 信号
  recv_data / recv_len      TCP 收到后拷贝给应用的数据
  send_data / send_len      _sendto() 正在发送的数据位置和剩余长度
```

`inpcb` 的作用可以画成：

```text
本地端                         远端
192.168.50.2:1234  <---->  192.168.50.3:8080
       |                         |
       +-------- inpcb ----------+

inp_laddr = 192.168.50.2
inp_lport = 1234
inp_faddr = 192.168.50.3
inp_fport = 8080
```

### 4.3 struct tcpcb：TCP 状态机和序列号

`tcpcb` 是 TCP 的核心。

关键字段：

```text
struct tcpcb
  t_state       当前 TCP 状态
  t_inpcb       反向指回 inpcb

  iss           initial send sequence，初始发送序列号
  snd_una       send unacknowledged，最早未确认序列号
  snd_nxt       send next，下一个要发送的序列号
  snd_wnd       对端发送窗口，当前实现使用较少

  rcv_nxt       receive next，下一个期望收到的序列号
  rcv_wnd       本端接收窗口，当前实现使用较少

  snd_cwnd      发送分段大小依据，当前初始化为 256
  snd_ssthresh  慢启动阈值，当前实现使用较少
```

发送序列号可以这样理解：

```text
已经确认的数据      已发送未确认的数据       还没发送的数据
+------------------+------------------------+-------------------+
                   ^                        ^
                   |                        |
                snd_una                  snd_nxt
```

接收序列号可以这样理解：

```text
已经按顺序收到的数据        下一个期望收到的位置
+--------------------------+-------------------+
                           ^
                           |
                        rcv_nxt
```

## 5. 初始化阶段：TCP 能工作前发生了什么

入口通常是 `tcpip_demo_init()`。

调用链：

```text
tcpip_demo_init()
  -> eth_init()
  -> arp_init()
  -> ip_init()
  -> tcp_init()
  -> socket_init()
  -> new_ifnet_class()
  -> g_ifp->init(...)
  -> ifnet_register(g_ifp)
  -> route_add(...)
  -> tcpip_seed_self_arp()
```

与 TCP 直接相关的结构变化：

```text
tcp_init():
  TcpInpcb 被初始化为空链表

socket_init():
  InpQue 被初始化为空链表

后续 _socket(..., IPPROTO_TCP):
  新 inpcb 会挂入 TcpInpcb
```

全局关系图：

```text
TcpInpcb
  |
  +-- inpcb(fd=0) -> tcpcb
  |
  +-- inpcb(fd=1) -> tcpcb

SocketHash
  [0] -> socket -> inpcb(fd=0)
  [1] -> socket -> inpcb(fd=1)
```

## 6. _socket：创建 TCP 控制块

关键代码路径：`_socket(domain, type, protocol)`。

当 `protocol == IPPROTO_TCP` 时，它做这些事：

1. 分配 `struct socket`。
2. 把 `SocketHash[fd]` 指向这个 socket。
3. 调用 `in_pcballoc(so, &TcpInpcb)` 分配 `inpcb`。
4. 初始化 `recv_sem`、`send_sem`、`sem_connected`。
5. 分配 `struct tcpcb`。
6. 设置 `tp->t_state = TCP_CLOSED`。
7. 设置 `tp->t_inpcb = inp`。
8. 设置 `tp->snd_cwnd = 256`。
9. 让 `inp->inp_ppcb = tp`。

执行后结构体关系：

```text
SocketHash[fd]
  |
  v
+------------------+
| struct socket    |
| so_pcb ----------+------+
+------------------+      |
                          v
                    +------------------+
TcpInpcb ---------->| struct inpcb     |
                    | inp_protocol=TCP |
                    | inp_ppcb --------+------+
                    +------------------+      |
                                              v
                                        +------------------+
                                        | struct tcpcb     |
                                        | t_state=CLOSED   |
                                        | snd_cwnd=256     |
                                        +------------------+
```

字段变化表：

```text
SocketHash[fd] = so
so->so_pcb = inp
inp->inp_socket = so
inp->inp_protocol = IPPROTO_TCP
inp->inp_ppcb = tp
tp->t_state = TCP_CLOSED
tp->t_inpcb = inp
tp->snd_cwnd = 256
```

## 7. _bind：写入本地地址

`_bind(sockfd, addr, addrlen)` 把应用提供的本地 IP 和端口写入 `inpcb`。

执行前：

```text
inp->inp_laddr = 0
inp->inp_lport = 0
```

执行后：

```text
inp->inp_laddr = s_in->sin_addr
inp->inp_lport = s_in->sin_port
```

示意：

```text
_bind(fd, 192.168.50.2:1234)

inpcb:
  local  = 192.168.50.2:1234
  remote = 0.0.0.0:0
```

此时 TCP 状态还没有变化，`tp->t_state` 仍然是 `TCP_CLOSED`。

## 8. _connect：主动发起连接

`_connect(sockfd, addr)` 是 TCP 客户端主动连接入口。

调用链：

```text
_connect()
  -> 设置 inp->inp_faddr / inp->inp_fport
  -> buf_get(0)
  -> tcp_send_syn(tp, sk)
  -> sem_wait(&inp->sem_connected)
```

### 8.1 _connect 自身修改 inpcb

执行前：

```text
inpcb:
  local  = 192.168.50.2:1234
  remote = 0.0.0.0:0
```

执行后：

```text
inpcb:
  local  = 192.168.50.2:1234
  remote = remote_ip:remote_port
```

字段变化：

```text
inp->inp_faddr = s_in->sin_addr
inp->inp_fport = s_in->sin_port
```

### 8.2 tcp_send_syn：进入 SYN_SENT

`tcp_send_syn(tp, sk)` 是真正构造 SYN 的函数。

执行前：

```text
tp->t_state = TCP_CLOSED
sk->data -> payload 起点
sk->data_len = 0
```

执行过程：

```text
sk->data     -= sizeof(struct tcpiphdr)
sk->data_len += sizeof(struct tcpiphdr)

tp->t_state = TCP_SYN_SENT
tp->iss     = ISS
tp->snd_una = ISS
tp->snd_nxt = ISS + 1

tcp_respond(tp, sk, tp->rcv_nxt, tp->iss, TH_SYN)
```

SYN 为什么让 `snd_nxt = ISS + 1`？

TCP 规定 SYN 会占用一个序列号。即使 SYN 没有 payload，也要消耗一个序号。

状态变化图：

```text
CLOSED
  |
  | 发送 SYN(seq=ISS)
  v
SYN_SENT

tp:
  iss     = ISS
  snd_una = ISS
  snd_nxt = ISS + 1
```

### 8.3 tcp_respond：填 TCP 头并交给 IP

`tcp_respond(tp, sk, ack, seq, flags)` 是 TCP 输出的公共函数。SYN、ACK、数据包、FIN 都走这里。

它主要写入：

```text
TCP 伪首部:
  ih_pr  = IPPROTO_TCP
  ih_len = TCP 长度
  ih_src = inp->inp_laddr
  ih_dst = inp->inp_faddr

TCP 头:
  th_sport = inp->inp_lport
  th_dport = inp->inp_fport
  th_seq   = htonl(seq)
  th_ack   = htonl(ack)
  th_flags = flags
  th_win   = 65535
  th_sum   = checksum

buf:
  sk->type = IPPROTO_TCP
```

然后调用：

```text
ip_output(sk, &sa)
```

`tcp_respond()` 自身不负责更新 `snd_nxt`，它只负责把调用者传进来的 `seq`、`ack` 写进 TCP 头。发送 SYN 时，`snd_nxt` 已经在 `tcp_send_syn()` 里提前推进。

## 9. 主动连接收到 SYN|ACK：tcp_input 在 SYN_SENT 状态下的变化

收到包时，大致调用链：

```text
ether_input()
  -> ip_input()
  -> tcp_input(sk, iphlen)
```

进入 `tcp_input()` 后，会解析：

```text
ack   = ntohl(ti->ti_t.th_ack)
seq   = ntohl(ti->ti_t.th_seq)
flags = ti->ti_t.th_flags
inp   = in_pcblookup(...)
tp    = inp->inp_ppcb
```

如果当前：

```text
tp->t_state == TCP_SYN_SENT
flags == TH_SYN | TH_ACK
```

那么执行：

```text
tp->snd_una = ack
tp->rcv_nxt = seq + 1

发送 ACK:
  tcp_respond(tp, sk_ack, tp->rcv_nxt, tp->snd_nxt, TH_ACK)

tp->t_state = TCP_ESTABLISHED
sem_post(&inp->sem_connected)
```

三次握手图：

```text
本端                                             对端
----                                             ----
SYN, seq=ISS  ----------------------------------->

                 <-------------------  SYN|ACK, seq=R, ack=ISS+1

ACK, seq=ISS+1, ack=R+1 ------------------------>

本端状态:
CLOSED -> SYN_SENT -> ESTABLISHED
```

`tcpcb` 字段变化：

```text
收到 SYN|ACK 前:
  t_state = TCP_SYN_SENT
  iss     = ISS
  snd_una = ISS
  snd_nxt = ISS + 1
  rcv_nxt = 0 或旧值

收到 SYN|ACK 后:
  snd_una = 对端 ACK，通常为 ISS + 1
  rcv_nxt = 对端 SEQ + 1
  t_state = TCP_ESTABLISHED
```

`sem_connected` 的作用：

```text
_connect() 正在 sem_wait(&inp->sem_connected)
tcp_input() 收到合法 SYN|ACK 后 sem_post(&inp->sem_connected)
_connect() 被唤醒并返回
```

## 10. _listen：被动监听入口

`_listen(sockfd, backlog)` 用于服务端被动等待连接。

执行过程：

```text
tp = inp->inp_ppcb
tp->t_state = TCP_LISTEN

so->so_q0 = heap_malloc(sizeof(struct list_node))
list_node_init(so->so_q0)

so->so_q = heap_malloc(sizeof(struct list_node))
list_node_init(so->so_q)
```

结构变化：

```text
listen socket
  so_pcb -> listen inpcb -> tcpcb(t_state=TCP_LISTEN)
  so_q0  -> 空半连接队列
  so_q   -> 空完成连接队列
```

当前实现需要注意：

```text
backlog 没有写入 so_qlimit
收到 SYN 后没有创建子 socket / 子 inpcb
_accept() 依赖 so_q，但 tcp_input() 当前没有把新 socket 放入 so_q
```

也就是说，当前服务端监听路径更像是“单 PCB 直接进入连接状态”的实验实现，还不是完整 BSD socket accept 模型。

## 11. 被动收到 SYN：tcp_input 在 LISTEN 状态下的变化

当 `tp->t_state == TCP_LISTEN` 且收到 SYN 时，`tcp_input()` 会：

1. 拒绝 RST。
2. 拒绝 ACK。
3. 要求必须有 SYN。
4. 从报文里取出远端 IP 和端口。
5. 调用 `in_pcbconnect(inp, sin)` 写入远端地址。
6. 初始化本端发送序列号。
7. 设置期望接收序列号。
8. 状态变为 `TCP_SYN_RECEIVED`。
9. 发出 SYN|ACK。

字段变化：

```text
inp->inp_faddr = 对端 IP
inp->inp_fport = 对端端口

tp->iss     = ISS
tp->snd_una = ISS
tp->snd_nxt = ISS + 1
tp->rcv_nxt = 对端 SYN 的 seq + 1
tp->t_state = TCP_SYN_RECEIVED
```

图示：

```text
LISTEN
  |
  | 收到 SYN(seq=R)
  | 保存 remote IP/port
  | rcv_nxt = R + 1
  | 发送 SYN|ACK(seq=ISS, ack=R+1)
  v
SYN_RECEIVED
```

内存关系变化：

```text
收到 SYN 前:

listen socket
  -> inpcb
       local  = 本地 IP:端口
       remote = 0.0.0.0:0
       inp_ppcb -> tcpcb(LISTEN)

收到 SYN 后:

listen socket
  -> inpcb
       local  = 本地 IP:端口
       remote = 对端 IP:端口
       inp_ppcb -> tcpcb(SYN_RECEIVED)
```

标准 TCP 服务端一般会保留监听 PCB 不变，另外创建一个子 PCB 处理新连接。当前工程不是这样，因此一次监听连接会改变原来的监听 PCB。

## 12. 被动收到第三次握手 ACK：进入 ESTABLISHED

当 `tp->t_state == TCP_SYN_RECEIVED` 且收到 ACK：

```text
if SEQ_GT(ack, tp->snd_una) && SEQ_LEQ(ack, tp->snd_nxt):
    tp->snd_una = ack
    tp->t_state = TCP_ESTABLISHED
    sem_post(&inp->sem_connected)
```

变化图：

```text
SYN_RECEIVED
  |
  | 收到 ACK(ack=ISS+1)
  v
ESTABLISHED
```

字段变化：

```text
tp->snd_una: ISS -> ISS + 1
tp->t_state: TCP_SYN_RECEIVED -> TCP_ESTABLISHED
```

## 13. _sendto：发送 TCP 数据

应用调用：

```text
_sendto(sockfd, str, len, addr)
```

TCP 分支里主要流程：

```text
inp->send_data = str
inp->send_len  = len

cwnd_len = tp->snd_cwnd

while inp->send_len > 0:
    分配 buf
    拷贝最多 cwnd_len 字节 payload
    sk->type = IPPROTO_TCP
    sk->data -= sizeof(struct tcpiphdr)
    sk->data_len += sizeof(struct tcpiphdr)
    tcp_respond(tp, sk, tp->rcv_nxt, tp->snd_nxt, TH_PUSH | TH_ACK)
    tp->snd_nxt += the_len
    如果还有剩余数据，等待 send_sem
```

### 13.1 发送前结构状态

假设连接已建立：

```text
tp->t_state = TCP_ESTABLISHED
tp->snd_una = 10087
tp->snd_nxt = 10087
tp->rcv_nxt = 5001
tp->snd_cwnd = 256
```

应用要发送 600 字节：

```text
inp->send_data = str
inp->send_len  = 600
```

### 13.2 分段发送时的字段变化

因为 `snd_cwnd = 256`，600 字节会分 3 段：

```text
第 1 段:
  payload = 256
  TCP seq = 10087
  TCP ack = 5001
  发送后 snd_nxt = 10343
  send_len = 344

第 2 段:
  payload = 256
  TCP seq = 10343
  TCP ack = 5001
  发送后 snd_nxt = 10599
  send_len = 88

第 3 段:
  payload = 88
  TCP seq = 10599
  TCP ack = 5001
  发送后 snd_nxt = 10687
  send_len = 0
```

序列号示意：

```text
发送前:
10087
  ^
  snd_nxt

发送 256 字节后:
10087 ---------------- 10343
                       ^
                       snd_nxt

再发送 256 字节后:
10087 ---------------- 10343 ---------------- 10599
                                             ^
                                             snd_nxt

再发送 88 字节后:
10087 ---------------- 10343 ---------------- 10599 ----- 10687
                                                       ^
                                                       snd_nxt
```

### 13.3 单个数据包的 buf 内存变化

假设这次发送 5 字节 `"hello"`：

```text
buf_get(5) 后:

+----------------------+----------------------+-------+
| struct buf           | 128 字节头部预留区   | hello |
+----------------------+----------------------+-------+
                                             ^
                                             sk->data
sk->data_len = 5
sk->data_mes_len = 5

_sendto() 插入 tcpiphdr 后:

+----------------------+----------+-----------+-------+
| struct buf           | 预留剩余 | tcpiphdr  | hello |
+----------------------+----------+-----------+-------+
                                  ^
                                  sk->data
sk->data_len = sizeof(tcpiphdr) + 5

ip_output() 后:

+----------------------+----------+-----------+-------+
| struct buf           | 预留剩余 | IP + TCP  | hello |
+----------------------+----------+-----------+-------+
                                  ^
                                  sk->data

ether_output() 后:

+----------------------+-----+-----------+-------+
| struct buf           | ETH | IP + TCP  | hello |
+----------------------+-----+-----------+-------+
                       ^
                       sk->data
```

## 14. 收到纯 ACK：确认发送数据

当连接处于 `TCP_ESTABLISHED`，收到只有 ACK、没有 PUSH、没有 FIN 的包时：

```text
if SEQ_GT(ackno, tp->snd_una) && SEQ_LEQ(ackno, tp->snd_nxt):
    tp->snd_una = ackno
    sem_post(&inp->send_sem)
```

字段变化：

```text
收到 ACK 前:
  snd_una = 10087
  snd_nxt = 10343

收到 ACK(ack=10343) 后:
  snd_una = 10343
  snd_nxt = 10343
```

发送窗口图：

```text
ACK 前:
已确认            已发送未确认
+----------------+----------------+
                 ^                ^
                 snd_una          snd_nxt

ACK 后:
已确认
+---------------------------------+
                                  ^
                                  snd_una == snd_nxt
```

`send_sem` 的作用：

```text
_sendto() 如果还有剩余分段，会等待 send_sem
tcp_input() 收到合法 ACK 后释放 send_sem
_sendto() 继续发送下一段
```

## 15. 收到 PSH|ACK：接收应用数据

当连接处于 `TCP_ESTABLISHED`，收到 `TH_PUSH | TH_ACK` 时，`tcp_input()` 执行接收逻辑。

关键条件：

```text
seqno == tp->rcv_nxt
```

也就是说，当前实现只接收“正好是下一个期望序号”的数据。乱序数据会被丢弃。

### 15.1 tcp_input 中的结构变化

执行逻辑：

```text
sk->data_mes_len = sk->data_len - iphlen - off
inp->inp_fport = ti->ti_t.th_sport
inp->sk = sk

data = sk->data + iphlen + off

inp->recv_data = heap_malloc(sk->data_mes_len)
inp->recv_len  = sk->data_mes_len
memcpy(inp->recv_data, data, inp->recv_len)

tp->rcv_nxt = seqno + sk->data_mes_len

发送 ACK:
  tcp_respond(tp, sk_ack, tp->rcv_nxt, tp->snd_nxt, TH_ACK)

sem_post(&inp->recv_sem)
```

字段变化例子：

```text
收到数据前:
  tp->rcv_nxt = 5001
  inp->recv_data = NULL
  inp->recv_len = 0

收到 seq=5001, payload_len=5 后:
  inp->recv_data = heap_malloc(5)
  inp->recv_len = 5
  recv_data 内容 = payload 副本
  tp->rcv_nxt = 5006
```

接收数据内存图：

```text
收到的 buf:

+-----+----+-----+---------+
| ETH | IP | TCP | payload |
+-----+----+-----+---------+
       ^
       ether_input() 后 sk->data

ip_input() 后:

+-----+----+-----+---------+
| ETH | IP | TCP | payload |
+-----+----+-----+---------+
            ^
            sk->data

tcp_input() 为了 checksum 又退回 IP 头:

+-----+----+-----+---------+
| ETH | IP | TCP | payload |
+-----+----+-----+---------+
       ^
       sk->data

payload 位置:

payload = sk->data + iphlen + tcp_header_len
```

应用可见的数据不是直接指向原 `buf`，而是被拷贝到：

```text
inp->recv_data
inp->recv_len
```

这样 `_recvfrom()` 可以从 `recv_data` 拷贝给用户 buffer。

### 15.2 ACK 如何回应

收到 5 字节数据，且 `seqno = 5001`：

```text
tp->rcv_nxt = 5001 + 5 = 5006
```

本端回复 ACK：

```text
ACK 包:
  seq = tp->snd_nxt
  ack = tp->rcv_nxt = 5006
  flags = TH_ACK
```

示意：

```text
对端发来:
SEQ=5001, payload=5

本端接收后:
rcv_nxt=5006

本端回 ACK:
ACK=5006
```

## 16. _recvfrom：应用取走 TCP 数据

`_recvfrom(sockfd, str, addr)` 的 TCP 接收路径依赖 `tcp_input()` 先填好 `inp->recv_data`。

执行过程：

```text
sem_wait(&inp->recv_sem)
memcpy(str, inp->recv_data, inp->recv_len)
heap_free(inp->recv_data)
socket->sin_addr = inp->inp_laddr
socket->sin_port = inp->inp_fport
return inp->recv_len
```

执行前：

```text
inp->recv_data -> TCP payload 副本
inp->recv_len  = payload_len
recv_sem       = 已释放
```

执行后：

```text
用户 buffer str 得到 payload
inp->recv_data 指向的堆内存被释放
返回 payload_len
```

注意：当前 `_recvfrom()` 填地址时使用：

```text
socket->sin_addr = inp->inp_laddr
socket->sin_port = inp->inp_fport
```

这里 `sin_addr` 填的是本地地址，通常接收接口更常见的是返回远端地址。阅读或改造时需要留意这个语义。

## 17. _close / _shutdown：主动关闭连接

`_close(sockfd)` 当前直接调用：

```text
_shutdown(sockfd, SHUT_WR)
```

`_shutdown()` 执行：

```text
sk = buf_get(0)
sk->type = IPPROTO_TCP
sk->data -= sizeof(struct tcpiphdr)
sk->data_len += sizeof(struct tcpiphdr)
tcp_send_fin(inp->inp_ppcb, sk)
```

### 17.1 tcp_send_fin 的字段变化

```text
tcp_respond(tp, sk, tp->rcv_nxt, tp->snd_nxt, TH_FIN | TH_ACK)
tp->snd_nxt++
tp->t_state = TCP_FIN_WAIT_1
```

FIN 和 SYN 一样，也会占用一个序列号，所以发送 FIN 后 `snd_nxt` 要加 1。

状态图：

```text
ESTABLISHED
  |
  | 发送 FIN|ACK
  | snd_nxt++
  v
FIN_WAIT_1
```

## 18. 关闭过程中 tcp_input 的状态变化

### 18.1 FIN_WAIT_1 收到 ACK

```text
if ACK 合法:
    tp->snd_una = ackno
    if ackno == tp->snd_nxt:
        tp->t_state = TCP_FIN_WAIT_2
```

图示：

```text
FIN_WAIT_1
  |
  | 对端 ACK 了本端 FIN
  v
FIN_WAIT_2
```

### 18.2 FIN_WAIT_1 或 FIN_WAIT_2 收到 FIN

收到对端 FIN 时：

```text
tp->rcv_nxt++
发送 ACK
tp->t_state = TCP_TIME_WAIT
```

图示：

```text
FIN_WAIT_2
  |
  | 收到对端 FIN
  | rcv_nxt++
  | 发送 ACK
  v
TIME_WAIT
```

### 18.3 ESTABLISHED 收到 FIN

如果对端先关闭：

```text
tp->rcv_nxt++
发送 ACK
tp->t_state = TCP_CLOSE_WAIT
```

图示：

```text
ESTABLISHED
  |
  | 收到 FIN
  v
CLOSE_WAIT
```

当前实现里 `CLOSE_WAIT` 后续应用通知和完整关闭流程还比较简化。

## 19. 从一次完整客户端流程看结构体变化

假设应用执行：

```text
fd = _socket(..., IPPROTO_TCP)
_bind(fd, local)
_connect(fd, remote)
_sendto(fd, data, len, remote)
_recvfrom(fd, buf, remote)
_close(fd)
```

### 19.1 _socket 后

```text
SocketHash[fd] -> so
so->so_pcb -> inp
inp->inp_ppcb -> tp
tp->t_state = TCP_CLOSED
tp->snd_cwnd = 256
inp->node 挂入 TcpInpcb
```

### 19.2 _bind 后

```text
inp->inp_laddr = local IP
inp->inp_lport = local port
```

### 19.3 _connect 发出 SYN 后

```text
inp->inp_faddr = remote IP
inp->inp_fport = remote port

tp->t_state = TCP_SYN_SENT
tp->iss     = ISS
tp->snd_una = ISS
tp->snd_nxt = ISS + 1
```

### 19.4 收到 SYN|ACK 后

```text
tp->snd_una = ISS + 1
tp->rcv_nxt = remote_seq + 1
tp->t_state = TCP_ESTABLISHED
sem_connected 被释放
```

### 19.5 _sendto 发送数据后

```text
inp->send_data = 当前发送指针
inp->send_len  = 剩余未发送长度，逐段减少到 0
tp->snd_nxt    = 按已发送 payload 长度向前推进
```

收到 ACK 后：

```text
tp->snd_una = ackno
send_sem 被释放
```

### 19.6 收到对端数据后

```text
inp->recv_data = payload 副本
inp->recv_len  = payload_len
tp->rcv_nxt    = seqno + payload_len
recv_sem 被释放
```

应用 `_recvfrom()` 后：

```text
payload 被拷贝到用户 buffer
inp->recv_data 被 heap_free
```

### 19.7 _close 后

```text
发送 FIN|ACK
tp->snd_nxt++
tp->t_state = TCP_FIN_WAIT_1
```

## 20. 初学者调试 TCP 时建议盯住的字段

调试连接建立：

```text
inp->inp_laddr / inp->inp_lport
inp->inp_faddr / inp->inp_fport
tp->t_state
tp->iss
tp->snd_una
tp->snd_nxt
tp->rcv_nxt
```

调试发送：

```text
inp->send_data
inp->send_len
tp->snd_una
tp->snd_nxt
sk->data
sk->data_len
sk->data_mes_len
TCP th_seq / th_ack / th_flags
```

调试接收：

```text
tp->rcv_nxt
inp->recv_data
inp->recv_len
sk->data
sk->data_len
iphlen
TCP th_off
payload = sk->data + iphlen + th_off
```

调试关闭：

```text
tp->t_state
tp->snd_una
tp->snd_nxt
tp->rcv_nxt
FIN / ACK flags
```

## 21. 当前 TCP 实现的边界

这份代码已经具备教学价值：能看到 TCP 连接、序列号、ACK、发送、接收、关闭的核心骨架。但它还不是完整工业级 TCP。

需要特别注意：

1. 没有重传定时器。
2. 没有乱序队列。
3. 没有完整滑动窗口。
4. 没有拥塞控制细节。
5. 服务端 `listen/accept` 路径不完整，没有创建子 socket 入队。
6. `TIME_WAIT` 没有定时释放。
7. 多个全局队列缺少统一并发保护。
8. 一些函数声明和返回值还需要整理。
9. `buf_get()` 没有检查 `heap_malloc()` 失败。

因此阅读时不要把它当成完整 TCP 协议栈，而要把它当成“TCP 核心机制的最小骨架”。

## 22. 一句话总结

当前 TCP 实现可以这样理解：

```text
socket 给应用一个 fd
inpcb 记录本地和远端地址端口
tcpcb 记录 TCP 状态和收发序列号
buf 承载每一个包的内存

发送时:
  payload 前面逐层添加 TCP/IP/Ethernet 头
  snd_nxt 随发送数据推进

接收时:
  逐层剥离 Ethernet/IP/TCP 头
  rcv_nxt 随接收数据推进
  recv_sem 通知应用取数据

ACK 到来时:
  snd_una 推进
  send_sem 通知发送方继续
```

只要抓住 `buf->data` 指针位置、`inpcb` 四元组、`tcpcb` 状态和序列号这三条线，就能读懂本工程 TCP 运行时的大部分行为。
