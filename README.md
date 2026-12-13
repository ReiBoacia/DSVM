# DSVM

[简体中文](README_zh-CN.md) · [User guide](USAGE.md) · [Build and test](docs/build.md) · [License](LICENSE)

**Disk Space Visualization & Management**  
Source-available disk space analysis and visualization tool.

Find out which folders grew, which files take up the most space and which copies match byte for byte. DSVM runs locally on Windows 11 x64. It is free, requires no account and sets no artificial limits on scan size, file count or number of runs.

![Storage overview in DSVM](docs/images/overview.jpg)

## Start with a drive or folder

1. Download **DSVM-v1.0.0-x64.zip** and the matching **.sha256** file from [GitHub Releases](https://github.com/ReiBoacia/DSVM/releases/tag/v1.0.0). The binaries are unsigned.
2. Extract the entire ZIP. Keep the configuration, languages and notices together. Run **DSVM.exe** without installing anything. For command-line help run `.\DSVM-CLI.exe --help`.
3. Choose **Analyze volume** in the overview or select a folder in Directory analysis. You can cancel a scan. Check the final status for missing areas.
4. Open the space map or sort by size. Use the file location command to inspect an item. Save a snapshot if you want to compare it with a later scan.

## Explore your results

| View | What to look for |
|---|---|
| Storage overview | Windows reports used and free space. Drive cards show the physical medium and model when available. Change between purpose and format to see a compatible breakdown. |
| Directory analysis | Navigate a list, treemap or split view. Readable mode enlarges or groups tiny items. Exact mode uses positive visible weights. Disk share and folder share use different denominators. |
| Large files | Combine name, category and size filters. Limit results for a faster first look. |
| Duplicate files | Authorize content access separately. DSVM checks SHA-256 and compares bytes before grouping matches. Review which copies you need. |
| Clean up disk | Detect caches, review groups, select eligible estimates and open Windows management tools. Browser instructions explain how to choose only cached data. |
| Space changes and scan history | Save snapshots explicitly, compare compatible observations and inspect growth. Export available reports as CSV or JSON. |
| Settings | Switch between English and Simplified Chinese, two solid themes and two native Mica Alt themes. Select an accent, configure schedules and capacity alerts, or manage local results. |

![Directory space map](docs/images/map.jpg)

| Large files | Verified duplicates |
|---|---|
| ![Large file list](docs/images/large.jpg) | ![Duplicate groups](docs/images/duplicates.jpg) |

![Disk cleanup in DSVM](docs/images/cleanup.jpg)

## Privacy and limits

- DSVM works offline. No telemetry, ads or uploads. Portable refers to installation. Settings and enabled databases are written under `%LOCALAPPDATA%\DSVM`.
- **Latest results are saved automatically by default.** Names, paths, file IDs, statistics and verification digests can be sensitive. They are stored locally without encryption. File contents are excluded. In Settings → Privacy & help, turn off saving or clear saved results. Turning saving off retains earlier records.
- History auto-save, scheduling, warnings, notifications, tray residency, sign-in startup and indexing are opt-in. Scheduled work runs only while DSVM is running. Quick and Automatic preferences are retained. **Both use full scans in this version** because native USN journal reuse has not passed live validation. A stored index may be marked stale.
- **Detection and estimates only.** Selected size counts logical bytes. Potential savings count eligible known allocation. Direct removal is disabled. Moving a file to recovery on the same drive would free 0 B immediately. Opening Windows settings or using browser controls gives DSVM no verified cleanup result.
- Tested on Windows 11 x64 build 26300 with NTFS. Build 22621 is a design target. Other Windows builds, exFAT, FAT32 and mixed-DPI displays remain unverified. Windows may substitute a solid background. Some device models cannot be identified. Long frames can occur in large lists and during scans.
- Review exports before sharing. Even with full paths hidden, file names and timestamps can identify a person. See [SECURITY.md](SECURITY.md) for the status of private reporting.

## Build from source

Use CMake 3.22+, Visual Studio 2022 with the x64 C++ build tools and Windows SDK, or TDM-GCC 9.2.0 x64 with MinGW Makefiles. Tests also use Python 3.14 and Windows PowerShell. Run the following commands from the snapshot. Use a separate shell with the chosen compiler on PATH.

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

See [build and test details](docs/build.md) for Debug, isolated tests, package validation and the role of SQLite. [Contributions](CONTRIBUTING.md) · [Changes](CHANGELOG.md).

## Author and terms

Rei · Project started December 8, 2026  
Copyright © 2026 Rei

[PolyForm Noncommercial License 1.0.0](LICENSE) · [Required Notice](NOTICE.txt) · [Third-party notices](THIRD_PARTY_NOTICES.md). The license text governs permitted use, modification and redistribution.
