# Disk Space Visualization & Management (DSVM) v1.1.0 · GPU setup

此工具只核验和复制你单独取得的三个运行库。它不包含 NVIDIA 二进制文件，也不会联网、提权、安装驱动或改动系统设置。不使用此工具也可以用 CPU 分析。

This kit contains a local verification script and checksums only. It does not include third-party libraries. Use only files you are licensed to use. The CPU model package works independently. The [NVIDIA CUDA terms](https://docs.nvidia.com/cuda/eula/index.html) and [llama.cpp license](https://github.com/ggml-org/llama.cpp/blob/b13171/LICENSE) apply to their respective components.

## 本地准备 / Preparation

1. 退出 DSVM，先解压主包和深度 CPU 包。Close DSVM. Install the main and Deep CPU archives in the same folder.
2. 在你有权使用的前提下，从 [llama.cpp b13171](https://github.com/ggml-org/llama.cpp/releases/tag/b13171) 获取以下原版归档。Verify the archive hashes before extracting the three named files into one new local directory named Libraries. Do not run any executable in these archives.
3. 把下列三个文件单独解压到同一新目录 Libraries 中。使用 GPU 工具里的 prepare-cuda.ps1，或手动核验并复制这三个文件到主程序的 packs/lrm。若系统策略不允许运行脚本，使用手工方式。Do not change execution policy. A manual copy after SHA-256 verification is equivalent.
4. 在 PowerShell 里从装配工具所在目录运行以下命令，按实际目录调整路径。Run from this kit folder and adjust the two example paths. Do not overwrite existing files.

~~~powershell
.\prepare-cuda.ps1 -Libraries .\Libraries -Application ..\DSVM
~~~

在设置中选择自动加速，实际设备以分析完成后的调用次数、执行设备和模型层数为准。只扫描文件或已识别全部用途时可能完全不用模型。Only Deep inference uses the GPU. Auto mode can fall back to CPU. Check actual calls, device and offloaded layer counts in Settings.

## SHA-256

- [cudart-llama-bin-win-cuda-13.5-x64.zip](https://github.com/ggml-org/llama.cpp/releases/download/b13171/cudart-llama-bin-win-cuda-13.5-x64.zip)  
  c2bf4cc202bfbaaa7a0b75f5082457c3811326947bb216059b72839d844e9cba
- [llama-b13171-bin-win-cuda-13.5-x64.zip](https://github.com/ggml-org/llama.cpp/releases/download/b13171/llama-b13171-bin-win-cuda-13.5-x64.zip)  
  a3dda258640781774c571ad944708a854f8058970c5a64494c8e9af7d13b106a
- ggml-cuda.dll  
  6c5518c444be271e673d3307b835711becf7d7f68a22f1312fcf8b0297bf34c6
- cublas64_13.dll  
  db5a1d5a0ed0ef126e005fc7449d3584353aaeb8739a18d716fe74be1254a3da
- cublasLt64_13.dll  
  ca478e1ea932f883ef4fc284f8f33d910079df4e77f9a2ec38d9b4387795f96f
