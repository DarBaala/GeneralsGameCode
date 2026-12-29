// Test of FocusGuard.cpp together with the change of the display mode in dx8wrapper.cpp, in an imitation of Windows: no window,
// no message and no change of the screen is real. In the Git Bash with the environment of the compiler:
//   sh NMTEG/tests/focus_guard.sh <folder for the output> [-v]
// The exit code is the number of failed checks. -v shows the lines that the game would write into its log.
#include "PreRTS.h"
#include <stdarg.h>
#include <string.h>

static int s_failed = 0;
static bool s_verbose = false;
#define CHECK(x) do { if (!(x)) { ++s_failed; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

// ---- the imitation of Windows. The number of a program is its process, its thread and its window. ----
enum { GAME = 1, EXPLORER, OTHER, FIREWALL };
static const WCHAR *const s_paths[] = { L"", L"C:\\Games\\generalszh.exe", L"C:\\Windows\\explorer.exe", L"C:\\Tools\\other.exe",
	L"C:\\Windows\\System32\\rundll32.exe" };
struct Size { int w, h; };
static struct Desktop
{
	ULONGLONG now;
	Size native, size, window;		// the screen without the game, the screen now, the window of the game
	Size kept;						// what Windows keeps for this monitor
	int front;
	bool minimized, keys[256];
	POINT cursor;
	UINT stepTimer, modeTimer;
	int minimizes, takes, changes;
	bool refuses[2];				// Windows does not set the mode: with a rate, without one
	int thief;						// comes to the front through the next change of the display mode ..
	int thiefDelay;					// .. so many ms after it, 0: during the change
	ULONGLONG thiefAt;
} w;
static const HWND WINDOW = (HWND)(size_t)GAME;
static void giveFront(int program);
static void changeScreen(Size size)
{
	++w.changes;
	w.now += 1500;
	w.size = size;
	if (w.thief == 0)
		return;
	if (w.thiefDelay != 0)
		w.thiefAt = w.now + w.thiefDelay;
	else
	{
		const int thief = w.thief;
		w.thief = 0;
		giveFront(thief);
	}
}
ULONGLONG fakeGetTickCount64() { return w.now; }
DWORD fakeGetCurrentProcessId() { return GAME; }
HANDLE fakeOpenProcess(DWORD, BOOL, DWORD process) { return (HANDLE)(size_t)process; }
HANDLE fakeOpenThread(DWORD, BOOL, DWORD thread) { return (HANDLE)(size_t)thread; }
DWORD fakeGetProcessIdOfThread(HANDLE thread) { return (DWORD)(size_t)thread; }
BOOL fakeCloseHandle(HANDLE) { return TRUE; }
BOOL fakeQueryFullProcessImageNameW(HANDLE process, DWORD, WCHAR *path, DWORD *) { wcscpy_s(path, 1024, s_paths[(size_t)process]); return TRUE; }
UINT fakeGetWindowsDirectoryW(WCHAR *path, UINT size) { wcscpy_s(path, size, L"C:\\Windows"); return 10; }
HWND fakeGetForegroundWindow() { return (HWND)(size_t)w.front; }
DWORD fakeGetWindowThreadProcessId(HWND window, DWORD *process) { *process = (DWORD)(size_t)window; return *process; }
SHORT fakeGetAsyncKeyState(int key) { const bool pressed = w.keys[key]; w.keys[key] = false; return pressed ? 1 : 0; }
BOOL fakeIsIconic(HWND window) { return window == WINDOW && w.minimized; }
BOOL fakeIsWindowVisible(HWND) { return TRUE; }
BOOL fakeGetCursorPos(POINT *point) { *point = w.cursor; return TRUE; }
BOOL fakeGetWindowRect(HWND, RECT *rect) { SetRect(rect, 0, 0, w.window.w, w.window.h); return TRUE; }
int fakeGetClassNameW(HWND, WCHAR *name, int size) { wcscpy_s(name, size, L"Window"); return 6; }
HMODULE fakeLoadLibraryExW(const WCHAR *, HANDLE, DWORD) { return nullptr; }
BOOL fakeSetForegroundWindow(HWND) { ++w.takes; giveFront(GAME); return TRUE; }
UINT_PTR fakeSetTimer(HWND, UINT_PTR id, UINT, TIMERPROC);
BOOL fakeKillTimer(HWND, UINT_PTR id);
BOOL fakeShowWindow(HWND, int command);
HMONITOR fakeMonitorFromWindow(HWND, DWORD) { return nullptr; }
BOOL fakeGetMonitorInfo(HMONITOR, MONITORINFO *info) { SetRect(&info->rcMonitor, 0, 0, w.size.w, w.size.h); return TRUE; }
BOOL fakeEnumDisplaySettings(const char *, DWORD index, DEVMODEA *mode)
{
	const Size sizes[] = { { 1024, 768 }, { 1920, 1080 }, { 3840, 2160 } };
	const Size size = index == ENUM_CURRENT_SETTINGS ? w.size : index == ENUM_REGISTRY_SETTINGS ? w.kept : index < 3 ? sizes[index] : Size();
	mode->dmPelsWidth = size.w; mode->dmPelsHeight = size.h; mode->dmDisplayFrequency = 60; mode->dmBitsPerPel = 32;
	mode->dmDisplayFlags = 0;
	return size.w != 0;
}
LONG fakeChangeDisplaySettingsEx(const char *, DEVMODEA *mode, HWND, DWORD, void *)
{
	if (mode != nullptr && w.refuses[mode->dmDisplayFrequency != 0 ? 0 : 1])
		return DISP_CHANGE_BADMODE;
	const Size size = { mode != nullptr ? (int)mode->dmPelsWidth : 0, mode != nullptr ? (int)mode->dmPelsHeight : 0 };
	changeScreen(mode != nullptr ? size : w.native);
	return DISP_CHANGE_SUCCESSFUL;
}
#undef GetMonitorInfo
#undef MONITORINFOEX
#undef EnumDisplaySettings
#undef ChangeDisplaySettingsEx
#undef DEVMODE
#define DEVMODE DEVMODEA
#define MONITORINFOEX MONITORINFOEXA
#define GetTickCount64 fakeGetTickCount64
#define GetCurrentProcessId fakeGetCurrentProcessId
#define OpenProcess fakeOpenProcess
#define OpenThread fakeOpenThread
#define GetProcessIdOfThread fakeGetProcessIdOfThread
#define CloseHandle fakeCloseHandle
#define QueryFullProcessImageNameW fakeQueryFullProcessImageNameW
#define GetWindowsDirectoryW fakeGetWindowsDirectoryW
#define GetForegroundWindow fakeGetForegroundWindow
#define GetWindowThreadProcessId fakeGetWindowThreadProcessId
#define GetAsyncKeyState fakeGetAsyncKeyState
#define IsIconic fakeIsIconic
#define IsWindowVisible fakeIsWindowVisible
#define GetCursorPos fakeGetCursorPos
#define GetWindowRect fakeGetWindowRect
#define GetClassNameW fakeGetClassNameW
#define LoadLibraryExW fakeLoadLibraryExW
#define SetForegroundWindow fakeSetForegroundWindow
#define SetTimer fakeSetTimer
#define KillTimer fakeKillTimer
#define ShowWindow fakeShowWindow
#define MonitorFromWindow fakeMonitorFromWindow
#define GetMonitorInfo fakeGetMonitorInfo
#define EnumDisplaySettings fakeEnumDisplaySettings
#define ChangeDisplaySettingsEx fakeChangeDisplaySettingsEx

