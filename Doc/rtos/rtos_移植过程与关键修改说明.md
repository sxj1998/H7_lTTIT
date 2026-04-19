# RTOS 移植过程与关键修改说明

## 1. 文档目的

本文档记录本次将外部 `RTOS` 模块移植到当前 `MY_LTTIT` 工程时，**实际修改了哪些文件、为什么要这样修改、以及最终如何验证成功**。

外部来源目录：

```text
F:\CODE_STUDY\MCU\lttit-main\lttit-main\demo\demo1\nodeA\lttit\RTOS
```

当前工程目录：

```text
F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT
```

移植目标不是“把源码复制过来”，而是要满足下面 4 个条件：

1. 能在当前 Keil 工程中正常编译
2. 能在 STM32H750 板卡上正常启动
3. 能完成任务切换和 SysTick 调度
4. 能通过 `COM3` 串口看到 RTOS 运行结果

---

## 2. 本次移植的总体思路

本次 RTOS 移植不是单点修改，而是分成 5 个层面：

1. 将 `RTOS` 模块本体拷入当前工程
2. 修改 Keil 工程配置，使其参与编译
3. 修改端口层，使其适配当前编译器和 STM32H750
4. 修改 `main.c`，让系统从裸机循环切换为 RTOS 启动
5. 实机烧录，通过 `COM3` 做串口验证

主流程可以概括为：

```text
外部 RTOS 源码
    ->
拷入当前工程
    ->
加入 uvprojx
    ->
修正 atomic / port / 中断入口
    ->
修改 main 启动路径
    ->
编译
    ->
烧录
    ->
串口验证
```

---

## 3. 新增了哪些目录和文件

### 3.1 新增 RTOS 目录

本次新增目录：

- [MY_LTTIT/RTOS](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS)

其中包含：

- `include/`
- `port/`
- `source/`

### 3.2 新增的主要源码

主要新增文件如下：

- [RTOS/include/atomic.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\include\atomic.h)
- [RTOS/include/mequeue.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\include\mequeue.h)
- [RTOS/include/mutex.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\include\mutex.h)
- [RTOS/include/PCqueue.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\include\PCqueue.h)
- [RTOS/include/RWlock.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\include\RWlock.h)
- [RTOS/include/schedule.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\include\schedule.h)
- [RTOS/include/sem.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\include\sem.h)
- [RTOS/include/timer.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\include\timer.h)
- [RTOS/port/config.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\port\config.h)
- [RTOS/port/port.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\port\port.h)
- [RTOS/port/port.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\port\port.c)
- [RTOS/source/mequeue.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\source\mequeue.c)
- [RTOS/source/mutex.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\source\mutex.c)
- [RTOS/source/PCqueue.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\source\PCqueue.c)
- [RTOS/source/RWlock.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\source\RWlock.c)
- [RTOS/source/schedule.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\source\schedule.c)
- [RTOS/source/sem.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\source\sem.c)
- [RTOS/source/timer.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\source\timer.c)

---

## 4. 修改了工程配置什么地方

修改文件：

- [MY_LTTIT.uvprojx](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\MDK-ARM\MY_LTTIT.uvprojx)

### 4.1 增加头文件搜索路径

为各个 target 的 `IncludePath` 增加了：

- `../RTOS/include`
- `../RTOS/port`

作用：

- 让 `main.c` 能找到 `schedule.h`
- 让 `schedule.c` 能找到 `port.h`
- 让 RTOS 源文件之间的相互引用成立

### 4.2 增加源码文件组

在 Keil 工程中新增分组：

```text
lttit/RTOS
```

加入了以下源文件：

- `port.c`
- `mequeue.c`
- `mutex.c`
- `PCqueue.c`
- `RWlock.c`
- `schedule.c`
- `sem.c`
- `timer.c`

作用：

- 让 RTOS 真正参与编译和链接
- 否则即使源码拷进工程目录，也不会生成进固件

---

## 5. 为什么必须修改 `atomic.h`

修改文件：

- [RTOS/include/atomic.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\include\atomic.h)

### 5.1 原始问题

外部工程中的 `atomic.h` 使用的是 GCC 风格扩展内联汇编。  
当前工程编译器是 Keil/ARMCC，第一次编译时在这里出现了大量错误：

- `expected a ")"`
- 宏展开后的寄存器约束不被接受

也就是说，**原始原子操作实现与当前工具链不兼容**。

### 5.2 实际修改方式

为保证 RTOS 在当前平台上先能运行，本次将 `atomic.h` 改成了**基于关中断临界区的版本**。

核心思路：

