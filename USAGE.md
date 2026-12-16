# Disk Space Visualization & Management (DSVM) v1.1.0 user guide

See [Quick start](README.md). An interactive folder or overview scan can now reuse its inventory for background analysis in the selected mode. Stop the job at any time or turn this off under Scan & history. Saved inventories do not restart content reads. The Deep model and adapter are optional downloads.

On Windows 11 x64, extract the archive and open DSVM.exe. Use a standard account. The program is unsigned and never downloads models.

## Start from Overview

1. Overview starts on All drives. Select a letter to filter, or select Hardware to see disk details. Multiple partitions may point to the same physical disk. A volume with two letters contributes once to combined space. If the OS does not report a field, DSVM leaves it unavailable. Network letters are display only.
2. The analysis button starts a scan immediately. For one folder, use Choose folder in the disk panel. Switching to Largest folders does not rescan. The ranking uses up to ten top-level folders, including descendants, from the latest available scan per drive. A selected leaf with no subfolders can appear as its own entry. Loose files are excluded from folder rankings. A partial scan cannot describe the whole volume.
3. The default metric is known unique allocation. A ≥ value is a lower bound. Switch to file size for path-based logical totals. Select a row to view the time, metrics and contents. A saved preview can require a rescan to browse contents.

## File analysis

1. Use Categories to browse games, personal files, software and other items. Search for a name or purpose. Groups are separated by drive. Select one for its largest files, evidence and members. Search, paging and the map use the entire category’s logical size as the denominator. Use List for items with no visible area.
2. Select Analysis options or press Ctrl+I. Choose a mode and a location. You may reuse the current inventory when changing modes. Scan again after changing the files. A new acceleration setting takes effect on the next run.
3. Select a purpose, type, application, game or platform to see the corresponding files. Sort, scroll, search and filter the list. Switch between logical size and known disk usage. Open the folder view to locate items in the tree or space map.
4. Select a file and inspect its evidence. Detailed information includes the type, format, location, basic use and specific role. Use the individual file or folder review action for difficult cases. Runtime details include coverage, conflicts, model activity and skipped items.
5. Select Categories from results to return to the charts. Folders retains the directory list, map and mixed view. Suggestions opens large-file, duplicate and cache checks. No cleanup action is enabled.
6. For games select the library with its manifests. A subfolder scan can use accessible parent evidence. Moves or contradicting records can leave parts of the answer unknown.

| Mode | Behavior |
|---|---|
| Basic | Uses local rules, manifests, hierarchy and bounded structural checks without a model. |
| Smart | Adds package, audio and code checks. Calls the lightweight SO when applicable. Recommended for general use. |
| Deep | Raises evidence limits and permits selective local LRM review. The verifier decides which proposals to keep. Some runs need no LRM calls. |

## Three checks for this build

1. Select a game library with its installation manifests. Compare Apps & games (location), Owner (file membership) and Module. In a mod tree check a descriptor, package index, resource pack and an unrelated image. Missing titles remain unresolved.
2. Drill into an Unreal installation. Check the difference between staging lists, physical engine modules, third-party libraries, plugins and configuration files. A virtual entry does not create a file. Direct children differ from recursive file counts.
3. Compare distribution claims in a Python environment with a folder of ordinary documents and videos. A verified record can remain visible even when the file suffix conflicts with its structure. No inference about authorship is made.

The five observations keep independent states. Membership and module evidence are also available. Public index R4 suggests products and file families. A name, extension or application identifier alone cannot prove membership. Use Evidence to check missing and conflicting information. Catalog name or type differences are shown separately. Local membership still requires file evidence. Conflicting local declarations stay unresolved.

An MP4 without a confirmed track can remain a media container. An image retains its basic use even if its creator is unknown. A third-party library can reside in a game folder. Location, package membership and producer metadata have separate evidence. Hints, conflicts and guesses do not count toward known use. Logical size counts paths. Known allocation counts each identified object once. Never add different classification axes together or use coverage as accuracy or recoverable space.

## Reading layout hints

Select a file and open the evidence view. **Location only** indicates where the file sits. For example, a document in a game folder might have this label. **Layout candidate** means that the relative structure and required local signals agree. Confirmation of a product, file role or module still requires independent evidence. Missing dependencies, contradictory declarations or tied candidates can suppress a hint. Advanced details show separate counts for file hints, location hints and ties.