// ---- the code under test ----
#define WWDEBUG_SAY(x)
static int ResolutionWidth, ResolutionHeight;
static bool IsInitted = true, IsWindowed = false;
static HWND _Hwnd = WINDOW;
struct DX8Wrapper { static void Set_Display_Mode_Active(bool active); static bool Resize_And_Position_Window();
	static bool Get_Desktop_Size(int &width, int &height); };
#include "display_mode.inc"	// cut out of dx8wrapper.cpp by focus_guard.sh
struct Success { operator bool() const { return true; } };
static bool operator,(bool result, Success) { return result; }	// so that a source tree where the change returns nothing can be tested too
bool DX8Wrapper::Resize_And_Position_Window()
{
	const bool success = (Set_Fullscreen_Display_Mode(_Hwnd, ResolutionWidth, ResolutionHeight), Success());
	w.window = { ResolutionWidth, ResolutionHeight };
	return success;
}
#include "FocusGuard.cpp"

static GlobalData s_data = {};
GlobalData *TheGlobalData = &s_data;
GameEngine *TheGameEngine = nullptr;
static char s_log[8000];
void MatchLog::event(const char *format, ...)
{
	char line[400];
	va_list list;
	va_start(list, format);
	vsnprintf(line, sizeof(line), format, list);
	va_end(list);
	strcat_s(s_log, line);
	strcat_s(s_log, "\n");
	if (s_verbose)
		printf("  %6llu  %s\n", w.now, line);
}

