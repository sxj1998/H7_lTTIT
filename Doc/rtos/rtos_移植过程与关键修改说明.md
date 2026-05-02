# RTOS 移植过程与关键修改说明

## 1. 文档目的

这份文档说明当前工程 `MY_LTTIT` 中 RTOS 的实际移植方式、关键改动原因，以及它在整机中的运行路径。

对应外部参考来源是：

```text
F:\CODE_STUDY\MCU\lttit-main\lttit-main\demo\demo1\nodeA\lttit\RTOS
```

当前工程目标目录是：

```text
F:\CODE_STUDY\MCU\my_lttit\MY_LTTIT
```

本次移植的目标不是单纯拷贝源码，而是让 RTOS 在 STM32H750 + Keil + 当前外设初始化链路下稳定运行，并支撑：

- shell 任务
- 屏幕任务
- 压力测试任务
- RPC 等待机制

## 2. 代码位置

RTOS 主要代码分布在：

- [RTOS/include](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/include)
- [RTOS/port](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/port)
- [RTOS/source](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/source)

核心文件包括：

- [port.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/port/port.c)
- [schedule.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/source/schedule.c)
- [atomic.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/include/atomic.h)
- [timer.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/source/timer.c)
- [mutex.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/source/mutex.c)

RTOS 在系统中的装配入口在：

- [main.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/main.c)
- [rtos_stress.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/rtos_stress.c)

## 3. 当前工程的 RTOS 启动链

系统启动后，`main()` 中的 RTOS 相关顺序是：

1. 硬件初始化
2. `comm_init_uart(NULL)`
3. `shell_init()`
4. FS / VFS 初始化
5. LCD 初始化
6. `scheduler_init()`
7. `rtos_stress_init()`
8. `task_create(ShellTask, ...)`
9. `task_create(ScreenTask, ...)`
10. `scheduler_start()`

对应代码在 [main.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/main.c)。

这条链路可以概括成：

```text
裸机初始化
  -> 调度器初始化
  -> 创建任务
  -> 启动调度器
  -> SVC 启动第一个任务
  -> SysTick 提供系统节拍
  -> PendSV 完成任务切换
```

## 4. `port.c` 的作用和修改原因

端口层文件是 [port.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/port/port.c)。

它负责四件核心事情：

1. 任务初始栈帧构造
2. 第一个任务启动
3. 中断临界区控制
4. `SVC / PendSV / SysTick` 三个系统异常入口

### 4.1 `StackInit()`

`StackInit()` 会为新任务手工构造 Cortex-M 异常返回所需的栈内容，包括：

- `xPSR`
- `PC`
- `LR`
- `R0`
- 其余通用寄存器槽位

这样在任务第一次被切入时，CPU 会像“从异常返回到任务函数”那样开始运行。

### 4.2 `SVC_Handler()`

`SVC_Handler()` 的职责是启动第一个任务。

它的逻辑是：

1. 读 `schedule_currentTCB`
2. 取出该任务的 `pxTopOfStack`
3. 恢复 `r4-r11`
4. 设置 `PSP`
5. 清空 `BASEPRI`
6. 通过异常返回切到任务上下文

### 4.3 `PendSV_Handler()`

`PendSV_Handler()` 负责任务切换。

它的流程是：

1. 从 `PSP` 取当前任务栈顶
2. 保存 `r4-r11`
3. 回写到当前 TCB
4. 进入受保护区，调用 `task_switch_context()`
5. 取出新的 `schedule_currentTCB`
6. 恢复新任务的 `r4-r11`
7. 写回 `PSP`
8. 返回到新任务

### 4.4 `SysTick_Handler()`

当前 `SysTick_Handler()` 很短，只做两件事：

1. `HAL_IncTick()`
2. `check_ticks()`

它被包在 `EnterCritical()/ExitCritical()` 中，避免 tick 更新和调度状态被并发打断。

### 4.5 `StartFirstTask()`

`StartFirstTask()` 负责把裸机状态切到 RTOS 状态。

它会：

1. 设置 `SVC / PendSV / SysTick` 优先级
2. 计算 `SysTick->LOAD`
3. 启动 SysTick
4. 设置 MSP
5. 开中断
6. 执行 `svc 0`

这里专门调用了 `HAL_RCC_GetHCLKFreq()` 来计算当前节拍，而不是写死外部 demo 的时钟值。这是适配 STM32H750 当前时钟配置的关键点。

## 5. `schedule.c` 的调度器结构

调度器主文件是 [schedule.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/source/schedule.c)。

### 5.1 任务控制块

`struct TCB_t` 中保留了任务切换和调度所需的关键信息：

- `pxTopOfStack`
- `pid`
- `respondLine`
- `deadline`
- `abs_deadline`
- `time_slice`
- `waiting_obj`
- `pxStack`
- `max_used_mem`

这说明当前调度器不是一个极简协程式调度器，而是具备完整任务元数据管理能力。

### 5.2 运行队列

调度器内部维护了几套队列/树：

- `ReadyRTTree`：实时任务红黑树
- `be_rq`：普通任务位图运行队列
- `WakeTicksTree`：延时唤醒树
- `SuspendTree`：挂起树
- `DeleteTree`：删除队列
- `pid_map`：PID 映射

这套结构的含义是：

- 实时任务优先由红黑树管理
- 普通任务按优先级位图管理
- 延时/挂起/删除状态独立管理

### 5.3 当前调度语义

调度器支持两类任务：