Compare an interpreter, a dependency and a personal attachment in a Python environment. Try a desktop application with shared components. The offline engineering report contains separate screenshots. Directory pack 2026.12.15-2 contains 165 templates. Only templates with supported evidence checks and a verified root can contribute hints. See `packs/knowledge/layout-sources.json` for versions, references and usage limits. Existing model weights are unchanged. Layout hints are excluded from model inputs.

### What enables the newer hints

- Smart and Deep can check the local registration of a package family in the selected current-user app data tree. A single registration must map back to that family. Copies and stale folders can lose their hints.
- Android SDK needs at least two tool classes and local version records. Cargo and Gradle need a known home and matching local cache structures.
- ComfyUI defaults depend on compatible project and folder declarations. An extra path configuration suppresses default model folder hints. Its values are never read by this provider. Launch options can change actual search locations. Folder context alone cannot identify a model.
- REDmod uses a verified local game manifest, matching game and tool metadata and a mod declaration for mod branches. Ren'Py checks a launcher, engine and runtime together. Archive inspection never expands a game archive.

## Offline operation

- The main archive includes the knowledge base and lightweight model. See [Deep review](DEEP.md) for optional components.
- Probe limits are 90,000, 180,000 and 400,000. Default read budgets are 192, 192 and 512 MiB with cooperative time budgets of 600, 600 and 900 seconds. Inventory, blocking I/O and final accounting may overrun. Deep defaults to 64 model calls at most. Target hardware verification on an RTX 3060 Laptop is pending.
- Analysis reads files in place. It excludes the protected folder, restricts ambiguous links, encrypted objects and sensitive stores, and makes bounded checks of headers, package metadata, text syntax, configuration and source prefixes. It never executes samples, decodes videos or unpacks game assets. These observations cannot prove authenticity, integrity or safety. Cleanup remains disabled.
- Semantic reuse is session-local. **Regular scans save recent path metadata locally without encryption by default.** Manage this in Settings → All settings and help → Privacy & help. Release builds use `%LOCALAPPDATA%\DSVM`. Automatic snapshots, indexing and automation start disabled.


## CLI

Run in the application directory. Default output contains totals. The optional `--rows` switch adds path-free records, while `--paths` includes private local data. Keep both outputs local. Use `--inventory-only` to skip registry, package-family and developer cache home checks as well as external Steam and Epic discovery for a controlled scan. It does not constrain the input roots. Use `--no-public` to omit both the public name index and directory pack, `--no-so` to omit the first classifier or `--metadata-only` to limit semantic analysis to metadata.

```powershell
.\DSVM-CLI.exe --version
.\DSVM-CLI.exe semantic .\packs\knowledge --root .\packs\so --mode basic
.\DSVM-CLI.exe semantic .\packs --mode smart
.\DSVM-CLI.exe semantic .\packs --mode deep --backend auto --budget-ms 60000 --max-lrm 8
```

Use --backend cpu for CPU only or --backend cuda for a strict diagnostic with no CPU retry. Check lrm_execution, lrm_calls, lrm_gpu_layers, lrm_lora and lrm_error. Deep mode can legitimately make zero calls.

The five entries of `levels` have exclusive checked, likely, hint, missing and conflict counts. Review flags can overlap. The fourth entry drives basic use in the GUI. The legacy purpose count is a separate result. Up to 64 roots are supported. Exit code 3 denotes a partial inventory and 130 denotes cancellation. Check `limited`, `scan_issues` and component errors as well.

## Read the charts

- Windows supplies capacity. Matching disk numbers indicate shared hardware. Medium is estimated from device properties. Controllers may mask device details. Combined charts aggregate volume capacities, not disk model capacities.
- Full-volume progress divides observed logical bytes by used bytes sampled at the start. Links, compression and skipped files affect the estimate. It stops at 99% until the task ends. Check the final state. Folder scans and tasks without a reliable reference show counters only.
- On each drive card, the drive bar includes free space. Switch between purpose and format. Colored sections use compatible measured allocation only. The rest of the used space can include files that could not be measured and filesystem overhead. A folder scan cannot explain the entire drive.
- At the top level, a drive shows its own used percentage. Inside the drive, the default share is known unique allocation divided by total drive capacity. Switch to shares of the current folder or compare file sizes. A lower bound (≥) can be incomplete. Unknown sizes are listed separately. The space map divides visible positive weights among tiles. Filtering can change tile areas without changing the denominator for bars.

