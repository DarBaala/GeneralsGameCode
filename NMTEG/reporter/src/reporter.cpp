// NMTEGReport.exe - crash reporter for the game (Win32 x64, no extra libraries).
// Watches the game process; after an abnormal end writes a report folder + zip in <user data>\CrashDumps and asks the
// player whether to send it. Nothing leaves the computer without the press on "Send". See INTERFACE.md.
//
//   NMTEGReport.exe -watch -handle <H> -pid <PID> -ctime <T> -userdata "<dir\>" -exe "<game exe>" -ver "<version>"
//   NMTEGReport.exe [-userdata "<dir\>"] -launch "<game exe>" [game arguments ...]
//   -noui: write the report, no window.  -lang ru|en.
//   Test build only (NMTEG_TEST): the window only on an own hidden desktop (exit 40 on "Default"), no Explorer,
//   no clipboard; -show <report dir>, -dpi N, -handtest <file>, -sendtest, -url http://127.0.0.1:..., -simdiskfull 1|2.
//   -cleanlog <file> <out> [cut] cleans a run log and ends, -work WxH plays a screen with that much room,
//   -clip <file> writes the size after every layout and the controls that do not fit. Its fallback folders are "local" and "temp" next to its exe, never the ones of the player, where real reports lie.
//   Release: one report window at a time on the PC; another crash while it is open or within 2 minutes -> report written quietly.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <winhttp.h>
#include <winevt.h>
#include <wincrypt.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <functional>
#include "../../../Core/GameEngine/Include/Common/DisplayCards.h"

#pragma comment(lib, "user32")
#pragma comment(lib, "gdi32")
#pragma comment(lib, "shell32")
#pragma comment(lib, "shlwapi")
#pragma comment(lib, "advapi32")
#pragma comment(lib, "winhttp")
#pragma comment(lib, "wevtapi")
#pragma comment(lib, "comctl32")
#pragma comment(lib, "ole32")

typedef std::wstring ws;
typedef std::string bs;

static const wchar_t *CONTACT = L"t.me/nmteg";
static const size_t MAX_ZIP = 5 * 1024 * 1024;
static bool g_ru = true;
static ws g_url;                // where reports go; empty: only by hand
static int g_simDiskFull = 0;   // test build: 1 = the CrashDumps folder cannot be written, 2 = nothing can be written

static const wchar_t *T(const wchar_t *ru, const wchar_t *en) { return g_ru ? ru : en; }
#ifdef NMTEG_TRACE
static void STEP(const char *s) { FILE *f = nullptr; fopen_s(&f, "trace.txt", "a"); if (f) { fprintf(f, "%s\n", s); fclose(f); } }
#else
#define STEP(x)
#endif

// ---------------------------------------------------------------------------------------------------------------- text
static ws widen(const bs &s) {
    if (s.empty()) return ws();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    ws w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w;
}
static bs narrow(const ws &w) {
    if (w.empty()) return bs();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    bs s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s;
}
static ws fmt(const wchar_t *f, ...) {
    wchar_t buf[2048]; va_list a; va_start(a, f); _vsnwprintf_s(buf, _countof(buf), _TRUNCATE, f, a); va_end(a); return buf;
}
static ws lower(ws s) { CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static ws upper(ws s) { CharUpperBuffW(&s[0], (DWORD)s.size()); return s; }
static void replaceAllI(ws &s, const ws &what, const ws &with) {
    if (what.size() < 2) return;
    ws ls = lower(s), lw = lower(what); size_t p = 0; ws out; size_t last = 0;
    while ((p = ls.find(lw, p)) != ws::npos) { out += s.substr(last, p - last) + with; p += lw.size(); last = p; }
    if (last == 0 && out.empty()) return;
    out += s.substr(last); s = out;
}
static ws trim(const ws &s) {
    size_t a = s.find_first_not_of(L" \t\r\n"), b = s.find_last_not_of(L" \t\r\n");
    return a == ws::npos ? ws() : s.substr(a, b - a + 1);
}
static ws baseName(const ws &p) { size_t k = p.find_last_of(L"\\/"); return k == ws::npos ? p : p.substr(k + 1); }
static ws dirName(const ws &p) { size_t k = p.find_last_of(L"\\/"); return k == ws::npos ? ws() : p.substr(0, k + 1); }
static ws addSlash(ws p) { if (!p.empty() && p.back() != L'\\' && p.back() != L'/') p += L'\\'; return p; }

// ------------------------------------------------------------------------------------------------------------- privacy
static ws g_user, g_pc, g_pcDns, g_profile;
static std::vector<ws> g_docs;      // the documents and the folder of the game: they may lie in another profile or in the OneDrive of a company
static std::vector<ws> g_people;    // every name of the player to hide, the longest first: one may be the beginning of another
// The folder of the profile often has another name than the user (Microsoft accounts: five letters).
static void collectNames() {
    g_people.clear();
    auto add = [](const ws &n) { if (n.empty() || lower(n) == L"public") return; for (auto &x : g_people) if (lower(x) == lower(n)) return; g_people.push_back(n); };
    add(g_user); add(baseName(g_profile));
    for (const ws &d : g_docs) for (const wchar_t *key : {L"\\users\\", L"\\onedrive - "}) {
        size_t p = lower(d).find(key); if (p == ws::npos) continue;
        p += wcslen(key); const size_t e = d.find(L'\\', p); if (e != ws::npos) add(d.substr(p, e - p));
    }
    std::stable_sort(g_people.begin(), g_people.end(), [](const ws &a, const ws &b) { return a.size() > b.size(); });
}
static void initPrivacy() {
    wchar_t b[512]; DWORD n = 512;
    if (GetUserNameW(b, &n)) g_user = b;
    n = 512; if (GetComputerNameW(b, &n)) g_pc = b;
    n = 512; if (GetComputerNameExW(ComputerNameDnsFullyQualified, b, &n)) g_pcDns = b;
    n = GetEnvironmentVariableW(L"USERPROFILE", b, 512); if (n && n < 512) g_profile = b;
    PWSTR docs = nullptr; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs))) { g_docs.push_back(ws(docs) + L"\\"); CoTaskMemFree(docs); }
    collectNames();
}
static bool isIpChar(wchar_t c) { return (c >= L'0' && c <= L'9') || c == L'.'; }
static ws stripIPs(const ws &s) {   // a.b.c.d with every part 0..255 -> x.x.x.x
    ws out; size_t i = 0;
    while (i < s.size()) {
        if (s[i] >= L'0' && s[i] <= L'9' && (i == 0 || !isIpChar(s[i - 1]))) {
            size_t j = i; int parts = 0; bool ok = true; int v = -1; int digits = 0;
            while (j < s.size() && isIpChar(s[j])) {
                if (s[j] == L'.') { if (v < 0 || v > 255) ok = false; parts++; v = -1; digits = 0; }
                else { v = (v < 0 ? 0 : v) * 10 + (s[j] - L'0'); if (++digits > 3) ok = false; }
                j++;
            }
            if (v < 0 && parts == 4 && j > i + 1 && s[j - 2] != L'.') j--;    // "... 10.0.0.1." the full stop of a sentence
            else if (v < 0 || v > 255) ok = false; else parts++;
            if (ok && parts == 4) { out += L"x.x.x.x"; i = j; continue; }
            out += s.substr(i, j - i); i = j; continue;
        }
        out += s[i++];
    }
    return out;
}
// A name of one or two letters stands inside many ordinary words, and a word with a hole in it would tell the name: it is
// replaced only as a whole word, which a part of a path is too. The letter of a drive stays.
static bool isWordChar(wchar_t c) { return c == L'_' || IsCharAlphaNumericW(c); }
static void hideName(ws &s, const ws &name, const ws &with, size_t letters) {
    if (name.empty()) return;
    if (letters > 2) { replaceAllI(s, name, with); return; }
    const ws ls = lower(s), ln = lower(name); ws out; size_t last = 0, p = 0;
    while ((p = ls.find(ln, p)) != ws::npos) {
        const size_t e = p + ln.size();
        if ((p > 0 && isWordChar(s[p - 1])) || (e < s.size() && isWordChar(s[e])) || (name.size() == 1 && e + 1 < s.size() && s[e] == L':' && (s[e + 1] == L'\\' || s[e + 1] == L'/'))) { p++; continue; }
        out += s.substr(last, p - last) + with; last = p = e;
    }
    s = out + s.substr(last);
}
static ws privacy(ws s, bool ips) {
    static const wchar_t *const MARKS[3] = {L"\uE0F1", L"\uE0F2", L"\uE0F3"};    // until the end, so no name is found inside "%USERPROFILE%"
    hideName(s, g_profile, MARKS[0], baseName(g_profile).size());
    hideName(s, g_pcDns, MARKS[2], g_pcDns.size());
    for (const ws &n : g_people) hideName(s, n, MARKS[1], n.size());
    hideName(s, g_pc, MARKS[2], g_pc.size());
    if (s.find_first_of(L"\uE0F1\uE0F2\uE0F3") != ws::npos) {
        ws o; for (wchar_t c : s) { if (c == *MARKS[0]) o += L"%USERPROFILE%"; else if (c == *MARKS[1]) o += L"<USER>"; else if (c == *MARKS[2]) o += L"<PC>"; else o += c; }
        s = o;
    }
    return ips ? stripIPs(s) : s;
}
// Same length replacement of the user and computer name in a binary (minidump copy), any case: UTF-16, ASCII, the code page of Windows, UTF-8.
// Two letters only as a whole string or a part of a path, one letter only as a part of a path or a value: more would destroy numbers.
static int blankNameInBytes(std::vector<BYTE> &d, const ws &name) {
    if (name.empty()) return 0;
    int cnt = 0; const size_t n = name.size(); const ws forms[3] = {name, lower(name), upper(name)};
    auto blank = [&](const std::vector<std::vector<BYTE>> &same, size_t unit) {     // the same place of the name in small and in capital letters
        const size_t L = same[0].size();
        auto edge = [&](size_t i, bool before) {
            if (i + unit > d.size()) return true;
            const unsigned c = unit == 2 ? d[i] | d[i + 1] << 8 : d[i];
            return c == '\\' || c == '/' || (before && c == '=') || (c == 0 && (n == 2 || !before));
        };
        for (size_t i = 0; i + L <= d.size(); i++) {
            bool hit = true;
            for (size_t k = 0; k < L && hit; k++) { hit = false; for (auto &f : same) if (d[i + k] == f[k]) hit = true; }
            if (!hit || (n < 3 && !((i < unit ? n == 2 : edge(i - unit, true)) && edge(i + L, false)))) continue;
            for (size_t k = 0; k < L; k++) d[i + k] = unit == 2 && k % 2 ? 0 : 'X';
            cnt++; i += L - 1;
        }
    };
    std::vector<std::vector<BYTE>> wide;
    for (auto &f : forms) if (f.size() == n) wide.push_back(std::vector<BYTE>((const BYTE *)f.data(), (const BYTE *)(f.data() + n)));
    blank(wide, 2);
    std::vector<std::vector<BYTE>> done;
    for (UINT page : {(UINT)CP_ACP, (UINT)CP_UTF8}) {
        std::vector<std::vector<BYTE>> same;
        for (auto &f : forms) {
            BYTE b[1024]; BOOL lost = FALSE; const int len = WideCharToMultiByte(page, page == CP_ACP ? WC_NO_BEST_FIT_CHARS : 0, f.data(), (int)f.size(), (LPSTR)b, sizeof(b), nullptr, page == CP_ACP ? &lost : nullptr);
            if (len > 0 && !lost && (same.empty() || same[0].size() == (size_t)len)) same.push_back(std::vector<BYTE>(b, b + len));
        }
        if (!same.empty() && same != done) blank(same, 1);
        done = same;
    }
    return cnt;
}

