#include "console.h"
#include "dsvm/automation.h"
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifdef DSVM_SEMANTIC_CLI
int semantic_cli(int,wchar_t **);
#endif
int index_cli(int,wchar_t **);
int cleanup_cli(int,wchar_t **);
int history_cli(int,wchar_t **);
static HANDLE historyCancel;
HANDLE cli_history_cancel(void){return historyCancel;}
static volatile LONG interrupted;
static bool output_failed;
bool cli_output_failed(void){return output_failed;}

static BOOL WINAPI interrupt(DWORD event)
{
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    InterlockedExchange(&interrupted, 1);
    if(historyCancel)SetEvent(historyCancel);
    return TRUE;
}

bool cli_stopped(void)
{
    return InterlockedCompareExchange(&interrupted, 0, 0) != 0;
}

static bool write_text(DWORD stream, const wchar_t *s)
{
    HANDLE h = GetStdHandle(stream);
    DWORD mode, written;
    size_t len = wcslen(s);
    if (!len) return true;
    if (len > INT_MAX) return false;
    if (GetConsoleMode(h, &mode)) {
        while (len) {
            DWORD n = len > 8192 ? 8192 : (DWORD)len;
            if (!WriteConsoleW(h, s, n, &written, NULL) || !written) return false;
            s += written;
            len -= written;
        }
        return true;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, s, (int)len, NULL, 0, NULL, NULL);
    if (!n) return false;
    char *buf = malloc((size_t)n);
    if (!buf) return false;
    bool ok = WideCharToMultiByte(CP_UTF8, 0, s, (int)len, buf, n, NULL, NULL) == n;
    DWORD pos = 0;
    while (ok && pos < (DWORD)n) {
        ok = WriteFile(h, buf + pos, (DWORD)n - pos, &written, NULL) && written;
        if (ok) pos += written;
    }
    free(buf);
    return ok;
}

void print(DWORD stream, const wchar_t *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int len = _vscwprintf(fmt, args);
    va_end(args);
    wchar_t *line = len < 0 ? NULL : malloc(((size_t)len + 1) * sizeof(*line));
    if (!line) { output_failed = true; return; }
    va_start(args, fmt);
    int actual = vswprintf(line, (size_t)len + 1, fmt, args);
    va_end(args);
    if (actual != len || !write_text(stream, line)) output_failed = true;
    free(line);
}

void diagnostic(const wchar_t *path, const wchar_t *operation, DWORD code)
{
    wchar_t *msg = NULL;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                             FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0, (LPWSTR)&msg, 0, NULL);
    while (n && (msg[n - 1] == L'\r' || msg[n - 1] == L'\n')) msg[--n] = 0;
    print(STD_ERROR_HANDLE, L"%ls\t%ls\tcode=%lu\t%ls\n", operation, path, code, msg ? msg : L"");
    if (msg) LocalFree(msg);
}

static void help(DWORD stream)
{
    print(stream, L"DSVM " DSVM_VERSION_W L"\nDisk Space Visualization & Management (DSVM) | 磁盘空间可视化管理工具\nCopyright © 2026 Rei\n"
          L"Index: scan <local-folder> --full|--incremental|--auto [--allow-index] [--db <index.db>] [--days N] [--rules FILE]\n"
          L"       index status [--db <index.db>] | index rebuild <folder> --allow-index | index remove <id> --confirm-remove\n"
          L"       --allow-index stores names, paths, sizes, times, categories and IDs locally. It uses extra disk space.\n"
          L"Usage: DSVM-CLI.exe --help | --version | drives | automation [config-file] | scan <local-directory> [--top N]\n"
          L"  scan <dirs...> --deep [--links] [--top N]\n"
          L"  classify <dirs...> [--by usage|format] [--rules FILE]\n"
          L"  large <dirs...> [--min-size 100MiB] [--metric logical|allocated] [--order asc|desc]\n"
          L"        [--top N] [--usage NAME] [--format NAME] [--ext EXT] [--rules FILE]\n"
          L"  duplicates <dirs...> [--include-empty] [--rules FILE]\n"
#ifdef DSVM_SEMANTIC_CLI
          L"  semantic <folder> [--root <folder>] [--mode basic|smart|deep] [--backend auto|cpu|cuda] [--rows|--paths] [--budget-ms N] [--no-so] [--no-lrm]\n"
          L"      [--metadata-only] [--reuse] [--focus-file <path>|--focus-dir <path>] (focus in deep mode)\n"
          L"      [--no-cache] [--probes N] [--read-mib N] [--max-lrm N]\n"
          L"       basic: rules and bounded checks. smart: more structure and SO. deep: local LRM. --paths includes names.\n"
          L"       JSON summary on stdout. Default mode is basic. Each --root adds one location (64 total).\n"
#endif
          L"  cleanup --help | cleanup detect (--category system|applications | --all-categories) [--dry-run]\n"
          L"  history [--db LOCAL_PATH] list | inspect ID | compare OLD NEW | integrity\n"
          L"  history [--db LOCAL_PATH] save DIR... --confirm-save [--include-partial] [--rules FILE]\n"
          L"Rank includes the root. Default top: 20. Ctrl+C cancels the scan.\n"
          L"Exit: 0 complete, 1 failed, 2 usage, 3 partial, 130 cancelled.\n");
}

