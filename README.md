# Disk Space Visualization & Management (DSVM)

[简体中文](README_zh-CN.md) · [User guide](USAGE.md) · [Build and test](docs/build.md) · [License](LICENSE)

**磁盘空间可视化管理工具（DSVM）** helps you explore disk usage on Windows 11 x64, identify what files are for and which apps or games they may belong to, and find large and duplicate files. All analysis runs locally without an account.

## Download v1.1.0

[Portable app](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/DSVM-v1.1.0-x64.zip) · [Deep model and CPU runtime](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/DSVM-v1.1.0-Deep-CPU-x64.zip) · [Offline GPU setup kit](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/DSVM-v1.1.0-GPU-Setup-x64.zip) · [Source](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/DSVM-v1.1.0-source.zip) · [Checksums](https://github.com/ReiBoacia/DSVM/releases/download/v1.1.0/SHA256SUMS.txt)

Extract the entire portable archive and open **DSVM.exe**. The main package includes an offline knowledge base and a small CPU model. The separate model package adds local Deep review. The GPU kit validates and stages separately obtained libraries. It contains no NVIDIA software or drivers. See [optional components](DEEP.md).

## Explore your disk

1. **Overview** shows volumes and physical drives. Select a drive to compare usage by purpose, type, format, application or folder. Switch to the largest folders to see where to start.
2. **File analysis** offers categories, folders, large files and duplicates. Click to select or double-click a folder to enter it. Compare the share of the whole drive with the share of the current folder. An installation location alone cannot establish ownership.
3. **Cleanup suggestions** are for review. DSVM does not automatically delete files. Unknown files may still be important.

Basic uses rules, Smart can consult the lightweight model and Deep increases evidence limits with optional model review. Results can be wrong. Permissions, reparse points and ambiguous hard links can leave gaps in totals. Duplicate verification reads file contents.

Ordinary scans save recent file names, paths and statistics locally without encryption by default. Manage this in Settings → All settings and help → Privacy & help. Inspect exports before sharing. This build is unsigned.

Source available under [PolyForm Noncommercial 1.0.0](LICENSE). Commercial use requires separate authorization. [Third-party components](THIRD_PARTY_NOTICES.md) retain their own licenses. Required Notice: Copyright © 2026 Rei