// --------------------------------------------------------------------------------------------------------------- files
static bool readFile(const ws &p, std::vector<BYTE> &d, size_t maxBytes = (size_t)-1) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz; GetFileSizeEx(h, &sz);
    size_t n = (size_t)std::min<ULONGLONG>((ULONGLONG)sz.QuadPart, (ULONGLONG)maxBytes);
    d.resize(n); DWORD got = 0; bool ok = n == 0 || (ReadFile(h, d.data(), (DWORD)n, &got, nullptr) && got == n);
    CloseHandle(h); return ok;
}
static bool writeFile(const ws &p, const void *data, size_t n) {
#ifdef NMTEG_TEST
    if (g_simDiskFull == 2 || (g_simDiskFull == 1 && lower(p).find(L"\\crashdumps\\") != ws::npos)) { SetLastError(ERROR_DISK_FULL); return false; }
#endif
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD w = 0; bool ok = n == 0 || (WriteFile(h, data, (DWORD)n, &w, nullptr) && w == n);
    CloseHandle(h); if (!ok) DeleteFileW(p.c_str()); return ok;
}
static bool writeText(const ws &p, const ws &t) { bs s = "\xEF\xBB\xBF" + narrow(t); return writeFile(p, s.data(), s.size()); }
static bool fileExists(const ws &p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static ULONGLONG fileSize(const ws &p) { WIN32_FILE_ATTRIBUTE_DATA a; if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a)) return 0; return ((ULONGLONG)a.nFileSizeHigh << 32) | a.nFileSizeLow; }
static ULONGLONG fileTime(const ws &p) { WIN32_FILE_ATTRIBUTE_DATA a; if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a)) return 0; return ((ULONGLONG)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime; }
static bool makeDirs(const ws &p) { int r = SHCreateDirectoryExW(nullptr, p.c_str(), nullptr); return r == ERROR_SUCCESS || r == ERROR_ALREADY_EXISTS || r == ERROR_FILE_EXISTS; }
// %LOCALAPPDATA%\NMTEGReport and %TEMP%\NMTEGReport: for reports when CrashDumps cannot be written, and the time of the last window
static ws fallbackDir(bool temp) {
    wchar_t b[MAX_PATH] = L"";
#ifdef NMTEG_TEST
    GetModuleFileNameW(nullptr, b, MAX_PATH); return dirName(b) + (temp ? L"temp\\" : L"local\\");
#else
    if (temp) return GetTempPathW(MAX_PATH, b) ? addSlash(b) + L"NMTEGReport\\" : ws();
    PWSTR la = nullptr; ws r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &la))) { r = addSlash(la) + L"NMTEGReport\\"; CoTaskMemFree(la); }
    return r;
#endif
}
static ws sizeText(ULONGLONG b) { return b >= 1048576 ? fmt(L"%.1f MB", b / 1048576.0) : fmt(L"%.0f KB", b / 1024.0 + 0.5); }

// ------------------------------------------------------------------------------------------------------------- hashing
static ws md5File(const ws &p) {
    std::vector<BYTE> d; if (!readFile(p, d)) return L"?";
    HCRYPTPROV prov = 0; HCRYPTHASH h = 0; ws out = L"?";
    if (CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT) && CryptCreateHash(prov, CALG_MD5, 0, 0, &h)) {
        CryptHashData(h, d.data(), (DWORD)d.size(), 0);
        BYTE r[16]; DWORD n = 16;
        if (CryptGetHashParam(h, HP_HASHVAL, r, &n, 0)) { out.clear(); for (int i = 0; i < 16; i++) out += fmt(L"%02x", r[i]); }
    }
    if (h) CryptDestroyHash(h); if (prov) CryptReleaseContext(prov, 0);
    return out;
}
static DWORD crcTable[256];
static DWORD crc32(const BYTE *p, size_t n) {
    if (!crcTable[1]) for (DWORD i = 0; i < 256; i++) { DWORD c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >> 1) : c >> 1; crcTable[i] = c; }
    DWORD c = 0xFFFFFFFF; for (size_t i = 0; i < n; i++) c = crcTable[(c ^ p[i]) & 0xFF] ^ (c >> 8); return c ^ 0xFFFFFFFF;
}
// zip without compression (stored), names in UTF-8
static bool makeZip(const ws &zipPath, const std::vector<std::pair<ws, ws>> &files, size_t *outSize) {
    std::vector<BYTE> z, cd; WORD cnt = 0;
    SYSTEMTIME st; GetLocalTime(&st);
    WORD dt = (WORD)(((st.wYear - 1980) << 9) | (st.wMonth << 5) | st.wDay), tm = (WORD)((st.wHour << 11) | (st.wMinute << 5) | (st.wSecond / 2));
    auto put16 = [](std::vector<BYTE> &v, WORD x) { v.push_back((BYTE)x); v.push_back((BYTE)(x >> 8)); };
    auto put32 = [](std::vector<BYTE> &v, DWORD x) { for (int i = 0; i < 4; i++) v.push_back((BYTE)(x >> (8 * i))); };
    for (auto &f : files) {
        std::vector<BYTE> d; if (!readFile(f.second, d)) continue;
        bs name = narrow(f.first); DWORD c = crc32(d.data(), d.size()); DWORD off = (DWORD)z.size();
        put32(z, 0x04034b50); put16(z, 10); put16(z, 0x0800); put16(z, 0); put16(z, tm); put16(z, dt); put32(z, c);
        put32(z, (DWORD)d.size()); put32(z, (DWORD)d.size()); put16(z, (WORD)name.size()); put16(z, 0);
        z.insert(z.end(), name.begin(), name.end()); z.insert(z.end(), d.begin(), d.end());
        put32(cd, 0x02014b50); put16(cd, 20); put16(cd, 10); put16(cd, 0x0800); put16(cd, 0); put16(cd, tm); put16(cd, dt); put32(cd, c);
        put32(cd, (DWORD)d.size()); put32(cd, (DWORD)d.size()); put16(cd, (WORD)name.size()); put16(cd, 0); put16(cd, 0); put16(cd, 0); put16(cd, 0);
        put32(cd, 0); put32(cd, off); cd.insert(cd.end(), name.begin(), name.end()); cnt++;
    }
    DWORD cdOff = (DWORD)z.size(); z.insert(z.end(), cd.begin(), cd.end());
    put32(z, 0x06054b50); put16(z, 0); put16(z, 0); put16(z, cnt); put16(z, cnt); put32(z, (DWORD)cd.size()); put32(z, cdOff); put16(z, 0);
    if (outSize) *outSize = z.size();
    return writeFile(zipPath, z.data(), z.size());
}