- RT 任务：`deadline != 0`
- 普通任务：使用 `respondLine` 作为优先级

普通任务通过 `be_runqueue_*()` 操作：

- `be_runqueue_add()`
- `be_runqueue_remove()`
- `be_runqueue_pick_first()`
- `be_runqueue_rotate()`

实时任务通过红黑树操作：

- `rt_ready_add()`
- `rt_ready_remove()`
- `rt_ready_pick_first()`

### 5.4 时间基准

系统时间基准是：

- `NowTickCount`

对应接口：

- [rtos_now_time()](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/source/schedule.c)

这个接口被多个上层模块使用：

- `rtos_stress`
- `rpc_waiter_wait`
- 屏幕调试逻辑

## 6. 原子与临界区适配

当前工程里的 [atomic.h](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/RTOS/include/atomic.h) 是移植关键点之一。

外部原始版本偏向 GCC 风格原子/内联汇编，而当前工程需要适配：

- Keil 编译器
- Cortex-M7 单核 MCU

所以当前策略是：

- 进入临界区
- 关中断或提升 `BASEPRI`
- 完成原子更新
- 恢复中断状态

它的目标是工程可用性和调度正确性，而不是保持原工程的汇编写法不变。

## 7. `main.c` 中 RTOS 的实际任务

### 7.1 `ShellTask`

`ShellTask` 持续执行 `shell_main()`。

这意味着串口命令处理已经不再依赖裸机主循环，而是变成 RTOS 下的普通任务。

### 7.2 `ScreenTask`

`ScreenTask` 是当前工程中最直观的 RTOS 示例任务之一。

它的流程是：

1. 递增 `g_screen_tick`
2. 构造 `screen_hook_frame`
3. 调用 `hook_run("hook_sched", ...)`
4. 根据返回值选择屏幕显示内容
5. 更新 LCD
6. `task_delay(1000U)`

这说明 RTOS 在当前工程中不仅负责跑 shell，还负责承接运行时 hook 逻辑。

### 7.3 `MonitorTask`

当前 `MonitorTask` 仍保留在代码里，但启动时没有创建。

它原本用于周期输出：

- `tick`
- `schedule_PendSV`

可以作为后续排查调度问题时的观测任务。

## 8. `rtos_stress.c` 的作用

压力测试文件在 [rtos_stress.c](/f:/CODE_STUDY/MCU/my_lttit/MY_LTTIT/Src/rtos_stress.c)。

它的作用不是业务逻辑，而是验证当前调度器在多任务切换下是否稳定。

### 8.1 任务组成

它创建了：

- `RTOS_STRESS_WORKERS` 个 worker
- 1 个 supervisor

当前 worker 栈深度和 supervisor 栈深度都已经压缩到较小值，以减轻堆压力：

- worker：`160`
- supervisor：`128`

### 8.2 Worker 行为

`StressWorkerTask` 持续做整数运算，更新：

- `g_stress_worker_checksums`
- `g_stress_worker_iterations`
- `g_stress_worker_last_tick`

然后 `task_delay(...)`。

### 8.3 Supervisor 行为

`StressSupervisorTask` 周期检查每个 worker 的 `last_tick`。

如果某个 worker 长时间不推进，就增加：

- `g_stress_error_count`

这使得压力测试不仅能看“系统在跑”，还能看“有没有任务卡死”。

### 8.4 shell 接口

压力测试通过 shell 暴露为：

- `stress start`
- `stress stop`
- `stress stat`
- `stress reset`

因此它已经成为日常板上验证的一部分。

## 9. RTOS 与其他模块的关系

当前工程中，RTOS 不是独立存在，而是支撑了多个上层模块：

- `shell`：运行在 `ShellTask`
- `ccBPF`：`ScreenTask` 周期调用 `hook_run`
- `CSC/RPC`：`rpc_waiter_wait()` 依赖 RTOS 等待对象
- `stress`：直接用于调度压力验证

关系可以概括为：

```text
RTOS
  -> 任务调度
  -> 中断驱动 tick
  -> 延时 / 等待 / 同步
  -> ShellTask / ScreenTask / stress tasks
  -> 为 shell / ccBPF / RPC 提供运行基础
```

## 10. 实际验证方式

当前工程里，RTOS 已经不是“理论移植完成”，而是有实机验证链路：

1. 编译通过
2. 烧录成功
3. `COM3` 上 `help` 可用
4. `ShellTask` 稳定运行
5. `ScreenTask` 可以驱动 LCD 内容切换
6. `stress` 命令可以启动和读取压力测试状态

典型验证命令包括：

```text
help
stress start
stress stat
screen
```

## 11. 当前结论

这次 RTOS 移植的结果可以概括为：

1. 已完成端口层适配
2. 已接入当前 `main.c` 启动链
3. 已稳定承接 shell 任务和屏幕任务
4. 已通过压力测试模块提供持续调度验证能力
5. 已成为 `CSC / ccBPF / shell` 等模块的基础运行环境

因此，当前工程中的 RTOS 已经不是“源码引入状态”，而是“整机运行基础设施”状态。

## 12. 相关文档

配套可参考：

- [CSC_ccBPF_TcpIP_RTOS_实现细节与代码原理.md](/f:/CODE_STUDY/MCU/my_lttit/Doc/CSC_ccBPF_TcpIP_RTOS_实现细节与代码原理.md)
- [tcpip_移植与验证说明.md](/f:/CODE_STUDY/MCU/my_lttit/Doc/tcpip/tcpip_移植与验证说明.md)
