// Test stand-in for the game: starts the reporter exactly as INTERFACE.md says, writes lastrun_<pid>.txt, then ends in one way.
//   dummy.exe <mode> -userdata <dir\> [-log <file>] [-oldlog <file>] [-end] [-rep <reporter exe> [more reporter args ...]]
//   modes: av dumpav heap cookie stackov abort purecall wait exit1 exitprocess clean clean3 exit0 norecord quick code:<hex>
//   -log: this text becomes the run log of this run; -oldlog: a log of 2020 with the same pid
//   -record: this text (UTF-8 or the code page of Windows) becomes the record at the end; code:C0000017 ends with that exit code
//   -end: sets the event of the normal end, as the game does
//   exit0: code 0, the record says state=running; exit3: the same with code 3; norecord: code 0 and no record; norecord1, norecordav: the same with code 1 and with a crash
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
typedef std::wstring ws;
static ws g_ud;
static void writeLastrun(const char *state, const char *extra) {
    ws dir = g_ud + L"CrashDumps\\"; CreateDirectoryW(g_ud.c_str(), nullptr); CreateDirectoryW(dir.c_str(), nullptr);
    wchar_t p[MAX_PATH]; swprintf_s(p, L"%slastrun_%u.txt", dir.c_str(), GetCurrentProcessId());
    FILE *f = _wfopen(p, L"wb"); if (!f) return;
    fprintf(f, "state=%s\nversion=dummy-1\nstart=now\nmode=skirmish\nmap=Maps\\golden oasis.map\nframe=1234\n%s", state, extra ? extra : "");
    fclose(f);
}
static void writeRunLog(const wchar_t *source, bool old) {
    ws dir = g_ud + L"Logs"; CreateDirectoryW(dir.c_str(), nullptr); SYSTEMTIME t; GetLocalTime(&t); if (old) t.wYear = 2020;
    wchar_t p[MAX_PATH]; swprintf_s(p, L"%s\\run_%04u%02u%02u_%02u%02u%02u_pid%u.txt", dir.c_str(), t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, GetCurrentProcessId());
    HANDLE in = CreateFileW(source, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr), out = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, 0, nullptr);
    static char b[1 << 16]; DWORD n = 0, w = 0; while (ReadFile(in, b, sizeof(b), &n, nullptr) && n) WriteFile(out, b, n, &w, nullptr);
    if (old) { FILETIME f; SystemTimeToFileTime(&t, &f); SetFileTime(out, &f, &f, &f); }
    CloseHandle(in); CloseHandle(out);
}
static void copyRecord(const wchar_t *source) {
    ws dir = g_ud + L"CrashDumps\\"; CreateDirectoryW(dir.c_str(), nullptr); wchar_t p[MAX_PATH]; swprintf_s(p, L"%slastrun_%u.txt", dir.c_str(), GetCurrentProcessId()); CopyFileW(source, p, FALSE);
}
static LONG WINAPI dumpFilter(EXCEPTION_POINTERS *ep) {
    ws dir = g_ud + L"CrashDumps\\"; SYSTEMTIME st; GetLocalTime(&st);
    wchar_t p[MAX_PATH]; swprintf_s(p, L"%sCrashMZ-%04d%02d%02d-%02d%02d%02d-test-pid%u.dmp", dir.c_str(), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, GetCurrentProcessId());
    typedef BOOL(WINAPI * MDW)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
    HMODULE m = LoadLibraryW(L"dbghelp.dll"); MDW f = m ? (MDW)GetProcAddress(m, "MiniDumpWriteDump") : nullptr;
    HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f && h != INVALID_HANDLE_VALUE) { MINIDUMP_EXCEPTION_INFORMATION mi = {GetCurrentThreadId(), ep, FALSE}; f(GetCurrentProcess(), GetCurrentProcessId(), h, MiniDumpNormal, &mi, nullptr, nullptr); }
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    char extra[600]; sprintf_s(extra, "reason=Exception 0xC0000005 at test\nwhere=dummy.cpp:crash\ndump_small=%ls\n", p);
    writeLastrun("fatal", extra);
    return EXCEPTION_CONTINUE_SEARCH;
}
__declspec(noinline) void cookie(const char *src, size_t n) { char buf[16]; memcpy(buf, src, n); printf("%c", buf[3]); }
__declspec(noinline) int recurse(int n) { volatile char big[4096]; big[0] = (char)n; return recurse(n + 1) + big[0]; }
struct Base; void callIt(Base *b);
struct Base { Base() { callIt(this); } virtual void f() = 0; };
void callIt(Base *b) { b->f(); }
struct Derived : Base { void f() override {} };

