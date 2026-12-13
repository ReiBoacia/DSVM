#include "fixture.h"
#include <string.h>

/* A small diagnostic pipe fills with placeholder notices. This keeps the
   real CLI inside its scan until we can signal its private console. */
int fixture_console_cancel(Fixture *f, const wchar_t *exe)
{
    wchar_t *target = fixture_dir(f, f->root, L"target");
    CHECK(target);
    for (int i = 0; i < 100; ++i) {
        wchar_t name[32];
        swprintf(name, 32, L"offline-%03d", i);
        wchar_t *p = fixture_file(f, target, name, 0);
        CHECK(p && SetFileAttributesW(p, FILE_ATTRIBUTE_OFFLINE));
    }
    wchar_t *out = fixture_file(f, f->root, L"stdout.txt", 0);
    CHECK(out);
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    HANDLE reader = NULL, writer = NULL;
    CHECK(CreatePipe(&reader, &writer, &sa, 1024) && SetHandleInformation(reader, HANDLE_FLAG_INHERIT, 0));
    HANDLE capture = CreateFileW(out, GENERIC_WRITE, FILE_SHARE_READ, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(capture != INVALID_HANDLE_VALUE && input != INVALID_HANDLE_VALUE);
    size_t len = wcslen(exe) + wcslen(target) + 32;
    wchar_t *command = malloc(len * sizeof(*command));
    CHECK(command && swprintf(command, len, L"\"%ls\" scan \"%ls\" --top 1", exe, target) > 0);
    STARTUPINFOW si = {0};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = input; si.hStdOutput = capture; si.hStdError = writer;
    PROCESS_INFORMATION pi = {0};
    BOOL launched = CreateProcessW(exe, command, NULL, NULL, TRUE, CREATE_NEW_CONSOLE,
                                   NULL, NULL, &si, &pi);
    free(command);
    CloseHandle(input); CloseHandle(writer); CloseHandle(capture);
    CHECK(launched);
    CloseHandle(pi.hThread);
    ULONGLONG start = GetTickCount64();
    DWORD available = 0;
    while (!available && GetTickCount64() - start < 5000) {
        if (!PeekNamedPipe(reader, NULL, 0, NULL, &available, NULL)) break;
        if (!available) Sleep(5);
    }
    FreeConsole();
    bool attached = AttachConsole(pi.dwProcessId) != 0;
    BOOL sent = available && attached && SetConsoleCtrlHandler(NULL, TRUE) &&
                GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0);
    char data[1024];
    DWORD n = 0, status = 0;
    if (sent) {
        /* Drain stderr without a blocking read so timeout cleanup stays reachable. */
        while (WaitForSingleObject(pi.hProcess, 5) == WAIT_TIMEOUT && GetTickCount64() - start < 10000) {
            if (PeekNamedPipe(reader, NULL, 0, NULL, &available, NULL) && available)
                ReadFile(reader, data, available < sizeof(data) ? available : (DWORD)sizeof(data), &n, NULL);
        }
    }
    if (WaitForSingleObject(pi.hProcess, 0) != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 99);
        WaitForSingleObject(pi.hProcess, 2000);
    }
    GetExitCodeProcess(pi.hProcess, &status);
    CloseHandle(pi.hProcess); CloseHandle(reader);
    if (attached) FreeConsole();
    CHECK(sent && status == 130);
    capture = CreateFileW(out, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(capture != INVALID_HANDLE_VALUE);
    BOOL ok = ReadFile(capture, data, (DWORD)sizeof(data) - 1, &n, NULL);
    CloseHandle(capture);
    CHECK(ok); data[n] = 0;
    CHECK(strstr(data, "state=cancelled") && strstr(data, "allocated_bytes=unknown"));
    return 0;
}