static void volume(const DsvmVolume *v, void *context)
{
    const wchar_t *types[] = {L"unknown", L"not-ready", L"removable", L"fixed",
                              L"remote", L"optical", L"RAM"};
    print(STD_OUTPUT_HANDLE, L"%ls\ttype=%ls\taccessible=%ls\tlabel=%ls\tfs=%ls\tguid=%ls\n",
          v->root, v->type <= DRIVE_RAMDISK ? types[v->type] : types[0],
          v->accessible ? L"yes" : L"no", v->info_error ? L"unknown" : v->label,
          *v->filesystem ? v->filesystem : L"unknown", *v->guid ? v->guid : L"unknown");
    if (v->volume_space_known) {
        print(STD_OUTPUT_HANDLE, L"  total=%llu\tfree=%llu\tused=%llu", v->total, v->free, v->used);
        if (v->total) print(STD_OUTPUT_HANDLE, L"\tused_percent=%.2f\n", 100.0 * (double)v->used / (double)v->total);
        else print(STD_OUTPUT_HANDLE, L"\tused_percent=unknown\n");
    } else {
        print(STD_OUTPUT_HANDLE, L"  total=unknown\tused=unknown\tused_percent=unknown");
        if (v->caller_space_known) print(STD_OUTPUT_HANDLE, L"\tfree=%llu\n", v->free);
        else print(STD_OUTPUT_HANDLE, L"\tfree=unknown\n");
    }
    if (v->caller_space_known)
        print(STD_OUTPUT_HANDLE, L"  caller_total=%llu\tcaller_available=%llu\n", v->caller_total, v->caller_available);
    else print(STD_OUTPUT_HANDLE, L"  caller_total=unknown\tcaller_available=unknown\n");
    if (!v->info_error && !v->known_filesystem)
        print(STD_ERROR_HANDLE, L"filesystem outside NTFS/exFAT/FAT32 coverage\t%ls\t%ls\n", v->root, v->filesystem);
    if (v->info_error) diagnostic(v->root, L"volume information", v->info_error);
    if (v->guid_error) diagnostic(v->root, L"volume GUID", v->guid_error);
    if (v->caller_error) diagnostic(v->root, L"caller capacity", v->caller_error);
    if (v->space_error) diagnostic(v->root, L"volume capacity", v->space_error);
    if (v->info_error || v->space_error || v->caller_error || v->guid_error) *(int *)context = 3;
}

static void issue(const wchar_t *path, bool dir, DsvmReason why, DWORD code, void *context)
{
    (void)context;
    if (code) diagnostic(path, dir ? L"directory" : L"file", code);
    else print(STD_ERROR_HANDLE, L"skipped %ls\t%ls\n",
               why == DSVM_REPARSE ? L"reparse point" : L"placeholder", path);
}

typedef struct { bool interactive; ULONGLONG tick; } Display;

static bool progress(const DsvmProgress *p, const wchar_t *path, void *context)
{
    (void)path;
    Display *d = context;
    ULONGLONG now = GetTickCount64();
    if (d->interactive && p->state == DSVM_RUNNING && now - d->tick >= 1000) {
        print(STD_ERROR_HANDLE, L"running files=%llu dirs=%llu bytes=%llu skipped_files=%llu skipped_dirs=%llu\n",
              p->files, p->directories, p->logical_bytes, p->skipped_files, p->skipped_dirs);
        d->tick = now;
    }
    return !InterlockedCompareExchange(&interrupted, 0, 0);
}