1. 用 `__get_PRIMASK()` 保存中断状态
2. `__disable_irq()` 进入临界区
3. 做简单读改写
4. 恢复原来的中断状态

### 5.3 保留了哪些接口

虽然实现方式变了，但上层接口保持不变，包括：

- `atomic_add_return`
- `atomic_add`
- `atomic_sub_return`
- `atomic_sub`
- `atomic_set_return`
- `atomic_set`
- `atomic_cmpxchg`
- `preempt_disable`
- `preempt_enable`
- `spin_lock`
- `spin_unlock`

### 5.4 为什么这种改法可行

因为当前目标平台是：

- Cortex-M7
- 单核 MCU
- RTOS 运行在单处理器环境

在这种场景下，用关中断保护共享变量，能够满足当前 RTOS 的基本原子性需求。

因此这次修改的目标不是“保留原始汇编形式”，而是：

- 保留接口
- 保留调度逻辑语义
- 先保证系统可编译、可运行

---

## 6. 为什么必须重写 `port.c`

修改文件：

- [RTOS/port/port.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\port\port.c)

`port.c` 是 RTOS 的核心端口层，负责：

- 任务初始栈构造
- `SVC` 启动第一个任务
- `PendSV` 上下文切换
- `SysTick` 驱动调度
- 临界区控制

### 6.1 原始问题

外部版本使用了：

- `__attribute__((naked))`
- GCC 风格内联汇编
- 局部标签和汇编约束

这些在当前 Keil 编译环境中出现了大量问题，例如：

- `unknown attribute "naked"`
- `Operand is wrong type`
- `label was referenced but not defined`

### 6.2 实际修改方式

因此本次将 `port.c` 改成了**Keil 风格的端口实现**，核心方式是：

- 用 `__asm void SVC_Handler(void)` 实现 `SVC`
- 用 `__asm void PendSV_Handler(void)` 实现 `PendSV`
- 用普通 C 函数实现 `SysTick_Handler(void)`

### 6.3 `StackInit()` 做了什么

`StackInit()` 用来为任务构造初始栈帧。  
它会在任务栈中预先写入：

- `xPSR`
- `PC`
- `LR`
- `R0`
- 其它通用寄存器清零

作用是让任务第一次切入时，看起来像“异常返回后开始执行任务函数”。

### 6.4 `SVC_Handler()` 做了什么

`SVC_Handler()` 的作用是：

1. 取出 `schedule_currentTCB`
2. 取得该任务的栈顶指针 `pxTopOfStack`
3. 恢复 `r4-r11`
4. 把 `PSP` 设置为任务栈
5. 清空 `BASEPRI`
6. 通过异常返回切到任务上下文

也就是说：

**它负责真正启动第一个任务。**

### 6.5 `PendSV_Handler()` 做了什么

`PendSV_Handler()` 的作用是：

1. 从 `PSP` 中取当前任务现场
2. 保存 `r4-r11` 到当前任务栈
3. 把当前任务栈顶写回 `schedule_currentTCB`
4. 提升 `BASEPRI`，避免切换过程被打断
5. 调用 `task_switch_context()`
6. 取新任务的栈顶
7. 恢复 `r4-r11`
8. 更新 `PSP`
9. 返回到新任务

也就是说：

**它负责任务切换。**

### 6.6 `SysTick_Handler()` 做了什么

`SysTick_Handler()` 当前实现为：

1. `EnterCritical()`
2. `HAL_IncTick()`
3. `check_ticks()`
4. `ExitCritical()`

作用有两个：

- 维持 HAL 的系统 tick
- 驱动 RTOS 的节拍调度

### 6.7 `StartFirstTask()` 做了什么

`StartFirstTask()` 负责：

1. 设置 `SVC / PendSV / SysTick` 优先级
2. 根据当前时钟配置计算 SysTick 重装值
3. 启动 SysTick
4. 设置 MSP
5. 开中断
6. 执行 `svc 0`

这一步就是从初始化阶段正式进入 RTOS 世界。

---

## 7. 为什么 `StartFirstTask()` 里不能直接照搬原始时钟配置

外部 `config.h` 中写死了：

```c
#define configSysTickClockHz ((unsigned long)72000000)
```

而当前工程实际时钟配置在 [main.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\main.c) 的 `SystemClock_Config()` 中，和外部 demo 不完全一致。

因此在新的 `StartFirstTask()` 中，做了如下处理：

1. 优先调用 `HAL_RCC_GetHCLKFreq()`
2. 如果返回 `0`，再退回 `configSysTickClockHz`

这样可以保证：

- SysTick 周期和当前工程真实时钟一致
- 不会因为外部示例写死 `72MHz` 而导致节拍错误

