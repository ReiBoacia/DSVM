# DSVM · Disk Space Visualization & Management

v1.0.0 for Windows 11 x64. Tested on build 26300. Build 22621 remains an unverified target.

For large results, set a positive row limit in Large files to reduce sorting memory. A zero limit keeps all matches. An unknown allocation is distinct from a measured zero. History comparison stops when snapshot records are inconsistent. Keep the database and its sidecars together for diagnosis. Check integrity in Settings before trying again.

Extract the whole ZIP to a local folder. Keep config, locales and the third-party notice. Run DSVM.exe or use `.\DSVM-CLI.exe --help` in PowerShell. No driver or service is required. Skip the first-run guide or reopen it under Settings → Privacy & help.

## Read the charts

- Windows supplies volume capacity. Details lists disk numbers. Several volumes can share a disk. Media type is an estimate from device properties. Controllers may hide the actual devices.
- Full-volume progress divides observed logical bytes by used bytes sampled at the start. Links, compression and skipped files affect the estimate. It stops at 99% until the task ends. Check the final state. Folder scans and tasks without a reliable reference show counters only.
- The drive bar includes free space. Switch between purpose and format. Colored sections use compatible measured allocation only. The rest of the used space can include files that could not be measured and filesystem overhead. A folder scan cannot explain the entire drive.
- At the top level, a drive shows its own used percentage. Inside the drive, the default share is known unique allocation divided by total drive capacity. Switch to shares of the current folder or compare file sizes. A lower bound (≥) can be incomplete. Unknown sizes are listed separately. The space map divides visible positive weights among tiles. Filtering can change tile areas without changing the denominator for bars.

## Analyze a folder

1. Click Analyze on a drive in Storage overview. It starts immediately. Follow progress or cancel on that card. To narrow the scan, choose locations, review the drives and folders, then start. Capacity comes from Windows. Categories and paths reflect the time of analysis.
2. Open a folder from a drive or the sidebar. Items start largest first. Click a heading to sort, then again to reverse. Names use natural order. Double-click a directory or a map tile to open it. Use Up for the parent folder. On Large files, combine a category and size threshold. Duplicate verification asks separately before hashing and comparing bytes. Expand a group to compare locations. Its total size includes a copy to keep.
3. Right-click to copy, locate or explore related results. Recheck historical paths before use.
4. Save an observation from its results. Select two compatible entries in Scan history and compare. Trends need only a baseline. Use Tasks from any page to inspect progress and cancel a specific job. Dashes indicate unavailable counters.

| Key | Action |
|---|---|
| Ctrl+O | Choose scopes without starting a scan |
| Ctrl+F | Open filters or search in supported lists |
| F5 | Refresh capacities, cached views or database queries |
| Ctrl+C | Copy the focused path. Text fields keep standard copy behavior |
| Alt+Left / Alt+Right or mouse side buttons | Back / forward without rescanning |
| F1 | Explain a focused advanced option. Hover for just over a second for the same hint |
| Esc | Close the current interaction |
| Ctrl+, | Open Settings |

## Reports and privacy

Select Export, choose an available result and CSV or JSON, then select a local destination. Confirm before replacing a file. Full paths and volume labels are hidden by default. Names, categories, times and sizes may still identify you. Review before sharing. Reports exclude file contents.

- Filtered folders cover the current level. Filtered large files honor the threshold and row limit. Matching duplicate groups retain all members. Clear the filter option for the entire result. The complete file table includes every file size. Changes use the selected comparison and view.
- CSV uses UTF-8 with a BOM. A metadata row precedes data rows. Blank cells can indicate missing information. Text with a formula prefix gets a leading apostrophe. Import large integer columns as text. JSON schema "1" uses decimal strings for integers and null for missing values. Times are marked as UTC, local or Windows FILETIME. Capacities use bytes.
- Path totals can include several links to one object. Folder totals include descendants. Purpose and format each summarize the same population. Avoid summing across levels or dimensions. Known allocation excludes unmeasured sizes.

## Local data and optional features

DSVM works offline. The desktop app automatically saves the last result per scope and analysis type to `%LOCALAPPDATA%\DSVM\results.db`. Names, paths, file IDs, times, statistics and any verification digests are stored locally without encryption. File contents are excluded. See Settings → Privacy & help to check space, disable saving or clear results. Turning saving off keeps previous records. Wait for the save to finish when exiting. A failed save leaves the previous committed result available.

At startup, DSVM checks the identity of the original drive and folder before reuse. Open a results page to load details. The date identifies an earlier observation. Files and duplicate matches can change. Analyze again for a fresh check. Saved history, quick scan records and automation have their own settings. Moving the program leaves local data in place.

- Optional indexing records metadata locally. Both Quick and Automatic use full scans in this release. Native journal replay is disabled. Records may show as stale. Turning indexing off keeps previous records.
- Use Automation and monitoring for schedules, capacity warnings and optional notifications. Schedules run only while DSVM is running. Enable complete snapshot saving per task to revisit results. Tray behavior and sign-in startup are independent options. Turn off an existing startup link before relocating the program.
- Manage history and indexes separately. Automation, automatic history and persistent indexing start off. Use regular account permissions. Successful live journal reads and extended background operation still require validation.

Always free. Source available under PolyForm Noncommercial 1.0.0. Commercial use requires authorization. See LICENSE and third_party/sqlite/NOTICE.txt for the SQLite public-domain notice.

### Disk cleanup

1. Analyze **All sources**. Review detected size, known allocation, unknown counts and any partial coverage. Restored reports are for reference only.
2. Close browsers and rescan. Expand an app and select groups or files for estimation. Only some identifiable web cache files with known allocation, one link and no duplicate detection qualify. Selected size counts logical bytes. Estimated savings use known allocation. Review does not change files.
3. Open Windows Storage or Recycle Bin when needed. In Edge, Chrome or Firefox press Ctrl+Shift+Del inside the browser. Check the time range and select only cached files. Deselect history, cookies, logins, passwords and all other data before confirming. The browser determines the scope. DSVM never sends it a file list.
4. DSVM processes zero files. Recovery moves are disabled. A same-volume move would immediately free 0 B. External results and net free-space changes are unverified. Other processes also affect the refreshed totals. Recovery copies from earlier versions remain untouched.

### Space map

Readable mode enlarges small targets and groups excess items. Select **Other small items** to jump to the first matching list entry. Click to select or double-click to inspect or enter. Exact scale uses visible positive bytes. Zero and unknown entries have counts. Disk share uses total capacity of the item's drive. Folder share uses known unique allocation in the current folder. These percentages are independent of visual area.
