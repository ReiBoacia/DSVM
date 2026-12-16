# Disk Space Visualization & Management (DSVM) · v1.1.0

## 可选深度模型

先完整解压主包。退出程序后，把 [深度 CPU 包](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/DSVM-v1.1.0-Deep-CPU-x64.zip) 里的 packs 文件夹合并到主程序旁。确认 packs/lrm/model.gguf 和 adapter.gguf 均存在。主包无需深度模型，缺包时仍能在本机进行常规分析。深度助手需要 x64 Microsoft Visual C++ 运行库。

## Optional Deep review

Extract the main archive first. Close DSVM and merge the packs directory from the [Deep CPU archive](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/DSVM-v1.1.0-Deep-CPU-x64.zip) beside DSVM.exe. Keep the supplied model, adapter and runtime together. The optional helper requires the x64 Microsoft Visual C++ runtime. Missing or damaged components leave the regular evidence-based results available.

## 显卡组件 / GPU libraries

[GPU Setup](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/DSVM-v1.1.0-GPU-Setup-x64.zip) 提供离线校验脚本和说明。它不含第三方二进制文件。仅在你有权使用相应运行库的情况下，按照 [GPU 说明](https://github.com/ReiBoacia/DSVM/blob/v1.1.0/docs/GPU.md) 准备文件。也可继续使用 CPU。

GPU setup requires separately supplied compatible libraries. See [instructions and hashes](https://github.com/ReiBoacia/DSVM/blob/v1.1.0/docs/GPU.md). No component downloads anything automatically. Check the actual backend, call count and loaded layers in Settings. GPU acceleration applies only to local Deep inference. Other steps use the CPU.

## 怎样判断是否用到了显卡

1. 在左下角设置中选择**自动加速**。选**仅使用处理器**可强制关闭显卡推理。新选择在下一次分析生效。
2. 在「文件分析」中点「分析选项」，选择**深度**。在一份已知有疑难文件的清单上运行，或对一个待确认文件发起深查。
3. 查看「高级详情」或设置中的上次分析。显示的是本次进程实际报告的调用次数和层数。文件已能识别时，可能完全不加载深度模型。

只有 LRM 的本地复核可以用 CUDA。扫描、目录关系、文件结构、轻量 SO 和独立校验仍使用处理器。模型从有限选项中评分，无连续文本生成阶段。一次任务在同一个进程内复用已加载的模型，任务结束后释放。新的深查会再次加载。程序不在空闲时常驻占用显存。

## 自动选择

先在独立助手中检查系统 NVIDIA 驱动、CUDA 驱动接口和兼容设备，再校验本地组件。此包采用保守门槛，驱动 API 至少 13000、计算能力至少 7.5、可用显存至少 2304 MiB。门槛是本版本的选择策略，实际可用性还取决于后端注册、内存、权重与适配器加载。多张可用卡选空闲显存最多的一张。需要确认 28 个重复层和输出层全部卸载到 GPU，且独立适配器已启用。

自动模式在确认显卡不可用或运行中断后，若剩余时间充足，最多启动一次新的 CPU 助手。已完成的调用仍保留。用户取消时不会重试。公用模型或适配器校验失败时不会改用未特化的模型。正常分析仍可提供已有结果。缺少深度组件、未调用、主动选 CPU 和故障改用 CPU 是不同状态。

## CLI diagnosis

Use the same input for comparisons. Without an explicit option, the CLI uses automatic selection independently of the window preference.

~~~powershell
.\DSVM-CLI.exe semantic .\packs --mode deep --backend auto --max-lrm 8
.\DSVM-CLI.exe semantic .\packs --mode deep --backend cpu --max-lrm 8
.\DSVM-CLI.exe semantic .\packs --mode deep --backend cuda --max-lrm 8
~~~

A scan with no hard cases may make zero model calls. Explicit CUDA mode reports errors without a CPU retry. Auto mode can fall back to the CPU.