---

## 8. 为什么必须修改 `schedule.c`

修改文件：

- [RTOS/source/schedule.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\source\schedule.c)

### 8.1 新增 `schedule_currentTCB = NULL`

在 `scheduler_init()` 中显式增加：

```c
schedule_currentTCB = NULL;
```

作用：

- 保证第一次调度前当前任务指针是确定状态
- 避免第一次 `task_switch_context()` 读取未初始化内容

### 8.2 新增 `timer_init()`

在 `scheduler_init()` 中增加：

```c
timer_init();
```

原因：

- `check_ticks()` 会调用 `timer_tick()`
- 若定时器子系统未初始化，其内部红黑树状态不可靠

这属于移植中补齐初始化链路的工作，而不是单纯复制原代码。

---

## 9. 为什么必须修改 `main.c`

修改文件：

- [Src/main.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\main.c)

### 9.1 原始启动方式

原始工程在初始化完成后进入裸机循环：

```text
while (1)
{
    shell_poll();
    LED_Task();
}
```

也就是说：

- shell 是主循环里轮询
- LED 闪烁也是主循环里轮询
- 没有任务调度器介入

### 9.2 移植后的启动方式

移植后改成：

1. 完成硬件初始化
2. 初始化 shell、FS、VFS
3. 输出 demo 信息
4. 调用 `scheduler_init()`
5. 创建任务
6. 调用 `scheduler_start()`

### 9.3 新增了哪些任务

新增 3 个任务：

#### `ShellTask`

作用：

- 周期性调用 `shell_poll()`
- 每次执行后 `task_delay(1)`

说明：

- 让 shell 成为 RTOS 下的普通任务
- 不再依赖 `main` 的死循环

#### `LedTask`

作用：

- 控制 LED 周期闪烁
- 用 `task_delay()` 替代原来的 `HAL_GetTick()` 轮询逻辑

说明：

- 证明 RTOS 的周期调度能接管外设任务

#### `MonitorTask`

作用：

- 周期性串口打印：
  - `tick`
  - `schedule_PendSV`

说明：

- 它本身就是 RTOS 运行验证任务
- 用于确认：
  - Tick 在走
  - PendSV 在发生
  - 任务在持续切换

### 9.4 为什么把 demo 结果和文件系统对象做成全局

新增了：

- `g_demo_result`
- `g_fs_sb`

作用：

- 避免这些初始化结果只存在于 `main()` 局部栈中
- 在 RTOS 环境下更稳妥

---

## 10. 为什么还要修改 `stm32h7xx_it.c`

修改文件：

- [Src/stm32h7xx_it.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\stm32h7xx_it.c)

### 10.1 原始问题

Cube 生成的 `stm32h7xx_it.c` 中本来定义了：

- `SVC_Handler`
- `PendSV_Handler`
- `SysTick_Handler`

而 RTOS 端口层 `port.c` 也需要定义这 3 个入口。

于是第一次链接时出现：

- `Symbol SVC_Handler multiply defined`
- `Symbol PendSV_Handler multiply defined`
- `Symbol SysTick_Handler multiply defined`

### 10.2 中间尝试过但失败的方案

曾经尝试过在 `stm32h7xx_it.c` 中保留这些函数，然后内部转发到 `RTOS_*` 版本。

这在逻辑上看起来合理，但实际会多出 C 函数栈帧包装。  
对于 `SVC` / `PendSV` 这种上下文切换异常入口，这是不允许的。

后续实机调试证明，这会直接导致 CPU 进入 `BusFault`。

### 10.3 最终正确做法

最终处理方式是：

- 在 `stm32h7xx_it.c` 中删除 `SVC_Handler`
- 删除 `PendSV_Handler`
- 删除 `SysTick_Handler`
- 保留其它异常和 `USART1_IRQHandler`
- 让 `port.c` 直接提供这 3 个系统异常入口

这样：

- 向量表入口名称不变
- 上下文切换不再被 C 包装破坏
- 链接冲突也被消除

---

## 11. 实机调试过程中遇到的关键问题

### 11.1 编译阶段问题

最开始的主要问题有两类：

1. `atomic.h` 的 GCC 风格内联汇编无法在当前 Keil 下通过
2. `port.c` 的 `naked` 属性和 GCC 风格内联汇编无法通过

处理方式：

- 改写 `atomic.h`
- 重写 `port.c`

### 11.2 链接阶段问题

问题：

- `SVC_Handler` / `PendSV_Handler` / `SysTick_Handler` 重定义

处理方式：

- 去掉 `stm32h7xx_it.c` 中的对应实体定义

