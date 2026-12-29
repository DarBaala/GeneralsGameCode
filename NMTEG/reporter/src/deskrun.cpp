// deskrun.exe - runs a test command on an own hidden desktop and watches the visible "Default" desktop.
//   deskrun.exe [-shot <file.bmp>] [-comment <text>] [-contact <text>] [-enter] [-preview <file>] [-click send|close] [-wait <ms>] [-timeout <ms>] -- <command line>
// -enter: Enter pressed in the contact field. -preview: the text of the view "What will be sent".
// Exit code: the command's exit code; 90 = a window of NMTEGReport/dummy was seen on "Default" (violation),
// 91 = could not create the desktop, 92 = could not start the command, 93 = timeout (process tree killed).
// Writes one line "deskrun: exit=.. default_violations=.. window=.." to stdout.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cstdio>
#pragma comment(lib, "user32")
#pragma comment(lib, "gdi32")
#pragma comment(lib, "advapi32")
typedef std::wstring ws;

static DWORD g_root;   // pid of the started command; its children are found by the job
static HANDLE g_job;
static bool inJob(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!h) return false;
    BOOL in = FALSE; IsProcessInJob(h, g_job, &in); CloseHandle(h); return in != FALSE;
}
static bool isOurImage(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!h) return false;
    wchar_t p[MAX_PATH]; DWORD n = MAX_PATH; bool r = false;
    if (QueryFullProcessImageNameW(h, 0, p, &n)) { ws s(p); for (auto &c : s) c = towlower(c); r = s.find(L"nmtegreport") != ws::npos || s.find(L"\\dummy.exe") != ws::npos; }
    CloseHandle(h); return r;
}
static int g_viol = 0, g_werHidden = 0; static ws g_violText;
static bool isWer(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!h) return false;
    wchar_t p[MAX_PATH]; DWORD n = MAX_PATH; bool r = false;
    if (QueryFullProcessImageNameW(h, 0, p, &n)) { ws s(p); for (auto &c : s) c = towlower(c); r = s.find(L"\\werfault.exe") != ws::npos; }
    CloseHandle(h); return r;
}
static std::vector<HWND> g_base;   // windows on "Default" before the run
static bool consoleClass(HWND w) {
    wchar_t c[128] = L""; GetClassNameW(w, c, 128);
    return !wcscmp(c, L"ConsoleWindowClass") || !wcscmp(c, L"PseudoConsoleWindow") || !wcscmp(c, L"CASCADIA_HOSTING_WINDOW_CLASS");
}
static bool isHostImage(DWORD pid) {   // console hosts / terminal / error reporting: a new visible window of these is a violation
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!h) return false;
    wchar_t p[MAX_PATH]; DWORD n = MAX_PATH; bool r = false;
    if (QueryFullProcessImageNameW(h, 0, p, &n)) { ws s(p); for (auto &c : s) c = towlower(c);
        r = s.find(L"\\windowsterminal.exe") != ws::npos || s.find(L"\\openconsole.exe") != ws::npos || s.find(L"\\conhost.exe") != ws::npos || s.find(L"\\werfault.exe") != ws::npos; }
    CloseHandle(h); return r;
}
static BOOL CALLBACK onBase(HWND w, LPARAM) { g_base.push_back(w); return TRUE; }
static BOOL CALLBACK onDefault(HWND w, LPARAM) {
    DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
    bool isNew = std::find(g_base.begin(), g_base.end(), w) == g_base.end();
    // Windows Error Reporting keeps a hidden window on the interactive desktop for every crash; only a visible one counts
    if (isNew && IsWindowVisible(w) && isHostImage(pid)) { wchar_t c[128] = L""; GetClassNameW(w, c, 128); g_viol++; wchar_t b[200]; swprintf_s(b, L"[new visible host window pid %u class %s] ", pid, c); g_violText += b; return TRUE; }
    if (isNew && isWer(pid)) { if (IsWindowVisible(w)) { g_viol++; g_violText += L"[visible WerFault] "; } else g_werHidden++; return TRUE; }
    if (inJob(pid) || isOurImage(pid) || (isNew && consoleClass(w))) {
        wchar_t c[128] = L""; GetClassNameW(w, c, 128); g_viol++;
        if (g_violText.size() < 400) { wchar_t b[200]; swprintf_s(b, L"[pid %u class %s visible %d] ", pid, c, IsWindowVisible(w) ? 1 : 0); g_violText += b; }
    }
    return TRUE;
}
static HWND g_found;
static BOOL CALLBACK onHidden(HWND w, LPARAM) {
    wchar_t c[128] = L""; GetClassNameW(w, c, 128);
    if (!wcscmp(c, L"NMTEGReport") && IsWindowVisible(w)) { g_found = w; return FALSE; }
    return TRUE;
}
static bool saveBmp(HWND w, const ws &file) {
    RECT r; GetWindowRect(w, &r); int W = r.right - r.left, H = r.bottom - r.top; if (W <= 0 || H <= 0) return false;
    HDC sdc = GetDC(nullptr), dc = CreateCompatibleDC(sdc);
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    void *bits = nullptr; HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); HGDIOBJ o = SelectObject(dc, bm);
    BOOL ok = PrintWindow(w, dc, 2 /*PW_RENDERFULLCONTENT*/);
    if (!ok) ok = PrintWindow(w, dc, 0);
    GdiFlush();
    bool res = false;
    HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (ok && f != INVALID_HANDLE_VALUE) {
        BITMAPFILEHEADER fh = {}; DWORD sz = W * H * 4; fh.bfType = 0x4D42; fh.bfOffBits = sizeof(fh) + sizeof(bi.bmiHeader); fh.bfSize = fh.bfOffBits + sz;
        DWORD wr; WriteFile(f, &fh, sizeof(fh), &wr, nullptr); WriteFile(f, &bi.bmiHeader, sizeof(bi.bmiHeader), &wr, nullptr); WriteFile(f, bits, sz, &wr, nullptr); res = true;
    }
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    SelectObject(dc, o); DeleteObject(bm); DeleteDC(dc); ReleaseDC(nullptr, sdc); return res;
}

