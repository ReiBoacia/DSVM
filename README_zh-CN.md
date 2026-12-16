# 磁盘空间可视化管理工具（DSVM）

[English](README.md) · [使用说明](USAGE_zh-CN.md) · [构建与测试](docs/build.md) · [许可证](LICENSE)

**Disk Space Visualization & Management (DSVM)** 让你在 Windows 11 x64 上查看磁盘占用，逐级了解文件夹，识别文件用途及其可能所属的软件或游戏，查找大文件和重复文件。所有分析在本机完成，无需账号。

## 下载 v1.1.0

[便携主包](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/DSVM-v1.1.0-x64.zip) · [深度模型和 CPU 运行库](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/DSVM-v1.1.0-Deep-CPU-x64.zip) · [GPU 离线装配工具](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/DSVM-v1.1.0-GPU-Setup-x64.zip) · [源码](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/DSVM-v1.1.0-source.zip) · [SHA-256 校验](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/SHA256SUMS.txt)

解压整个便携主包，双击 **DSVM.exe**。主包已含离线知识库和轻量模型，无需显卡。只有需要本地深度模型复核时才安装第二个包。GPU 工具仅校验和装配另行取得的库，不含 NVIDIA 软件或驱动。见[深度分析说明](DEEP.md)。

## 从磁盘找到文件

1. **空间概览**显示每个分区与物理硬盘。点击盘名，按用途、类型、格式、应用或文件夹比较占用。点“占用最多的文件夹”查看排行。
2. **文件分析**可切换分类、目录、大文件和重复文件。单击选中，双击文件夹进入下一层。占整盘与占本层使用不同的分母。位置只说明文件在哪里，实际归属还要看清单与结构证据。
3. **清理建议**供人工判断。程序不会自动删除文件。用途未知的文件也可能很重要。

基础模式依靠规则。智能模式按需使用轻量模型。深度模式提高检查预算，安装可选组件后可以复核疑难项。结果可能有误，权限限制、重解析点和无法确定身份的硬链接可能造成统计不完整。重复文件核验会读取文件内容。

普通扫描默认在本机未加密保存最近结果，包括文件名、路径和统计。可在“设置 → 更多设置与帮助 → 隐私与帮助”管理。分享导出结果前请检查隐私。构建未签名。

项目源码公开，使用 [PolyForm Noncommercial 1.0.0](LICENSE)，商业使用需另行授权。[第三方组件](THIRD_PARTY_NOTICES.md)各自适用原许可。Required Notice: Copyright © 2026 Rei