// ---- the rest of the imitation ----
UINT_PTR fakeSetTimer(HWND, UINT_PTR id, UINT, TIMERPROC) { if (id == TIMER_STEP) w.stepTimer = 1; if (id == TIMER_MODE) w.modeTimer = 1; return id; }
BOOL fakeKillTimer(HWND, UINT_PTR id) { if (id == TIMER_STEP) w.stepTimer = 0; if (id == TIMER_MODE) w.modeTimer = 0; return TRUE; }
BOOL fakeShowWindow(HWND, int command)
{
	w.minimized = command == SW_SHOWMINNOACTIVE;
	w.minimizes += w.minimized;
	FocusGuard::onMessage(WINDOW, WM_SIZE, w.minimized ? SIZE_MINIMIZED : SIZE_RESTORED);
	return TRUE;
}
static void giveFront(int program)
{
	const int before = w.front;
	w.front = program;
	if ((before == GAME) != (program == GAME))
		FocusGuard::setActive(WINDOW, program == GAME, program == GAME ? before : program);
}
static void run(int ms)
{
	for (const ULONGLONG end = w.now + ms; w.now < end; )
	{
		w.now += 50;
		if (w.thiefAt != 0 && w.now >= w.thiefAt)
		{
			const int thief = w.thief;
			w.thief = 0;
			w.thiefAt = 0;
			giveFront(thief);
		}
		if (w.modeTimer)
			FocusGuard::onMessage(WINDOW, WM_TIMER, TIMER_MODE);
		if (w.stepTimer)
			FocusGuard::onMessage(WINDOW, WM_TIMER, TIMER_STEP);
	}
}
// The game runs for a minute in this resolution, the player clicked in the menu.
static void start(const char *name, int width, int height)
{
	if (s_verbose)
		printf("%s\n", name);
	s_guard = FocusLogic::Guard();
	s_loopSince = 0;
	_DisplayModeChanged = false;
	_DisplayModeAppActive = -1;
	_DisplayModeChangeTime = 0;
	const ULONGLONG now = w.now + 100000;
	w = Desktop();
	w.now = now;
	w.native = w.size = w.window = w.kept = { 3840, 2160 };
	w.front = GAME;
	ResolutionWidth = width;
	ResolutionHeight = height;
	DX8Wrapper::Resize_And_Position_Window();
	FocusGuard::start(WINDOW, SW_SHOW);
	FocusGuard::setActive(WINDOW, TRUE, 0);
	FocusGuard::onMessage(WINDOW, WM_TIMER, TIMER_LOOP);
	run(60000);
	w.keys[VK_LBUTTON] = true;
	w.changes = 0;
	s_log[0] = '\0';
}
// Like W3DDisplay::setDisplayMode: after a failure the resolution before comes back.
static bool setResolution(int width, int height)
{
	const int oldWidth = ResolutionWidth, oldHeight = ResolutionHeight;
	ResolutionWidth = width;
	ResolutionHeight = height;
	if (DX8Wrapper::Resize_And_Position_Window())
		return true;
	ResolutionWidth = oldWidth;
	ResolutionHeight = oldHeight;
	w.refuses[0] = w.refuses[1] = false;
	DX8Wrapper::Resize_And_Position_Window();
	return false;
}
static bool isGood(int width, int height)
{
	return w.front == GAME && !w.minimized && w.minimizes == 0 && w.size.w == width && w.size.h == height;
}

