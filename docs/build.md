# Building DSVM for Windows x64

Use a local NTFS workspace with a short path. CMake 3.31.10, Visual Studio 2022 Build Tools (MSVC x64, Windows SDK 10.0.22621.0), TDM-GCC 9.2.0 x64 and CPython 3.14.7 were used for local verification. CMake 3.22 is the declared minimum. Select x64. The Visual Studio C++ workload includes the C compiler, linker and resource compiler. TDM-GCC needs gcc, windres and mingw32-make on PATH. The two compilers can use separate terminals.

Use Windows PowerShell or PowerShell 7. For tests, make sure Windows PowerShell and Python are available. If CMake selects the Microsoft Store alias, pass `-DPython3_EXECUTABLE=<full path to python.exe>` at configuration. No package manager or network fetch is required. The SQLite amalgamation is included. The icon is already built. Optional tooling for the SVG is in tools.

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

Use fresh build directories for Debug. Set `--config Debug` and `-C Debug` for MSVC. For GCC set `-DCMAKE_BUILD_TYPE=Debug` before building. Run one CTest suite at a time. The application coordinates scans across instances. Do not use parallel CTest. Add `--output-junit result.xml` to retain the individual results outside the source tree. Tests rely on an interactive Windows session for native windows, shell and window station checks. Hosted runner or policy restrictions can affect those results. Do not weaken security controls in response to a failure.

## Product boundary

The Windows frontends use the same C17 storage, analysis, duplicate verification, history, index, automation and cache detection libraries. The GUI uses GDI and native DWM. Source-level rules restrict product file operations. Tests cover the read-only estimator as linked into the product. A separate test frontend replays older move behavior inside a newly created synthetic cache tree. It cannot be used to configure the product. The shipping build excludes all test executables and fixture providers. No tests require a browser profile, a full drive scan, elevation or changes to a real sign-in shortcut.

History and index use version 2 of their respective SQLite schemas. Recent analysis uses a separate version 1 database with its own format identifier. Never change the data format number to match the application release. The optional automation store has version 1. Test upgrades on copies with matching sidecars after a clean shutdown.

## Distribution

The script refuses existing package paths. It installs the Release payload, checks the expected list and release PE fields, then writes a manifest covering every other file. Verify the ZIP with `Get-FileHash -Algorithm SHA256` against its independent .sha256 file. Unpack the whole archive to a fresh folder. This procedure rebuilds the application from source. PE timestamps, toolchain versions, file times and compression can affect the bytes.

CI uses the Windows Server 2025 runner with Visual Studio 2022 for the DWM assertions. The synthetic DPI test permits a hidden window larger than the host screen so the requested 780 × 640 DIP layout fits at 200% scaling. CI builds and runs tests with read-only checkout and no publish job. TDM-GCC is checked locally. Local tests cannot establish hosted runner success.
