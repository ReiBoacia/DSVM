# Contributing to DSVM

Read [LICENSE](LICENSE) and [NOTICE.txt](NOTICE.txt) before sharing modifications. For a change, describe the user-visible problem, add a small reproducible test, keep strings bilingual and explain how the change affects local data. Keep analysis read-only, automation opt-in and all networking out of the product. Preserve Per-Monitor V2 and native DWM behavior.

Follow the [build and test guide](docs/build.md). Run CTest serially in an isolated development session. Use only newly created fixtures. Verify changes on MSVC and TDM-GCC when available. Include toolchain versions and counts for failures and skipped tests. Exclude private paths, credentials, databases, raw logs, build outputs and generated test files. Read [SECURITY.md](SECURITY.md) before mentioning any security issue.