static bool startReporter(int argc, wchar_t **argv, int at) {
    HANDLE self = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self, SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, TRUE, 0)) return false;
    FILETIME c, e, k, u; GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
    wchar_t me[MAX_PATH]; GetModuleFileNameW(nullptr, me, MAX_PATH);
    ws cmd = L"\"" + ws(argv[at]) + L"\" -watch -handle " + std::to_wstring((ULONG_PTR)self) + L" -pid " + std::to_wstring(GetCurrentProcessId()) +
             L" -ctime " + std::to_wstring(((ULONGLONG)c.dwHighDateTime << 32) | c.dwLowDateTime) + L" -userdata \"" + g_ud.substr(0, g_ud.size() - 1) + L"\" -exe \"" + me + L"\" -ver dummy-1";
    for (int i = at + 1; i < argc; i++) cmd += L" \"" + ws(argv[i]) + L"\"";
    SIZE_T sz = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &sz);
    LPPROC_THREAD_ATTRIBUTE_LIST al = (LPPROC_THREAD_ATTRIBUTE_LIST)HeapAlloc(GetProcessHeap(), 0, sz);
    InitializeProcThreadAttributeList(al, 1, 0, &sz);
    UpdateProcThreadAttribute(al, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &self, sizeof(self), nullptr, nullptr);
    STARTUPINFOEXW si = {}; si.StartupInfo.cb = sizeof(si); si.lpAttributeList = al;
    PROCESS_INFORMATION pi;
    DWORD fl = EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | DETACHED_PROCESS | BELOW_NORMAL_PRIORITY_CLASS;
    BOOL ok = CreateProcessW(argv[at], &cmd[0], nullptr, nullptr, TRUE, fl | CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &si.StartupInfo, &pi);
    if (!ok && GetLastError() == ERROR_ACCESS_DENIED) ok = CreateProcessW(argv[at], &cmd[0], nullptr, nullptr, TRUE, fl, nullptr, nullptr, &si.StartupInfo, &pi);
    if (ok) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    DeleteProcThreadAttributeList(al); HeapFree(GetProcessHeap(), 0, al); CloseHandle(self);
    return ok != 0;
}

static void setEnd() {
    wchar_t n[48]; swprintf_s(n, L"Local\\NMTEGReport_End_%lu", GetCurrentProcessId());
    HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, n); if (e) { SetEvent(e); CloseHandle(e); }
}

int wmain(int argc, wchar_t **argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG);
    if (argc < 2) return 99;
    ws mode = argv[1]; int rep = 0; const wchar_t *log = nullptr, *oldLog = nullptr, *record = nullptr; bool end = false;
    for (int i = 2; i < argc; i++) {
        if (!wcscmp(argv[i], L"-userdata") && i + 1 < argc) g_ud = argv[++i];
        else if (!wcscmp(argv[i], L"-log") && i + 1 < argc) log = argv[++i];
        else if (!wcscmp(argv[i], L"-oldlog") && i + 1 < argc) oldLog = argv[++i];
        else if (!wcscmp(argv[i], L"-record") && i + 1 < argc) record = argv[++i];
        else if (!wcscmp(argv[i], L"-end")) end = true;
        else if (!wcscmp(argv[i], L"-rep") && i + 1 < argc) { rep = i + 1; break; }
    }
    if (!g_ud.empty() && g_ud.back() != L'\\') g_ud += L'\\';
    if (oldLog) writeRunLog(oldLog, true);
    if (log) writeRunLog(log, false);
    if (rep && !startReporter(argc, argv, rep)) return 98;
    if (mode.compare(0, 8, L"norecord") && (record || mode.compare(0, 5, L"code:"))) writeLastrun("running", "replay=\n");
    if (mode == L"quick") { writeLastrun("clean_exit", nullptr); return 0; }
    Sleep(1500);   // the game runs a while
    if (end) setEnd();
    if (record) copyRecord(record);
    if (!mode.compare(0, 5, L"code:")) TerminateProcess(GetCurrentProcess(), wcstoul(argv[1] + 5, nullptr, 16));
    if (mode == L"clean") { writeLastrun("clean_exit", nullptr); return 0; }
    if (mode == L"clean3") { writeLastrun("clean_exit", nullptr); return 3; }
    if (mode == L"exit0" || mode == L"norecord") return 0;
    if (mode == L"exit3") return 3;
    if (mode == L"norecord1") return 1;
    if (mode == L"av" || mode == L"norecordav") { volatile int *p = nullptr; *p = 1; }
    if (mode == L"dumpav") { SetUnhandledExceptionFilter(dumpFilter); volatile int *p = nullptr; *p = 1; }
    if (mode == L"heap") { HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0); HANDLE h = HeapCreate(0, 0, 0); HeapSetInformation(h, HeapEnableTerminationOnCorruption, nullptr, 0);
                           void *p = HeapAlloc(h, 0, 64); HeapFree(h, 0, p); HeapFree(h, 0, p); char *q = (char *)HeapAlloc(h, 0, 64); memset(q - 32, 0x41, 200); HeapFree(h, 0, q); HeapDestroy(h); }
    if (mode == L"cookie") { char src[256]; memset(src, 0x41, sizeof(src)); volatile size_t n = 200; cookie(src, n); }
    if (mode == L"stackov") recurse(0);
    if (mode == L"abort") abort();
    if (mode == L"purecall") { Derived d; }
    if (mode == L"wait") { Sleep(INFINITE); }
    if (mode == L"wait1") { Sleep(1500); volatile int *p = nullptr; *p = 1; }
    if (mode == L"exit1") _exit(1);
    if (mode == L"exitprocess") ExitProcess(7);
    return 50;
}