## Analyze a folder

1. Click the drive’s analysis button in Overview to begin. Check progress or cancel from the same page. For a folder, open the disk panel and select Choose folder. See the scan notes for inaccessible files.
2. Open File analysis and select Folders. Items start largest first. Click a heading to sort, then again to reverse. Names use natural order. Double-click a directory or a map tile to open it. Use Up for the parent folder. On Large files, combine a category and size threshold. Duplicate verification asks separately before hashing and comparing bytes. Expand a group to compare locations. Its total size includes a copy to keep.
3. Right-click to copy, locate or explore related results. Recheck historical paths before use.
4. Save an observation from its results. Select two compatible entries in Scan history and compare. Trends need only a baseline. Use Tasks from any page to inspect progress and cancel a specific job. Dashes indicate unavailable counters.

| Key | Action |
|---|---|
| Ctrl+O | Choose scopes without starting a scan |
| Ctrl+F | Search names or purposes in Categories, or open filters or search for the current view |
| F5 | Refresh capacities, cached views or database queries |
| Ctrl+C | Copy the focused path. Text fields keep standard copy behavior |
| Alt+Left / Alt+Right or mouse side buttons | Back / forward without rescanning |
| F1 | Explain a focused advanced option. Hover for just over a second for the same hint |
| Esc | Close the current interaction |
| Ctrl+, | Open Settings |

## Reports and privacy

Select Export, choose an available result and CSV or JSON, then select a local destination. Confirm before replacing a file. Full paths and volume labels are hidden by default. Hidden semantic exports also omit file, product and module names and free-form descriptions. Names, categories, times and sizes may still identify you. Review before sharing. Reports exclude file contents.

- Filtered folders cover the current level. Filtered large files honor the threshold and row limit. Matching duplicate groups retain all members. Clear the filter option for the entire result. The complete file table includes every file size. Changes use the selected comparison and view.
- CSV uses UTF-8 with a BOM. A metadata row precedes data rows. Blank cells can indicate missing information. Text with a formula prefix gets a leading apostrophe. Import large integer columns as text. JSON schema "1" uses decimal strings for integers and null for missing values. Times are marked as UTC, local or Windows FILETIME. Capacities use bytes.
- Path totals can include several links to one object. Folder totals include descendants. Purpose and format each summarize the same population. Avoid summing across levels or dimensions. Known allocation excludes unmeasured sizes.

## Local data and optional features

DSVM works offline. Regular scans automatically save the last result per scope and analysis type to `%LOCALAPPDATA%\DSVM\results.db`. Names, paths, file IDs, times, statistics and any verification digests are stored locally without encryption. File contents are excluded. See Settings → All settings and help → Privacy & help to check space, disable saving or clear results. Turning saving off keeps previous records. Wait for the save to finish when exiting. A failed save leaves the previous committed result available. Ranked folder summaries are included in local results. Viewing the preview does not reopen file contents.

At startup, DSVM checks the identity of the original drive and folder before reuse. Open a results page to load details. The date identifies an earlier observation. Files and duplicate matches can change. Analyze again for a fresh check. Saved history, quick scan records and automation have their own settings. Moving the program leaves local data in place.

- Optional indexing records metadata locally. Both Quick and Automatic use full scans in this release. Native journal replay is disabled. Records may show as stale. Turning indexing off keeps previous records.
- Use Automation and monitoring for schedules, capacity warnings and optional notifications. Schedules run only while DSVM is running. Enable complete snapshot saving per task to revisit results. Tray behavior and sign-in startup are independent options. Turn off an existing startup link before relocating the program.
- Manage history and indexes separately. Automation, automatic history and persistent indexing start off. Use regular account permissions. Successful live journal reads and extended background operation still require validation.

Project licensed under PolyForm Noncommercial 1.0.0. Commercial use requires authorization. See LICENSE and third_party/sqlite/NOTICE.txt for the SQLite public-domain notice.
