# DSVM

[English](README.md) · [使用说明](USAGE_zh-CN.md) · [构建与测试](docs/build.md) · [许可证](LICENSE)

**磁盘空间可视化管理工具 · Disk Space Visualization & Management**  
源码公开的磁盘空间分析与可视化工具。

磁盘快满了，可以先看看哪些文件夹增长最快，再找出大文件和内容相同的副本。DSVM 在 Windows 11 x64 本机运行，永久免费，无需注册，不人为限制分析容量、文件数量和使用次数。

![DSVM 存储概览](docs/images/overview-zh.jpg)

## 从一个卷或文件夹开始

1. 从 [GitHub Releases](https://github.com/ReiBoacia/DSVM/releases/tag/v1.0.0) 下载 **DSVM-v1.0.0-x64.zip** 和对应的 **.sha256** 校验文件。此版本未签名。
2. 完整解压，保留配置、语言文件和声明，运行 **DSVM.exe**，无需安装。命令行帮助可运行 `.\DSVM-CLI.exe --help`。
3. 在存储概览点击「分析此卷」，或在目录分析中选择文件夹。运行中可以取消。请通过最终状态确认是否有区域未能访问。
4. 按大小排序或打开空间分布图，定位要检查的文件。想知道下次有哪些变化，可先保存一份快照。

## 查看分析结果

| 页面 | 可以做什么 |
|---|---|
| 存储概览 | 查看 Windows 报告的已用和剩余空间，以及可识别的物理硬盘型号和介质类型。分类数据满足条件时，可按用途或格式查看彩色占比。 |
| 目录分析 | 在列表、空间分布图和混合视图之间切换。易读模式会放大或合并小项目。精确比例按可见正值绘制。数值占比可选卷容量或当前目录。 |
| 大文件 | 组合名称、类别和大小筛选。限制显示条数有助于更快查看最大的项目。 |
| 重复文件 | 单独授权读取内容后，以 SHA-256 和逐字节比较核验。相同内容仍可能各有用途，请自行判断。 |
| 清理磁盘 | 检测缓存、按应用查看、勾选估算并复核。可打开 Windows 管理入口，或查看浏览器内只选择缓存的操作指引。 |
| 空间变化与扫描历史 | 主动保存快照，比较兼容记录，找到增长位置。支持将已有报告导出为 CSV 或 JSON。 |
| 设置 | 切换简体中文和英语。提供标准浅色、标准暗色、Mica Alt 浅色和深色，以及系统或自定义强调色。可配置定时扫描和容量预警，管理本机记录。 |

![目录空间分布图](docs/images/map.jpg)

| 大文件 | 已核验的重复文件 |
|---|---|
| ![大文件列表](docs/images/large.jpg) | ![重复文件组](docs/images/duplicates.jpg) |

![清理磁盘](docs/images/cleanup.jpg)

## 隐私和限制

- 完全离线，无广告、遥测和数据上传。便携版免安装，仍会在 `%LOCALAPPDATA%\DSVM` 写入设置及启用的本地数据。
- **最近分析结果默认自动保存。** 文件名、路径、标识、统计和验证摘要可能涉及隐私，以未加密形式保存在本机，不保存正文。可到「设置 → 隐私与帮助」关闭保存或清除结果。关闭开关会保留已有记录。
- 自动历史快照、计划、预警、通知、托盘驻留、登录启动和索引默认关闭。计划只在程序运行时触发。快速与自动模式保留偏好，**本版均执行完整扫描**。真实 USN 日志增量复用尚未通过实机验收，已有索引可能显示为过期。
- **清理页只检测和估算。** 所选大小按文件长度计算，预计可释放量按适用项目的已知分配空间计算。直接移出已禁用。同卷恢复移动立即释放 0 B。打开系统设置或按指引进入浏览器后，DSVM 无法核实外部清理结果。
- 实测 Windows 11 x64 Build 26300 和 NTFS。Build 22621 为设计目标。其他系统版本、exFAT、FAT32 和混合 DPI 多屏尚未验证。Mica Alt 不可用时回退到纯色。部分磁盘型号无法识别。大型列表和扫描期间可能出现长帧。
- 导出后请先核查再分享。即使隐藏完整路径，文件名和时间也可能暴露隐私。私密安全报告渠道见 [SECURITY.md](SECURITY.md)。

## 从源码构建

需要 CMake 3.22 以上，以及带 x64 C++ 生成工具、Windows SDK 的 Visual Studio 2022，或带 MinGW Makefiles 的 TDM-GCC 9.2.0 x64。测试还使用 Python 3.14 和 Windows PowerShell。请在源码根目录运行，分别将所选工具链加入当前终端的 PATH。

```powershell
# MSVC x64
cmake -S . -B build/msvc -G "Visual Studio 17 2022" -A x64 -DBUILD_TESTING=ON
cmake --build build/msvc --config Release --parallel 8
ctest --test-dir build/msvc -C Release --output-on-failure

# TDM-GCC x64
cmake -S . -B build/gcc -G "MinGW Makefiles" -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build/gcc --parallel 8
ctest --test-dir build/gcc -C Release --output-on-failure

# MSVC portable release
cmake -S . -B build/ship -G "Visual Studio 17 2022" -A x64 -DBUILD_TESTING=OFF
cmake --build build/ship --config Release --parallel 8
.\tools\package.ps1 -Build build/ship -Output build/package
```

[构建和测试细节](docs/build.md) 包括 Debug、夹具隔离、打包和 SQLite 依赖。[贡献指南](CONTRIBUTING.md) · [更新日志](CHANGELOG.md)。

## 作者和许可

Rei · 项目始于 2026 年 12 月 8 日  
Copyright © 2026 Rei

[PolyForm Noncommercial 1.0.0 许可证](LICENSE) · [Required Notice](NOTICE.txt) · [第三方声明](THIRD_PARTY_NOTICES.md)。使用、修改和再分发权限以许可证原文为准。