static int scan(const wchar_t *target, size_t top)
{
    if (!SetConsoleCtrlHandler(interrupt, TRUE)) {
        diagnostic(target, L"console control", GetLastError());
        return 1;
    }
    DWORD mode;
    Display display = {GetConsoleMode(GetStdHandle(STD_ERROR_HANDLE), &mode) != 0, GetTickCount64()};
    DsvmOptions options = {0};
    options.context = &display;
    options.progress = progress;
    options.issue = issue;
    DsvmResult r;
    DsvmState state = dsvm_scan(target, &options, &r);
    SetConsoleCtrlHandler(interrupt, FALSE);
    const wchar_t *states[] = {L"running", L"complete", L"partial", L"cancelled", L"failed"};
    DsvmProgress *p = &r.progress;
    print(STD_OUTPUT_HANDLE, L"state=%ls files=%llu directories=%llu logical_bytes=%llu skipped_files=%llu skipped_dirs=%llu errors=%llu\n"
          L"allocated_bytes=unknown unattributed_bytes=unknown\n", states[state], p->files,
          p->directories, p->logical_bytes, p->skipped_files, p->skipped_dirs, p->errors);
    const DsvmDirectory **order = NULL;
    DWORD e = dsvm_rank(&r, &order);
    if (e) diagnostic(target, L"ranking", e);
    else {
        print(STD_OUTPUT_HANDLE, L"tree_bytes\tdirect_bytes\tdirectory\n");
        for (size_t i = 0; i < r.count && i < top; ++i)
            print(STD_OUTPUT_HANDLE, L"%llu\t%llu\t%ls\n", order[i]->tree_bytes,
                  order[i]->direct_bytes, order[i]->path);
    }
    if (r.fatal_error) diagnostic(target, L"scan stopped", r.fatal_error);
    free(order);
    dsvm_dispose(&r);
    if (e || state == DSVM_FAILED) return 1;
    return state == DSVM_CANCELLED ? 130 : state == DSVM_PARTIAL ? 3 : 0;
}

bool positive_size(const wchar_t *s, size_t *out)
{
    size_t value = 0;
    for (; *s; ++s) {
        if (*s < L'0' || *s > L'9') return false;
        unsigned digit = (unsigned)(*s - L'0');
        if (value > (SIZE_MAX - digit) / 10) return false;
        value = value * 10 + digit;
    }
    *out = value;
    return value != 0;
}

static int automation_data(const wchar_t *file,wchar_t *config)
{
    if(!file){
        if(hist_default_path(config))return 1;
        wchar_t *leaf=wcsrchr(config,L'\\');
        if(!leaf || leaf-config>32745)return 1;
        memcpy(leaf+1,L"automation.dat",sizeof(L"automation.dat"));file=config;
    }
    AuModel m={0};
    if(!au_load(file,&m)){
        print(STD_ERROR_HANDLE,L"Automation configuration unavailable or invalid\n");return 1;
    }
    const wchar_t *states[]={L"waiting",L"queued",L"running",L"cancelling",L"completed",L"partial",
        L"cancelled",L"failed",L"missed",L"unavailable",L"disabled"};
    const wchar_t *health[]={L"normal",L"warning",L"critical",L"unavailable"};
    print(STD_OUTPUT_HANDLE,L"version=%u tasks=%u volumes=%u records=%u\n",m.h.version,m.h.count,m.h.disks,m.h.records);
    for(unsigned i=0;i<m.h.count;i++){
        AuSpec *t=&m.tasks[i].spec;wchar_t when[32];
        au_stamp(t->flags&AU_ENABLE?t->plan.next:0,when);
        print(STD_OUTPUT_HANDLE,L"id=%llu name=%ls enabled=%u state=%ls last_result=%ls next_local=%ls requested=%ls\n",
            t->id,t->name,t->flags&AU_ENABLE,states[t->state],states[t->result],when,ix_mode(t->flags>>5,false));
    }
    for(unsigned i=0;i<m.h.disks;i++){
        AuMonitor *d=m.volumes+i;
        print(STD_OUTPUT_HANDLE,L"volume=%ls state=%ls notification=%u\n",d->root,
            d->flags&AU_MONITOR?health[d->state]:L"off",d->notice);
    }
    for(unsigned i=0;i<m.h.records;i++){
        AuRecord *r=m.h.log+i;wchar_t when[32];au_stamp(r->at,when);
        print(STD_OUTPUT_HANDLE,L"at=%ls id=%llu state=%ls files=%llu bytes=%llu code=%u snapshot=%lld save_error=%u notification=%u mode=%u reason=%u actual=%ls detail=\"%ls\"\n",
            when,r->id,states[r->state],r->files,r->logical,r->code,r->snapshot,r->save_error,r->notice,r->actual,r->reason,ix_mode(r->actual,false),
            !r->actual && !r->reason?L"not recorded":ix_reason(r->reason,false));
    }
    au_free(&m);return output_failed?1:0;
}