int main(int argc, char **argv)
{
	s_verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
	const Size sizes[][2] = { { { 1024, 768 }, { 3840, 2160 } }, { { 3840, 2160 }, { 1024, 768 } }, { { 1024, 768 }, { 1920, 1080 } } };
	const int programs[] = { EXPLORER, OTHER };
	for (int i = 0; i < 3; ++i)
	{
		const Size from = sizes[i][0], to = sizes[i][1];
		start("nobody takes the front", from.w, from.h);
		setResolution(to.w, to.h); run(20000);
		CHECK(isGood(to.w, to.h) && w.takes == 0);
		for (int p = 0; p < 2; ++p)
			for (int delay = 0; delay <= 2000; delay += 1000)
				for (int outside = 0; outside < 2; ++outside)
				{
					char name[100];
					sprintf_s(name, "%dx%d to %dx%d, %ls comes %d ms after the change, cursor %s", from.w, from.h, to.w, to.h,
						s_paths[programs[p]], delay, outside ? "outside" : "inside");
					start(name, from.w, from.h);
					if (outside)
						w.cursor = { 3000, 2000 };
					w.thief = programs[p];
					w.thiefDelay = delay;
					setResolution(to.w, to.h);
					run(20000);
					// The old code fails here at 1024x768 to 3840x2160.
					if (!isGood(to.w, to.h)) printf("not good: %s, minimized %d time(s)\n", name, w.minimizes);
					CHECK(isGood(to.w, to.h) && w.takes == 1);
				}
	}
	for (int i = 0; i < 2; ++i)
	{
		start("the player switches right after the change", 1024, 768);
		setResolution(i ? 1920 : 3840, i ? 1080 : 2160); run(1000);
		w.keys[VK_MENU] = true; giveFront(OTHER);
		CHECK(w.minimized && w.takes == 0 && w.size.w == 3840); run(20000); CHECK(w.minimized && w.front == OTHER);
		w.minimized = false; giveFront(GAME); run(20000);
		CHECK(w.front == GAME && !w.minimized && w.minimizes == 1 && w.size.w == (i ? 1920 : 3840));
	}
	start("the firewall asks right after the change", 1024, 768);
	w.thief = FIREWALL; w.thiefDelay = 500; setResolution(3840, 2160); run(20000);
	CHECK(w.minimized && w.takes == 0 && strstr(s_log, "a program of Windows"));
	start("the shell comes a minute after the change", 1024, 768);
	setResolution(3840, 2160); run(60000); giveFront(EXPLORER); run(20000);
	CHECK(w.minimized && w.minimizes == 1 && w.takes == 0);
	start("three changes, each one gives the front away", 1024, 768);
	for (int i = 0; i < 3; ++i)
	{
		w.thief = EXPLORER; setResolution(i == 1 ? 1024 : 3840, i == 1 ? 768 : 2160); run(20000);
		CHECK(isGood(i == 1 ? 1024 : 3840, i == 1 ? 768 : 2160) && w.takes == i + 1);
	}
	for (int thief = 0; thief < 2; ++thief)
	{
		start("Windows refuses the new resolution, from the size of the desktop", 3840, 2160);
		w.thief = thief ? EXPLORER : 0; w.refuses[0] = w.refuses[1] = true;
		CHECK(!setResolution(1024, 768)); run(20000); CHECK(isGood(3840, 2160) && w.window.w == 3840 && w.changes == 0);
		start("Windows refuses the new resolution, from another size", 1024, 768);
		w.thief = thief ? EXPLORER : 0; w.refuses[0] = w.refuses[1] = true;
		CHECK(!setResolution(1920, 1080)); run(20000); CHECK(isGood(1024, 768) && w.window.w == 1024 && w.takes == thief);
	}
	start("Windows refuses only the rate", 3840, 2160);
	w.refuses[0] = true; CHECK(setResolution(1920, 1080)); run(20000); CHECK(isGood(1920, 1080));
	start("the game waits in the background: no failure, the resolution comes with the return", 3840, 2160);
	w.keys[VK_MENU] = true; giveFront(OTHER); CHECK(setResolution(1920, 1080)); run(20000); CHECK(w.size.w == 3840);
	w.minimized = false; giveFront(GAME); run(20000); CHECK(w.size.w == 1920 && w.window.w == 1920);
#ifdef HAS_DESKTOP_SIZE
	{	// the size of the desktop for the default and the mark in the list
		int x, y;
		start("in the mode of the desktop", 3840, 2160);
		CHECK(DX8Wrapper::Get_Desktop_Size(x, y) && x == 3840 && y == 2160);
		start("in a mode of the game", 1024, 768);
		CHECK(w.size.w == 1024 && DX8Wrapper::Get_Desktop_Size(x, y) && x == 3840 && y == 2160);
		w.kept = {}; CHECK(DX8Wrapper::Get_Desktop_Size(x, y) && x == 3840 && y == 2160);
		w.keys[VK_MENU] = true; giveFront(OTHER); CHECK(DX8Wrapper::Get_Desktop_Size(x, y) && x == 3840 && y == 2160);
		start("another program has changed the mode for a time", 3840, 2160);
		w.size = { 1024, 768 }; CHECK(DX8Wrapper::Get_Desktop_Size(x, y) && x == 3840 && y == 2160);
		start("Windows keeps a size that this monitor does not have", 3840, 2160);
		w.size = { 1920, 1080 }; w.kept = { 5120, 2880 }; CHECK(DX8Wrapper::Get_Desktop_Size(x, y) && x == 1920 && y == 1080);
		start("the player gave the desktop a smaller size", 3840, 2160);
		w.size = w.kept = { 1920, 1080 }; CHECK(DX8Wrapper::Get_Desktop_Size(x, y) && x == 1920 && y == 1080);
	}
#endif
	printf(s_failed ? "%d checks failed\n" : "all checks passed\n", s_failed);
	return s_failed;
}
