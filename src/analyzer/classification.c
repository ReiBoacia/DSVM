#include "analysis_internal.h"
#include <bcrypt.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef struct {
    wchar_t *name, *pattern;
    unsigned priority;
    bool usage;
} Rule;
struct DsRules {
    Rule *items;
    size_t count, capacity;
};

static bool equal_n(const wchar_t *a, const wchar_t *b, size_t n)
{
    return n <= INT_MAX && CompareStringOrdinal(a, (int)n, b, (int)n, TRUE) == CSTR_EQUAL;
}
bool ds_within(const wchar_t *root, const wchar_t *path, bool fold)
{
    size_t n = wcslen(root);
    if (!n || wcslen(path) < n || !(fold ? equal_n(root, path, n) : !wcsncmp(root, path, n)))
        return false;
    return !path[n] || root[n - 1] == L'\\' || path[n] == L'\\';
}
static DWORD add_rule(DsRules *r, bool usage, unsigned priority, const wchar_t *name, const wchar_t *pattern)
{
    Rule *p = ds_grow(r->items, r->count, &r->capacity, sizeof(*p));
    if (!p)
        return ERROR_OUTOFMEMORY;
    r->items = p;
    Rule *rule = &p[r->count++];
    *rule = (Rule){0};
    rule->priority = priority;
    rule->usage = usage;
    rule->name = ds_join(name, L"");
    if (!rule->name)
        return ERROR_OUTOFMEMORY;
    if (usage)
        return ds_path(pattern, &rule->pattern);
    rule->pattern = ds_join(pattern, L"");
    return rule->pattern ? 0 : ERROR_OUTOFMEMORY;
}
static DWORD defaults(DsRules *r)
{
    const struct {
        const KNOWNFOLDERID *id;
        const wchar_t *name;
        unsigned priority;
    } known[] = {{&FOLDERID_Windows, L"system", 5},
                 {&FOLDERID_ProgramFiles, L"application", 4},
                 {&FOLDERID_ProgramFilesX86, L"application", 4},
                 {&FOLDERID_ProgramData, L"application", 4},
                 {&FOLDERID_LocalAppData, L"application", 4},
                 {&FOLDERID_RoamingAppData, L"application", 4},
                 {&FOLDERID_Profile, L"user", 1},
                 {&FOLDERID_Documents, L"user", 2},
                 {&FOLDERID_Downloads, L"user", 2},
                 {&FOLDERID_Desktop, L"user", 2}};
    for (size_t i = 0; i < sizeof(known) / sizeof(*known); ++i) {
        PWSTR p = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(known[i].id, KF_FLAG_DONT_VERIFY, NULL, &p))) {
            DWORD e = add_rule(r, true, known[i].priority, known[i].name, p);
            CoTaskMemFree(p);
            if (e == ERROR_OUTOFMEMORY)
                return e;
            if (e) {
                free(r->items[r->count - 1].name);
                --r->count;
            }
        }
    }
    wchar_t *temp = calloc(32768, sizeof(*temp));
    if (!temp) return ERROR_OUTOFMEMORY;
    DWORD n = GetTempPathW(32768, temp);
    if (n && n < 32768) {
        DWORD e = add_rule(r, true, 8, L"temporary", temp);
        if (e == ERROR_OUTOFMEMORY) {free(temp); return e;}
        if (e) {
            free(r->items[r->count - 1].name);
            --r->count;
        }
    }
    free(temp);
    return 0;
}
static bool valid_list(const wchar_t *s)
{
    if (!*s)
        return false;
    for (const wchar_t *p = s;;) {
        size_t n = wcscspn(p, L",");
        if (!n || p[0] == L'.' || p[n - 1] == L'.')
            return false;
        for (size_t i = 0; i < n; ++i)
            if (p[i] <= L' ' || wcschr(L":/\\*?<>\"|", p[i]))
                return false;
        if (!p[n])
            return true;
        p += n + 1;
    }
}
static DWORD parse(DsRules *r, wchar_t *s)
{
    wchar_t *fields[5] = {s};
    for (int i = 1; i < 5; ++i) {
        wchar_t *p = wcschr(fields[i - 1], L'|');
        if (!p)
            return ERROR_BAD_FORMAT;
        *p = 0;
        fields[i] = p + 1;
    }
    if (wcschr(fields[4], L'|') || !*fields[3] || !*fields[4])
        return ERROR_BAD_FORMAT;
    for (const wchar_t *p = fields[3]; *p; ++p)
        if (*p < L' ')
            return ERROR_BAD_FORMAT;
    bool enabled = !wcscmp(fields[0], L"on"), usage = !wcscmp(fields[2], L"usage");
    if ((!enabled && wcscmp(fields[0], L"off")) || (!usage && wcscmp(fields[2], L"format")))
        return ERROR_BAD_FORMAT;
    unsigned priority = 0;
    if (!*fields[1])
        return ERROR_BAD_FORMAT;
    for (const wchar_t *p = fields[1]; *p; ++p) {
        if (*p < L'0' || *p > L'9' || priority > 9999)
            return ERROR_BAD_FORMAT;
        priority = priority * 10 + (unsigned)(*p - L'0');
    }
    if (!usage && !valid_list(fields[4]))
        return ERROR_BAD_FORMAT;
    if (!enabled)
        return 0;
    if (!usage)
        return add_rule(r, false, 100 + priority, fields[3], fields[4]);
    DWORD n = ExpandEnvironmentStringsW(fields[4], NULL, 0);
    if (n < 4 || n > 32767)
        return ERROR_INVALID_NAME;
    wchar_t *expanded = calloc(n, sizeof(*expanded));
    if (!expanded)
        return ERROR_OUTOFMEMORY;
    DWORD k = ExpandEnvironmentStringsW(fields[4], expanded, n);
    DWORD e = ERROR_INVALID_NAME;
    if (k >= 4 && k <= n && wcslen(expanded) >= 3 && expanded[1] == L':' &&
        (expanded[2] == L'\\' || expanded[2] == L'/'))
        e = add_rule(r, true, 100 + priority, fields[3], expanded);
    free(expanded);
    return e;
}
static DWORD config(DsRules *r, const wchar_t *filename, size_t *line,BYTE digest[32])
{
    wchar_t *p = NULL;
    DWORD e = ds_path(filename, &p);
    DsGuard g = {0};
    if (!e)
        e = ds_guard_open(p, GENERIC_READ, false, &g);
    free(p);
    char *bytes = NULL;
    wchar_t *buf = NULL;
    LARGE_INTEGER len = {0};
    if (!e && (!g.h || g.h==INVALID_HANDLE_VALUE))e=ERROR_INVALID_HANDLE;
    if (!e && !GetFileSizeEx(g.h, &len))
        e = GetLastError();
    if (!e && (len.QuadPart < 0 || len.QuadPart > 1024 * 1024))
        e = ERROR_FILE_TOO_LARGE;
    if (!e) {
        DWORD n = (DWORD)len.QuadPart, got = 0;
        bytes = malloc((size_t)n + 1);
        buf = calloc((size_t)n + 2, sizeof(*buf));
        if (!bytes || !buf)
            e = ERROR_OUTOFMEMORY;
        else if (!ReadFile(g.h, bytes, n, &got, NULL) || got != n)
            e = ERROR_READ_FAULT;
        else if (memchr(bytes, 0, n))
            e = ERROR_BAD_FORMAT;
        else if (n && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, (int)n, buf, (int)n + 1))
            e = GetLastError();
    }
    if (!e) {
        BCRYPT_ALG_HANDLE provider=NULL;
        NTSTATUS status=BCryptOpenAlgorithmProvider(&provider,BCRYPT_SHA256_ALGORITHM,NULL,0);
        BCRYPT_HASH_HANDLE hash=NULL;
        if(status>=0)status=BCryptCreateHash(provider,&hash,NULL,0,NULL,0,0);
        if(status>=0)status=BCryptHashData(hash,(PUCHAR)bytes,(ULONG)len.QuadPart,0);
        if(status>=0)status=BCryptFinishHash(hash,digest,32,0);
        if(hash)BCryptDestroyHash(hash);
        if(provider) BCryptCloseAlgorithmProvider(provider,0);
        if(status<0)e=ERROR_INVALID_DATA;
        wchar_t *s = buf + (*buf == 0xfeff);
        while (*s && !e) {
            ++*line;
            wchar_t *next = wcschr(s, L'\n');
            if (next)
                *next++ = 0;
            size_t n = wcslen(s);
            if (n && s[n - 1] == L'\r')
                s[--n] = 0;
            if (n && *s != L'#')
                e = parse(r, s);
            if (!next)
                break;
            s = next;
        }
    }
    free(buf);
    free(bytes);
    ds_guard_close(&g);
    return e;
}
DWORD ds_rules_load(const wchar_t *file, DsRules **out, size_t *line,BYTE digest[32])
{
    *out = calloc(1, sizeof(**out));
    if (!*out)
        return ERROR_OUTOFMEMORY;
    DWORD e = defaults(*out);
    return !e && file ? config(*out, file, line,digest) : e;
}
void ds_rules_free(DsRules *r)
{
    if (!r)
        return;
    for (size_t i = 0; i < r->count; ++i) {
        free(r->items[i].name);
        free(r->items[i].pattern);
    }
    free(r->items);
    free(r);
}
static bool suffix_list(const wchar_t *name, const wchar_t *list)
{
    size_t len = wcslen(name);
    for (const wchar_t *p = list; *p;) {
        size_t n = wcscspn(p, L",");
        if (len > n + 1 && name[len - n - 1] == L'.' && equal_n(name + len - n, p, n))
            return true;
        p += n;
        if (*p)
            ++p;
    }
    return false;
}
const wchar_t *ds_class(const DsRules *r, const DsvmFile *f, bool usage)
{
    static const struct {
        const wchar_t *name, *ext;
    } formats[] = {{L"document", L"pdf,txt,rtf,doc,docx,xls,xlsx,ppt,pptx,odt,epub,csv,md"},
                   {L"image", L"jpg,jpeg,png,gif,webp,bmp,heic,tif,tiff,svg"},
                   {L"audio", L"mp3,wav,aac,flac,ogg,m4a"},
                   {L"video", L"mp4,mkv,mov,avi,webm"},
                   {L"archive", L"zip,7z,rar,tar,gz,xz,bz2,zst,tar.gz"},
                   {L"executable", L"exe,dll,sys,msi"},
                   {L"development", L"c,h,cpp,hpp,cs,js,ts,py,rs,go,cmake,json,xml"},
                   {L"ai-model", L"safetensors,gguf,onnx,ckpt,pt,pth"},
                   {L"3d-asset", L"blend,fbx,obj,glb,gltf,usd,usda,usdc,usdz"},
                   {L"disk-image", L"iso,vhd,vhdx,vmdk,img,qcow2"},
                   {L"font", L"ttf,otf,woff,woff2"},
                   {L"game-resource", L"pak,vpk,uasset,umap,unitypackage"}};
    const wchar_t *name = L"unknown";
    unsigned best = 0;
    if (usage && wcslen(f->path) >= 7 && ds_within(L"$Recycle.Bin", f->path + 7, true)) {
        name = L"recycle-bin";
        best = 9;
    }
    for (size_t i = 0; i < r->count; ++i) {
        const Rule *rule = &r->items[i];
        if (rule->usage != usage || rule->priority <= best)
            continue;
        if (usage ? ds_within(rule->pattern, f->path, true) : suffix_list(f->name, rule->pattern)) {
            best = rule->priority;
            name = rule->name;
        }
    }
    if (!usage && !best) {
        for (size_t i = 0; i < sizeof(formats) / sizeof(*formats); ++i)
            if (suffix_list(f->name, formats[i].ext))
                return formats[i].name;
    }
    return name;
}