### 11.3 上板运行阶段问题

第一次烧录后，`COM3` 没有任何输出。  
通过 J-Link 读取寄存器发现：

- CPU 进入 `BusFault`
- `PC` 停在 fault 处理区域附近

继续通过 `.map` / 反汇编定位后确认：

问题根因不是普通业务代码，而是：

**`SVC/PendSV` 被普通 C 包装函数中转，破坏了异常返回上下文。**

处理方式：

- 恢复为端口层直接定义真正的 `SVC_Handler` / `PendSV_Handler`

修正后，系统成功运行。

---

## 12. 最终验证过程

### 12.1 编译验证

编译结果：

```text
0 Error(s), 1 Warning(s)
```

剩余告警为：

- 汇编对齐 padding

该告警不影响功能。

### 12.2 烧录验证

使用 J-Link 烧录成功，HEX 文件正常写入 Flash。

### 12.3 串口验证

通过 `COM3` 实际读取到 RTOS 周期输出：

```text
[rtos] tick=20372 pendsv=117
[rtos] tick=22377 pendsv=27
[rtos] tick=24381 pendsv=193
```

这说明：

- SysTick 在持续中断
- RTOS tick 正在推进
- `PendSV` 在被触发
- 调度器在运行

### 12.4 Shell 验证

通过串口发送：

```text
help
```

实际返回：

```text
help
commands: help mem demo ls cat touch mkdir cd vfs vim
> [rtos] tick=60465 pendsv=93
```

说明：

- `ShellTask` 正常工作
- 串口接收和发送路径正常
- 原有 shell 命令系统仍可继续使用

---

## 13. 本次移植后系统的运行模型

移植前：

```text
main()
    ->
硬件初始化
    ->
while(1)
    -> shell_poll()
    -> LED_Task()
```

移植后：

```text
main()
    ->
硬件初始化
    ->
scheduler_init()
    ->
task_create(ShellTask)
task_create(LedTask)
task_create(MonitorTask)
    ->
scheduler_start()
    ->
SVC 启动第一个任务
    ->
SysTick 驱动 tick
    ->
PendSV 完成任务切换
```

也就是说，当前系统已经从“裸机主循环”切换为“基于 SysTick + PendSV 的任务调度模型”。

---

## 14. 总结

## 14. 压力测试与联合验证记录

在 RTOS 移植完成并能稳定启动之后，又进一步加入了压力测试模块，并完成了 3 轮实机验证。  
这些验证的目标不是只看系统“能启动”，而是确认：

1. 调度器在持续切换下仍然稳定
2. shell 在高负载下仍然可用
3. FS / VFS 基本操作在高负载下仍然可用
4. `vim` 在高负载下仍然可以正常编辑、保存和退出

### 14.1 新增压力测试模块

新增文件：

- [Inc/rtos_stress.h](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Inc\rtos_stress.h)
- [Src/rtos_stress.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\rtos_stress.c)

同时修改：

- [Src/main.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\Src\main.c)
- [shell/source/shell.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\shell\source\shell.c)
- [RTOS/source/schedule.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\source\schedule.c)
- [MY_LTTIT.uvprojx](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\MDK-ARM\MY_LTTIT.uvprojx)

### 14.2 压力测试模块的实现思路

压力测试模块由 5 个任务组成：

- 4 个 `stress worker`
- 1 个 `stress supervisor`

其中：

- `worker` 持续执行整数运算、更新校验值、计数、延时
- `supervisor` 周期性检查每个 worker 的最近推进时间

如果某个 worker 长时间不推进，则：

- `error_count++`

### 14.3 shell 中新增的压力测试命令

新增命令：

```text
stress start
stress stop
stress stat
stress reset
```

其中：

- `stress start`
  - 启动压力测试
- `stress stop`
  - 停止压力测试
- `stress stat`
  - 输出压力测试统计结果
- `stress reset`
  - 清零统计计数

### 14.4 为避免压力测试导致崩溃，修正了 `task_create()` 的失败路径

在加入压力测试模块后，第一次上板运行时出现过 `HardFault`。  
定位后确认根因是：

- `task_create()` 内部没有对 `heap_malloc()` 的失败做检查
- 当一次性创建过多任务时，堆内存不足
- 空指针被后续解引用，最终进入 `HardFault`

因此在 [schedule.c](F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT\RTOS\source\schedule.c) 中补充了：

1. `px_stack == NULL` 检查
2. `new_tcb == NULL` 检查
3. 分配失败时已分配内存回收
4. `*self = NULL`
5. 返回 `0` 表示失败

同时将压力测试任务的栈深度下调，减少堆压力：