static HWND g_preview;
static BOOL CALLBACK onPreview(HWND w, LPARAM) { wchar_t c[128] = L""; GetClassNameW(w, c, 128); if (!wcscmp(c, L"NMTEGPreview")) { g_preview = w; return FALSE; } return TRUE; }
static void writeUtf8(const ws &file, const ws &t) {
    int n = WideCharToMultiByte(CP_UTF8, 0, t.data(), (int)t.size(), nullptr, 0, nullptr, nullptr); std::string s(n, 0); if (n) WideCharToMultiByte(CP_UTF8, 0, t.data(), (int)t.size(), &s[0], n, nullptr, nullptr);
    HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); DWORD w; WriteFile(f, s.data(), (DWORD)s.size(), &w, nullptr); CloseHandle(f);
}
static ws textOf(HWND w) { ws t((size_t)SendMessageW(w, WM_GETTEXTLENGTH, 0, 0) + 1, 0); t.resize((size_t)SendMessageW(w, WM_GETTEXT, t.size(), (LPARAM)&t[0])); return t; }
int wmain(int argc, wchar_t **argv) {
    bool normalPrio = false;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ws shot, comment, click, contact, preview; bool enter = false; DWORD waitMs = 1500, timeout = 120000, killRoot = 0; int at = -1;
    for (int i = 1; i < argc; i++) {
        ws a = argv[i];
        if (a == L"--") { at = i + 1; break; }
        else if (a == L"-shot" && i + 1 < argc) shot = argv[++i];
        else if (a == L"-comment" && i + 1 < argc) comment = argv[++i];
        else if (a == L"-contact" && i + 1 < argc) contact = argv[++i];
        else if (a == L"-enter") enter = true;
        else if (a == L"-preview" && i + 1 < argc) preview = argv[++i];
        else if (a == L"-click" && i + 1 < argc) click = argv[++i];
        else if (a == L"-wait" && i + 1 < argc) waitMs = (DWORD)_wtoi(argv[++i]);
        else if (a == L"-killroot" && i + 1 < argc) killRoot = (DWORD)_wtoi(argv[++i]);
        else if (a == L"-timeout" && i + 1 < argc) timeout = (DWORD)_wtoi(argv[++i]);
        else if (a == L"-normalprio") normalPrio = true;   // measurements: same priority as a played game
    }
    if (at < 0 || at >= argc) { wprintf(L"usage\n"); return 2; }
    // the rest of our own command line after "--" goes unchanged to the command
    ws cl = GetCommandLineW(); size_t p = cl.find(L" -- "); ws cmd = p == ws::npos ? ws() : cl.substr(p + 4);

    wchar_t dname[64]; swprintf_s(dname, L"NMTEGTest_%u", GetCurrentProcessId());
    HDESK hid = CreateDesktopW(dname, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!hid) { wprintf(L"deskrun: CreateDesktop failed %u\n", GetLastError()); return 91; }
    HDESK def = OpenDesktopW(L"Default", 0, FALSE, DESKTOP_READOBJECTS | DESKTOP_ENUMERATE);
    if (!def) { wprintf(L"deskrun: cannot open Default for watching %u\n", GetLastError()); CloseDesktop(hid); return 91; }

    EnumDesktopWindows(def, onBase, 0);
    g_job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {}; li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &li, sizeof(li));

    ws deskFull = ws(L"WinSta0\\") + dname;
    STARTUPINFOW si = {sizeof(si)}; si.lpDesktop = &deskFull[0];
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW | (normalPrio ? NORMAL_PRIORITY_CLASS : BELOW_NORMAL_PRIORITY_CLASS), nullptr, nullptr, &si, &pi)) {
        wprintf(L"deskrun: CreateProcess failed %u\n", GetLastError()); return 92;
    }
    AssignProcessToJobObject(g_job, pi.hProcess); g_root = pi.dwProcessId; ResumeThread(pi.hThread); CloseHandle(pi.hThread);
    wprintf(L"deskrun: pid=%u\n", g_root); fflush(stdout);

    // this thread looks into the hidden desktop (for the screenshot and clicks)
    SetThreadDesktop(hid);
    DWORD t0 = GetTickCount(); bool shotDone = shot.empty(), clicked = click.empty(), killed = false; DWORD seenAt = 0, sendAt = 0, hiddenCheck = 0; int hiddenOk = -1; ws windowInfo = L"none";
    std::vector<std::pair<DWORD, HANDLE>> procs;   // every process of the job, to read the reporter's exit code
    auto track = [&]() {
        BYTE buf[4096]; JOBOBJECT_BASIC_PROCESS_ID_LIST *l = (JOBOBJECT_BASIC_PROCESS_ID_LIST *)buf;
        if (!QueryInformationJobObject(g_job, JobObjectBasicProcessIdList, l, sizeof(buf), nullptr)) return;
        for (DWORD i = 0; i < l->NumberOfProcessIdsInList; i++) {
            DWORD id = (DWORD)l->ProcessIdList[i]; bool have = false; for (auto &x : procs) if (x.first == id) have = true;
            if (!have && isOurImage(id) && id != g_root) { HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id); if (h) procs.push_back({id, h}); }
        }
    };
    for (;;) {
        track();
        EnumDesktopWindows(def, onDefault, 0);
        if (g_viol) { TerminateJobObject(g_job, 90); Sleep(300); break; }   // first violation ends the whole run
        g_found = nullptr; EnumDesktopWindows(hid, onHidden, 0);
        if (g_found) {
            if (!seenAt) { seenAt = GetTickCount(); RECT r; GetWindowRect(g_found, &r); wchar_t b[80]; swprintf_s(b, L"%dx%d", r.right - r.left, r.bottom - r.top); windowInfo = b; }
            if (GetTickCount() - seenAt >= waitMs) {
                if (!comment.empty()) { HWND e = GetDlgItem(g_found, 101); if (e) SendMessageW(e, WM_SETTEXT, 0, (LPARAM)comment.c_str()); comment.clear(); Sleep(200); }
                if (HWND e = GetDlgItem(g_found, 113)) {
                    if (!contact.empty()) { SendMessageW(e, WM_SETTEXT, 0, (LPARAM)contact.c_str()); contact.clear(); Sleep(200); }
                    if (enter) { enter = false; PostMessageW(e, WM_KEYDOWN, VK_RETURN, 0x1C0001); PostMessageW(e, WM_KEYUP, VK_RETURN, 0xC01C0001); Sleep(1500); }
                }
                if (!preview.empty()) {
                    PostMessageW(g_found, WM_COMMAND, 103, 0); g_preview = nullptr;     // ID_PREVIEW
                    for (int k = 0; k < 50 && !g_preview; k++) { Sleep(100); EnumDesktopWindows(hid, onPreview, 0); }
                    Sleep(500); if (g_preview) { writeUtf8(preview, textOf(GetDlgItem(g_preview, 1))); PostMessageW(g_preview, WM_CLOSE, 0, 0); Sleep(300); }
                    preview.clear();
                }
                if (click == L"waitstatus") {   // wait for the final status after Send (not "Sending...")
                    wchar_t st[512] = L""; GetDlgItemTextW(g_found, 106, st, 512); ws t(st);
                    bool done = t.find(L"Отправлено") != ws::npos || t.find(L"Не отправлено") != ws::npos || t.find(L"Sent.") != ws::npos || t.find(L"Not sent") != ws::npos;
                    if (!done && GetTickCount() - sendAt < 45000) { Sleep(100); continue; }
                    Sleep(300); click = L"close";
                }
                if (!shotDone) { shotDone = true; if (!saveBmp(g_found, shot)) wprintf(L"deskrun: PrintWindow failed\n"); }
                if (!clicked) {
                    clicked = true;
                    if (click == L"send") PostMessageW(g_found, WM_COMMAND, 104, 0);         // ID_SEND
                    else if (click == L"close") PostMessageW(g_found, WM_CLOSE, 0, 0);
                    else if (click == L"sendclose") { PostMessageW(g_found, WM_COMMAND, 104, 0); Sleep(700); PostMessageW(g_found, WM_CLOSE, 0, 0); hiddenCheck = GetTickCount(); }
                    else if (click == L"sendshot") { PostMessageW(g_found, WM_COMMAND, 104, 0); shotDone = false; clicked = false; click = L"waitstatus"; sendAt = GetTickCount(); }
                }
            }
        }
        if (hiddenCheck && GetTickCount() - hiddenCheck > 1500 && hiddenOk < 0) {   // after close during send: window must be hidden, process still sending
            g_found = nullptr; EnumDesktopWindows(hid, onHidden, 0); hiddenOk = g_found ? 0 : 1;
        }
        if (killRoot && GetTickCount() - t0 > killRoot) { TerminateProcess(pi.hProcess, 1); killRoot = 0; }   // "hang, then killed" / TerminateProcess cases
        if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
            // the root ended; wait for the rest of the job (the reporter outlives dummy)
            JOBOBJECT_BASIC_ACCOUNTING_INFORMATION ai = {}; QueryInformationJobObject(g_job, JobObjectBasicAccountingInformation, &ai, sizeof(ai), nullptr);
            if (ai.ActiveProcesses == 0) break;
        }
        if (GetTickCount() - t0 > timeout) { TerminateJobObject(g_job, 93); killed = true; Sleep(300); break; }
        Sleep(100);
    }
    EnumDesktopWindows(def, onDefault, 0);
    DWORD code = 0; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hProcess);
    ws rep;
    for (auto &x : procs) { DWORD c = 0; GetExitCodeProcess(x.second, &c); wchar_t b[40]; swprintf_s(b, L"%s%u", rep.empty() ? L"" : L",", c); rep += b; CloseHandle(x.second); }
    wprintf(L"deskrun: exit=%u reporter_exit=%s default_violations=%d window=%s wer_hidden=%d hidden_after_close=%d %s\n", code, rep.empty() ? L"-" : rep.c_str(), g_viol, windowInfo.c_str(), g_werHidden ? 1 : 0, hiddenOk, g_violText.c_str());
    CloseHandle(g_job); CloseDesktop(def); SetThreadDesktop(GetThreadDesktop(GetCurrentThreadId())); CloseDesktop(hid);
    if (g_viol) return 90;
    if (killed) return 93;
    return (int)code;
}