static int automation(const wchar_t *file)
{
    wchar_t *config=file?NULL:calloc(32768,sizeof(*config));
    if(!file && !config)return 1;
    int rc=automation_data(file,config);
    free(config);
    return rc;
}

int wmain(int argc, wchar_t **argv)
{
    int code = 0;
    size_t top = 20;
    if (argc == 2 && !wcscmp(argv[1], L"--help")) help(STD_OUTPUT_HANDLE);
    else if (argc == 2 && !wcscmp(argv[1], L"--version"))
        print(STD_OUTPUT_HANDLE, L"DSVM " DSVM_VERSION_W L"\nCopyright © 2026 Rei\n");
#ifdef DSVM_SEMANTIC_CLI
    else if(argc>=2&&!wcscmp(argv[1],L"semantic")){
        if(!SetConsoleCtrlHandler(interrupt,TRUE))return 1;
        code=semantic_cli(argc,argv);SetConsoleCtrlHandler(interrupt,FALSE);
        if(code==2)help(STD_ERROR_HANDLE);
    }
#endif
    else if ((argc==2 || argc==3) && !wcscmp(argv[1],L"automation"))return automation(argc==3?argv[2]:NULL);
    else if((argc>=2 && !wcscmp(argv[1],L"index")) || (argc>=4 && !wcscmp(argv[1],L"scan") &&
        (!wcscmp(argv[3],L"--full") || !wcscmp(argv[3],L"--incremental") || !wcscmp(argv[3],L"--auto")))){
        historyCancel=CreateEventW(NULL,TRUE,FALSE,NULL);if(!historyCancel)return 1;
        if(!SetConsoleCtrlHandler(interrupt,TRUE)){CloseHandle(historyCancel);return 1;}
        code=index_cli(argc,argv);SetConsoleCtrlHandler(interrupt,FALSE);CloseHandle(historyCancel);historyCancel=NULL;
        if(code==2)help(STD_ERROR_HANDLE);
    }
    else if (argc == 2 && !wcscmp(argv[1], L"drives")) {
        DWORD e = dsvm_volumes(volume, &code);
        if (e) { diagnostic(L"", L"enumeration", e); code = 1; }
    } else if (argc>=2 && !wcscmp(argv[1],L"cleanup")) {
        if(!SetConsoleCtrlHandler(interrupt,TRUE))return 1;
        code=cleanup_cli(argc,argv);SetConsoleCtrlHandler(interrupt,FALSE);
    } else if (argc>=2 && !wcscmp(argv[1],L"history")) {
        if(!SetConsoleCtrlHandler(interrupt,TRUE))return 1;
        historyCancel=CreateEventW(NULL,TRUE,FALSE,NULL);if(!historyCancel)return 1;
        code=history_cli(argc,argv);SetConsoleCtrlHandler(interrupt,FALSE);if(code==2)help(STD_ERROR_HANDLE);
    } else if ((argc == 3 || argc == 5) && !wcscmp(argv[1], L"scan") && *argv[2] &&
               wcsncmp(argv[2], L"--", 2) && (argc == 3 ||
               (!wcscmp(argv[3], L"--top") && positive_size(argv[4], &top)))) {
        code = scan(argv[2], top);
    } else if (argc >= 2 && (!wcscmp(argv[1], L"scan") || !wcscmp(argv[1], L"classify") ||
               !wcscmp(argv[1], L"large") || !wcscmp(argv[1], L"duplicates"))) {
        if (!SetConsoleCtrlHandler(interrupt, TRUE)) return 1;
        code = analysis_cli(argc, argv);
        SetConsoleCtrlHandler(interrupt, FALSE);
        if (code == 2) help(STD_ERROR_HANDLE);
    } else {
        help(STD_ERROR_HANDLE);
        code = 2;
    }
    return output_failed ? 1 : code;
}