- worker：`384 -> 160`
- supervisor：`384 -> 128`

这一步之后，压力测试模块才能稳定加入系统。

---

### 14.5 第一轮压力测试：短时纯调度验证

测试流程：

```text
stress reset
stress start
等待约 10 秒
stress stat
stress stop
```

实机返回结果：

```text
stress init=1 enabled=1 workers=4 starts=1 stops=0 rounds=221 errors=0 total=62388
stress worker0=22019 worker1=11010 worker2=7340 worker3=22019
```

这一轮说明：

- 压力测试模块初始化成功
- 4 个 worker 正常推进
- supervisor 正常轮询
- 约 10 秒内总迭代次数达到 `62388`
- `errors=0`

结论：

- 调度器在短时间连续切换下稳定

---

### 14.6 第二轮压力测试：压力 + shell + 文件系统基本操作

测试流程：

```text
stress reset
stress start
等待约 15 秒
mem
touch stress_chk.txt
ls
再等待约 15 秒
stress stat
stress stop
```

实机关键返回：

```text
mem
heap_remain=1672 free_iter=1672 max_block=1672 free_blocks=2
```

```text
touch stress_chk.txt
```

```text
ls
stress_chk.txt
```

压力统计结果：

```text
stress init=1 enabled=1 workers=4 starts=1 stops=0 rounds=693 errors=0 total=196206
stress worker0=69247 worker1=34626 worker2=23085 worker3=69248
```

这一轮说明：

- 压力测试连续运行约 30 秒后仍然稳定
- shell 可以在高负载下正常响应
- `touch` 和 `ls` 在高负载下正常工作
- FS / VFS 基本操作没有因为调度压力失效
- `errors=0`

结论：

- 调度器、shell、FS/VFS 的基础链路在高负载下可用

---

### 14.7 第三轮压力测试：压力 + `vim` 联合验证

这一轮验证的目标是：

- 在压力测试运行期间，验证交互式文本编辑器 `vim` 是否仍然稳定

测试流程：

```text
stress reset
stress start
vim stress_vim.txt
在 vim 中输入两行：
ABC
DEF
ESC
:wq
cat stress_vim.txt
stress stat
stress stop
```

实机关键返回如下。

`vim` 正常退出后重新回到 shell：

```text
>
```

文件内容回读正确：

```text
cat stress_vim.txt
ABC
DEF
>
```

压力统计结果：

```text
stress stat
stress init=1 enabled=1 workers=4 starts=1 stops=0 rounds=167 errors=0 total=39579
stress worker0=13533 worker1=7296 worker2=5216 worker3=13534
>
```

这一轮说明：

- 在 RTOS 压力运行期间，`vim` 仍然可以正常进入
- 插入、换行、保存、退出都可完成
- 文件保存结果正确
- shell 能在退出 `vim` 后继续处理命令
- 压力测试统计仍正常推进
- `errors=0`

结论：

- 高负载下，交互式编辑器链路仍然稳定

---

### 14.8 压力测试阶段的最终结论

综合上述 3 轮测试，可以得到本次移植后的实际结论：

1. RTOS 调度器在持续任务切换下稳定
2. shell 在压力运行期间仍然可响应
3. FS / VFS 基本文件操作在压力下仍然可用
4. `vim` 在压力下仍可编辑、保存、退出
5. 当前压力测试窗口内未发现任务停滞，`errors=0`

因此，本次 RTOS 移植不仅完成了“启动成功”，还完成了：

```text
调度压力验证
+ shell 验证
+ 文件系统验证
+ vim 联合验证
```

也就是说，当前系统已经通过了面向实际使用场景的基础稳定性测试。

---

## 15. 总结

本次 RTOS 移植的核心，不是简单复制目录，而是完成了以下工程级适配：

1. 将外部 `RTOS` 模块引入当前工程目录
2. 修改 `uvprojx`，让 RTOS 参与编译和链接
3. 重写 `atomic.h`，解决 Keil 编译器不兼容问题
4. 重写 `port.c`，实现适合当前平台的 `SVC / PendSV / SysTick` 端口层
5. 修改 `schedule.c`，补齐初始化链路
6. 修改 `main.c`，让系统从裸机循环切换为 RTOS 启动
7. 修改 `stm32h7xx_it.c`，消除中断入口冲突并避免上下文切换被 C 包装破坏
8. 完成编译、烧录和 `COM3` 串口实机验证
9. 完成压力测试、shell 文件操作验证和 `vim` 联合验证

因此这次移植的结果，不是“代码放进来了”，而是：

**RTOS 已经真正接管了当前工程的任务调度，并在板子上稳定运行。**