// -------------------------------------------------------------------------------------------------------- system info
static ws regStr(HKEY root, const wchar_t *key, const wchar_t *val) {
    wchar_t b[512]; DWORD n = sizeof(b);
    if (RegGetValueW(root, key, val, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, b, &n) == ERROR_SUCCESS) return trim(b);
    return ws();
}
static DWORD regDword(HKEY root, const wchar_t *key, const wchar_t *val) {
    DWORD v = 0, n = sizeof(v); RegGetValueW(root, key, val, RRF_RT_REG_DWORD, nullptr, &v, &n); return v;
}
static ws windowsText() {
    const wchar_t *k = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    ws prod = regStr(HKEY_LOCAL_MACHINE, k, L"ProductName"), disp = regStr(HKEY_LOCAL_MACHINE, k, L"DisplayVersion"), build = regStr(HKEY_LOCAL_MACHINE, k, L"CurrentBuild");
    DWORD ubr = regDword(HKEY_LOCAL_MACHINE, k, L"UBR");
    if (_wtoi(build.c_str()) >= 22000) { size_t p = prod.find(L"Windows 10"); if (p != ws::npos) prod.replace(p, 10, L"Windows 11"); }
    return fmt(L"%s %s, build %s.%u", prod.c_str(), disp.c_str(), build.c_str(), ubr);
}
static ws cpuText() {
    SYSTEM_INFO si; GetNativeSystemInfo(&si);
    return fmt(L"%s, %u logical processors", regStr(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString").c_str(), si.dwNumberOfProcessors);
}
// The registry keeps the drivers of cards that are switched off or gone, so each one gets its state from the Device Manager.
static ws cardState(const std::vector<DisplayCards::Card> &cards, const ws &key) {
    for (const DisplayCards::Card &c : cards) if (_wcsicmp(c.driverKey.c_str(), key.c_str()) == 0) switch (c.state) {
        case DisplayCards::WORKING: return T(L"работает", L"works");
        case DisplayCards::SWITCHED_OFF: return T(L"выключена в Диспетчере устройств", L"switched off in the Device Manager");
        case DisplayCards::NOT_PRESENT: return T(L"сейчас не подключена", L"not present now");
        default: return fmt(T(L"неисправна, код %lu", L"has a fault, code %lu"), c.problem);
    }
    return T(L"не на шине PCI или удалена", L"not on the PCI bus or removed");
}
static ws gpuText() {
    const std::vector<DisplayCards::Card> cards = DisplayCards::read();
    ws out; const ws cls = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\";
    for (int i = 0; i < 16; i++) {
        ws k = cls + fmt(L"%04d", i);
        ws desc = regStr(HKEY_LOCAL_MACHINE, k.c_str(), L"DriverDesc"); if (desc.empty()) continue;
        ws ver = regStr(HKEY_LOCAL_MACHINE, k.c_str(), L"DriverVersion"), date = regStr(HKEY_LOCAL_MACHINE, k.c_str(), L"DriverDate");
        ULONGLONG mem = 0; DWORD n = sizeof(mem);
        RegGetValueW(HKEY_LOCAL_MACHINE, k.c_str(), L"HardwareInformation.qwMemorySize", RRF_RT_QWORD, nullptr, &mem, &n);
        out += fmt(L"  %s, driver %s (%s)%s: %s\r\n", desc.c_str(), ver.c_str(), date.c_str(), mem ? fmt(L", %llu MB", mem / 1048576).c_str() : L"",
            cardState(cards, fmt(L"{4d36e968-e325-11ce-bfc1-08002be10318}\\%04d", i)).c_str());
    }
    for (const DisplayCards::Card &c : cards) if (c.driverKey.empty())  // no driver, so it is not in the list above
        out += fmt(L"  %s: %s\r\n", c.name.c_str(), c.state == DisplayCards::NOT_PRESENT ? T(L"без драйвера, сейчас не подключена", L"no driver, not present now") : fmt(T(L"без драйвера, код %lu", L"no driver, code %lu"), c.problem).c_str());
    return out.empty() ? L"  ?\r\n" : out;
}
static ws timeText(const FILETIME &utc) {
    FILETIME lt; SYSTEMTIME st; FileTimeToLocalFileTime(&utc, &lt); FileTimeToSystemTime(&lt, &st);
    return fmt(L"%04d-%02d-%02d %02d:%02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
}
static ULONGLONG ft64(const FILETIME &f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; }
static FILETIME ftOf(ULONGLONG v) { FILETIME f; f.dwLowDateTime = (DWORD)v; f.dwHighDateTime = (DWORD)(v >> 32); return f; }

struct CodeName { DWORD code; const wchar_t *ru, *en; };
static const CodeName CODES[] = {
    {0, L"Игра закрылась без отметки о нормальном выходе", L"The game closed without its normal exit mark"},
    {1, L"Игра завершилась с ошибкой или была закрыта извне (например, Диспетчером задач)", L"The game ended with an error or was closed from outside (for example by Task Manager)"},
    {3, L"Игра аварийно остановила себя (abort)", L"The game stopped itself (abort)"},
    {0xC0000005, L"Ошибка доступа к памяти", L"Memory access error"},
    {0xC0000374, L"Повреждение памяти (куча)", L"Memory corruption (heap)"},
    {0xC0000409, L"Аварийная остановка: защита стека, abort или чистый виртуальный вызов", L"Emergency stop: stack protection, abort or pure virtual call"},
    {0xC00000FD, L"Переполнение стека", L"Stack overflow"},
    {0xC000001D, L"Недопустимая инструкция процессора", L"Illegal processor instruction"},
    {0xC0000094, L"Деление на ноль", L"Division by zero"},
    {0xC0000017, L"Не хватило памяти", L"Out of memory"},
    {0xC0000420, L"Сработала внутренняя проверка", L"Internal check failed"},
    {0x80000003, L"Точка останова", L"Breakpoint"},
    {0xC0000135, L"Не найдена нужная DLL", L"A needed DLL was not found"},
    {0xC0000142, L"Ошибка запуска DLL", L"DLL start-up failed"},
    {0xC000013A, L"Прервано (Ctrl+C)", L"Interrupted (Ctrl+C)"},
    {0xE06D7363, L"Необработанное исключение C++", L"Unhandled C++ exception"},
    {0x40010004, L"Завершено отладчиком или извне", L"Ended by a debugger or from outside"},
    {0xC0000602, L"Аварийная остановка (fail fast)", L"Emergency stop (fail fast)"},
};
static ws codeName(DWORD c) {   // plain words only; the code is shown separately
    for (auto &x : CODES) if (x.code == c) return T(x.ru, x.en);
    return (c & 0xF0000000) == 0xC0000000 ? T(L"Ошибка Windows", L"Windows error") : T(L"Необычный код выхода", L"Unusual exit code");
}

// --------------------------------------------------------------------------------------------------------- event log
static ws xmlField(const ws &x, const ws &tag, const ws &attr) {   // value of attr in the first <tag ...>
    size_t p = x.find(L"<" + tag); if (p == ws::npos) return ws();
    size_t e = x.find(L'>', p); size_t a = x.find(attr + L"='", p);
    if (a == ws::npos || a > e) { a = x.find(attr + L"=\"", p); if (a == ws::npos || a > e) return ws(); }
    a += attr.size() + 2; size_t b = x.find_first_of(L"'\"", a); return x.substr(a, b - a);
}
static ws xmlDecode(ws s) {
    replaceAllI(s, L"&lt;", L"<"); replaceAllI(s, L"&gt;", L">"); replaceAllI(s, L"&quot;", L"\""); replaceAllI(s, L"&apos;", L"'"); replaceAllI(s, L"&amp;", L"&");
    return s;
}
static ws collectEvents(ULONGLONG fromUtc, const ws &exeName) {
    SYSTEMTIME st; FILETIME f = ftOf(fromUtc); FileTimeToSystemTime(&f, &st);
    ws since = fmt(L"%04d-%02d-%02dT%02d:%02d:%02d.000Z", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    struct Q { const wchar_t *chan; const wchar_t *prov; bool needExe; } qs[] = {
        {L"Application", L"Provider[@Name='Application Error' or @Name='Windows Error Reporting' or @Name='Application Hang' or @Name='.NET Runtime']", true},
        {L"System", L"Provider[@Name='Display' or @Name='nvlddmkm' or @Name='amdkmdag' or @Name='amdkmdap' or @Name='igfx' or @Name='igfxn' or @Name='Microsoft-Windows-DxgKrnl' or @Name='Microsoft-Windows-Resource-Exhaustion-Detector' or @Name='Microsoft-Windows-WER-SystemErrorReporting']", false},
    };
    ws out; int total = 0; ws lexe = lower(exeName);
    for (auto &q : qs) {
        ws xp = fmt(L"*[System[(%s) and TimeCreated[@SystemTime>='%s']]]", q.prov, since.c_str());
        EVT_HANDLE h = EvtQuery(nullptr, q.chan, xp.c_str(), EvtQueryChannelPath | EvtQueryForwardDirection);
        if (!h) continue;
        EVT_HANDLE ev[16]; DWORD got = 0;
        while (total < 20 && EvtNext(h, 16, ev, 2000, 0, &got)) {
            for (DWORD i = 0; i < got; i++) {
                DWORD need = 0, props = 0; EvtRender(nullptr, ev[i], EvtRenderEventXml, 0, nullptr, &need, &props);
                ws x(need / 2 + 1, 0);
                if (EvtRender(nullptr, ev[i], EvtRenderEventXml, need, &x[0], &need, &props)) {
                    if (!q.needExe || lower(x).find(lexe) != ws::npos) {
                        ws line = fmt(L"  [%s] %s, event %s, %s:", q.chan, xmlField(x, L"Provider", L"Name").c_str(),
                                      [&] { size_t a = x.find(L"<EventID"); if (a == ws::npos) return ws(); a = x.find(L'>', a) + 1; return x.substr(a, x.find(L'<', a) - a); }().c_str(),
                                      xmlField(x, L"TimeCreated", L"SystemTime").substr(0, 19).c_str());
                        size_t p = 0; ws data;
                        while ((p = x.find(L"<Data", p)) != ws::npos) {
                            size_t a = x.find(L'>', p); if (a == ws::npos || x[a - 1] == L'/') { p = a; continue; }
                            size_t b = x.find(L"</Data>", a); if (b == ws::npos) break;
                            ws v = trim(xmlDecode(x.substr(a + 1, b - a - 1))); if (!v.empty()) data += L" | " + v;
                            p = b;
                        }
                        if (data.size() > 1500) data = data.substr(0, 1500) + L" ...";
                        out += line + data + L"\r\n"; total++;
                    }
                }
                EvtClose(ev[i]);
            }
        }
        EvtClose(h);
    }
    return out.empty() ? T(L"  нет\r\n", L"  none\r\n") : out;
}

// ------------------------------------------------------------------------------------------------------------- replay
// The slot list in the replay header ("...;S=H<name>,<ip hex>,<port>,...:C...:") holds player names and IP addresses.
// The copy gets "Player1".. and IP 0; everything else stays, so the replay still plays.
static bool cleanReplay(const ws &src, const ws &dst, int *names) {
    std::vector<BYTE> d; if (!readFile(src, d) || d.size() < 64 || memcmp(d.data(), "GENREP", 6) != 0) return false;
    size_t s = ws::npos;
    for (size_t i = 6; i + 8 < d.size() && i < 4096; i++) {
        if ((d[i] == 'M' && d[i + 1] == '=' && (i == 0 || d[i - 1] == 0 || d[i - 1] == ';')) || (d[i] == 'U' && d[i + 1] == 'S' && d[i + 2] == '=' && d[i - 1] == 0)) {
            size_t e = i; while (e < d.size() && d[e]) e++;
            bs str((const char *)&d[i], e - i);
            if (str.find(";S=") != bs::npos && str.find(";MC=") != bs::npos) { s = i; break; }
        }
    }
    if (s == ws::npos) return false;
    size_t e = s; while (e < d.size() && d[e]) e++;
    bs str((const char *)&d[s], e - s);
    size_t sp = str.find(";S=") + 3; size_t se = str.find(';', sp); if (se == bs::npos) se = str.size();
    bs slots = str.substr(sp, se - sp), outSlots; int n = 0; size_t p = 0;
    while (p < slots.size()) {
        size_t q = slots.find(':', p); if (q == bs::npos) q = slots.size();
        bs slot = slots.substr(p, q - p);
        if (!slot.empty() && slot[0] == 'H') {
            size_t c1 = slot.find(','), c2 = c1 == bs::npos ? bs::npos : slot.find(',', c1 + 1);
            char nm[32]; sprintf_s(nm, "Player%d", ++n);
            if (c2 != bs::npos) slot = bs("H") + nm + ",0" + slot.substr(c2);
            else slot = bs("H") + nm;
        }
        outSlots += slot; if (q < slots.size()) outSlots += ':';
        p = q + 1;
    }
    bs nstr = str.substr(0, sp) + outSlots + str.substr(se);
    std::vector<BYTE> o(d.begin(), d.begin() + s); o.insert(o.end(), nstr.begin(), nstr.end()); o.insert(o.end(), d.begin() + e, d.end());
    if (names) *names = n;
    return writeFile(dst, o.data(), o.size());
}

// ------------------------------------------------------------------------------------------------------------- report
struct Report {
    ws dir, zip, text, name, version, smallDump, fullDump, replayOrig, replayClean, exitName, lastrunCopy;
    ULONGLONG fullDumpSize = 0; int replayNames = 0; bool fallback = false, noFiles = false;
    DWORD exitCode = 0;
    ws title, advice, label;    // what the window tells the player, see explain.h
    ws runLog, runLogEnd;   // the cleaned log of the run (runlog.txt in the zip) and its last lines for the letter
};
// The record of the game holds paths in the code page of Windows and names of graphics cards in UTF-8: every line for itself.
static ws widenLines(const bs &s) {
    ws o; size_t a = 0;
    while (a < s.size()) {
        size_t b = s.find('\n', a); b = b == bs::npos ? s.size() : b + 1; const char *l = s.data() + a; const int len = (int)(b - a); UINT cp = CP_UTF8;
        int n = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, l, len, nullptr, 0); if (!n) { cp = CP_ACP; n = MultiByteToWideChar(cp, 0, l, len, nullptr, 0); }
        ws w(n, 0); MultiByteToWideChar(cp, 0, l, len, &w[0], n); o += w; a = b;
    }
    return o;
}
static std::map<ws, ws> readKeyValues(const ws &p, ws *raw) {
    std::map<ws, ws> m; std::vector<BYTE> d; if (!readFile(p, d, 65536)) return m;
    bs s((const char *)d.data(), d.size()); if (s.compare(0, 3, "\xEF\xBB\xBF") == 0) s.erase(0, 3);
    ws w = widenLines(s); if (raw) *raw = w; size_t a = 0;
    while (a < w.size()) {
        size_t b = w.find(L'\n', a); if (b == ws::npos) b = w.size();
        ws line = trim(w.substr(a, b - a)); size_t eq = line.find(L'=');
        if (eq != ws::npos) m[lower(trim(line.substr(0, eq)))] = trim(line.substr(eq + 1));
        a = b + 1;
    }
    return m;
}
static ws findDump(const ws &dumpDir, wchar_t type, DWORD pid, ULONGLONG since) {
    WIN32_FIND_DATAW fd; ws pat = dumpDir + fmt(L"Crash%c*-pid%u.dmp", type, pid); ws best; ULONGLONG bt = 0;
    HANDLE h = FindFirstFileW(pat.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return ws();
    do { ULONGLONG t = ft64(fd.ftLastWriteTime); if (t + 10000000ULL * 5 >= since && t >= bt) { bt = t; best = dumpDir + fd.cFileName; } } while (FindNextFileW(h, &fd));
    FindClose(h); return best;
}

struct Game { DWORD pid = 0; HANDLE h = nullptr; ws exe, userdata, ver; ULONGLONG ctime = 0; };

// The game keeps its mark of the normal end only in CrashDumps. Where Windows refuses writing there (ransomware protection,
// rights, full disk) every normal end would look like a crash. Such an end has exit code 0 and no record of the run at all.
// The game begins its run log before the record: with neither of them it could write nothing, or it ended before it began.
static ws findRunLog(const ws &userdata, DWORD pid, ULONGLONG createT, ULONGLONG exitT);
static bool normalEndWithoutRecord(const Game &g, DWORD code, ULONGLONG createT, ULONGLONG exitT) {
    if (code != 0) return false;
    const ws dir = addSlash(g.userdata) + L"CrashDumps\\"; WIN32_FIND_DATAW fd;
    HANDLE record = FindFirstFileW((dir + fmt(L"lastrun_%u.txt*", g.pid)).c_str(), &fd);   // and the .new the game writes first
    if (record != INVALID_HANDLE_VALUE) { FindClose(record); return false; }
    if (findRunLog(g.userdata, g.pid, createT, exitT).empty()) return true;
    const ws probe = dir + fmt(L"probe_%u.tmp", g.pid);
    if (!makeDirs(dir) || !writeText(probe, L"x")) return true;
    DeleteFileW(probe.c_str()); return false;
}

#include "runlog.h"
#include "explain.h"

static const size_t LETTER_LOG = 6000;      // characters of the end of the run log that stand in the letter itself
static void takeRunLog(const Game &g, ULONGLONG createT, ULONGLONG exitT, Report &r, ws &t) {
    const ws path = findRunLog(g.userdata, g.pid, createT, exitT);
    if (path.empty()) { t += T(L"Журнал игры (Logs): нет журнала этого запуска\r\n", L"Game log (Logs): none of this run\r\n"); return; }
    const RunLog log = readRunLog(path);
    if (log.text.empty()) { t += T(L"Журнал игры (Logs): пуст или не читается\r\n", L"Game log (Logs): empty or not readable\r\n"); return; }
    t += fmt(T(L"Журнал игры (Logs): %s, %s, в отчёте без личных данных%s, скрыто строк: %d\r\n", L"Game log (Logs): %s, %s, in the report without private data%s, lines left out: %d\r\n"),
             baseName(path).c_str(), sizeText(log.size).c_str(), log.skipped ? T(L", начало и конец", L", start and end") : L"", log.leftOut);
    r.runLog = log.text;
    size_t from = log.text.size() > LETTER_LOG ? log.text.find(L'\n', log.text.size() - LETTER_LOG) + 1 : 0;
    r.runLogEnd = log.text.substr(from);
}

#ifdef NMTEG_TEST
static ws g_testCards;          // -cards 8086:0412,10de:2484 instead of the cards of this PC
static long long g_testFree = -1;   // -freemb
#endif
static std::vector<std::pair<unsigned, unsigned>> workingCards() {
    std::vector<std::pair<unsigned, unsigned>> v;
#ifdef NMTEG_TEST
    for (size_t p = 0; p < g_testCards.size(); p += 10) v.push_back({(unsigned)wcstoul(g_testCards.c_str() + p, nullptr, 16), (unsigned)wcstoul(g_testCards.c_str() + p + 5, nullptr, 16)});
    if (!v.empty()) return v;
#endif
    for (const DisplayCards::Card &c : DisplayCards::read()) if (c.state == DisplayCards::WORKING) v.push_back({c.vendor, c.device});
    return v;
}

static int buildReport(const Game &g, DWORD code, ULONGLONG createT, ULONGLONG exitT, Report &r) {
    r.exitCode = code; r.exitName = codeName(code);
    ws dumpDir = addSlash(g.userdata) + L"CrashDumps\\";
    ws lastrunPath = dumpDir + fmt(L"lastrun_%u.txt", g.pid), lastrunRaw;
    auto kv = readKeyValues(lastrunPath, &lastrunRaw);
    FILETIME nowF; GetSystemTimeAsFileTime(&nowF); SYSTEMTIME lt; GetLocalTime(&lt);
    r.name = fmt(L"Report-%04d%02d%02d-%02d%02d%02d-pid%u", lt.wYear, lt.wMonth, lt.wDay, lt.wHour, lt.wMinute, lt.wSecond, g.pid);
    // where to write: CrashDumps, else %LOCALAPPDATA%\NMTEGReport, else %TEMP%
    const ws cands[3] = {dumpDir, fallbackDir(false), fallbackDir(true)};
    Facts facts; facts.code = code; facts.kv = kv; facts.record = !lastrunRaw.empty(); facts.userdata = addSlash(g.userdata);
    for (int i = 0; i < 3; i++) {
        if (cands[i].empty()) continue;
        ws d = cands[i] + r.name + L"\\";
        if (makeDirs(d) && writeText(d + L"probe.tmp", L"x")) { DeleteFileW((d + L"probe.tmp").c_str()); r.dir = d; r.fallback = i > 0; break; }
        if (i == 0) { const DWORD e = GetLastError(); facts.writeError = e ? e : ERROR_ACCESS_DENIED; }
        RemoveDirectoryW(d.c_str());
    }
    r.noFiles = r.dir.empty();
    // dumps
    r.smallDump = kv.count(L"dump_small") && fileExists(kv[L"dump_small"]) ? kv[L"dump_small"] : findDump(dumpDir, L'M', g.pid, createT);
    r.fullDump = kv.count(L"dump_full") && fileExists(kv[L"dump_full"]) ? kv[L"dump_full"] : findDump(dumpDir, L'F', g.pid, createT);
    if (!r.fullDump.empty()) r.fullDumpSize = fileSize(r.fullDump);
    // replay of the interrupted match
    ws rep = kv.count(L"replay") && !kv[L"replay"].empty() ? kv[L"replay"] : addSlash(g.userdata) + L"Replays\\00000000.rep";
    if (fileExists(rep) && fileTime(rep) + 10000000ULL * 5 >= createT) r.replayOrig = rep;
    r.version = !g.ver.empty() ? g.ver : (kv.count(L"version") ? kv[L"version"] : L"?");
    // text
    ULONGLONG run = exitT > createT ? (exitT - createT) / 10000000ULL : 0;
    MEMORYSTATUSEX ms = {sizeof(ms)}; GlobalMemoryStatusEx(&ms);
    ULARGE_INTEGER freeB = {}; if (GetDiskFreeSpaceExW(addSlash(g.userdata).c_str(), &freeB, nullptr, nullptr)) facts.freeMB = freeB.QuadPart / 1048576;
    facts.events = collectEvents(exitT - 60ULL * 10000000ULL, baseName(g.exe)); facts.cards = workingCards(); facts.canSend = !r.noFiles || g_url.empty();
#ifdef NMTEG_TEST
    if (g_testFree >= 0) facts.freeMB = g_testFree;
#endif
    const Told told = explain(facts); r.title = told.title; r.advice = told.advice; r.label = told.label;
    ws t;
    t += T(L"Отчёт о вылете игры (NMTEGReport 1.0)\r\n", L"Game crash report (NMTEGReport 1.0)\r\n");
    t += fmt(L"%s: %s\r\n", T(L"Время отчёта", L"Report time"), timeText(nowF).c_str());
    t += fmt(L"%s: 0x%08X (%u) %s\r\n", T(L"Код выхода", L"Exit code"), r.exitCode, r.exitCode, r.exitName.c_str());
    t += fmt(L"%s: %s %s\r\n", T(L"Текст для игрока", L"Text for the player"), r.title.c_str(), r.advice.c_str());
    t += fmt(L"%s: %s, %s %s, %s %llu:%02llu:%02llu\r\n", T(L"Игра запущена", L"Game started"), timeText(ftOf(createT)).c_str(),
             T(L"закрылась", L"ended"), timeText(ftOf(exitT)).c_str(), T(L"работала", L"ran"), run / 3600, run / 60 % 60, run % 60);
    t += fmt(L"%s: %s\r\n", T(L"Версия игры", L"Game version"), r.version.c_str());
    t += fmt(L"%s: %s, %s, md5 %s\r\n", T(L"Файл игры", L"Game file"), privacy(g.exe, false).c_str(), sizeText(fileSize(g.exe)).c_str(), md5File(g.exe).c_str());
    t += fmt(L"%s:\r\n", T(L"Последняя запись игры (lastrun)", L"Last game record (lastrun)"));
    if (lastrunRaw.empty()) t += T(L"  нет (игра не успела записать)\r\n", L"  none (the game did not write it)\r\n");
    else { ws lr = privacy(lastrunRaw, true); size_t a = 0; while (a < lr.size()) { size_t b = lr.find(L'\n', a); if (b == ws::npos) b = lr.size(); ws l = trim(lr.substr(a, b - a)); if (!l.empty()) t += L"  " + l + L"\r\n"; a = b + 1; } }
    takeRunLog(g, createT, exitT, r, t);
    t += fmt(L"Windows: %s\r\n", windowsText().c_str());
    t += fmt(L"%s: %s\r\n", T(L"Процессор", L"CPU"), cpuText().c_str());
    t += fmt(L"%s: %llu MB, %s %llu MB, %s %llu MB\r\n", T(L"Память", L"Memory"), ms.ullTotalPhys / 1048576, T(L"свободно сейчас", L"free now"), ms.ullAvailPhys / 1048576,
             T(L"файл подкачки свободно", L"page file free"), ms.ullAvailPageFile / 1048576);
    t += fmt(L"%s: %llu MB\r\n", T(L"Свободно на диске с данными игры", L"Free on the game data disk"), freeB.QuadPart / 1048576);
    t += fmt(L"%s:\r\n%s", T(L"Видеокарта", L"Video card"), gpuText().c_str());
    t += fmt(L"%s:\r\n", T(L"Дампы этого запуска", L"Dumps of this run"));
    if (r.smallDump.empty() && r.fullDump.empty()) t += T(L"  нет\r\n", L"  none\r\n");
    if (!r.smallDump.empty()) t += fmt(L"  %s (%s) - %s\r\n", baseName(r.smallDump).c_str(), sizeText(fileSize(r.smallDump)).c_str(), T(L"малый, в архиве", L"small, in the zip"));
    if (!r.fullDump.empty()) t += fmt(L"  %s (%s) - %s\r\n", baseName(r.fullDump).c_str(), sizeText(r.fullDumpSize).c_str(), T(L"полный, остаётся на диске, не отправляется", L"full, stays on the disk, never sent"));
    t += fmt(L"%s:\r\n%s", T(L"События Windows (ошибки приложений, WER, видеодрайвер) с минуты перед вылетом", L"Windows events (application errors, WER, display driver) from the minute before"),
             privacy(facts.events, false).c_str());
    if (r.fallback) t += fmt(L"%s\r\n", T(L"Примечание: папка CrashDumps недоступна для записи, отчёт сохранён в запасной папке.", L"Note: the CrashDumps folder could not be written, the report is in a fallback folder."));
    if (r.noFiles) t += fmt(L"%s\r\n", T(L"Примечание: на диск ничего записать не удалось (нет места или прав), отчёт только в памяти.", L"Note: nothing could be written to the disk (no space or permission), the report is in memory only."));
    r.text = t;
    if (r.noFiles) return 12;
    writeText(r.dir + L"report.txt", t);
    if (!lastrunRaw.empty()) { r.lastrunCopy = r.dir + L"lastrun.txt"; writeText(r.lastrunCopy, privacy(lastrunRaw, true)); }
    if (!r.runLog.empty()) writeText(r.dir + L"runlog.txt", r.runLog);
    if (!r.smallDump.empty()) {
        std::vector<BYTE> d;
        if (fileSize(r.smallDump) <= 64ULL * 1048576 && readFile(r.smallDump, d)) {
            for (const ws &n : g_people) blankNameInBytes(d, n);
            blankNameInBytes(d, g_pc);
            if (!writeFile(r.dir + baseName(r.smallDump), d.data(), d.size())) r.smallDump.clear();
        } else r.smallDump.clear();
    }
    if (!r.replayOrig.empty()) {
        ws dst = r.dir + L"replay_clean.rep";
        if (cleanReplay(r.replayOrig, dst, &r.replayNames)) r.replayClean = dst;
    }
    DeleteFileW(lastrunPath.c_str());
    return r.fallback ? 11 : 10;
}
static std::vector<std::pair<ws, ws>> zipList(const Report &r, bool withReplay) {
    std::vector<std::pair<ws, ws>> f;
    f.push_back({L"report.txt", r.dir + L"report.txt"});
    if (fileExists(r.dir + L"comment.txt")) f.push_back({L"comment.txt", r.dir + L"comment.txt"});
    if (!r.lastrunCopy.empty()) f.push_back({L"lastrun.txt", r.lastrunCopy});
    if (fileExists(r.dir + L"runlog.txt")) f.push_back({L"runlog.txt", r.dir + L"runlog.txt"});
    if (!r.smallDump.empty()) f.push_back({baseName(r.smallDump), r.dir + baseName(r.smallDump)});
    if (withReplay && !r.replayClean.empty()) f.push_back({L"replay_clean.rep", r.replayClean});
    // MatchReturn.dat holds the match token and the addresses of friends: it never goes into a report,
    // even if a later change collects whole folders.
    f.erase(std::remove_if(f.begin(), f.end(), [](const std::pair<ws, ws> &e) {
        return lower(baseName(e.second)) == L"matchreturn.dat" || lower(e.first) == L"matchreturn.dat"; }), f.end());
    return f;
}
static bool rebuildZip(Report &r, bool withReplay, const ws &comment) {
    if (r.noFiles) return false;
    if (!comment.empty()) writeText(r.dir + L"comment.txt", privacy(comment, true)); else DeleteFileW((r.dir + L"comment.txt").c_str());
    r.zip = addSlash(dirName(r.dir.substr(0, r.dir.size() - 1))) + r.name + L".zip";
    size_t sz = 0; auto list = zipList(r, withReplay);
    bool ok = makeZip(r.zip, list, &sz);
    if (ok && sz > MAX_ZIP && withReplay) return rebuildZip(r, false, comment);
    return ok;
}

// ------------------------------------------------------------------------------------------------------------ sending
static bool g_sendTest = false; static ws g_handTest;
static bs b64(const std::vector<BYTE> &d) {
    static const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; bs o; o.reserve(d.size() * 4 / 3 + 4);
    for (size_t i = 0; i < d.size(); i += 3) {
        DWORD v = d[i] << 16 | (i + 1 < d.size() ? d[i + 1] << 8 : 0) | (i + 2 < d.size() ? d[i + 2] : 0);
        o += A[v >> 18 & 63]; o += A[v >> 12 & 63]; o += i + 1 < d.size() ? A[v >> 6 & 63] : '='; o += i + 2 < d.size() ? A[v & 63] : '=';
    }
    return o;
}
static bs jsonStr(const ws &w) {
    bs s = narrow(w), o = "\"";
    for (unsigned char c : s) {
        if (c == '"') o += "\\\""; else if (c == '\\') o += "\\\\"; else if (c == '\n') o += "\\n"; else if (c == '\r') o += "\\r"; else if (c == '\t') o += "\\t";
        else if (c < 0x20) { char b[8]; sprintf_s(b, "\\u%04x", c); o += b; } else o += (char)c;
    }
    return o + "\"";
}
static bool urlAllowed(const ws &u) {
    if (lower(u).compare(0, 8, L"https://") == 0) return true;
#ifdef NMTEG_TEST
    if (lower(u).compare(0, 17, L"http://127.0.0.1:") == 0) return true;
#endif
    return false;
}
// POST, then follow redirects (302/303 -> GET as Apps Script needs, 307/308 -> POST again). Success: final 200 and "OK".
static bool httpSend(const ws &url0, const bs &body, ws &err) {
    HINTERNET s = WinHttpOpen(L"NMTEGReport/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) s = WinHttpOpen(L"NMTEGReport/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) { err = L"WinHttpOpen"; return false; }
    WinHttpSetTimeouts(s, 15000, 15000, 60000, 60000);
    ws url = url0; bool post = true; bool ok = false;
    for (int hop = 0; hop < 6 && !ok; hop++) {
        if (!urlAllowed(url)) { err = T(L"адрес не https", L"address is not https"); break; }
        URL_COMPONENTS uc = {sizeof(uc)}; wchar_t host[256], path[4096];
        uc.lpszHostName = host; uc.dwHostNameLength = 256; uc.lpszUrlPath = path; uc.dwUrlPathLength = 4096;
        wchar_t extra[4096]; uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 4096;
        if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) { err = L"URL"; break; }
        ws full = ws(path, uc.dwUrlPathLength) + ws(extra, uc.dwExtraInfoLength);
        HINTERNET c = WinHttpConnect(s, ws(host, uc.dwHostNameLength).c_str(), uc.nPort, 0);
        HINTERNET q = c ? WinHttpOpenRequest(c, post ? L"POST" : L"GET", full.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : nullptr;
        if (!q) { err = fmt(L"connect %u", GetLastError()); if (c) WinHttpCloseHandle(c); break; }
        DWORD feat = WINHTTP_DISABLE_REDIRECTS; WinHttpSetOption(q, WINHTTP_OPTION_DISABLE_FEATURE, &feat, sizeof(feat));
        BOOL sent = post ? WinHttpSendRequest(q, L"Content-Type: application/json; charset=utf-8\r\n", (DWORD)-1, (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0)
                         : WinHttpSendRequest(q, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
        if (!sent || !WinHttpReceiveResponse(q, nullptr)) {
            DWORD e = GetLastError();
            err = e == ERROR_WINHTTP_SECURE_FAILURE ? T(L"ошибка сертификата сервера", L"server certificate error")
                : (e == ERROR_WINHTTP_TIMEOUT ? T(L"нет ответа (время вышло)", L"no answer (time-out)")
                : (e == ERROR_WINHTTP_NAME_NOT_RESOLVED || e == ERROR_WINHTTP_CANNOT_CONNECT ? T(L"нет соединения с интернетом или сервером", L"no connection to the internet or the server") : fmt(L"WinHTTP %u", e)));
            WinHttpCloseHandle(q); WinHttpCloseHandle(c); break;
        }
        DWORD status = 0, sl = sizeof(status);
        WinHttpQueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &sl, WINHTTP_NO_HEADER_INDEX);
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            wchar_t loc[4096]; DWORD ll = sizeof(loc);
            if (!WinHttpQueryHeaders(q, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc, &ll, WINHTTP_NO_HEADER_INDEX)) { err = L"redirect without Location"; WinHttpCloseHandle(q); WinHttpCloseHandle(c); break; }
            ws l = loc;
            if (l.compare(0, 1, L"/") == 0) l = (uc.nScheme == INTERNET_SCHEME_HTTPS ? L"https://" : L"http://") + ws(host, uc.dwHostNameLength) + (uc.nPort != 443 && uc.nPort != 80 ? fmt(L":%u", uc.nPort) : L"") + l;
            url = l; if (status != 307 && status != 308) post = false;
            WinHttpCloseHandle(q); WinHttpCloseHandle(c); continue;
        }
        bs resp; DWORD avail = 0;
        while (WinHttpQueryDataAvailable(q, &avail) && avail && resp.size() < 65536) {
            bs chunk(avail, 0); DWORD rd = 0; if (!WinHttpReadData(q, &chunk[0], avail, &rd) || !rd) break; resp.append(chunk.data(), rd);
        }
        WinHttpCloseHandle(q); WinHttpCloseHandle(c);
        ws r = trim(widen(resp));
        if (status == 200 && r == L"OK") ok = true;
        else { err = fmt(L"%s %u: %s", T(L"ответ сервера", L"server answer"), status, r.substr(0, 120).c_str()); break; }
    }
    WinHttpCloseHandle(s);
    return ok;
}
static ws commentText(const Report &r) {
    std::vector<BYTE> c; if (r.noFiles || !readFile(r.dir + L"comment.txt", c)) return ws();
    bs cs((const char *)c.data(), c.size()); if (cs.compare(0, 3, "\xEF\xBB\xBF") == 0) cs.erase(0, 3); return widen(cs);
}
// How the author can answer, typed by the player. It lives only in the window and in the text that is sent: never in a file,
// also not in the report folder or the zip, and it is not taken from anywhere.
static ws g_contact;
static const size_t CONTACT_MAX = 100;
static ws oneLine(const ws &typed) {
    ws o;
    for (wchar_t c : typed) {
        if ((c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF) continue;    // invisible, turns the direction
        if (c < 0x20 || (c >= 0x7F && c <= 0xA0) || c == 0x2028 || c == 0x2029) c = L' ';
        if (c != L' ' || (!o.empty() && o.back() != L' ')) o += c;
    }
    if (o.size() > CONTACT_MAX) { o.resize(CONTACT_MAX); if (IS_HIGH_SURROGATE(o.back())) o.pop_back(); }
    return trim(o);
}
// The text of the letter, the same for sending, by hand and in the view "What will be sent". The server cuts it at 20000
// characters, so the end of the run log takes only the room that is left.
static ws letterText(const Report &r) {
    static const size_t LETTER_MAX = 19500;
    ws t = r.text; const ws c = commentText(r);
    if (!g_contact.empty()) t.insert(t.find(L'\n') + 1, L"contact: " + g_contact + L"\r\n");    // on top, where the server never cuts
    if (!c.empty()) t += ws(T(L"\r\nКомментарий игрока:\r\n", L"\r\nPlayer comment:\r\n")) + c + L"\r\n";
    const ws title = r.zip.empty() ? T(L"\r\nКонец журнала игры:\r\n", L"\r\nEnd of the game log:\r\n") : T(L"\r\nКонец журнала игры (больше в файле runlog.txt):\r\n", L"\r\nEnd of the game log (more in the file runlog.txt):\r\n");
    ws log = r.runLogEnd; const size_t room = t.size() + title.size() < LETTER_MAX ? LETTER_MAX - t.size() - title.size() : 0;
    if (log.size() > room) { size_t p = log.find(L'\n', log.size() - room); log = p == ws::npos ? ws() : log.substr(p + 1); }
    return log.empty() ? t : t + title + log;
}
static bool sendReport(Report &r, ws &err) {
    std::vector<BYTE> z; if (r.zip.empty() || !readFile(r.zip, z)) { err = T(L"архив не найден", L"zip not found"); return false; }
    if (z.size() > MAX_ZIP) { err = T(L"архив больше 5 МБ", L"zip larger than 5 MB"); return false; }
    const ws text = letterText(r);
    bs body = "{\"app\":\"NMTEG\",\"version\":" + jsonStr(r.version) + ",\"text\":" + jsonStr(text) + ",\"fileName\":" + jsonStr(r.name) + ",\"zip\":\"" + b64(z) + "\"}";
    return httpSend(g_url, body, err);
}
static void copyToClipboard(HWND w, const ws &t) {
    if (!OpenClipboard(w)) return; EmptyClipboard();
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * 2);
    if (g) { memcpy(GlobalLock(g), t.c_str(), (t.size() + 1) * 2); GlobalUnlock(g); SetClipboardData(CF_UNICODETEXT, g); }
    CloseClipboard();
}
// b) by hand: opens the folder with the zip selected, copies the text. Returns the message to show.
static ws sendByHand(HWND w, Report &r) {
    const ws text = letterText(r);
    ws msg = r.zip.empty()
        ? fmt(T(L"Текст отчёта скопирован. Передайте его автору патча: %s.", L"The report text is in the clipboard. Give it to the author of the patch: %s."), CONTACT)
        : fmt(T(L"Папка с файлом %s открыта, файл выделен. Передайте его автору патча: %s.",
                L"The folder with the file %s is open, the file is selected. Give it to the author of the patch: %s."), baseName(r.zip).c_str(), CONTACT);
#ifdef NMTEG_TEST
    // test build: never starts Explorer, never touches the clipboard
    writeText(!g_handTest.empty() ? g_handTest : r.dir + L"byhand_test.txt", msg + L"\r\nselect: " + r.zip + L"\r\n" + text);
#else
    ws sel = L"/select,\"" + r.zip + L"\"";
    if (!r.zip.empty()) ShellExecuteW(w, L"open", L"explorer.exe", sel.c_str(), nullptr, SW_SHOWNORMAL);
    copyToClipboard(w, text);
#endif
    return msg;
}

// ----------------------------------------------------------------------------------------------------------------- UI
enum { ID_COMMENT = 101, ID_REPLAY, ID_PREVIEW, ID_SEND, ID_CLOSE, ID_STATUS, ID_TITLE, ID_INFO, ID_LABEL, ID_NOTE, ID_CODE, ID_CONTACTLABEL, ID_CONTACT, ID_CONTACTNOTE, ID_TECH };
static Report *g_r; static HFONT g_font, g_bold, g_small; static bool g_sentOk = false, g_handMode = false, g_busy = false;
static UINT g_dpi = 96, g_forceDpi = 0;
static HWND g_main;
static int g_scale = 100;       // less than 100 only when the window would not fit on the screen
static SIZE g_testWork = {};    // test build: the room of this screen
static int S(int v) { return MulDiv(v, g_dpi * g_scale, 9600); }
static void makeFonts() {
    if (g_font) DeleteObject(g_font); if (g_bold) DeleteObject(g_bold); if (g_small) DeleteObject(g_small);
    g_font = CreateFontW(-S(15), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_bold = CreateFontW(-S(19), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_small = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
}
static ws ctrlText(HWND c) { int n = GetWindowTextLengthW(c); ws t(n + 1, 0); GetWindowTextW(c, &t[0], n + 1); t.resize(n); return t; }
static SIZE measure(HWND c, HFONT f, int width, bool single) {   // text size of a control at the current font
    HDC dc = GetDC(c); HGDIOBJ o = SelectObject(dc, f); RECT r = {0, 0, width, 0}; ws t = ctrlText(c); if (t.empty()) t = L" ";
    DrawTextW(dc, t.c_str(), -1, &r, DT_CALCRECT | DT_NOPREFIX | (single ? DT_SINGLELINE : DT_WORDBREAK | DT_EDITCONTROL));
    SelectObject(dc, o); ReleaseDC(c, dc); SIZE s = {r.right, r.bottom}; return s;
}
static const int PAD = 20;
static RECT workArea(HWND w) {
    MONITORINFO mi = {sizeof(mi)}; GetMonitorInfoW(w ? MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
    if (g_testWork.cx) { mi.rcWork.right = mi.rcWork.left + g_testWork.cx; mi.rcWork.bottom = mi.rcWork.top + g_testWork.cy; }
    return mi.rcWork;
}
// places every control by its measured text (no clipped text at any scaling) and returns the height; "move" false: only the height
static int place(HWND w, int width, int commentLines, bool move) {
    int W = S(width - 2 * PAD), x = S(PAD), y = S(14), gap = S(6);
    auto at = [&](int id, HFONT f, int cx, int cy, int cw, int ch) { if (!move) return; HWND c = GetDlgItem(w, id); SendMessageW(c, WM_SETFONT, (WPARAM)f, FALSE); SetWindowPos(c, nullptr, cx, cy, cw, ch, SWP_NOZORDER | SWP_NOACTIVATE); };
    auto put = [&](int id, HFONT f, int h) { at(id, f, x, y, W, h); y += h + gap; };
    auto text = [&](int id, HFONT f) { put(id, f, measure(GetDlgItem(w, id), f, W, false).cy); };
    text(ID_TITLE, g_bold); y += S(2);
    text(ID_INFO, g_font); y += S(2);
    text(ID_TECH, g_small); y -= gap;
    put(ID_CODE, g_small, measure(GetDlgItem(w, ID_CODE), g_small, W, true).cy); y += S(6);
    text(ID_LABEL, g_font); y -= gap - S(2);
    const int line = measure(GetDlgItem(w, ID_TITLE), g_font, W, true).cy;
    put(ID_COMMENT, g_font, line * commentLines + S(10));
    {   // the contact: label and field in one row, the small text under the field
        const SIZE label = measure(GetDlgItem(w, ID_CONTACTLABEL), g_font, W, true); const int h = line + S(8), fx = x + label.cx + S(10), fw = W - label.cx - S(10);
        at(ID_CONTACTLABEL, g_font, x, y + (h - label.cy) / 2, label.cx, label.cy); at(ID_CONTACT, g_font, fx, y, fw, h); y += h + S(2);
        const int hn = measure(GetDlgItem(w, ID_CONTACTNOTE), g_small, fw, false).cy; at(ID_CONTACTNOTE, g_small, fx, y, fw, hn); y += hn + gap;
    }
    HWND cb = GetDlgItem(w, ID_REPLAY);
    if (IsWindowVisible(cb) || !g_r->replayClean.empty()) put(ID_REPLAY, g_font, measure(cb, g_font, W - S(24), false).cy + S(4));
    text(ID_NOTE, g_font);
    put(ID_STATUS, g_font, std::max((int)measure(GetDlgItem(w, ID_STATUS), g_font, W, false).cy, commentLines > 2 ? line * 2 : line));
    y += S(4);
    int bh = S(34), bx = x + W; int ids[3] = {ID_CLOSE, ID_SEND, ID_PREVIEW};
    for (int i = 0; i < 3; i++) {
        int bw = std::max(S(110), (int)measure(GetDlgItem(w, ids[i]), g_font, 0, true).cx + S(28));
        if (i == 2) at(ids[i], g_font, x, y, bw, bh);
        else { bx -= bw; at(ids[i], g_font, bx, y, bw, bh); bx -= S(10); }
    }
    return y + bh + S(16);
}
#ifdef NMTEG_TEST
// the controls whose text does not fit, or that lie outside the window or over each other
static ws g_testClip;
static ws clipped(HWND w) {
    ws bad; RECT client; GetClientRect(w, &client); std::vector<std::pair<int, RECT>> all;
    for (HWND c = GetWindow(w, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        if (!IsWindowVisible(c)) continue;
        RECT r; GetWindowRect(c, &r); MapWindowPoints(nullptr, w, (POINT *)&r, 2); const int id = GetDlgCtrlID(c); wchar_t cls[32] = L""; GetClassNameW(c, cls, 32);
        ws t = ctrlText(c); HDC dc = GetDC(c); HGDIOBJ o = SelectObject(dc, (HFONT)SendMessageW(c, WM_GETFONT, 0, 0)); RECT n = {0, 0, r.right - r.left - (id == 102 ? 20 : 0), 0};
        const bool button = !_wcsicmp(cls, L"Button") && id != 102, edit = !_wcsicmp(cls, L"Edit"); if (edit || t.empty()) t = L"Щy";
        DrawTextW(dc, t.c_str(), -1, &n, DT_CALCRECT | DT_NOPREFIX | (button || edit || id == 111 ? DT_SINGLELINE : DT_WORDBREAK)); SelectObject(dc, o); ReleaseDC(c, dc);
        const bool tight = n.bottom > r.bottom - r.top || (id != 111 && n.right > r.right - r.left);   // the path in 111 is shortened by itself
        const bool outside = r.left < 0 || r.top < 0 || r.right > client.right || r.bottom > client.bottom; bool over = false;
        for (auto &x : all) { RECT i; if (IntersectRect(&i, &x.second, &r)) over = true; }
        all.push_back({id, r});
        if (tight || outside || over) bad += std::to_wstring(id) + (tight ? L" small" : L"") + (outside ? L" outside" : L"") + (over ? L" over" : L"") + L"; ";
    }
    return bad;
}
#endif
// Sizes the window to its texts. Where the screen has no room for it (1366x768 at 150 %), the comment gets fewer lines, then the
// window gets wider, and only then everything gets smaller.
static void layout(HWND w) {
    static const struct { int width, lines, scale; } TRIES[] = {{600, 4, 100}, {600, 3, 100}, {600, 2, 100}, {720, 2, 100}, {840, 2, 100}, {840, 2, 90}, {840, 2, 80}, {840, 2, 70}, {840, 2, 60}, {840, 2, 50}};
    const RECT work = workArea(w); const int roomX = work.right - work.left, roomY = work.bottom - work.top; RECT rc = {};
    for (auto &t : TRIES) {
        if (t.scale != g_scale) { g_scale = t.scale; makeFonts(); }
        rc = {0, 0, S(t.width), place(w, t.width, t.lines, false)};
        AdjustWindowRectExForDpi(&rc, (DWORD)GetWindowLongW(w, GWL_STYLE), FALSE, (DWORD)GetWindowLongW(w, GWL_EXSTYLE), GetDpiForWindow(w));    // g_dpi, but for -dpi of the test build
        if ((rc.right - rc.left <= roomX && rc.bottom - rc.top <= roomY) || &t == &TRIES[_countof(TRIES) - 1]) { place(w, t.width, t.lines, true); break; }
    }
    RECT cur; GetWindowRect(w, &cur); const int cx = rc.right - rc.left, cy = rc.bottom - rc.top;   // a longer text can make it grow over the edge
    SetWindowPos(w, nullptr, std::max((int)work.left, std::min((int)cur.left, (int)work.right - cx)), std::max((int)work.top, std::min((int)cur.top, (int)work.bottom - cy)), cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(w, nullptr, TRUE);
#ifdef NMTEG_TEST
    if (!g_testClip.empty() && IsWindowVisible(w)) { static ws all; all += fmt(L"%dx%d %s\r\n", cx, cy, clipped(w).c_str()); writeText(g_testClip, all); }
#endif
}
static ws previewText() {
    Report &r = *g_r; ws t = T(L"Будет отправлено (только по кнопке «Отправить»):\r\n\r\n", L"This is sent (only when you press \"Send\"):\r\n\r\n");
    t += letterText(r);
    t += T(L"\r\nФайлы в архиве ", L"\r\nFiles in the zip ") + baseName(r.zip) + L":\r\n";
    bool rep = IsDlgButtonChecked(g_main, ID_REPLAY) == BST_CHECKED;
    for (auto &f : zipList(r, true)) {
        if (f.first == L"replay_clean.rep" && !rep) { t += fmt(L"  (%s: %s)\r\n", f.first.c_str(), T(L"не отправляется, пока не отмечено «Приложить повтор»", L"not sent unless \"Attach the replay\" is ticked")); continue; }
        t += fmt(L"  %s, %s\r\n", f.first.c_str(), sizeText(fileSize(f.second)).c_str());
    }
    if (!r.fullDump.empty()) t += fmt(L"\r\n%s: %s (%s)\r\n", T(L"Не отправляется, остаётся на диске", L"Not sent, stays on the disk"), baseName(r.fullDump).c_str(), sizeText(r.fullDumpSize).c_str());
    if (!r.runLog.empty()) t += ws(T(L"\r\nЖурнал игры, файл runlog.txt:\r\n", L"\r\nGame log, the file runlog.txt:\r\n")) + r.runLog;
    t += T(L"\r\nОб этих данных: имя пользователя Windows и имя компьютера заменены на <USER> и <PC>, IP-адреса убраны. "
           L"В журнале игры остаются только известные строки без имён, адресов, кодов комнат и переписки, остальные скрыты. "
           L"В повторе имена игроков заменены на Player1.., IP на 0. Малый дамп памяти (.dmp) содержит части памяти игры в момент вылета "
           L"и пути к файлам; имя пользователя и компьютера в нём затёрты, но другие данные из памяти игры могут остаться.\r\n",
           L"\r\nAbout this data: the Windows user name and computer name are replaced by <USER> and <PC>, IP addresses are removed. "
           L"In the game log only known lines stay, without names, addresses, room codes and chat, the others are left out. "
           L"In the replay the player names are Player1.. and the IPs 0. The small memory dump (.dmp) holds parts of the game memory at the "
           L"crash and file paths; the user and computer names in it are blanked, other data from the game memory may remain.\r\n");
    t += fmt(T(L"Получатель: автор патча NMTEG, на почту (связь: %s)\r\n", L"Recipient: the author of the NMTEG patch, by e-mail (contact: %s)\r\n"), CONTACT);
    return t;
}
static LRESULT CALLBACK PreviewProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_SIZE) { RECT rc; GetClientRect(w, &rc); SetWindowPos(GetDlgItem(w, 1), nullptr, 0, 0, rc.right, rc.bottom, SWP_NOZORDER); return 0; }
    if (m == WM_CLOSE) { EnableWindow(g_main, TRUE); DestroyWindow(w); SetForegroundWindow(g_main); return 0; }
    return DefWindowProcW(w, m, wp, lp);
}
static void showPreview(HWND owner) {
    RECT o; GetWindowRect(owner, &o); const RECT work = workArea(owner);
    const int cx = std::min(S(760), (int)(work.right - work.left)), cy = std::min(S(620), (int)(work.bottom - work.top));
    HWND p = CreateWindowExW(0, L"NMTEGPreview", T(L"Что будет отправлено", L"What will be sent"), WS_OVERLAPPEDWINDOW,
                             std::max((int)work.left, std::min((int)o.left + S(20), (int)work.right - cx)), std::max((int)work.top, std::min((int)o.top + S(20), (int)work.bottom - cy)), cx, cy, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    HWND e = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, 0, 0, 10, 10, p, (HMENU)1, nullptr, nullptr);
    SendMessageW(e, WM_SETFONT, (WPARAM)g_font, TRUE);
    SetWindowTextW(e, previewText().c_str());
    RECT rc; GetClientRect(p, &rc); SetWindowPos(e, nullptr, 0, 0, rc.right, rc.bottom, SWP_NOZORDER);
    EnableWindow(owner, FALSE); ShowWindow(p, SW_SHOW);
}
#define WM_SENT (WM_APP + 1)
struct SendJob { HWND w; bool ok; ws err; };
static DWORD WINAPI SendThread(LPVOID p) { SendJob *j = (SendJob *)p; j->ok = sendReport(*g_r, j->err); PostMessageW(j->w, WM_SENT, 0, (LPARAM)j); return 0; }
static ws commentOf(HWND w) { return trim(ctrlText(GetDlgItem(w, ID_COMMENT))); }
// what the player typed and ticked goes into the zip and into the letter
static bool takeInput(HWND w) {
    g_contact = oneLine(ctrlText(GetDlgItem(w, ID_CONTACT)));
    return rebuildZip(*g_r, IsDlgButtonChecked(w, ID_REPLAY) == BST_CHECKED, commentOf(w));
}
static void setStatus(HWND w, const ws &t) { SetDlgItemTextW(w, ID_STATUS, t.c_str()); layout(w); }
static void doByHand(HWND w) {
    takeInput(w);
    ws msg = sendByHand(w, *g_r); SetDlgItemTextW(w, ID_CLOSE, T(L"Закрыть", L"Close")); setStatus(w, msg);
}
// Closing while a send runs: the player already pressed Send, so the window hides and the send finishes in the
// background (at most 30 s), then the program ends. The zip stays on disk in any case.
static bool g_closeAfterSend = false;
static void closeMain(HWND w) {
    if (!g_busy) { DestroyWindow(w); return; }
    g_closeAfterSend = true;
    HWND p = FindWindowExW(nullptr, nullptr, L"NMTEGPreview", nullptr); if (p) ShowWindow(p, SW_HIDE);
    ShowWindow(w, SW_HIDE); SetTimer(w, 1, 30000, nullptr);
}
static LRESULT CALLBACK MainProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_CREATE: {
        g_dpi = g_forceDpi ? g_forceDpi : GetDpiForWindow(w); if (!g_dpi) g_dpi = 96; makeFonts();
        auto mk = [&](const wchar_t *cls, const wchar_t *txt, DWORD st, int id, DWORD ex = 0) { return CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | st, 0, 0, 10, 10, w, (HMENU)(INT_PTR)id, nullptr, nullptr); };
        mk(L"STATIC", g_r->title.c_str(), SS_NOPREFIX, ID_TITLE);
        mk(L"STATIC", g_r->advice.c_str(), SS_NOPREFIX, ID_INFO);
        mk(L"STATIC", (ws(T(L"Техническая причина: ", L"Technical cause: ")) + g_r->exitName).c_str(), SS_NOPREFIX, ID_TECH);
        ws code = fmt(L"%s 0x%08X", T(L"код", L"code"), g_r->exitCode) + L"  ·  " +
                  (g_r->noFiles ? ws(T(L"отчёт не удалось записать на диск", L"the report could not be written to the disk")) : ws(T(L"отчёт сохранён: ", L"report saved: ")) + privacy(g_r->zip, false));
        mk(L"STATIC", code.c_str(), SS_NOPREFIX | SS_PATHELLIPSIS, ID_CODE);
        mk(L"STATIC", g_r->label.c_str(), SS_NOPREFIX, ID_LABEL);
        mk(L"EDIT", L"", ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP | ES_WANTRETURN, ID_COMMENT, WS_EX_CLIENTEDGE);
        SendDlgItemMessageW(w, ID_COMMENT, EM_SETLIMITTEXT, 4000, 0);
        mk(L"STATIC", T(L"Как с вами связаться (по желанию)", L"How can we reach you (optional)"), SS_NOPREFIX, ID_CONTACTLABEL);
        mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, ID_CONTACT, WS_EX_CLIENTEDGE);
        SendDlgItemMessageW(w, ID_CONTACT, EM_SETLIMITTEXT, CONTACT_MAX, 0);
        SendDlgItemMessageW(w, ID_CONTACT, EM_SETCUEBANNER, TRUE, (LPARAM)T(L"Telegram или почта", L"Telegram or e-mail"));
        mk(L"STATIC", T(L"Только чтобы ответить вам по этому вылету.", L"Only to answer you about this crash."), SS_NOPREFIX, ID_CONTACTNOTE);
        HWND cb = mk(L"BUTTON", T(L"Приложить повтор матча (имена игроков и IP-адреса в копии убраны)", L"Attach the match replay (player names and IP addresses removed in the copy)"),
                     BS_AUTOCHECKBOX | BS_MULTILINE | WS_TABSTOP, ID_REPLAY);
        if (g_r->replayClean.empty()) ShowWindow(cb, SW_HIDE);
        mk(L"STATIC", T(L"Ничего не отправляется без нажатия «Отправить». Малый дамп памяти может содержать части памяти игры и пути к файлам "
                        L"(имя пользователя и компьютера убраны). Полный дамп остаётся на диске и не отправляется.",
                        L"Nothing is sent unless you press \"Send\". The small memory dump can hold parts of the game memory and file paths "
                        L"(user and computer names removed). The full dump stays on the disk and is never sent."), SS_NOPREFIX, ID_NOTE);
        mk(L"STATIC", g_url.empty() ? T(L"Файл отчёта нужно будет передать автору вручную.", L"You will give the report file to the author by hand.")
                                    : T(L"Отчёт придёт автору на почту.", L"The report goes to the author by e-mail."), SS_NOPREFIX, ID_STATUS);
        mk(L"BUTTON", T(L"Что будет отправлено", L"What will be sent"), WS_TABSTOP, ID_PREVIEW);
        mk(L"BUTTON", T(L"Отправить", L"Send"), WS_TABSTOP | BS_DEFPUSHBUTTON, ID_SEND);
        mk(L"BUTTON", T(L"Не отправлять", L"Don't send"), WS_TABSTOP, ID_CLOSE);
        if (g_r->noFiles && !g_url.empty()) EnableWindow(GetDlgItem(w, ID_SEND), FALSE);
        layout(w); return 0; }
    case WM_DPICHANGED: {
        if (g_forceDpi) return 0;
        g_dpi = HIWORD(wp); makeFonts(); RECT *rc = (RECT *)lp;
        SetWindowPos(w, nullptr, rc->left, rc->top, rc->right - rc->left, rc->bottom - rc->top, SWP_NOZORDER | SWP_NOACTIVATE); layout(w); return 0; }
    case WM_CTLCOLORSTATIC: { HDC dc = (HDC)wp; SetBkMode(dc, TRANSPARENT); int id = GetDlgCtrlID((HWND)lp);
        if (id == ID_STATUS) SetTextColor(dc, RGB(0, 70, 160)); else if (id == ID_TECH || id == ID_CODE || id == ID_CONTACTNOTE) SetTextColor(dc, RGB(110, 110, 110));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW); }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_PREVIEW: takeInput(w); showPreview(w); return 0;
        case IDCANCEL: case ID_CLOSE: closeMain(w); return 0;
        case ID_SEND:
            if (g_busy || g_sentOk) return 0;
            if (g_url.empty() || g_handMode) { doByHand(w); return 0; }
            if (!takeInput(w)) { setStatus(w, T(L"Не удалось собрать архив.", L"Could not build the zip.")); return 0; }
            g_busy = true; EnableWindow(GetDlgItem(w, ID_SEND), FALSE);
            setStatus(w, T(L"Отправка...", L"Sending..."));
            { SendJob *j = new SendJob{w, false, ws()}; HANDLE t = CreateThread(nullptr, 0, SendThread, j, 0, nullptr); if (t) CloseHandle(t); }
            return 0;
        }
        break;
    case WM_SENT: {
        SendJob *j = (SendJob *)lp; g_busy = false; EnableWindow(GetDlgItem(w, ID_SEND), TRUE);
        if (!g_r->noFiles) writeText(g_r->dir + L"send_result.txt", j->ok ? ws(L"OK") : L"FAIL " + j->err);   // local note only, never contains the url
        if (g_closeAfterSend) { delete j; DestroyWindow(w); return 0; }
        if (j->ok) { g_sentOk = true; EnableWindow(GetDlgItem(w, ID_SEND), FALSE); SetDlgItemTextW(w, ID_CLOSE, T(L"Закрыть", L"Close"));
                     setStatus(w, T(L"Отправлено. Сервер подтвердил получение.", L"Sent. The server confirmed it.")); }
        else { g_handMode = true; SetDlgItemTextW(w, ID_SEND, T(L"Вручную", L"By hand"));
               setStatus(w, fmt(T(L"Не отправлено: %s. Можно передать файл вручную.", L"Not sent: %s. You can give the file by hand."), j->err.c_str())); }
        delete j; return 0; }
    case WM_CLOSE: closeMain(w); return 0;
    case WM_TIMER: if (wp == 1) DestroyWindow(w); return 0;   // background send took too long: give up, the zip stays on disk
    case WM_DESTROY: PostQuitMessage(0); return 0;   // closing by X = do not send, final
    }
    return DefWindowProcW(w, m, wp, lp);
}
// At most one report window on the PC, and none within 2 minutes after the last one: then the report is written quietly.
static ws windowStateFile() { return fallbackDir(false) + L"last_window.txt"; }
static void touchWindowState() { ws f = windowStateFile(); makeDirs(dirName(f)); FILETIME n; GetSystemTimeAsFileTime(&n); ULONGLONG v = ft64(n); writeFile(f, &v, sizeof(v)); }
static bool windowRecently() {
    std::vector<BYTE> d; if (!readFile(windowStateFile(), d) || d.size() != 8) return false;
    ULONGLONG v; memcpy(&v, d.data(), 8); FILETIME n; GetSystemTimeAsFileTime(&n);
    return ft64(n) >= v && ft64(n) - v < 120ULL * 10000000ULL;
}
static bool g_noRule = false;   // test build: -norule skips the 2-minute rule (the one-window mutex stays)
static int runUI(Report &r) {
#ifdef NMTEG_TEST
    // test build: the window may exist only on an own hidden desktop, never on the visible "Default" desktop
    { wchar_t name[256] = L""; DWORD n = 0; GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, name, sizeof(name), &n);
      if (!_wcsicmp(name, L"Default") || !_wcsicmp(name, L"Winlogon") || !name[0]) return 40; }
    HANDLE wm = CreateMutexW(nullptr, TRUE, L"Global\\NMTEGReport_Window_Test");
#else
    HANDLE wm = CreateMutexW(nullptr, TRUE, L"Global\\NMTEGReport_Window");
#endif
    if (!wm) wm = CreateMutexW(nullptr, TRUE, L"Local\\NMTEGReport_Window");
    if (GetLastError() == ERROR_ALREADY_EXISTS || (windowRecently() && !g_noRule)) { if (wm) CloseHandle(wm); return 41; }   // quiet: report is on the disk
    touchWindowState();
    g_r = &r; INITCOMMONCONTROLSEX ic = {sizeof(ic), ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic);
    WNDCLASSW wc = {}; wc.lpfnWndProc = MainProc; wc.hInstance = GetModuleHandleW(nullptr); wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"NMTEGReport"; wc.hIcon = LoadIcon(nullptr, IDI_WARNING); RegisterClassW(&wc);
    wc.lpfnWndProc = PreviewProc; wc.lpszClassName = L"NMTEGPreview"; RegisterClassW(&wc);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    g_main = CreateWindowExW(0, L"NMTEGReport", T(L"Отчёт о вылете игры", L"Game crash report"), style, 0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    if (!g_main) { CloseHandle(wm); return 2; }
    RECT wr; GetWindowRect(g_main, &wr); const RECT work = workArea(nullptr);
    SetWindowPos(g_main, nullptr, (work.left + work.right - (wr.right - wr.left)) / 2, (work.top + work.bottom - (wr.bottom - wr.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(g_main, SW_SHOWNORMAL); SetForegroundWindow(g_main);
#ifdef NMTEG_TEST
    if (!g_testClip.empty()) layout(g_main);
#endif
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { if (!IsDialogMessageW(g_main, &m)) { TranslateMessage(&m); DispatchMessageW(&m); } }
    touchWindowState(); CloseHandle(wm);
    return 0;
}

// --------------------------------------------------------------------------------------------------------------- main
static ws defaultUserData() {
    PWSTR p = nullptr; ws r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p))) { r = addSlash(p) + L"Command and Conquer Generals Zero Hour Data\\"; CoTaskMemFree(p); }
    return r;
}
static ws quoteArg(const ws &a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == ws::npos) return a;
    ws o = L"\""; int bs_ = 0;
    for (wchar_t c : a) { if (c == L'\\') { bs_++; continue; } if (c == L'"') o.append(bs_ * 2 + 1, L'\\'); else o.append(bs_, L'\\'); bs_ = 0; o += c; }
    o.append(bs_ * 2, L'\\'); return o + L"\"";
}
static void loadIni(const ws &exeDir) {
    std::vector<BYTE> d; if (!readFile(exeDir + L"NMTEGReport.ini", d, 65536)) return;
    bs s((const char *)d.data(), d.size()); if (s.compare(0, 3, "\xEF\xBB\xBF") == 0) s.erase(0, 3);
    ws w = widen(s); size_t a = 0;
    while (a < w.size()) {
        size_t b = w.find(L'\n', a); if (b == ws::npos) b = w.size();
        ws line = trim(w.substr(a, b - a)); size_t eq = line.find(L'=');
        if (eq != ws::npos && line[0] != L';' && line[0] != L'#') {
            ws k = lower(trim(line.substr(0, eq))), v = trim(line.substr(eq + 1));
            if (k == L"url") g_url = urlAllowed(v) ? v : L"";
            if (k == L"language") g_ru = lower(v) != L"en";
        }
        a = b + 1;
    }
}

