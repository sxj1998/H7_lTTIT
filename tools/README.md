# tools 使用说明

这个目录放的是构建、烧录和 ccBPF 运行时下发工具。

## 文件

- `build.ps1`：编译工程
- `flash.ps1`：烧录固件
- `build_and_flash.ps1`：编译并烧录
- `push_ccbpf.ps1`：上传本地 ccBPF 源码并可选挂载到 `hook_sched`
- `examples/led_rule.cc`：屏幕切换示例

## 当前屏幕示例

板端 `ScreenTask` 会根据 hook 返回值切换屏幕内容：

- `0`：显示 `HELLO WORLD`
- `1`：显示 `TEST`

`examples/led_rule.cc` 默认逻辑是每 8 个 tick 返回一次 `1`，其余时间返回 `0`，所以屏幕会在 `HELLO WORLD` 和 `TEST` 之间切换。

## 上传并挂载

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\push_ccbpf.ps1 `
  -LocalPath .\tools\examples\led_rule.cc `
  -RemotePath /bpf/led_rule.cc `
  -HookName hook_sched
```

脚本会打印 4 个步骤：

1. 打开串口
2. 发送 `bpf_put`
3. 发送源码内容
4. 发送 `bpf_hook`

脚本运行期间会独占 `COM3`，这是正常行为。等脚本结束后，再重新打开串口 shell。
当前脚本默认关闭 `DTR/RTS`，避免打开串口时把板子复位。

## 修改规则

如果你想固定显示 `TEST`，把 `hook()` 改成：

```c
int hook(void *ctx)
{
    (void)ctx;
    return 1;
}
```

如果你想固定显示 `HELLO WORLD`，把 `hook()` 改成始终返回 `0`。

## 串口注意事项

不要使用会在打开串口时自动拉高 `DTR/RTS` 的工具配置，否则板子会复位，运行时挂上的 hook 和 `/bpf` 文件都会丢失。
