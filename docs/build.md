# Disk Space Visualization & Management (DSVM) v1.1.0

Use a short NTFS workspace outside protected personal folders, on a local volume separate from the system drive. Some fixtures require two visible names for one object. The system drive intentionally excludes ambiguous hard links, and a cleanup test inside Documents intentionally sees no eligible temporary files. Do not weaken those checks. If your machine only has a system volume, expect these differences. The app itself supports system volumes.

## MSVC x64

Use Visual Studio 2022 with Desktop development with C++, the Windows SDK, CMake 3.22+ and Python 3.12. The project compiles as C17. CI uses the matching Visual Studio 2026 generator on the Windows Server 2025 runner.

~~~powershell
$env:DSVM_INVENTORY_ONLY='1'
$env:PYTHONDONTWRITEBYTECODE='1'
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release --parallel 6
ctest --test-dir build -C Release --no-tests=error --output-on-failure
.\tools\package.ps1 -Build build -Output out
~~~

Repeat with Debug for checks only. Package a clean MSVC Release tree. The package script creates a fresh output directory, checks the list of install files and PE versions, and writes a ZIP and SHA-256. The archive excludes optional Deep assets.

## TDM-GCC x64

With the x64 TDM-GCC 9.2 toolchain on PATH, configure a separate directory for each build type.

~~~powershell
$env:DSVM_INVENTORY_ONLY='1'
cmake -S . -B gcc-release -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build gcc-release --parallel 6
ctest --test-dir gcc-release -C Release --no-tests=error --output-on-failure
~~~

The public suite uses self-contained synthetic fixtures and Python standard library tests. Run tests serially. The independent numerical check semantic.math is registered only when the optional DSVM_MATH_REFERENCE driver is supplied. Training and validation material is excluded. Rebuilding the application and its release package does not require any external model, private checkout or research folder. The included SQLite amalgamation, inference headers, model and catalog files are pinned inputs. The reasoning assistant checks exact binary hashes. Use only its matching optional components.

See [GPU preparation](GPU.md), [licenses](../THIRD_PARTY_NOTICES.md) and [user guide](../USAGE.md).