// "C:\dir\" would make CommandLineToArgvW read \" as a quote character and glue the next arguments on;
// a backslash right before a closing quote (quote followed by space or end) is dropped
static ws fixCmdLine(const wchar_t *c) {
    ws s(c), o; bool inq = false;
    for (size_t i = 0; i < s.size(); i++) {
        wchar_t ch = s[i];
        if (ch == L'"') inq = !inq;
        if (inq && ch == L'\\') {
            size_t j = i; while (j < s.size() && s[j] == L'\\') j++;
            if (j < s.size() && s[j] == L'"' && (j + 1 == s.size() || s[j + 1] == L' ' || s[j + 1] == L'\t')) { i = j - 1; continue; }   // drop the backslashes
            o.append(s, i, j - i); i = j - 1; continue;
        }
        o += ch;
    }
    return o;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    g_ru = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN;
    initPrivacy();
    wchar_t me[MAX_PATH]; GetModuleFileNameW(nullptr, me, MAX_PATH);
    loadIni(dirName(me));
    int argc = 0; ws cl = fixCmdLine(GetCommandLineW()); LPWSTR *argv = CommandLineToArgvW(cl.c_str(), &argc);
    Game g; bool watch = false, noui = false; ws launchExe, launchArgs, showDir; HANDLE inh = nullptr;
    for (int i = 1; i < argc; i++) {
        ws a = lower(argv[i]); auto next = [&]() -> ws { return i + 1 < argc ? ws(argv[++i]) : ws(); };
        if (a == L"-watch") watch = true;
        else if (a == L"-handle") inh = (HANDLE)(ULONG_PTR)_wcstoui64(next().c_str(), nullptr, 0);
        else if (a == L"-pid") g.pid = (DWORD)_wtoi(next().c_str());
        else if (a == L"-ctime") g.ctime = _wcstoui64(next().c_str(), nullptr, 10);
        else if (a == L"-userdata") g.userdata = addSlash(next());
        else if (a == L"-exe") g.exe = next();
        else if (a == L"-ver") g.ver = next();
        else if (a == L"-noui") noui = true;
        else if (a == L"-lang") g_ru = lower(next()) != L"en";
#ifdef NMTEG_TEST
        else if (a == L"-show") showDir = addSlash(next());
        else if (a == L"-handtest") g_handTest = next();
        else if (a == L"-norule") g_noRule = true;
        else if (a == L"-dpi") g_forceDpi = (UINT)_wtoi(next().c_str());
        else if (a == L"-clip") g_testClip = next();
        else if (a == L"-work") swscanf_s(next().c_str(), L"%ldx%ld", &g_testWork.cx, &g_testWork.cy);
        else if (a == L"-sendtest") g_sendTest = true;
        else if (a == L"-url") { ws u = next(); g_url = urlAllowed(u) ? u : L""; }
        else if (a == L"-cleanlog") {
            const ws in = next(), out = next(); g_logCut = next() == L"cut"; const RunLog log = readRunLog(in);
            return writeText(out, log.text + fmt(L"left out: %d, bytes: %llu, part: %d\r\n", log.leftOut, log.size, log.skipped ? 1 : 0)) ? 0 : 3;
        }
        else if (a == L"-user") { g_user = next(); g_profile = L"C:\\Users\\" + g_user; g_docs.clear(); collectNames(); }
        else if (a == L"-folder") { g_profile = L"C:\\Users\\" + next(); collectNames(); }     // after -user
        else if (a == L"-docs") { g_docs.push_back(addSlash(next())); collectNames(); }
        else if (a == L"-pc") { g_pc = next(); g_pcDns = g_pc; }
        else if (a == L"-hide") {   // <file> <text|bytes> <file>: the names of -user and -pc taken out
            std::vector<BYTE> d; readFile(next(), d); const bool text = next() == L"text"; const ws to = next();
            if (text) return writeText(to, privacy(widen(bs((const char *)d.data(), d.size())), true)) ? 0 : 3;
            for (const ws &n : g_people) blankNameInBytes(d, n);
            blankNameInBytes(d, g_pc); return writeFile(to, d.data(), d.size()) ? 0 : 3;
        }
        else if (a == L"-cards") g_testCards = next();
        else if (a == L"-freemb") g_testFree = _wtoi(next().c_str());
        else if (a == L"-explain") {    // <record or -> <exit code> <file>: only what the window would say
            const ws in = next(); Facts f; f.code = (DWORD)wcstoul(next().c_str(), nullptr, 16); f.kv = readKeyValues(in, nullptr); f.record = !f.kv.empty(); f.userdata = g.userdata; f.cards = workingCards();
            if (g_testFree >= 0) f.freeMB = g_testFree;
            if (g_simDiskFull) f.writeError = g_simDiskFull == 5 ? ERROR_ACCESS_DENIED : ERROR_DISK_FULL;
            const Told t = explain(f); return writeText(next(), widen(t.id) + L"\r\n" + t.title + L"\r\n" + t.advice + L"\r\n") ? 0 : 3;
        }
        else if (a == L"-simdiskfull") g_simDiskFull = _wtoi(next().c_str());
#endif
        else if (a == L"-launch") { launchExe = next(); for (int k = i + 1; k < argc; k++) launchArgs += L" " + quoteArg(argv[k]); break; }
    }
#ifdef NMTEG_TEST
    // a window for an existing report (tests, picture of the dialog; hidden desktop only)
    if (!showDir.empty()) {
        Report r; r.dir = showDir; ws d = showDir.substr(0, showDir.size() - 1); r.name = baseName(d);
        std::vector<BYTE> t; readFile(showDir + L"report.txt", t); bs ts((const char *)t.data(), t.size()); if (ts.compare(0, 3, "\xEF\xBB\xBF") == 0) ts.erase(0, 3); r.text = widen(ts);
        r.exitCode = 0xC0000005;
        { size_t p = r.text.find(T(L"Код выхода: ", L"Exit code: ")); if (p != ws::npos) { p += wcslen(T(L"Код выхода: ", L"Exit code: ")); r.exitCode = (DWORD)wcstoul(r.text.c_str() + p, nullptr, 16); } }
        r.exitName = codeName(r.exitCode);
        { Facts f; f.code = r.exitCode; f.kv = readKeyValues(showDir + L"lastrun.txt", nullptr); f.record = !f.kv.empty(); f.cards = workingCards(); const Told told = explain(f); r.title = told.title; r.advice = told.advice; r.label = told.label; }
        WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((showDir + L"Crash*.dmp").c_str(), &fd); if (h != INVALID_HANDLE_VALUE) { r.smallDump = showDir + fd.cFileName; FindClose(h); }
        if (fileExists(showDir + L"replay_clean.rep")) r.replayClean = showDir + L"replay_clean.rep";
        if (fileExists(showDir + L"lastrun.txt")) r.lastrunCopy = showDir + L"lastrun.txt";
        r.zip = addSlash(dirName(d)) + r.name + L".zip"; r.version = L"?";
        return runUI(r);
    }
#endif
    if (!g.userdata.empty()) { g_docs.push_back(g.userdata); collectNames(); }
    // get the game process
    if (!launchExe.empty()) {
        if (g.exe.empty()) g.exe = launchExe;
        if (g.userdata.empty()) {
            ws la = lower(launchArgs); size_t p = la.find(L"-userdatadir");
            if (p != ws::npos) { int n = 0; LPWSTR *av = CommandLineToArgvW((L"x " + launchArgs.substr(p)).c_str(), &n); if (n >= 3) g.userdata = addSlash(av[2]); LocalFree(av); }
            else g.userdata = defaultUserData();
        }
        ws cmd = quoteArg(launchExe) + launchArgs;
        STARTUPINFOW si = {sizeof(si)}; PROCESS_INFORMATION pi;
        if (!CreateProcessW(launchExe.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dirName(launchExe).empty() ? nullptr : dirName(launchExe).c_str(), &si, &pi)) return 20;
        CloseHandle(pi.hThread); g.h = pi.hProcess; g.pid = pi.dwProcessId;
    } else if (watch) {
        if (inh && GetProcessId(inh) == g.pid && g.pid) g.h = inh;
        else if (g.pid) {
            g.h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, g.pid);
            FILETIME c, e, k, u;
            if (g.h && g.ctime && GetProcessTimes(g.h, &c, &e, &k, &u) && ft64(c) != g.ctime) { CloseHandle(g.h); g.h = nullptr; }   // PID reused
        }
        if (!g.h) return 21;
        if (g.userdata.empty()) g.userdata = defaultUserData();
        if (g.exe.empty()) { wchar_t p[MAX_PATH]; DWORD n = MAX_PATH; if (QueryFullProcessImageNameW(g.h, 0, p, &n)) g.exe = p; }
    } else return 22;
    // one watcher per game process
    HANDLE mtx = CreateMutexW(nullptr, TRUE, (L"Local\\NMTEGReport_" + fmt(L"%u", g.pid)).c_str());
    if (GetLastError() == ERROR_ALREADY_EXISTS) { if (!launchExe.empty()) { WaitForSingleObject(g.h, INFINITE); } return 23; }
    // The game sets this event at its normal end (CrashRecord::finish), the proof of it without the disk. An older game never does.
    HANDLE ended = CreateEventW(nullptr, TRUE, FALSE, (L"Local\\NMTEGReport_End_" + fmt(L"%u", g.pid)).c_str());
    SetPriorityClass(GetCurrentProcess(), IDLE_PRIORITY_CLASS);
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
    // wait: no CPU, nothing held
    WaitForSingleObject(g.h, INFINITE);
    DWORD code = 0; GetExitCodeProcess(g.h, &code);
    FILETIME c = {}, e = {}, k, u; GetProcessTimes(g.h, &c, &e, &k, &u);
    ULONGLONG createT = ft64(c), exitT = ft64(e); if (!exitT) { FILETIME n; GetSystemTimeAsFileTime(&n); exitT = ft64(n); }
    CloseHandle(g.h);
    const bool normalEnd = ended && WaitForSingleObject(ended, 0) == WAIT_OBJECT_0; if (ended) CloseHandle(ended);
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    ws lastrun = addSlash(g.userdata) + L"CrashDumps\\" + fmt(L"lastrun_%u.txt", g.pid);
    auto kv = readKeyValues(lastrun, nullptr);
    if (code == 0 && (normalEnd || lower(kv[L"state"]) == L"clean_exit")) { DeleteFileW(lastrun.c_str()); return 0; }
    if (normalEndWithoutRecord(g, code, createT, exitT)) return 0;
    Sleep(3000);   // Windows Error Reporting writes its events a moment after the end
    Report r; int rc = buildReport(g, code, createT, exitT, r);
    if (!r.noFiles) rebuildZip(r, false, L"");
#ifdef NMTEG_TEST
    if (g_sendTest) { ws err; bool ok = !g_url.empty() && sendReport(r, err); writeText(r.dir + L"sendtest.txt", ok ? L"OK" : L"FAIL " + err); return ok ? rc : 30; }
#endif
#ifdef NMTEG_TEST
    if (!g_handTest.empty() && noui) { sendByHand(nullptr, r); return rc; }
#endif
    if (noui) return rc;
    int ui = runUI(r);
    ReleaseMutex(mtx);
    return ui == 40 ? 40 : ui == 41 ? 41 : rc;
}
