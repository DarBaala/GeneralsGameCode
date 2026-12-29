// NMTEGRooms: room helper of the NMTEG patch. It talks to the game over stdin/stdout (text lines) and
// loopback UDP (data), and to Epic Online Services (a lobby per room, P2P for the data). It links the
// EOS SDK so that the game never has to. It ends when stdin closes. Protocol: NMTEG/rooms/README.md.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _CRT_RAND_S
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <mmsystem.h>
#include <wincred.h>
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#include <stdio.h>
#include <share.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <string>
#include <vector>
#include <deque>
#include <map>
#include <set>
#include "eos_sdk.h"
#include "eos_logging.h"
#include "eos_connect.h"
#include "eos_lobby.h"
#include "eos_p2p.h"
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "advapi32.lib")
using namespace std;

// ---------------------------------------------------------------- basics
static LARGE_INTEGER g_freq, g_t0;
static double now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return double(t.QuadPart - g_t0.QuadPart) / g_freq.QuadPart; }

static const char ALPHABET[] = "23456789ABCDEFGHJKMNPQRSTUVWXYZ"; // no 0 O 1 I L
static const int CODE_LEN = 6;
static const int MAX_PACKET = 1101;      // game packet with its port byte, without the number byte
static const char* SOCKET_NAME = "NMTEG";
static double LOST_LIMIT = 300.0;        // seconds without the lobby before "closed lost"; in a match only without any linked player
static const double REJOIN_FAST = 60.0;  // a match with links: tries every 5 s for this long, then every 20 s

// options
static string o_config, o_log, o_identityFile;
static double o_loseAt = 0, o_loseFor = 0; static bool o_loseSilent = false;
static bool o_identityNew = false, o_testTransport = false, o_relay = false;
static bool o_testSearch = false; // test only: "testsearch <code>" shows what a search finds
static bool o_missJoin = false, o_dropFirstTry = false; // test only: planted faults for the two repairs
static vector<int> o_testRoom; static int o_testRoomMe = 0; // test only: a room of helpers on these loopback ports, without Epic and without any sign-in
static double o_epicAt = 0, o_epicFor = 0; // test only, in such a room: Epic's services are out while the links stay
static int o_max = 8;
static bool o_testMark = false; // test only: open rooms of a test stand apart, a player never sees them; every other test switch turns it on too
static int o_testList = -1;     // test only: "list" answers with this many made up rooms, without Epic
static bool o_openRelay = false; // test only: open rooms only over Epic's relay, for all members

// log file: only with --log; never addresses, user ids, room codes or secrets
static FILE* g_log = nullptr;
static string g_code; // current room code, masked in the log
static string sanitize(const string& s)
{
	string r; r.reserve(s.size());
	for (size_t i = 0; i < s.size();) {
		size_t j = i; while (j < s.size() && isxdigit((unsigned char)s[j])) j++;
		if (j - i >= 8) { r += "#"; i = j; continue; }
		j = i; while (j < s.size() && (isalnum((unsigned char)s[j]) || s[j] == '-' || s[j] == '_')) j++;
		if (j - i >= 20) { r += "#"; i = j; continue; } // tokens, correlation ids
		j = i; int dots = 0; while (j < s.size() && (isdigit((unsigned char)s[j]) || s[j] == '.')) { if (s[j] == '.') dots++; j++; }
		if (dots >= 3 && j - i >= 7) { r += "#.#.#.#"; i = j; continue; }
		if (!g_code.empty() && s.compare(i, g_code.size(), g_code) == 0) { r += "######"; i += g_code.size(); continue; }
		unsigned char c = s[i]; r += (c < 32 || c == 127) ? '?' : (char)c; i++;
	}
	return r;
}
static void LOG(const char* fmt, ...)
{
	if (!g_log) return;
	static double win = -100; static int cnt = 0, skipped = 0;
	if (now() - win > 60) {
		if (skipped) fprintf(g_log, "(%d log lines skipped)\n", skipped);
		win = now(); cnt = 0; skipped = 0;
	}
	if (++cnt > 300) { skipped++; return; }
	char b[1024]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
	SYSTEMTIME st; GetLocalTime(&st);
	fprintf(g_log, "%02d:%02d:%02d.%03d %9.3f %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, now(), sanitize(b).c_str());
	fflush(g_log);
}

// output to the game: one line, then flush; a broken pipe ends the helper
static bool g_running = true;
static void say(const char* fmt, ...)
{
	char b[512]; va_list a; va_start(a, fmt); int n = vsnprintf(b, sizeof b - 2, fmt, a); va_end(a);
	if (n < 0) return; if (n > (int)sizeof b - 2) n = sizeof b - 2;
	b[n++] = '\n';
	DWORD w = 0;
	if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), b, n, &w, nullptr) || w != (DWORD)n) g_running = false;
	b[n - 1] = 0;
	if (strncmp(b, "room ", 5) == 0) LOG("> room ...");
	else if (strncmp(b, "list\troom", 9) == 0) return; // names of other players
	else LOG("> %s", b);
}

// ---------------------------------------------------------------- stdin reader thread
static CRITICAL_SECTION g_qcs;
static deque<string> g_lines;
static bool g_eof = false;
static HANDLE g_qev;
static DWORD WINAPI readerThread(void*)
{
	HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
	char b[4096]; DWORD n; string cur; bool skip = false;
	while (ReadFile(h, b, sizeof b, &n, nullptr) && n) {
		for (DWORD i = 0; i < n; i++) {
			char c = b[i];
			if (c == '\n') {
				if (!skip) { EnterCriticalSection(&g_qcs); if (g_lines.size() < 256) g_lines.push_back(cur); LeaveCriticalSection(&g_qcs); SetEvent(g_qev); }
				cur.clear(); skip = false;
			} else if (c != '\r' && !skip) {
				cur += c; if (cur.size() > 512) { cur.clear(); skip = true; } // too long: drop the whole line
			}
		}
	}
	EnterCriticalSection(&g_qcs); g_eof = true; LeaveCriticalSection(&g_qcs); SetEvent(g_qev);
	return 0;
}

// ---------------------------------------------------------------- loopback data sockets
static SOCKET g_ls = INVALID_SOCKET;  // game <-> helper
static SOCKET g_ts = INVALID_SOCKET;  // test transport between helpers (only --test-transport)
static unsigned g_rounds = 0; // of the main loop
static WSAEVENT g_lev = WSA_INVALID_EVENT, g_tev = WSA_INVALID_EVENT;
static int g_gamePort = 0, g_helperPort = 0, g_testPort = 0;
static sockaddr_in g_gameAddr;

static SOCKET openLoopback(int* port, WSAEVENT* ev, int want = 0)
{
	SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s == INVALID_SOCKET) return s;
	sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = htons((u_short)want);
	if (bind(s, (sockaddr*)&a, sizeof a) != 0) { closesocket(s); return INVALID_SOCKET; }
	int len = sizeof a; getsockname(s, (sockaddr*)&a, &len); *port = ntohs(a.sin_port);
	BOOL off = FALSE; DWORD ret = 0; WSAIoctl(s, SIO_UDP_CONNRESET, &off, sizeof off, nullptr, 0, &ret, nullptr, nullptr);
	int buf = 1 << 20; setsockopt(s, SOL_SOCKET, SO_RCVBUF, (char*)&buf, sizeof buf); setsockopt(s, SOL_SOCKET, SO_SNDBUF, (char*)&buf, sizeof buf);
	*ev = WSACreateEvent(); WSAEventSelect(s, *ev, FD_READ);
	return s;
}
static void setGamePort(int p)
{
	g_gamePort = p;
	g_gameAddr = {}; g_gameAddr.sin_family = AF_INET; g_gameAddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK); g_gameAddr.sin_port = htons((u_short)p);
}

// ---------------------------------------------------------------- EOS state
static EOS_HPlatform P = nullptr;
static EOS_HConnect C = nullptr;
static EOS_HLobby L = nullptr;
static EOS_HP2P N = nullptr;
static EOS_P2P_SocketId g_sock = { EOS_P2P_SOCKETID_API_LATEST, "NMTEG" };
static map<string, string> g_cfg;
static double g_netTimeout = 10.0;

static EOS_ProductUserId g_me = nullptr;
static string g_meStr;
static bool g_loggedIn = false, g_loginBusy = false, g_notifiesSet = false;
static double g_loginStart = 0, g_nextRelogin = 0;
static bool g_renewDue = false; // AuthExpiration came; retried until a sign-in succeeds
static string g_version;
static string g_release; // the release number ("2.7.0"), shown to a player whose version differs
static bool g_helloDone = false;

static string idStr(EOS_ProductUserId u)
{
	if (!u) return string();
	char b[EOS_PRODUCTUSERID_MAX_LENGTH + 1]; int32_t n = sizeof b;
	if (EOS_ProductUserId_ToString(u, b, &n) != EOS_EResult::EOS_Success) return string();
	return b;
}
static map<string, EOS_ProductUserId> g_ids;
static EOS_ProductUserId idOf(const string& s)
{
	auto it = g_ids.find(s); if (it != g_ids.end()) return it->second;
	EOS_ProductUserId u = EOS_ProductUserId_FromString(s.c_str()); g_ids[s] = u; return u;
}
static const char* rs(EOS_EResult r) { return EOS_EResult_ToString(r); }
static bool isNetworkError(EOS_EResult r)
{
	return r == EOS_EResult::EOS_NoConnection || r == EOS_EResult::EOS_TimedOut || r == EOS_EResult::EOS_ServiceFailure ||
		r == EOS_EResult::EOS_TooManyRequests || r == EOS_EResult::EOS_RequestInProgress || r == EOS_EResult::EOS_UnexpectedError;
}

// ---------------------------------------------------------------- room state
enum class St { Idle, Creating, Searching, Joining, WaitNumber, InRoom };
static St g_st = St::Idle;
static enum class Op { None, Create, Join } g_op = Op::None; // waiting for the sign-in
static double g_opStart = 0;
static int g_gen = 1;                 // bumped on leave; stale callbacks compare it
static string g_lobbyId;              // == room code
static int g_createTries = 0;
static int g_searchTries = 0;
static double g_nextSearch = 0, g_waitNumberUntil = 0;
static EOS_HLobbySearch g_search = nullptr;
static bool g_joinBusy = false, g_joinChecked = false, g_numberRetried = false;
static double g_numberRetryAt = 0;
static void startLeave(bool tell = true);
static bool g_searchLockSeen = false; // the found room was locked (reason for a kick while joining)

static bool g_roomSent = false;       // "room" told to the game
static int g_myNum = 0, g_ownerNum = 0;
static string g_tab[9];               // number table: index 1..8 -> user id text
static bool g_lockAttr = false, g_wantLock = false;
static string g_owner;                // owner user id text
static set<string> g_members;
static map<string, int> g_memberTestPort; // test transport: member -> loopback port
static bool g_lobbyDirty = false, g_wasOwner = false;
static bool g_updBusy = false, g_updDirty = false, g_needVer = false;
static int g_updFails = 0; static double g_updRetryAt = 0; static int g_updCount = 0; static double g_updWindow = 0;
static set<string> g_kicked;
static bool g_lost = false; static double g_lostSince = 0, g_nextRejoin = 0; static bool g_lostClosed = false;
static double g_nextCheck = 0;
static double g_linkedAt = 0;    // room lost during a match: when a player was linked last
static bool g_lostTold = false;  // the note that the match goes on without the room
static double g_epicFrom = 0;    // --test-lose-epic A:S: A s after the first link Epic does not answer for S s, the links work on
static bool testEpicOut() { return g_epicFrom && now() >= g_epicFrom && now() < g_epicFrom + o_epicFor; }

struct Peer { bool joined = false; int conn = 0; /*0 none 1 direct 2 relay 3 interrupted*/ double lastPing = 0; bool accepted = false;
	double tokens = 0, bytes = 0, lastFill = 0; unsigned dropped = 0; double sesChangedAt = 0; int lastKind = 1;
	double heardAt = -100, upAt = -100, attemptAt = 0, retryAt = 0; uint16_t theirMask = 0; // keepalives both ways
	int tries = 0; uint16_t upMask = 0; double upMaskAt = -100;
	double outTokens = 0, outFill = 0; deque<vector<uint8_t>> outQ; size_t outQBytes = 0; unsigned outDropped = 0; };
static const double RELAY_RATE = 600000.0;  // bytes per second towards a relayed player: Epic's relay drops bursts above ~700 KB/s
static const double RELAY_BURST = 64000.0;
static const size_t RELAY_QUEUE = 2u << 20;
static Peer g_peer[9];
static string g_peerSession[9];   // member attribute "s" of each number: random per helper process
static string g_session;
static uint16_t g_memberMask[9];
// Epic's local copy of a lobby can miss a join ("MemberData update failed on unknown user"). Repairs: the
// owner writes who is present (attribute "pm"), others add those; keepalives carry whom the sender hears
// both ways; a joiner without a number after 8 s joins again (the owner's copy may have missed it).
static map<string, double> g_leftAt; // when the local copy saw a member go
static double g_memberChangeAt = 0;
static bool g_hiddenOver = false; // the hidden member left: its next join is seen
static string g_hiddenMember;   // --test-miss-join: the local copy "never got" this member's join
static int g_dropTryPeer = 0;   // --test-drop-first-try: keepalives of this player's first try are dropped  // member attribute "m" of each number: whom it hears both ways
static string g_meshLine; static double g_meshSaid = 0;
static bool initiator(int n) { return g_myNum && g_myNum < n; } // only the lower number of a pair opens the link
static bool heard(int n) { return now() - g_peer[n].heardAt < 3; }
static bool linkUp(int n) { return heard(n) && (g_peer[n].theirMask & (1u << g_myNum)); }
static uint16_t peerMask(int n) // whom player n hears both ways: its member attribute, or its last keepalive
{
	uint16_t m = g_memberMask[n];
	if (now() - g_peer[n].upMaskAt < 3) m |= g_peer[n].upMask;
	return m;
}
static uint16_t myMask() { uint16_t m = 0; for (int n = 1; n <= 8; n++) if (n != g_myNum && linkUp(n)) m |= uint16_t(1u << n); return m; }

static int numOf(const string& id) { if (id.empty()) return 0; for (int n = 1; n <= 8; n++) if (g_tab[n] == id) return n; return 0; }
static bool amOwner() { return !g_owner.empty() && g_owner == g_meStr; }

// Open rooms: everybody finds them with "list". What the room shows comes from the game of the owner ("info").
static bool g_open = false;
static const char* const INFO_KEYS[] = { "pl", "sl", "gm", "mc", "mp", "hn", "tt" }; // players, places, game (1, 2), number of the map, name of the map, player name of the owner, title
static const int INFO_COUNT = 7;
static string g_info[INFO_COUNT]; static bool g_infoSet = false, g_infoDirty = false;
static set<string> g_banned;          // owner of an open room: marks of the players it removed
static bool g_relayOn = false;
static string markOf(const string& id) // not the id itself: enough to know the player again
{
	unsigned h = 2166136261u; for (unsigned char c : id) { h ^= c; h *= 16777619u; }
	char b[12]; snprintf(b, sizeof b, "%08x", h); return b;
}
static void setRelay(bool on) // counts for the links made from now on; one side is enough
{
	on = on || o_relay;
	if (!N || on == g_relayOn) return;
	g_relayOn = on;
	EOS_P2P_SetRelayControlOptions r = {}; r.ApiVersion = EOS_P2P_SETRELAYCONTROL_API_LATEST; r.RelayControl = on ? EOS_ERelayControl::EOS_RC_ForceRelays : EOS_ERelayControl::EOS_RC_AllowRelays;
	LOG("links %s: %s", on ? "only over the relay" : "direct where possible", rs(EOS_P2P_SetRelayControl(N, &r)));
}
// Text of another player: valid UTF-8 of the usual letters and signs, no controls, no marks that change the direction or pile up.
static string cleanText(const string& s, size_t maxChars)
{
	string r; size_t chars = 0; bool space = true;
	for (size_t i = 0; i < s.size() && chars < maxChars;) {
		unsigned char c = s[i]; int len = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
		if (!len || i + len > s.size()) { i++; continue; }
		unsigned u = len == 1 ? c : c & (0xFF >> (len + 1)); bool ok = true;
		for (int k = 1; k < len; k++) { if ((s[i + k] & 0xC0) != 0x80) ok = false; u = (u << 6) | (s[i + k] & 0x3F); }
		if (!ok) { i++; continue; }
		const string one = s.substr(i, len); i += len;
		if ((len == 2 && u < 0x80) || (len == 3 && u < 0x800) || len == 4) continue; // longer than needed, or no letter of our font
		if (u < 32 || (u >= 0x7F && u < 0xA0) || u == 0xAD || (u >= 0x300 && u < 0x370) || (u >= 0x483 && u < 0x48A) || (u >= 0x590 && u < 0x900) ||
			(u >= 0x1AB0 && u < 0x1B00) || (u >= 0x1DC0 && u < 0x1E00) || (u >= 0x200B && u < 0x2010) || (u >= 0x2028 && u < 0x2030) || (u >= 0x205F && u < 0x2070) ||
			(u >= 0x20D0 && u < 0x2100) || (u >= 0xD800 && u < 0xF900) || u >= 0xFB1D) continue;
		const bool sp = u == ' ' || u == 0xA0 || (u >= 0x2000 && u < 0x200B) || u == 0x3000;
		if (sp && space) continue;
		space = sp; r += sp ? string(" ") : one; chars++;
	}
	while (!r.empty() && r.back() == ' ') r.pop_back();
	return r;
}
static string cleanNumber(const string& s, int lo, int hi) { int v = atoi(s.c_str()); return to_string(max(lo, min(hi, v))); }
static void cleanInfo(string v[INFO_COUNT])
{
	v[1] = cleanNumber(v[1], 1, 8); v[0] = cleanNumber(v[0], 0, 8); v[2] = v[2] == "2" ? "2" : "1";
	if (v[3].size() != 8 || v[3].find_first_not_of("0123456789ABCDEF") != string::npos) v[3] = "00000000";
	v[4] = cleanText(v[4], 40); v[5] = cleanText(v[5], 12); v[6] = cleanText(v[6], 28);
}

static void resetRoom()
{
	g_open = false; g_infoSet = g_infoDirty = false; g_banned.clear(); setRelay(false);
	g_st = St::Idle; g_op = Op::None; g_gen++;
	g_lobbyId.clear(); g_code.clear(); g_roomSent = false; g_myNum = g_ownerNum = 0;
	for (int n = 0; n <= 8; n++) { g_tab[n].clear(); g_peer[n] = Peer(); g_peerSession[n].clear(); g_memberMask[n] = 0; }
	g_meshLine.clear();
	g_leftAt.clear(); g_memberChangeAt = 0; g_hiddenMember.clear(); g_hiddenOver = false; g_dropTryPeer = 0;
	g_joinChecked = false; g_numberRetried = false;
	g_lockAttr = g_wantLock = false; g_owner.clear(); g_members.clear(); g_memberTestPort.clear();
	g_lobbyDirty = false; g_wasOwner = false; g_updBusy = g_updDirty = false; g_updFails = 0; g_updRetryAt = 0; g_needVer = false; g_kicked.clear(); // the answer to an update of the old room is ignored (g_gen), so it cannot end "busy"
	g_lost = false; g_lostClosed = false; g_linkedAt = 0; g_lostTold = false;
	if (g_search) { EOS_LobbySearch_Release(g_search); g_search = nullptr; }
	if (N && g_me) { EOS_P2P_CloseConnectionsOptions o = {}; o.ApiVersion = EOS_P2P_CLOSECONNECTIONS_API_LATEST; o.LocalUserId = g_me; o.SocketId = &g_sock; EOS_P2P_CloseConnections(N, &o); }
}
static void fail(const char* word, const char* text)
{
	say("error %s %s", word, text);
	LOG("operation failed: %s %s", word, text);
}

// ---------------------------------------------------------------- transport (EOS P2P or the loopback test transport)
static double g_loseFrom = 0; // --test-lose-network A:S: A s after the first link nothing comes or goes for S s, the new address comes 4 s before the end
static bool testLost() { return g_loseFrom && now() >= g_loseFrom && now() < g_loseFrom + o_loseFor; }
static void transportSend(const string& to, uint8_t channel, const uint8_t* data, uint32_t len)
{
	if (testLost()) return;
	if (o_testTransport) {
		auto it = g_memberTestPort.find(to); if (it == g_memberTestPort.end()) return;
		uint8_t b[1300]; size_t idl = g_meStr.size(); if (idl > 64 || 2 + idl + len > sizeof b) return;
		b[0] = channel; b[1] = (uint8_t)idl; memcpy(b + 2, g_meStr.data(), idl); memcpy(b + 2 + idl, data, len);
		sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = htons((u_short)it->second);
		sendto(g_ts, (const char*)b, int(2 + idl + len), 0, (sockaddr*)&a, sizeof a);
		return;
	}
	if (!N || !g_me) return;
	EOS_P2P_SendPacketOptions s = {};
	s.ApiVersion = EOS_P2P_SENDPACKET_API_LATEST; s.LocalUserId = g_me; s.RemoteUserId = idOf(to); s.SocketId = &g_sock;
	s.Channel = channel; s.DataLengthBytes = len; s.Data = data; s.bAllowDelayedDelivery = EOS_TRUE;
	s.Reliability = EOS_EPacketReliability::EOS_PR_UnreliableUnordered;
	s.bDisableAutoAcceptConnection = EOS_TRUE; // links are opened only by acceptPeer: both sides opening at once crossed their signals
	EOS_P2P_SendPacket(N, &s);
}

static void sayConn(int n)
{
	const int c = g_peer[n].conn;
	if (c) say(c == 1 ? "peer %d connected direct" : c == 2 ? "peer %d connected relay" : "peer %d interrupted", n);
}
static void setConn(int n, int c)
{
	if (n < 1 || n > 8 || n == g_myNum || g_peer[n].conn == c) return;
	if (c == 3 && g_peer[n].conn == 0) return;
	g_peer[n].conn = c;
	if (c == 1 || c == 2) g_peer[n].lastKind = c;
	if (g_roomSent) sayConn(n);
}

// game data to player n: direct links get it at once; relayed links are paced, with a queue
static void sendData(int n, const uint8_t* data, uint32_t len)
{
	Peer& p = g_peer[n];
	if (!o_testTransport && !p.accepted) return; // no link yet: EOS would only warn
	if (o_testTransport || p.conn != 2) { transportSend(g_tab[n], 0, data, len); return; }
	double t = now();
	p.outTokens = min(RELAY_BURST, p.outTokens + (t - p.outFill) * RELAY_RATE); p.outFill = t;
	if (p.outQ.empty() && p.outTokens >= len) { p.outTokens -= len; transportSend(g_tab[n], 0, data, len); return; }
	if (p.outQBytes + len > RELAY_QUEUE) { p.outDropped++; return; }
	p.outQ.emplace_back(data, data + len); p.outQBytes += len;
}
static void flushPaced()
{
	double t = now();
	for (int n = 1; n <= 8; n++) {
		Peer& p = g_peer[n];
		if (p.outQ.empty()) continue;
		if (p.conn != 2 || g_tab[n].empty()) { // link changed: send the rest at once (or drop it)
			for (auto& v : p.outQ) if (!g_tab[n].empty()) transportSend(g_tab[n], 0, v.data(), (uint32_t)v.size());
			p.outQ.clear(); p.outQBytes = 0; continue;
		}
		p.outTokens = min(RELAY_BURST, p.outTokens + (t - p.outFill) * RELAY_RATE); p.outFill = t;
		while (!p.outQ.empty() && p.outTokens >= p.outQ.front().size()) {
			auto& v = p.outQ.front();
			p.outTokens -= v.size(); p.outQBytes -= v.size();
			transportSend(g_tab[n], 0, v.data(), (uint32_t)v.size());
			p.outQ.pop_front();
		}
	}
}

// data from another player -> game, with a per-sender limit against floods
static unsigned g_dropFlood = 0, g_dropBad = 0;
static void fromPeer(const string& from, uint8_t channel, const uint8_t* data, uint32_t len)
{
	int n = numOf(from);
	if (n == 0 || n == g_myNum) { g_dropBad++; return; }
	Peer& p = g_peer[n];
	if (channel == 1) { // keepalive: 'p', number, mask of the numbers it hears (2 bytes)
		if (n == g_dropTryPeer && p.tries <= 1) return; // planted fault
		if (len <= 16) {
			p.lastPing = p.heardAt = now();
			if (len >= 4 && data[0] == 'p') p.theirMask = uint16_t(data[2] | (data[3] << 8));
			if (len >= 6 && data[0] == 'p') { p.upMask = uint16_t(data[4] | (data[5] << 8)); p.upMaskAt = now(); }
			if (linkUp(n)) p.upAt = now();
			if (p.conn == 0 || p.conn == 3) setConn(n, o_testTransport ? 1 : p.lastKind); // traffic proves the link
		}
		return;
	}
	if (channel != 0 || len == 0 || len > MAX_PACKET) { g_dropBad++; return; }
	p.lastPing = now();
	if (p.conn == 0 || p.conn == 3) setConn(n, o_testTransport ? 1 : p.lastKind);
	double t = now();
	// up to 2000 packets and 2 MB per second, a burst of one second
	p.tokens = min(2000.0, p.tokens + (t - p.lastFill) * 2000.0);
	p.bytes = min(2.0e6, p.bytes + (t - p.lastFill) * 2.0e6);
	p.lastFill = t;
	if (p.tokens < 1 || p.bytes < len) { p.dropped++; g_dropFlood++; return; }
	p.tokens -= 1; p.bytes -= len;
	if (!g_gamePort) return;
	uint8_t b[MAX_PACKET + 1]; b[0] = (uint8_t)n; memcpy(b + 1, data, len);
	sendto(g_ls, (const char*)b, int(len + 1), 0, (sockaddr*)&g_gameAddr, sizeof g_gameAddr);
}

// targets: everybody in the table who is in the lobby; during a match also those who are away
static bool isTarget(int n)
{
	if (n < 1 || n > 8 || n == g_myNum || g_tab[n].empty()) return false;
	return g_members.count(g_tab[n]) || g_lockAttr || g_wantLock || g_lost;
}

static void pumpGame()
{
	uint8_t b[2048]; sockaddr_in a; int al;
	for (int i = 0; i < 4096; i++) {
		al = sizeof a;
		int n = recvfrom(g_ls, (char*)b, sizeof b, 0, (sockaddr*)&a, &al);
		if (n == SOCKET_ERROR) { if (WSAGetLastError() == WSAEWOULDBLOCK) break; continue; }
		if (!g_gamePort || a.sin_addr.s_addr != htonl(INADDR_LOOPBACK) || ntohs(a.sin_port) != g_gamePort) { g_dropBad++; continue; }
		if (n < 2 || n > MAX_PACKET + 1 || g_myNum == 0) { g_dropBad++; continue; }
		int to = b[0];
		if (to == 255) { for (int k = 1; k <= 8; k++) if (isTarget(k)) sendData(k, b + 1, n - 1); }
		else if (isTarget(to)) sendData(to, b + 1, n - 1);
		else g_dropBad++;
	}
}

static void pumpTransport()
{
	if (o_testTransport) {
		uint8_t b[2048]; sockaddr_in a; int al;
		for (int i = 0; i < 4096; i++) {
			al = sizeof a;
			int n = recvfrom(g_ts, (char*)b, sizeof b, 0, (sockaddr*)&a, &al);
			if (n == SOCKET_ERROR) { if (WSAGetLastError() == WSAEWOULDBLOCK) break; continue; }
			if (n < 3 || b[1] == 0 || 2 + b[1] > n || a.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) { g_dropBad++; continue; }
			string from((const char*)b + 2, b[1]);
			auto it = g_memberTestPort.find(from);
			if (it == g_memberTestPort.end() || it->second != ntohs(a.sin_port)) { g_dropBad++; continue; }
			fromPeer(from, b[0], b + 2 + b[1], uint32_t(n - 2 - b[1]));
		}
		return;
	}
	if (!N || !g_me) return;
	uint8_t b[EOS_P2P_MAX_PACKET_SIZE];
	for (int i = 0; i < 4096; i++) {
		EOS_P2P_ReceivePacketOptions r = {}; r.ApiVersion = EOS_P2P_RECEIVEPACKET_API_LATEST; r.LocalUserId = g_me; r.MaxDataSizeBytes = sizeof b;
		EOS_ProductUserId from = nullptr; EOS_P2P_SocketId si = {}; uint8_t ch = 0; uint32_t n = 0;
		if (EOS_P2P_ReceivePacket(N, &r, &from, &si, &ch, b, &n) != EOS_EResult::EOS_Success) break;
		if (testLost()) continue;
		fromPeer(idStr(from), ch, b, n);
	}
}

// Accepting also asks the other side for a link, so only the lower number calls it on its own; the higher
// one accepts when the request comes (answer = true).
static void acceptPeer(int n, bool answer = false)
{
	if (o_testTransport || !N || !g_me || g_peer[n].accepted || g_tab[n].empty() || n == g_myNum) return;
	if (!answer && (!initiator(n) || now() < g_peer[n].retryAt)) return;
	EOS_P2P_AcceptConnectionOptions a = {}; a.ApiVersion = EOS_P2P_ACCEPTCONNECTION_API_LATEST; a.LocalUserId = g_me; a.RemoteUserId = idOf(g_tab[n]); a.SocketId = &g_sock;
	if (EOS_P2P_AcceptConnection(N, &a) == EOS_EResult::EOS_Success) {
		g_peer[n].accepted = true; g_peer[n].attemptAt = now(); g_peer[n].tries++;
		if (o_dropFirstTry && !answer && !g_dropTryPeer) { g_dropTryPeer = n; LOG("test: the first try of the link to %d is dropped", n); }
	}
}
static void closePeer(int n)
{
	if (o_testTransport || !N || !g_me || g_tab[n].empty()) return;
	EOS_P2P_CloseConnectionOptions c = {}; c.ApiVersion = EOS_P2P_CLOSECONNECTION_API_LATEST; c.LocalUserId = g_me; c.RemoteUserId = idOf(g_tab[n]); c.SocketId = &g_sock;
	EOS_P2P_CloseConnection(N, &c);
	g_peer[n].accepted = false;
}

// Closes the P2P link to player n and opens the door again: after a restart of its helper the old link
// would otherwise block the new one until it times out (about 35 s).
static void resetPeerLink(int n)
{
	if (o_testTransport || !N || !g_me || g_tab[n].empty() || n == g_myNum) return;
	closePeer(n);
	if (g_peer[n].conn == 1 || g_peer[n].conn == 2) setConn(n, 3);
	g_peer[n].retryAt = now() + 0.5;
	LOG("p2p link to %d renewed", n);
}
// The own network came back (a new address): a link that is down is opened again at once instead of at the end of its try. The
// lower number of a pair does that itself; for the others a new session value makes them renew their link to this player.
static HANDLE g_addrEvent = nullptr; static OVERLAPPED g_addrOv = {}; static set<uint32_t> g_addrs; static double g_addrAt = 0;
static set<uint32_t> ownAddresses()
{
	set<uint32_t> r; ULONG size = 0; GetIpAddrTable(nullptr, &size, FALSE); vector<uint8_t> b(size + 512); size = (ULONG)b.size();
	MIB_IPADDRTABLE* t = (MIB_IPADDRTABLE*)b.data();
	if (GetIpAddrTable(t, &size, FALSE) == NO_ERROR) for (DWORD i = 0; i < t->dwNumEntries; i++) {
		const uint32_t a = ntohl(t->table[i].dwAddr);
		if (a && (a >> 24) != 127 && (a >> 16) != 0xA9FE) r.insert(a);
	}
	return r;
}
static void watchAddresses()
{
	if (!g_addrEvent) { g_addrEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr); g_addrs = ownAddresses(); }
	HANDLE h = nullptr; g_addrOv = {}; g_addrOv.hEvent = g_addrEvent; NotifyAddrChange(&h, &g_addrOv);
}
static void newSession() { unsigned a = 0, b = 0; rand_s(&a); rand_s(&b); char t[20]; snprintf(t, sizeof t, "%08x%08x", a, b); g_session = t; }
static void tickAddresses()
{
	if (o_loseFor && !g_loseFrom) for (int n = 1; n <= 8; n++) if (linkUp(n)) { g_loseFrom = now() + o_loseAt; break; }
	static bool s_back = false;
	if (g_loseFrom && !s_back && now() > g_loseFrom + o_loseFor - 4) { s_back = true; LOG("test: the network is back"); if (!o_loseSilent) g_addrAt = now(); }
	if (g_addrEvent && WaitForSingleObject(g_addrEvent, 0) == WAIT_OBJECT_0) { g_addrAt = now(); watchAddresses(); }
	if (!g_addrAt || now() - g_addrAt < 1) return; // the changes come in groups
	g_addrAt = 0;
	const set<uint32_t> old = g_addrs; g_addrs = ownAddresses();
	bool more = g_loseFrom && now() > g_loseFrom + o_loseFor - 4; for (uint32_t a : g_addrs) if (!old.count(a)) more = true;
	if (!more || !g_myNum || o_testTransport) return;
	bool ask = false; int down = 0;
	for (int n = 1; n <= 8; n++) if (n != g_myNum && !g_tab[n].empty() && !linkUp(n)) { down++; if (initiator(n)) { closePeer(n); g_peer[n].retryAt = 0; } else ask = true; }
	if (down) say("note the network of this computer is back, %d links are opened again", down);
	if (ask) { newSession(); g_lobbyDirty = true; }
}

static void EOS_CALL onNatType(const EOS_P2P_OnQueryNATTypeCompleteInfo* d)
{
	if (d->ResultCode != EOS_EResult::EOS_Success) { say("note router type: no answer (%s)", rs(d->ResultCode)); return; }
	say("note router type: %s", d->NATType == EOS_ENATType::EOS_NAT_Open ? "open" : d->NATType == EOS_ENATType::EOS_NAT_Moderate ? "moderate" : d->NATType == EOS_ENATType::EOS_NAT_Strict ? "strict" : "unknown");
}
static void EOS_CALL onP2PRequest(const EOS_P2P_OnIncomingConnectionRequestInfo* d)
{
	string id = idStr(d->RemoteUserId); int n = numOf(id);
	if (n && n != g_myNum) { g_peer[n].accepted = false; acceptPeer(n, true); }
	else LOG("p2p request from somebody outside the table ignored");
}
static void EOS_CALL onP2PEstablished(const EOS_P2P_OnPeerConnectionEstablishedInfo* d)
{
	int n = numOf(idStr(d->RemoteUserId));
	if (n) g_peer[n].attemptAt = now(); // a fresh link: not the one of a dead helper
	setConn(n, d->NetworkType == EOS_ENetworkConnectionType::EOS_NCT_RelayedConnection ? 2 : 1);
	LOG("p2p peer %d established (%s, %s)", n, d->ConnectionType == EOS_EConnectionEstablishedType::EOS_CET_Reconnection ? "reconnection" : "new",
		d->NetworkType == EOS_ENetworkConnectionType::EOS_NCT_RelayedConnection ? "relay" : "direct");
}
static void EOS_CALL onP2PInterrupted(const EOS_P2P_OnPeerConnectionInterruptedInfo* d)
{
	int n = numOf(idStr(d->RemoteUserId)); LOG("p2p peer %d interrupted", n); setConn(n, 3);
}
static void EOS_CALL onP2PClosed(const EOS_P2P_OnRemoteConnectionClosedInfo* d)
{
	int n = numOf(idStr(d->RemoteUserId)); LOG("p2p peer %d closed, reason %d", n, (int)d->Reason);
	if (n) { g_peer[n].accepted = false; setConn(n, 3); g_peer[n].retryAt = now() + 2; } // the lower number opens it again
}

// ---------------------------------------------------------------- lobby helpers
static string attrStr(EOS_HLobbyDetails D, const char* key)
{
	EOS_LobbyDetails_CopyAttributeByKeyOptions o = {}; o.ApiVersion = EOS_LOBBYDETAILS_COPYATTRIBUTEBYKEY_API_LATEST; o.AttrKey = key;
	EOS_Lobby_Attribute* a = nullptr; string r;
	if (EOS_LobbyDetails_CopyAttributeByKey(D, &o, &a) == EOS_EResult::EOS_Success && a) {
		if (a->Data && a->Data->ValueType == EOS_EAttributeType::EOS_AT_STRING && a->Data->Value.AsUtf8) r = a->Data->Value.AsUtf8;
		EOS_Lobby_Attribute_Release(a);
	}
	return r;
}
static string memberAttrStr(EOS_HLobbyDetails D, EOS_ProductUserId u, const char* key)
{
	EOS_LobbyDetails_CopyMemberAttributeByKeyOptions o = {}; o.ApiVersion = EOS_LOBBYDETAILS_COPYMEMBERATTRIBUTEBYKEY_API_LATEST; o.TargetUserId = u; o.AttrKey = key;
	EOS_Lobby_Attribute* a = nullptr; string r;
	if (EOS_LobbyDetails_CopyMemberAttributeByKey(D, &o, &a) == EOS_EResult::EOS_Success && a) {
		if (a->Data && a->Data->ValueType == EOS_EAttributeType::EOS_AT_STRING && a->Data->Value.AsUtf8) r = a->Data->Value.AsUtf8;
		EOS_Lobby_Attribute_Release(a);
	}
	return r;
}
static void readTable(EOS_HLobbyDetails D, string tab[9])
{
	for (int n = 1; n <= 8; n++) { char k[4] = { 'n', char('0' + n), 0 }; tab[n] = attrStr(D, k); if (tab[n] == "-") tab[n].clear(); }
}
static vector<EOS_ProductUserId> membersOf(EOS_HLobbyDetails D)
{
	vector<EOS_ProductUserId> v;
	EOS_LobbyDetails_GetMemberCountOptions mo = {}; mo.ApiVersion = EOS_LOBBYDETAILS_GETMEMBERCOUNT_API_LATEST;
	uint32_t c = EOS_LobbyDetails_GetMemberCount(D, &mo);
	for (uint32_t i = 0; i < c; i++) {
		EOS_LobbyDetails_GetMemberByIndexOptions gi = {}; gi.ApiVersion = EOS_LOBBYDETAILS_GETMEMBERBYINDEX_API_LATEST; gi.MemberIndex = i;
		EOS_ProductUserId u = EOS_LobbyDetails_GetMemberByIndex(D, &gi); if (u) v.push_back(u);
	}
	return v;
}
static EOS_HLobbyDetails copyDetails()
{
	if (g_lobbyId.empty() || !g_me) return nullptr;
	EOS_Lobby_CopyLobbyDetailsHandleOptions o = {}; o.ApiVersion = EOS_LOBBY_COPYLOBBYDETAILSHANDLE_API_LATEST; o.LobbyId = g_lobbyId.c_str(); o.LocalUserId = g_me;
	EOS_HLobbyDetails D = nullptr;
	if (EOS_Lobby_CopyLobbyDetailsHandle(L, &o, &D) != EOS_EResult::EOS_Success) return nullptr;
	return D;
}

static void startRejoin();
static void pushUpdate();
static string presentHex() // owner: numbers of the players it sees in the room
{
	uint16_t m = 0; for (int n = 1; n <= 8; n++) if (!g_tab[n].empty() && g_members.count(g_tab[n])) m |= uint16_t(1u << n);
	char b[8]; snprintf(b, sizeof b, "%x", m); return b;
}

static void EOS_CALL onUpdate(const EOS_Lobby_UpdateLobbyCallbackInfo* d)
{
	if ((int)(intptr_t)d->ClientData != g_gen) return;
	g_updBusy = false;
	if (d->ResultCode != EOS_EResult::EOS_Success) {
		g_updFails++;
		double wait = min(30.0, 1.0 * (1 << min(g_updFails, 5)));
		if (d->ResultCode == EOS_EResult::EOS_TooManyRequests) wait = max(wait, 5.0);
		LOG("room update: %s, again in %.0f s", rs(d->ResultCode), wait);
		if (g_open && amOwner()) g_infoDirty = true;
		g_updRetryAt = now() + wait; g_updDirty = false;
		return;
	}
	g_updFails = 0;
	g_lobbyDirty = true;
	if (g_updDirty) { g_updDirty = false; pushUpdate(); }
}

static void addAttr(EOS_HLobbyModification M, const char* key, const string& val, bool member)
{
	EOS_Lobby_AttributeData ad = {}; ad.ApiVersion = EOS_LOBBY_ATTRIBUTEDATA_API_LATEST; ad.Key = key; ad.Value.AsUtf8 = val.c_str(); ad.ValueType = EOS_EAttributeType::EOS_AT_STRING;
	if (member) {
		EOS_LobbyModification_AddMemberAttributeOptions o = {}; o.ApiVersion = EOS_LOBBYMODIFICATION_ADDMEMBERATTRIBUTE_API_LATEST; o.Attribute = &ad; o.Visibility = EOS_ELobbyAttributeVisibility::EOS_LAT_PUBLIC;
		EOS_LobbyModification_AddMemberAttribute(M, &o);
	} else {
		EOS_LobbyModification_AddAttributeOptions o = {}; o.ApiVersion = EOS_LOBBYMODIFICATION_ADDATTRIBUTE_API_LATEST; o.Attribute = &ad; o.Visibility = EOS_ELobbyAttributeVisibility::EOS_LAT_PUBLIC;
		EOS_LobbyModification_AddAttribute(M, &o);
	}
}

// Writes what this helper owns into the lobby: as owner the table, lock and version; always its own test port.
static void pushUpdate()
{
	if (g_lobbyId.empty() || !g_me || g_lost) return;
	if (g_updBusy) { g_updDirty = true; return; }
	if (g_updRetryAt) { if (now() < g_updRetryAt) return; g_updRetryAt = 0; }
	EOS_HLobbyDetails D = copyDetails(); if (!D) return;
	string cur[9]; readTable(D, cur);
	bool owner = amOwner();
	bool lockNow = attrStr(D, "lock") == "1";
	string pmNow = attrStr(D, "pm");
	bool verMissing = attrStr(D, "ver").empty();
	const string placesNow = g_open ? attrStr(D, INFO_KEYS[1]) : string();
	const bool foreignInfo = g_open && !g_infoSet && !placesNow.empty() && placesNow != "-"; // this player got the room from another one: its old game is not offered in the list
	string myTp = o_testTransport ? memberAttrStr(D, g_me, "tp") : string();
	string mySes = memberAttrStr(D, g_me, "s");
	string myM = memberAttrStr(D, g_me, "m");
	bool vChange = memberAttrStr(D, g_me, "v") != g_version;
	char mHex[8]; snprintf(mHex, sizeof mHex, "%x", myMask());
	EOS_LobbyDetails_Release(D);
	bool change = false;
	if (owner) {
		for (int n = 1; n <= 8; n++) if (cur[n] != g_tab[n]) change = true;
		if (lockNow != g_lockAttr) change = true;
		if (verMissing || g_needVer) change = true;
		if (pmNow != presentHex()) change = true;
		if (g_infoDirty || foreignInfo) change = true;
	}
	bool tpChange = o_testTransport && myTp != to_string(g_testPort);
	bool sesChange = mySes != g_session;
	bool mChange = myM != mHex;
	if (!change && !tpChange && !sesChange && !mChange && !vChange) return;
	EOS_Lobby_UpdateLobbyModificationOptions mo = {}; mo.ApiVersion = EOS_LOBBY_UPDATELOBBYMODIFICATION_API_LATEST; mo.LocalUserId = g_me; mo.LobbyId = g_lobbyId.c_str();
	EOS_HLobbyModification M = nullptr;
	if (EOS_Lobby_UpdateLobbyModification(L, &mo, &M) != EOS_EResult::EOS_Success) return;
	if (owner && change) {
		addAttr(M, "ver", g_version, false);
		if (!g_release.empty()) addAttr(M, "rel", g_release, false);
		addAttr(M, "lock", g_lockAttr ? "1" : "0", false);
		addAttr(M, "pm", presentHex(), false);
		for (int n = 1; n <= 8; n++) { char k[4] = { 'n', char('0' + n), 0 }; addAttr(M, k, g_tab[n].empty() ? "-" : g_tab[n], false); }
		if (g_open) {
			addAttr(M, "op", o_openRelay ? "r" : "d", false);
			if (g_infoSet) for (int k = 0; k < INFO_COUNT; k++) addAttr(M, INFO_KEYS[k], g_info[k].empty() ? "-" : g_info[k], false);
			else addAttr(M, INFO_KEYS[1], "-", false); // without places the room is not listed; the info of this player's game brings it back
			string b; for (const string& m : g_banned) b += m + ","; addAttr(M, "bn", b.empty() ? "-" : b, false);
			g_infoDirty = false;
		}
		g_needVer = false;
	}
	if (tpChange) addAttr(M, "tp", to_string(g_testPort), true);
	if (sesChange) addAttr(M, "s", g_session, true);
	if (mChange) addAttr(M, "m", mHex, true);
	if (vChange) addAttr(M, "v", g_version, true); // the owner gives a number only to the same version
	if (now() - g_updWindow > 10) { g_updWindow = now(); g_updCount = 0; }
	if (++g_updCount > 10) { EOS_LobbyModification_Release(M); g_updRetryAt = g_updWindow + 10; LOG("room updates paused (too many)"); return; }
	EOS_Lobby_UpdateLobbyOptions uo = {}; uo.ApiVersion = EOS_LOBBY_UPDATELOBBY_API_LATEST; uo.LobbyModificationHandle = M;
	g_updBusy = true;
	EOS_Lobby_UpdateLobby(L, &uo, (void*)(intptr_t)g_gen, onUpdate);
	EOS_LobbyModification_Release(M);
}

static void EOS_CALL onKick(const EOS_Lobby_KickMemberCallbackInfo* d) { if (d->ResultCode != EOS_EResult::EOS_Success) LOG("kick: %s", rs(d->ResultCode)); }
static void kick(const string& id, const char* why)
{
	if (g_kicked.count(id)) return;
	g_kicked.insert(id);
	LOG("room owner removes a newcomer: %s", why);
	EOS_Lobby_KickMemberOptions o = {}; o.ApiVersion = EOS_LOBBY_KICKMEMBER_API_LATEST; o.LobbyId = g_lobbyId.c_str(); o.LocalUserId = g_me; o.TargetUserId = idOf(id);
	EOS_Lobby_KickMember(L, &o, nullptr, onKick);
}

// Reads the lobby and reacts: numbers (as owner), my number, owner, peers.
static void refresh()
{
	g_lobbyDirty = false;
	if (g_lobbyId.empty() || g_lost || (g_st != St::InRoom && g_st != St::WaitNumber)) return;
	EOS_HLobbyDetails D = copyDetails();
	if (!D) return;
	EOS_LobbyDetails_GetLobbyOwnerOptions oo = {}; oo.ApiVersion = EOS_LOBBYDETAILS_GETLOBBYOWNER_API_LATEST;
	g_owner = idStr(EOS_LobbyDetails_GetLobbyOwner(D, &oo));
	set<string> mem; map<string, int> tp; map<string, string> ses, ver; map<string, uint16_t> masks;
	for (EOS_ProductUserId u : membersOf(D)) {
		string s = idStr(u);
		if (o_missJoin && !g_hiddenOver && s != g_meStr && (g_hiddenMember.empty() || g_hiddenMember == s) && s != g_owner) {
			if (g_hiddenMember.empty()) { g_hiddenMember = s; LOG("test: the join of one member is ignored by the local copy"); }
			continue;
		}
		mem.insert(s);
		ses[s] = memberAttrStr(D, u, "s");
		ver[s] = memberAttrStr(D, u, "v");
		masks[s] = (uint16_t)strtoul(memberAttrStr(D, u, "m").c_str(), nullptr, 16);
		if (o_testTransport) { int p = atoi(memberAttrStr(D, u, "tp").c_str()); if (p > 0 && p < 65536) tp[s] = p; }
	}
	string lobbyTab[9]; readTable(D, lobbyTab);
	bool iOwn = !g_owner.empty() && g_owner == g_meStr;
	if (!iOwn) { // players the owner sees but the local copy missed
		uint16_t pm = (uint16_t)strtoul(attrStr(D, "pm").c_str(), nullptr, 16);
		for (int n = 1; n <= 8; n++) {
			if (!(pm & (1u << n)) || lobbyTab[n].empty() || mem.count(lobbyTab[n])) continue;
			auto l = g_leftAt.find(lobbyTab[n]); if (l != g_leftAt.end() && now() - l->second < 5) continue; // just left; the owner's list follows
			mem.insert(lobbyTab[n]);
			static set<string> told; if (told.insert(lobbyTab[n]).second) LOG("number %d added from the owner's list (missing in the local copy)", n);
		}
	}
	string lobbyVer = attrStr(D, "ver"), lobbyRel = attrStr(D, "rel");
	if (lobbyRel.size() > 12 || lobbyRel.find_first_not_of("0123456789.") != string::npos) lobbyRel.clear();
	bool lobbyLock = attrStr(D, "lock") == "1";
	string lobbyOpen = attrStr(D, "op"); bool banned = attrStr(D, "bn").find(markOf(g_meStr)) != string::npos;
	EOS_LobbyDetails_Release(D);
	if (!iOwn && !lobbyOpen.empty()) { g_open = true; setRelay(lobbyOpen == "r"); } // "d": direct where possible, as in a closed room
	if (!mem.count(g_meStr)) return; // not (yet) in the member list
	if (g_st == St::WaitNumber && !g_joinChecked && !g_lost) { // checks a search did before joining
		if (lobbyVer.empty()) return; // the owner has not written it yet
		bool known = false; for (int n = 1; n <= 8; n++) if (lobbyTab[n] == g_meStr) known = true;
		g_searchLockSeen = lobbyLock;
		if (lobbyVer != g_version) { fail("version", lobbyRel.empty() ? "-" : lobbyRel.c_str()); startLeave(false); return; }
		if (banned) { fail("removed", "the owner removed this player"); startLeave(false); return; }
		if (lobbyLock && !known) { fail("locked", "a match is running"); startLeave(false); return; }
		g_joinChecked = true;
	}
	if (mem != g_members) g_memberChangeAt = now();
	{ // a new number in the table (somebody joined, maybe unseen by the local copy) also counts as a change
		static string lastTab; string tj; for (int n = 1; n <= 8; n++) tj += lobbyTab[n] + ",";
		if (tj != lastTab) { lastTab = tj; g_memberChangeAt = now(); }
	}
	g_members = mem; if (o_testTransport) g_memberTestPort = tp;

	if (amOwner()) {
		if (!g_wasOwner) { // just became the owner (created, migrated or made again): take over the lobby's state
			g_wasOwner = true;
			bool emptyLobby = true; for (int n = 1; n <= 8; n++) if (!lobbyTab[n].empty()) emptyLobby = false;
			if (!emptyLobby) for (int n = 1; n <= 8; n++) g_tab[n] = lobbyTab[n];
			g_lockAttr = g_lockAttr || lobbyLock || g_wantLock;
			LOG("this player owns the room");
		}
		for (const string& m : g_members) {
			if (g_open && m != g_meStr && g_banned.count(markOf(m))) { kick(m, "removed by the player"); continue; }
			if (numOf(m)) continue;
			if (g_lockAttr) { kick(m, "locked"); continue; }
			if (ver[m] != g_version) continue; // not checked in yet, or another version (it leaves by itself)
			int pick = 0;
			for (int n = 1; n <= o_max && !pick; n++) if (g_tab[n].empty()) pick = n;
			for (int n = 1; n <= o_max && !pick; n++) if (!g_members.count(g_tab[n])) pick = n;
			if (pick) { g_tab[pick] = m; LOG("number %d given", pick); }
			else kick(m, "full");
		}
		pushUpdate();
	} else {
		g_wasOwner = false;
		for (int n = 1; n <= 8; n++) g_tab[n] = lobbyTab[n];
		g_lockAttr = lobbyLock;
		pushUpdate(); // own session value (and test port)
	}
	for (int n = 1; n <= 8; n++) { auto it = masks.find(g_tab[n]); g_memberMask[n] = (g_tab[n].empty() || it == masks.end()) ? 0 : it->second; }
	// a new session value of a player = its helper was started again: renew the P2P link to it
	for (int n = 1; n <= 8; n++) {
		if (n == numOf(g_meStr) || g_tab[n].empty()) { g_peerSession[n].clear(); continue; }
		auto it = ses.find(g_tab[n]); if (it == ses.end() || it->second.empty()) continue;
		if (!g_peerSession[n].empty() && g_peerSession[n] != it->second && !o_testTransport) {
			LOG("number %d runs a new helper", n);
			// A link opened long ago belongs to the dead helper and only blocks the new one: away with it at once. A young one may be
			// the new link already: it is reset only if it stays silent.
			if (g_peer[n].accepted && now() - g_peer[n].attemptAt > 5) resetPeerLink(n);
			else g_peer[n].sesChangedAt = now();
		}
		g_peerSession[n] = it->second;
	}

	int my = numOf(g_meStr);
	if (!my) return;
	if (g_st == St::WaitNumber) g_st = St::InRoom;
	g_myNum = my;
	int own = numOf(g_owner);
	if (!g_roomSent) {
		if (!own) return;
		g_roomSent = true; g_ownerNum = own;
		if (g_open) say("kind open"); // before the room, so that the game knows it from the start
		say("room %s %d %d", g_code.c_str(), my, own);
		LOG("in the room as number %d, owner %d", my, own);
	} else if (own && own != g_ownerNum) {
		g_ownerNum = own; say("owner %d", own);
	}
	for (int n = 1; n <= 8; n++) {
		if (n == my) continue;
		bool in = !g_tab[n].empty() && g_members.count(g_tab[n]);
		if (in && !g_peer[n].joined) { g_peer[n].joined = true; say("peer %d joined", n); sayConn(n); } // the first keepalive may come before "room": the game was never told of that link
		else if (!in && g_peer[n].joined) {
			g_peer[n].joined = false; say("peer %d left", n);
			if (!g_lockAttr && !g_wantLock) { g_peer[n].conn = 0; g_peer[n].accepted = false; }
		}
		if (in) acceptPeer(n);
	}
}

// ---------------------------------------------------------------- lobby callbacks
static void EOS_CALL onLobbyUpdate(const EOS_Lobby_LobbyUpdateReceivedCallbackInfo* d) { if (d->LobbyId && g_lobbyId == d->LobbyId) g_lobbyDirty = true; }
static void EOS_CALL onMemberUpdate(const EOS_Lobby_LobbyMemberUpdateReceivedCallbackInfo* d) { if (d->LobbyId && g_lobbyId == d->LobbyId) g_lobbyDirty = true; }
static void EOS_CALL onMemberStatus(const EOS_Lobby_LobbyMemberStatusReceivedCallbackInfo* d)
{
	if (!d->LobbyId || g_lobbyId != d->LobbyId) return;
	g_lobbyDirty = true;
	string who = idStr(d->TargetUserId);
	if (d->CurrentStatus == EOS_ELobbyMemberStatus::EOS_LMS_JOINED) { g_leftAt.erase(who); g_kicked.erase(who); }
	else if (d->CurrentStatus != EOS_ELobbyMemberStatus::EOS_LMS_PROMOTED) { g_leftAt[who] = now(); if (who == g_hiddenMember) g_hiddenOver = true; }
	if (who != g_meStr) {
		int n = numOf(who);
		LOG("lobby: number %d status %d", n, (int)d->CurrentStatus);
		return;
	}
	EOS_ELobbyMemberStatus s = d->CurrentStatus;
	if (s == EOS_ELobbyMemberStatus::EOS_LMS_JOINED || s == EOS_ELobbyMemberStatus::EOS_LMS_PROMOTED) return;
	LOG("this player is out of the room, status %d", (int)s);
	if (g_st == St::WaitNumber) {
		if (s == EOS_ELobbyMemberStatus::EOS_LMS_KICKED) fail(g_searchLockSeen ? "locked" : "full", g_searchLockSeen ? "a match is running" : "no free number");
		else fail("network", "removed from the room while joining");
		resetRoom();
	} else if (g_st == St::InRoom && !g_lost) {
		if (s == EOS_ELobbyMemberStatus::EOS_LMS_KICKED) { say("closed kicked"); resetRoom(); return; }
		startRejoin();
	}
}

// ---------------------------------------------------------------- create
static void EOS_CALL onCreate(const EOS_Lobby_CreateLobbyCallbackInfo* d);
static string newCode()
{
	string c;
	for (int i = 0; i < CODE_LEN; i++) { unsigned r = 0; rand_s(&r); c += ALPHABET[r % (sizeof ALPHABET - 1)]; }
	return c;
}
static const char* openBucket() { return o_testMark ? "nmo-test" : "nmo"; }
static void createLobby(const string& id)
{
	EOS_Lobby_CreateLobbyOptions o = {};
	o.ApiVersion = EOS_LOBBY_CREATELOBBY_API_LATEST; o.LocalUserId = g_me; o.MaxLobbyMembers = (uint32_t)o_max;
	o.PermissionLevel = g_open ? EOS_ELobbyPermissionLevel::EOS_LPL_PUBLICADVERTISED : EOS_ELobbyPermissionLevel::EOS_LPL_JOINVIAPRESENCE; // the second one is not listed in searches
	o.bPresenceEnabled = EOS_FALSE; o.bAllowInvites = EOS_FALSE;
	o.BucketId = g_open ? openBucket() : "nm"; o.bDisableHostMigration = EOS_FALSE; o.bEnableRTCRoom = EOS_FALSE; o.LobbyId = id.c_str(); o.bEnableJoinById = EOS_TRUE;
	o.bRejoinAfterKickRequiresInvite = EOS_FALSE;
	g_lobbyId = id;
	EOS_Lobby_CreateLobby(L, &o, (void*)(intptr_t)g_gen, onCreate);
}
static bool g_wantOpen = false;
static void startCreate()
{
	g_st = St::Creating; g_createTries++; g_open = g_wantOpen;
	if (g_open) setRelay(o_openRelay);
	g_code = newCode();
	LOG("creating a room, try %d", g_createTries);
	createLobby(g_code);
}
static void leaveLobbyQuiet(const char* id);
static void EOS_CALL onCreate(const EOS_Lobby_CreateLobbyCallbackInfo* d)
{
	if ((int)(intptr_t)d->ClientData != g_gen) { if (d->ResultCode == EOS_EResult::EOS_Success && d->LobbyId) leaveLobbyQuiet(d->LobbyId); return; }
	if (g_lost) { // created again after a loss of the room
		if (d->ResultCode == EOS_EResult::EOS_Success) { LOG("room made again after its loss"); g_lost = false; g_owner = g_meStr; g_wasOwner = true; g_lockAttr = g_lockAttr || g_wantLock; g_needVer = true; g_updBusy = false; g_lobbyDirty = true; pushUpdate(); }
		else LOG("making the room again: %s", rs(d->ResultCode));
		return;
	}
	if (g_st != St::Creating) return;
	if (d->ResultCode == EOS_EResult::EOS_Success) {
		g_st = St::InRoom; g_owner = g_meStr;
		for (int n = 1; n <= 8; n++) g_tab[n].clear();
		g_tab[1] = g_meStr; g_lockAttr = g_wantLock; g_needVer = true; g_wasOwner = true;
		LOG("room created");
		pushUpdate();
		return;
	}
	LOG("create: %s", rs(d->ResultCode));
	if (isNetworkError(d->ResultCode)) { fail("network", rs(d->ResultCode)); resetRoom(); return; }
	if (g_createTries < 6) { startCreate(); return; } // most likely the code exists already
	fail("internal", rs(d->ResultCode)); resetRoom();
}

// ---------------------------------------------------------------- join
static void EOS_CALL onJoinById(const EOS_Lobby_JoinLobbyByIdCallbackInfo* d);
// Rooms are not advertised: only who knows the code (= lobby id) can join, by id.
static void startJoinById(const string& id)
{
	EOS_Lobby_JoinLobbyByIdOptions o = {}; o.ApiVersion = EOS_LOBBY_JOINLOBBYBYID_API_LATEST; o.LobbyId = id.c_str(); o.LocalUserId = g_me;
	o.bPresenceEnabled = EOS_FALSE; o.LocalRTCOptions = nullptr;
	g_joinBusy = true; g_searchTries++; g_nextSearch = 0;
	EOS_Lobby_JoinLobbyById(L, &o, (void*)(intptr_t)g_gen, onJoinById);
}
static void EOS_CALL onJoinById(const EOS_Lobby_JoinLobbyByIdCallbackInfo* d)
{
	g_joinBusy = false;
	if ((int)(intptr_t)d->ClientData != g_gen) { if (d->ResultCode == EOS_EResult::EOS_Success && d->LobbyId) leaveLobbyQuiet(d->LobbyId); return; }
	if (g_lost) {
		if (d->ResultCode == EOS_EResult::EOS_Success) { LOG("back in the room"); g_lost = false; g_updBusy = false; g_lobbyDirty = true; }
		else if (d->ResultCode == EOS_EResult::EOS_NotFound) { LOG("rejoin: room gone, making it again"); createLobby(g_lobbyId); }
		else LOG("rejoin: %s", rs(d->ResultCode));
		return;
	}
	if (g_st != St::Joining) return;
	if (d->ResultCode == EOS_EResult::EOS_Success) {
		g_lobbyId = d->LobbyId ? d->LobbyId : g_code;
		g_st = St::WaitNumber; g_waitNumberUntil = now() + 20; g_numberRetryAt = now() + 8; g_joinChecked = false; g_lobbyDirty = true;
		LOG("joined, waiting for a number");
		return;
	}
	LOG("join: %s", rs(d->ResultCode));
	if (d->ResultCode == EOS_EResult::EOS_NotFound && g_searchTries < 3) { g_nextSearch = now() + 1.5; return; } // a room made just now
	if (d->ResultCode == EOS_EResult::EOS_Lobby_TooManyPlayers) fail("full", "the room is full");
	else if (d->ResultCode == EOS_EResult::EOS_NotFound) fail("notfound", "no room with this code");
	else if (isNetworkError(d->ResultCode)) fail("network", rs(d->ResultCode));
	else fail("internal", rs(d->ResultCode));
	resetRoom();
}

// ---------------------------------------------------------------- leave / lost room
static void EOS_CALL onLeaveQuiet(const EOS_Lobby_LeaveLobbyCallbackInfo*) {}
static void leaveLobbyQuiet(const char* id)
{
	EOS_Lobby_LeaveLobbyOptions o = {}; o.ApiVersion = EOS_LOBBY_LEAVELOBBY_API_LATEST; o.LocalUserId = g_me; o.LobbyId = id;
	EOS_Lobby_LeaveLobby(L, &o, nullptr, onLeaveQuiet);
}
static bool g_leaveDone = false, g_leaveTell = true, g_leaving = false;
static double g_leaveUntil = 0;
static void EOS_CALL onLeave(const EOS_Lobby_LeaveLobbyCallbackInfo* d) { LOG("left the room: %s", rs(d->ResultCode)); g_leaveDone = true; }
static void startLeave(bool tell)
{
	bool inLobby = !g_lobbyId.empty() && (g_st == St::InRoom || g_st == St::WaitNumber || g_st == St::Joining || g_st == St::Creating);
	string id = g_lobbyId;
	resetRoom();
	if (inLobby && g_me) {
		g_leaving = true; g_leaveDone = false; g_leaveUntil = now() + 5; g_leaveTell = tell;
		static string keep; keep = id;
		EOS_Lobby_LeaveLobbyOptions o = {}; o.ApiVersion = EOS_LOBBY_LEAVELOBBY_API_LATEST; o.LocalUserId = g_me; o.LobbyId = keep.c_str();
		EOS_Lobby_LeaveLobby(L, &o, nullptr, onLeave);
	} else if (tell) say("closed left");
}
static void startRejoin()
{
	if (g_lost) return;
	g_lost = true; g_lostSince = now(); g_nextRejoin = now() + 2; g_updBusy = false; g_linkedAt = 0; g_lostTold = false;
	LOG("the room is lost, trying to get back");
}
static void tickRejoin()
{
	if (!g_lost || g_lostClosed) return;
	// Epic's services may be out while the players still reach each other: closing the room would close their links and end a
	// healthy match. While the own match runs and somebody is linked the time does not run; without a link it runs from the last one.
	const bool linked = g_wantLock && myMask() != 0;
	if (linked) g_linkedAt = now();
	if (now() - max(g_lostSince, g_linkedAt) > LOST_LIMIT) { say("closed lost"); LOG("no way back into the room for %d s", (int)LOST_LIMIT); resetRoom(); return; }
	if (!g_lostTold && now() - g_lostSince > LOST_LIMIT) { g_lostTold = true; say("note the room is lost for %d s, the match goes on over the links", (int)LOST_LIMIT); }
	if (now() < g_nextRejoin || (!g_loggedIn && o_testRoom.empty()) || g_joinBusy) return;
	g_nextRejoin = now() + (linked && now() - g_lostSince > REJOIN_FAST ? 20 : 5);
	if (testEpicOut()) { LOG("test: rejoin, no answer from Epic"); return; }
	if (!o_testRoom.empty()) { g_lost = false; LOG("test: back in the room"); return; }
	EOS_HLobbyDetails D = copyDetails();
	if (D) { // still a member? then the loss is over
		bool in = false; for (EOS_ProductUserId u : membersOf(D)) if (idStr(u) == g_meStr) in = true;
		EOS_LobbyDetails_Release(D);
		if (in) { g_lost = false; g_lobbyDirty = true; LOG("still in the room"); return; }
	}
	startJoinById(g_lobbyId); // code == lobby id
}

// ---------------------------------------------------------------- sign-in (device id, renewed before expiry)
static void EOS_CALL onLogin(const EOS_Connect_LoginCallbackInfo* d);
static bool g_idSave = false;
static void saveIdentityFile();
static void loginFailed(EOS_EResult r)
{
	g_loginBusy = false; g_nextRelogin = now() + 15;
	LOG("sign-in failed: %s", rs(r));
	if (g_op != Op::None) { fail(isNetworkError(r) ? "network" : "login", rs(r)); resetRoom(); }
}
static void doLogin()
{
	EOS_Connect_Credentials cr = {}; cr.ApiVersion = EOS_CONNECT_CREDENTIALS_API_LATEST; cr.Token = nullptr; cr.Type = EOS_EExternalCredentialType::EOS_ECT_DEVICEID_ACCESS_TOKEN;
	EOS_Connect_UserLoginInfo ui = {}; ui.ApiVersion = EOS_CONNECT_USERLOGININFO_API_LATEST; ui.DisplayName = "Player";
	EOS_Connect_LoginOptions lo = {}; lo.ApiVersion = EOS_CONNECT_LOGIN_API_LATEST; lo.Credentials = &cr; lo.UserLoginInfo = &ui;
	EOS_Connect_Login(C, &lo, nullptr, onLogin);
}
static void EOS_CALL onDevice(const EOS_Connect_CreateDeviceIdCallbackInfo* d)
{
	if (d->ResultCode == EOS_EResult::EOS_Success || d->ResultCode == EOS_EResult::EOS_DuplicateNotAllowed) {
		if (g_idSave) { g_idSave = false; saveIdentityFile(); }
		doLogin();
	}
	else loginFailed(d->ResultCode);
}
static void createDevice()
{
	EOS_Connect_CreateDeviceIdOptions o = {}; o.ApiVersion = EOS_CONNECT_CREATEDEVICEID_API_LATEST; o.DeviceModel = "PC";
	EOS_Connect_CreateDeviceId(C, &o, nullptr, onDevice);
}
// Test identities (--identity-file, --identity new). Epic keeps one device identity per product in the Windows credential store: that one
// belongs to the player of this PC. With a test identity the three calls the library uses for it are redirected to the memory of this
// process before the library starts, so the Windows store is neither read nor written. If that is not possible the helper ends.
static const char IDENTITY_MARK[] = "NMTEG own identity store 1"; // the test scripts look for this text in the exe and refuse an older one
struct OwnCred { wstring user; vector<BYTE> blob; DWORD persist = CRED_PERSIST_LOCAL_MACHINE; };
static map<wstring, OwnCred> g_ownStore; static SRWLOCK g_ownLock = SRWLOCK_INIT; static unsigned g_ownRead = 0, g_ownWritten = 0, g_ownDeleted = 0;
static bool testIdentity() { return o_identityNew || !o_identityFile.empty(); }
static BOOL WINAPI ownCredRead(LPCWSTR target, DWORD type, DWORD, PCREDENTIALW* out)
{
	AcquireSRWLockExclusive(&g_ownLock); g_ownRead++;
	auto it = target ? g_ownStore.find(target) : g_ownStore.end(); BYTE* m = nullptr;
	if (it != g_ownStore.end() && out) {
		const OwnCred& c = it->second; const size_t t = (it->first.size() + 1) * sizeof(wchar_t), u = (c.user.size() + 1) * sizeof(wchar_t);
		m = (BYTE*)calloc(1, sizeof(CREDENTIALW) + t + u + c.blob.size());
		if (m) {
			CREDENTIALW* r = (CREDENTIALW*)m; BYTE* q = m + sizeof(CREDENTIALW);
			r->Type = type; r->Persist = c.persist; r->TargetName = (LPWSTR)q; memcpy(q, it->first.c_str(), t); q += t;
			r->UserName = (LPWSTR)q; memcpy(q, c.user.c_str(), u); q += u;
			r->CredentialBlob = q; r->CredentialBlobSize = (DWORD)c.blob.size(); if (!c.blob.empty()) memcpy(q, c.blob.data(), c.blob.size());
			*out = r;
		}
	}
	ReleaseSRWLockExclusive(&g_ownLock);
	if (!m) SetLastError(ERROR_NOT_FOUND);
	return m != nullptr;
}
static BOOL WINAPI ownCredWrite(PCREDENTIALW c, DWORD)
{
	if (!c || !c->TargetName) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
	AcquireSRWLockExclusive(&g_ownLock); g_ownWritten++;
	OwnCred& o = g_ownStore[c->TargetName]; o.user = c->UserName ? c->UserName : L""; o.persist = c->Persist;
	o.blob.assign(c->CredentialBlob, c->CredentialBlob + c->CredentialBlobSize);
	ReleaseSRWLockExclusive(&g_ownLock);
	return TRUE;
}
static BOOL WINAPI ownCredDelete(LPCWSTR target, DWORD, DWORD)
{
	AcquireSRWLockExclusive(&g_ownLock); g_ownDeleted++;
	const bool was = target && g_ownStore.erase(target) != 0;
	ReleaseSRWLockExclusive(&g_ownLock);
	if (!was) SetLastError(ERROR_NOT_FOUND);
	return was;
}
static VOID WINAPI ownCredFree(PVOID p) { free(p); }
// Every import of the library whose name starts with "Cred" must be one of the four above; anything else: false.
static bool redirectStore()
{
	BYTE* m = (BYTE*)GetModuleHandleA("EOSSDK-Win64-Shipping.dll"); if (!m) return false;
	const IMAGE_NT_HEADERS64* nt = (const IMAGE_NT_HEADERS64*)(m + ((const IMAGE_DOS_HEADER*)m)->e_lfanew);
	const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; if (!dir.VirtualAddress) return false;
	const struct { const char* name; void* own; } table[] = { { "CredReadW", (void*)ownCredRead }, { "CredWriteW", (void*)ownCredWrite }, { "CredDeleteW", (void*)ownCredDelete }, { "CredFree", (void*)ownCredFree } };
	int done = 0;
	for (const IMAGE_IMPORT_DESCRIPTOR* d = (const IMAGE_IMPORT_DESCRIPTOR*)(m + dir.VirtualAddress); d->Name; d++) {
		if (!d->OriginalFirstThunk) return false;
		const IMAGE_THUNK_DATA64* names = (const IMAGE_THUNK_DATA64*)(m + d->OriginalFirstThunk); IMAGE_THUNK_DATA64* calls = (IMAGE_THUNK_DATA64*)(m + d->FirstThunk);
		for (; names->u1.AddressOfData; names++, calls++) {
			if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) continue;
			const char* name = (const char*)((const IMAGE_IMPORT_BY_NAME*)(m + names->u1.AddressOfData))->Name;
			if (strncmp(name, "Cred", 4) != 0) continue;
			void* own = nullptr; for (auto& t : table) if (strcmp(t.name, name) == 0) own = t.own;
			DWORD old = 0;
			if (!own || !VirtualProtect(calls, sizeof *calls, PAGE_READWRITE, &old)) return false;
			calls->u1.Function = (ULONGLONG)own;
			VirtualProtect(calls, sizeof *calls, old, &old);
			if (calls->u1.Function != (ULONGLONG)own) return false;
			done++;
		}
	}
	return done == 4;
}
static bool isOurCred(const string& target)
{
	if (target.compare(0, 8, "eos-sdk:") != 0) return false;
	const char* keys[] = { "ProductId", "ClientId", "DeploymentId" };
	for (const char* k : keys) { const string& v = g_cfg[k]; if (!v.empty() && target.find(v) != string::npos) return true; }
	return false;
}
// The identity file: target name, user name and the entry as hex, one line each. Nothing of it is logged.
static bool loadIdentityFile()
{
	FILE* f = nullptr; if (fopen_s(&f, o_identityFile.c_str(), "rb") || !f) return false;
	static char line[3][8192]; int n = 0;
	while (n < 3 && fgets(line[n], sizeof line[n], f)) { size_t l = strlen(line[n]); while (l && (line[n][l - 1] == '\n' || line[n][l - 1] == '\r')) line[n][--l] = 0; n++; }
	fclose(f);
	const bool ok = n == 3 && isOurCred(line[0]);
	if (ok) {
		const string target = line[0], user = line[1]; OwnCred c; c.user = wstring(user.begin(), user.end());
		for (const char* h = line[2]; h[0] && h[1]; h += 2) { char t[3] = { h[0], h[1], 0 }; c.blob.push_back((BYTE)strtoul(t, nullptr, 16)); }
		AcquireSRWLockExclusive(&g_ownLock); g_ownStore[wstring(target.begin(), target.end())] = c; ReleaseSRWLockExclusive(&g_ownLock);
	}
	SecureZeroMemory(line, sizeof line);
	LOG("identity file: %s", ok ? "used" : "unusable, making a new identity");
	return ok;
}
static void saveIdentityFile()
{
	bool ok = false;
	AcquireSRWLockShared(&g_ownLock);
	for (auto& kv : g_ownStore) {
		string target, user; for (wchar_t c : kv.first) target += (char)c; for (wchar_t c : kv.second.user) user += (char)c; // plain ASCII texts
		if (ok || !isOurCred(target)) continue;
		FILE* f = nullptr; if (fopen_s(&f, o_identityFile.c_str(), "wb") || !f) break;
		fprintf(f, "%s\n%s\n", target.c_str(), user.c_str());
		for (BYTE b : kv.second.blob) fprintf(f, "%02x", b);
		fprintf(f, "\n"); fclose(f); ok = true;
	}
	ReleaseSRWLockShared(&g_ownLock);
	LOG("identity file: %s", ok ? "saved" : "could not be saved");
}
static void startLogin()
{
	if (g_loginBusy || !C) return;
	g_loginBusy = true; g_loginStart = now();
	LOG("signing in");
	static bool s_loaded = false; // the entry stays in memory for a renewal
	if (!s_loaded && !o_identityFile.empty()) { s_loaded = true; g_idSave = !loadIdentityFile(); }
	createDevice(); // --identity new: the own store starts empty, so the library makes a new identity
}
static void EOS_CALL onCreateUser(const EOS_Connect_CreateUserCallbackInfo* d);
static void afterLogin(EOS_ProductUserId u);
static void EOS_CALL onLogin(const EOS_Connect_LoginCallbackInfo* d)
{
	if (d->ResultCode == EOS_EResult::EOS_Success) { afterLogin(d->LocalUserId); return; }
	if (d->ResultCode == EOS_EResult::EOS_InvalidUser && d->ContinuanceToken) {
		EOS_Connect_CreateUserOptions o = {}; o.ApiVersion = EOS_CONNECT_CREATEUSER_API_LATEST; o.ContinuanceToken = d->ContinuanceToken;
		EOS_Connect_CreateUser(C, &o, nullptr, onCreateUser);
		return;
	}
	loginFailed(d->ResultCode);
}
static void EOS_CALL onCreateUser(const EOS_Connect_CreateUserCallbackInfo* d)
{
	if (d->ResultCode == EOS_EResult::EOS_Success) afterLogin(d->LocalUserId); else loginFailed(d->ResultCode);
}
static void EOS_CALL onAuthExpiration(const EOS_Connect_AuthExpirationCallbackInfo*) { LOG("sign-in expires soon, renewing"); g_renewDue = true; startLogin(); }
static void EOS_CALL onLoginStatus(const EOS_Connect_LoginStatusChangedCallbackInfo* d)
{
	LOG("sign-in status %d -> %d", (int)d->PreviousStatus, (int)d->CurrentStatus);
	if (d->CurrentStatus == EOS_ELoginStatus::EOS_LS_NotLoggedIn) { g_loggedIn = false; g_nextRelogin = now() + 1; }
}
static void beginOp();
static void afterLogin(EOS_ProductUserId u)
{
	g_loginBusy = false; g_renewDue = false;
	string s = idStr(u);
	if (g_me && s != g_meStr) LOG("renewed sign-in gave another identity (another helper made a new one on this PC)");
	if (!g_me) { g_me = u; g_meStr = s; }
	g_loggedIn = true;
	LOG("signed in after %.2f s", now() - g_loginStart);
	if (!g_notifiesSet) {
		g_notifiesSet = true;
		EOS_Lobby_AddNotifyLobbyUpdateReceivedOptions l1 = {}; l1.ApiVersion = EOS_LOBBY_ADDNOTIFYLOBBYUPDATERECEIVED_API_LATEST;
		EOS_Lobby_AddNotifyLobbyUpdateReceived(L, &l1, nullptr, onLobbyUpdate);
		EOS_Lobby_AddNotifyLobbyMemberUpdateReceivedOptions l2 = {}; l2.ApiVersion = EOS_LOBBY_ADDNOTIFYLOBBYMEMBERUPDATERECEIVED_API_LATEST;
		EOS_Lobby_AddNotifyLobbyMemberUpdateReceived(L, &l2, nullptr, onMemberUpdate);
		EOS_Lobby_AddNotifyLobbyMemberStatusReceivedOptions l3 = {}; l3.ApiVersion = EOS_LOBBY_ADDNOTIFYLOBBYMEMBERSTATUSRECEIVED_API_LATEST;
		EOS_Lobby_AddNotifyLobbyMemberStatusReceived(L, &l3, nullptr, onMemberStatus);
		if (!o_testTransport) {
			N = EOS_Platform_GetP2PInterface(P);
			{
				EOS_P2P_GetPacketQueueInfoOptions gq = {}; gq.ApiVersion = EOS_P2P_GETPACKETQUEUEINFO_API_LATEST; EOS_P2P_PacketQueueInfo qi = {};
				EOS_P2P_GetPacketQueueInfo(N, &gq, &qi);
				LOG("p2p queues before: in %llu, out %llu bytes (0 = unlimited)", (unsigned long long)qi.IncomingPacketQueueMaxSizeBytes, (unsigned long long)qi.OutgoingPacketQueueMaxSizeBytes);
				EOS_P2P_SetPacketQueueSizeOptions q = {}; q.ApiVersion = EOS_P2P_SETPACKETQUEUESIZE_API_LATEST;
				q.IncomingPacketQueueMaxSizeBytes = 8ull << 20; q.OutgoingPacketQueueMaxSizeBytes = 8ull << 20; // a resync burst must fit
				EOS_P2P_SetPacketQueueSize(N, &q);
			}
			setRelay(false); // --relay turns it on
			EOS_P2P_AddNotifyPeerConnectionRequestOptions a1 = {}; a1.ApiVersion = EOS_P2P_ADDNOTIFYPEERCONNECTIONREQUEST_API_LATEST; a1.LocalUserId = g_me; a1.SocketId = &g_sock;
			EOS_P2P_AddNotifyPeerConnectionRequest(N, &a1, nullptr, onP2PRequest);
			EOS_P2P_AddNotifyPeerConnectionEstablishedOptions a2 = {}; a2.ApiVersion = EOS_P2P_ADDNOTIFYPEERCONNECTIONESTABLISHED_API_LATEST; a2.LocalUserId = g_me; a2.SocketId = &g_sock;
			EOS_P2P_AddNotifyPeerConnectionEstablished(N, &a2, nullptr, onP2PEstablished);
			EOS_P2P_AddNotifyPeerConnectionInterruptedOptions a3 = {}; a3.ApiVersion = EOS_P2P_ADDNOTIFYPEERCONNECTIONINTERRUPTED_API_LATEST; a3.LocalUserId = g_me; a3.SocketId = &g_sock;
			EOS_P2P_AddNotifyPeerConnectionInterrupted(N, &a3, nullptr, onP2PInterrupted);
			EOS_P2P_AddNotifyPeerConnectionClosedOptions a4 = {}; a4.ApiVersion = EOS_P2P_ADDNOTIFYPEERCONNECTIONCLOSED_API_LATEST; a4.LocalUserId = g_me; a4.SocketId = &g_sock;
			EOS_P2P_AddNotifyPeerConnectionClosed(N, &a4, nullptr, onP2PClosed);
			EOS_P2P_QueryNATTypeOptions nq = {}; nq.ApiVersion = EOS_P2P_QUERYNATTYPE_API_LATEST; EOS_P2P_QueryNATType(N, &nq, nullptr, onNatType);
			watchAddresses();
		}
	}
	if (g_op != Op::None) beginOp();
}

// ---------------------------------------------------------------- commands from the game
static string g_joinCode;
static void beginOp()
{
	Op op = g_op; g_op = Op::None;
	if (op == Op::Create) { g_createTries = 0; startCreate(); }
	else if (op == Op::Join) { g_code = g_joinCode; g_searchTries = 0; g_st = St::Joining; startJoinById(g_code); }
}
static void enterTestRoom() // everybody of --test-room is a member from the start, player 1 owns it
{
	g_st = St::InRoom; g_code = g_lobbyId = "TESTAA"; g_myNum = o_testRoomMe; g_ownerNum = 1; g_owner = "test1"; g_roomSent = true;
	for (int n = 1; n <= (int)o_testRoom.size(); n++) { g_tab[n] = "test" + to_string(n); g_members.insert(g_tab[n]); g_memberTestPort[g_tab[n]] = o_testRoom[n - 1]; }
	say("room %s %d %d", g_code.c_str(), g_myNum, g_ownerNum);
	for (int n = 1; n <= (int)o_testRoom.size(); n++) if (n != g_myNum) { g_peer[n].joined = true; say("peer %d joined", n); }
}
static void requestOp(Op op)
{
	if (g_st != St::Idle || g_op != Op::None) { fail("internal", "already in a room"); return; }
	if (!o_testRoom.empty()) { if (testEpicOut()) fail("network", "test: Epic is out"); else enterTestRoom(); return; }
	if (!P) { fail("login", "no configuration"); return; }
	g_op = op; g_opStart = now();
	if (g_loggedIn) beginOp(); else startLogin();
}
static vector<string> words(const string& s)
{
	vector<string> v; size_t i = 0;
	while (i < s.size()) { while (i < s.size() && s[i] == ' ') i++; size_t j = i; while (j < s.size() && s[j] != ' ') j++; if (j > i) v.push_back(s.substr(i, j - i)); i = j; }
	return v;
}
static EOS_HLobbySearch g_testSearchId = nullptr;
// test only: a search in the bucket, or by id; prints how many rooms it finds (rooms are not advertised)
static void EOS_CALL onTestSearch(const EOS_LobbySearch_FindCallbackInfo* d)
{
	EOS_HLobbySearch h = (EOS_HLobbySearch)d->ClientData;
	uint32_t n = 0;
	if (d->ResultCode == EOS_EResult::EOS_Success) { EOS_LobbySearch_GetSearchResultCountOptions o = {}; o.ApiVersion = EOS_LOBBYSEARCH_GETSEARCHRESULTCOUNT_API_LATEST; n = EOS_LobbySearch_GetSearchResultCount(h, &o); }
	say("testsearch %s %u %s", h == g_testSearchId ? "id" : "bucket", n, rs(d->ResultCode));
	EOS_LobbySearch_Release(h);
}
static void testSearch(const string& code, bool byId)
{
	EOS_Lobby_CreateLobbySearchOptions co = {}; co.ApiVersion = EOS_LOBBY_CREATELOBBYSEARCH_API_LATEST; co.MaxResults = 10;
	EOS_HLobbySearch h = nullptr; if (EOS_Lobby_CreateLobbySearch(L, &co, &h) != EOS_EResult::EOS_Success) { say("testsearch failed"); return; }
	if (byId) { EOS_LobbySearch_SetLobbyIdOptions o = {}; o.ApiVersion = EOS_LOBBYSEARCH_SETLOBBYID_API_LATEST; o.LobbyId = code.c_str(); EOS_LobbySearch_SetLobbyId(h, &o); g_testSearchId = h; }
	else {
		EOS_Lobby_AttributeData ad = {}; ad.ApiVersion = EOS_LOBBY_ATTRIBUTEDATA_API_LATEST; ad.Key = EOS_LOBBY_SEARCH_BUCKET_ID; ad.Value.AsUtf8 = "nm"; ad.ValueType = EOS_EAttributeType::EOS_AT_STRING;
		EOS_LobbySearch_SetParameterOptions o = {}; o.ApiVersion = EOS_LOBBYSEARCH_SETPARAMETER_API_LATEST; o.Parameter = &ad; o.ComparisonOp = EOS_EComparisonOp::EOS_CO_EQUAL;
		EOS_LobbySearch_SetParameter(h, &o);
	}
	EOS_LobbySearch_FindOptions fo = {}; fo.ApiVersion = EOS_LOBBYSEARCH_FIND_API_LATEST; fo.LocalUserId = g_me;
	EOS_LobbySearch_Find(h, &fo, h, onTestSearch);
}
// ---------------------------------------------------------------- the list of open rooms
// Answer: "list\troom\t<code>\t<state>\t<release>\t<players>\t<places>\t<game>\t<map number>\t<map>\t<owner>\t<title>" for each room, then
// "list\tend\t<count>" or "list\terror\tnetwork". State: 0 = can be joined, 1 = the other game of the same release, 2 = another version.
static bool g_listWant = false, g_listBusy = false; static double g_listAsked = 0, g_listAt = -100;
static const double LIST_PAUSE = 2.5; // Epic allows 30 searches per minute and player
static bool sayRoom(const string& code, const string& ver, const string& rel, string v[INFO_COUNT])
{
	if (code.size() != CODE_LEN) return false; for (char ch : code) if (!ch || !strchr(ALPHABET, ch)) return false;
	cleanInfo(v);
	const bool relOk = rel.size() <= 12 && rel.find_first_not_of("0123456789.") == string::npos;
	const int state = ver == g_version ? 0 : relOk && !rel.empty() && rel == g_release && g_info[2] != v[2] ? 1 : 2;
	say("list\troom\t%s\t%d\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s", code.c_str(), state, relOk && !rel.empty() ? rel.c_str() : "-", v[0].c_str(), v[1].c_str(), v[2].c_str(), v[3].c_str(),
		v[4].empty() ? "-" : v[4].c_str(), v[5].empty() ? "-" : v[5].c_str(), v[6].empty() ? "-" : v[6].c_str());
	return true;
}
static void listFailed(EOS_EResult r) { LOG("list of rooms: %s", rs(r)); say("list\terror\tnetwork"); }
static void EOS_CALL onList(const EOS_LobbySearch_FindCallbackInfo* d)
{
	EOS_HLobbySearch h = (EOS_HLobbySearch)d->ClientData;
	g_listBusy = false;
	if (d->ResultCode != EOS_EResult::EOS_Success && d->ResultCode != EOS_EResult::EOS_NotFound) { EOS_LobbySearch_Release(h); listFailed(d->ResultCode); return; }
	EOS_LobbySearch_GetSearchResultCountOptions co = {}; co.ApiVersion = EOS_LOBBYSEARCH_GETSEARCHRESULTCOUNT_API_LATEST;
	const uint32_t n = EOS_LobbySearch_GetSearchResultCount(h, &co); int said = 0;
	for (uint32_t i = 0; i < n; i++) {
		EOS_LobbySearch_CopySearchResultByIndexOptions ro = {}; ro.ApiVersion = EOS_LOBBYSEARCH_COPYSEARCHRESULTBYINDEX_API_LATEST; ro.LobbyIndex = i;
		EOS_HLobbyDetails D = nullptr; if (EOS_LobbySearch_CopySearchResultByIndex(h, &ro, &D) != EOS_EResult::EOS_Success || !D) continue;
		EOS_LobbyDetails_CopyInfoOptions io = {}; io.ApiVersion = EOS_LOBBYDETAILS_COPYINFO_API_LATEST; EOS_LobbyDetails_Info* info = nullptr; string code;
		if (EOS_LobbyDetails_CopyInfo(D, &io, &info) == EOS_EResult::EOS_Success && info) { if (info->LobbyId) code = info->LobbyId; EOS_LobbyDetails_Info_Release(info); }
		string v[INFO_COUNT]; for (int k = 0; k < INFO_COUNT; k++) { v[k] = attrStr(D, INFO_KEYS[k]); if (v[k] == "-") v[k].clear(); }
		const string ver = attrStr(D, "ver"), rel = attrStr(D, "rel"), bn = attrStr(D, "bn"), lock = attrStr(D, "lock");
		EOS_LobbyDetails_Release(D);
		if (ver.empty() || v[1].empty() || lock != "0" || bn.find(markOf(g_meStr)) != string::npos) continue; // not set up yet, a match runs, or this player was removed there
		if (sayRoom(code, ver, rel, v)) said++;
	}
	EOS_LobbySearch_Release(h);
	say("list\tend\t%d", said);
}
static void searchOpenRooms()
{
	EOS_Lobby_CreateLobbySearchOptions co = {}; co.ApiVersion = EOS_LOBBY_CREATELOBBYSEARCH_API_LATEST; co.MaxResults = 100;
	EOS_HLobbySearch h = nullptr; EOS_EResult r = EOS_Lobby_CreateLobbySearch(L, &co, &h);
	if (r != EOS_EResult::EOS_Success) { listFailed(r); return; }
	const char* const want[2][2] = { { EOS_LOBBY_SEARCH_BUCKET_ID, openBucket() }, { "lock", "0" } };
	for (auto& w : want) {
		EOS_Lobby_AttributeData ad = {}; ad.ApiVersion = EOS_LOBBY_ATTRIBUTEDATA_API_LATEST; ad.Key = w[0]; ad.Value.AsUtf8 = w[1]; ad.ValueType = EOS_EAttributeType::EOS_AT_STRING;
		EOS_LobbySearch_SetParameterOptions o = {}; o.ApiVersion = EOS_LOBBYSEARCH_SETPARAMETER_API_LATEST; o.Parameter = &ad; o.ComparisonOp = EOS_EComparisonOp::EOS_CO_EQUAL;
		EOS_LobbySearch_SetParameter(h, &o);
	}
	EOS_LobbySearch_FindOptions fo = {}; fo.ApiVersion = EOS_LOBBYSEARCH_FIND_API_LATEST; fo.LocalUserId = g_me;
	g_listBusy = true;
	EOS_LobbySearch_Find(h, &fo, h, onList);
}
static void testList() // --test-list: rooms of every kind, also with texts nobody should send
{
	const char* titles[] = { "", "\xD0\x91\xD0\xB5\xD0\xB7 \xD1\x80\xD0\xB0\xD1\x88\xD0\xB0 20 \xD0\xBC\xD0\xB8\xD0\xBD\xD1\x83\xD1\x82", "2x2", "\xE2\x80\xAE" "abc\x01\x02\tdef\n%s%n", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", "Z\xCC\x81\xCC\x81\xCC\x81\xCC\x81" "algo \xF0\x9F\x98\x80\xFF\xC0" };
	const char* names[] = { "Sergey", "\xD0\x98\xD0\xB3\xD1\x80\xD0\xBE\xD0\xBA", "Tank_77", "  x  " };
	const char* maps[] = { "Twilight Flame", "Tournament Desert", "Defcon 6", "\xD0\x9E\xD1\x87\xD0\xB5\xD0\xBD\xD1\x8C \xD0\xB4\xD0\xBB\xD0\xB8\xD0\xBD\xD0\xBD\xD0\xBE\xD0\xB5 \xD0\xBD\xD0\xB0\xD0\xB7\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xB8\xD0\xB5 \xD0\xBA\xD0\xB0\xD1\x80\xD1\x82\xD1\x8B \xD0\xB4\xD0\xBB\xD1\x8F \xD0\xB4\xD1\x80\xD1\x83\xD0\xB7\xD0\xB5\xD0\xB9" };
	for (int i = 0; i < o_testList; i++) {
		string code = "TEST22"; code[4] = ALPHABET[i / 31 % 31]; code[5] = ALPHABET[i % 31];
		const int places = i % 3 == 0 ? 4 : i % 3 == 1 ? 2 : 8, kind = i % 7 == 3 ? 1 : i % 11 == 5 ? 2 : 0;
		string v[INFO_COUNT] = { to_string(i % 5 == 4 ? places : 1 + i % (places > 2 ? 3 : 1)), to_string(places), kind == 1 ? (g_info[2] == "2" ? "1" : "2") : g_info[2], "00000000", maps[i % 4], names[i % 4], titles[i % 6] };
		sayRoom(code, kind ? "other" : g_version, kind == 2 ? "1.0" : g_release, v);
	}
	say("list\tend\t%d", o_testList);
}
static void tickList()
{
	if (!g_listWant || g_listBusy || now() - g_listAt < LIST_PAUSE) return;
	if (o_testList >= 0) { g_listWant = false; g_listAt = now(); testList(); return; }
	if (!g_loggedIn) { // signing in takes a moment; without a network the answer comes after 15 s
		if (P && now() - g_listAsked < 15) { if (!g_loginBusy && now() > g_nextRelogin) startLogin(); return; }
		g_listWant = false; listFailed(EOS_EResult::EOS_NoConnection); return;
	}
	g_listWant = false; g_listAt = now(); searchOpenRooms();
}

static vector<string> tabWords(const string& s)
{
	vector<string> v(1); for (char c : s) if (c == '\t') v.push_back(string()); else v.back() += c; return v;
}
static void command(const string& line)
{
	if (line.compare(0, 5, "info\t") == 0) { // from the game of the owner: players, places, game, map number, map, player name, title
		vector<string> t = tabWords(line); if (t.size() != 1 + INFO_COUNT) return;
		string v[INFO_COUNT]; for (int k = 0; k < INFO_COUNT; k++) v[k] = t[k + 1];
		cleanInfo(v);
		bool same = g_infoSet; for (int k = 0; k < INFO_COUNT; k++) { if (g_info[k] != v[k]) same = false; g_info[k] = v[k]; }
		g_infoSet = true;
		if (!same) { g_infoDirty = true; if (g_open && amOwner() && g_st == St::InRoom) pushUpdate(); }
		return;
	}
	vector<string> w = words(line);
	if (w.empty()) return;
	const string& c = w[0];
	if (c == "quit") { g_running = false; return; }
	if (c == "hello") {
		if (w.size() < 3 || w[1] != "1") { fail("internal", "protocol"); return; }
		int p = atoi(w[2].c_str()); if (p <= 0 || p > 65535) { fail("internal", "bad port"); return; }
		setGamePort(p);
		size_t pos = 0;
		for (int k = 0; k < 3; k++) { while (pos < line.size() && line[pos] == ' ') pos++; while (pos < line.size() && line[pos] != ' ') pos++; }
		string v = line.substr(pos);
		if (w.size() >= 5 && w[4].size() <= 12 && w[4].find_first_not_of("0123456789.") == string::npos) { g_release = w[4]; v = w[3]; }
		while (!v.empty() && v[0] == ' ') v.erase(0, 1);
		while (!v.empty() && v.back() == ' ') v.pop_back();
		// only a hash of the version text goes to Epic: no name of the game in anything sent there
		unsigned long long h = 1469598103934665603ULL;
		for (unsigned char ch : v) { h ^= ch; h *= 1099511628211ULL; }
		char hv[24]; snprintf(hv, sizeof hv, "v%016llx", h);
		g_version = hv; g_helloDone = true;
		say("ready %d", g_helperPort);
		if (P && !g_loggedIn) startLogin();
		return;
	}
	if (!g_helloDone) return;
	if (c == "myport") { int p = w.size() > 1 ? atoi(w[1].c_str()) : 0; if (p > 0 && p <= 65535) setGamePort(p); return; }
	if (c == "create") { g_wantOpen = w.size() > 1 && w[1] == "open"; requestOp(Op::Create); return; }
	if (c == "list") { // list <1|2>: the game this copy runs
		if (!g_infoSet) g_info[2] = w.size() > 1 && w[1] == "2" ? "2" : "1";
		if (!g_listWant) g_listAsked = now();
		g_listWant = true; tickList(); return;
	}
	if (c == "kick") {
		const int n = w.size() > 1 ? atoi(w[1].c_str()) : 0;
		if (!g_open || !amOwner() || g_st != St::InRoom || n < 1 || n > 8 || n == g_myNum || g_tab[n].empty()) return;
		const string id = g_tab[n];
		LOG("number %d is removed by the player", n);
		closePeer(n); g_banned.insert(markOf(id)); g_tab[n].clear(); g_infoDirty = true;
		if (g_members.count(id)) kick(id, "removed by the player");
		pushUpdate(); g_lobbyDirty = true;
		return;
	}
	if (c == "join") {
		string code = w.size() > 1 ? w[1] : string();
		for (char& ch : code) ch = (char)toupper((unsigned char)ch);
		bool ok = code.size() == CODE_LEN; for (char ch : code) if (!strchr(ALPHABET, ch) || !ch) ok = false;
		if (!ok) { fail("notfound", "not a room code"); return; }
		g_joinCode = code; requestOp(Op::Join); return;
	}
	if (c == "lock" || c == "unlock") {
		g_wantLock = c == "lock";
		if (amOwner() && g_st == St::InRoom) { g_lockAttr = g_wantLock; pushUpdate(); }
		LOG("%s", c.c_str());
		return;
	}
	if (c == "leave") { if (g_leaving && g_st == St::Idle) return; startLeave(); return; }
	if (c == "testsearch" && o_testSearch && g_loggedIn && w.size() > 1) { testSearch(w[1], false); testSearch(w[1], true); return; }
}

// ---------------------------------------------------------------- periodic work
static double g_nextPing = 0, g_nextStat = 0;
static void timers()
{
	double t = now();
	if (g_op != Op::None && t - g_opStart > 15) { fail("network", "no answer from the sign-in server"); resetRoom(); }
	if (!g_loginBusy && g_helloDone && P && g_nextRelogin && t > g_nextRelogin && (g_renewDue || (!g_loggedIn && (g_st != St::Idle || g_lost)))) startLogin();
	if (g_loginBusy && t - g_loginStart > 60) { g_loginBusy = false; LOG("sign-in hangs, will try again"); g_nextRelogin = t + 5; }
	if (g_st == St::Joining && g_nextSearch && t >= g_nextSearch && !g_joinBusy) startJoinById(g_code);
	// no number after 8 s: the owner's copy of the room may have missed this join; join once more
	if (g_st == St::WaitNumber && !g_numberRetried && t > g_numberRetryAt) {
		g_numberRetried = true; LOG("no number after 8 s, joining again");
		leaveLobbyQuiet(g_lobbyId.c_str());
		g_st = St::Joining; g_searchTries = 0; g_nextSearch = t + 1.5; g_opStart = t;
	}
	if ((g_st == St::Creating || g_st == St::Searching || g_st == St::Joining) && t - g_opStart > 30) { fail("network", "no answer from the server"); startLeave(false); }
	if (g_st == St::WaitNumber && t > g_waitNumberUntil) { fail("network", "the room owner gives no number"); startLeave(false); }
	if (g_leaving && (g_leaveDone || t > g_leaveUntil)) { g_leaving = false; if (g_leaveTell) say("closed left"); }
	if (g_st == St::InRoom && !g_lost && t > g_nextCheck && o_testRoom.empty()) {
		g_nextCheck = t + 5;
		EOS_HLobbyDetails D = copyDetails();
		if (!D) startRejoin(); else EOS_LobbyDetails_Release(D);
	}
	if (o_epicFor && !o_testRoom.empty()) {
		static bool s_out = false;
		if (!g_epicFrom) for (int n = 1; n <= 8; n++) if (linkUp(n)) { g_epicFrom = t + o_epicAt; break; }
		if (!s_out && testEpicOut()) { s_out = true; LOG("test: Epic is out"); if (g_st == St::InRoom) startRejoin(); }
	}
	tickRejoin();
	tickList();
	tickAddresses();
	for (int n = 1; n <= 8; n++) {
		Peer& p = g_peer[n];
		if (!p.sesChangedAt || t - p.sesChangedAt < 4) continue;
		if (p.lastPing < p.sesChangedAt) resetPeerLink(n); else LOG("link to %d works after its restart", n);
		p.sesChangedAt = 0;
	}
	if (g_updRetryAt && t >= g_updRetryAt && !g_updBusy) pushUpdate();
	if (t > g_nextPing && g_myNum) {
		g_nextPing = t + 0.5;
		uint16_t hm = 0; for (int n = 1; n <= 8; n++) if (heard(n)) hm |= uint16_t(1u << n);
		uint16_t um = myMask();
		uint8_t ping[6] = { 'p', (uint8_t)g_myNum, uint8_t(hm & 0xFF), uint8_t(hm >> 8), uint8_t(um & 0xFF), uint8_t(um >> 8) };
		for (int n = 1; n <= 8; n++) if (isTarget(n)) {
			Peer& p = g_peer[n];
			acceptPeer(n); // the lower number opens (again) when it is time
			if (o_testTransport || p.accepted) transportSend(g_tab[n], 1, ping, 6);
			if (o_testTransport && p.conn && p.conn != 3 && t - p.lastPing > 5) setConn(n, 3);
			// an attempt that brings no keepalive both ways within 10 s is closed and made again after 2 s
			// A player never reached yet gets longer every second time: a slow way over Epic's relay may need more than 10 s.
			const double limit = p.upAt < 0 && p.tries % 2 == 0 ? 25 : 10;
			if (!o_testTransport && initiator(n) && p.accepted && !linkUp(n) && t - max(p.attemptAt, p.upAt) > limit) {
				LOG("link to %d: no answer both ways in %.0f s, trying again", n, limit);
				say("note no link to player %d in %.0f s, try %d", n, limit, p.tries);
				closePeer(n); p.retryAt = t + 2;
				if (p.conn == 1 || p.conn == 2) setConn(n, 3);
			}
		}
		if (g_roomSent && !g_lost) {
			if (myMask() != g_memberMask[g_myNum]) pushUpdate(); // tell the others whom this helper hears
			// mesh: every pair of players in the room linked both ways?
			string wait;
			for (int a = 1; a <= 8; a++) for (int b = a + 1; b <= 8; b++) {
				if (g_tab[a].empty() || g_tab[b].empty() || !g_members.count(g_tab[a]) || !g_members.count(g_tab[b])) continue;
				uint16_t ma = a == g_myNum ? myMask() : peerMask(a), mb = b == g_myNum ? myMask() : peerMask(b);
				if (!(ma & (1u << b)) || !(mb & (1u << a))) wait += " " + to_string(a) + "-" + to_string(b);
			}
			string line = wait.empty() ? "mesh ok" : "mesh wait" + wait;
			if (line != g_meshLine || t - g_meshSaid >= 5) { if (line != g_meshLine) LOG("%s", line.c_str()); g_meshLine = line; g_meshSaid = t; say("%s", line.c_str()); }
		}
	}
	if (t > g_nextStat) {
		static double statAt = 0; static double statCpu = 0; static unsigned statRounds = 0;
		FILETIME a, b, k, u; GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u);
		double cpu = ((((uint64_t)k.dwHighDateTime << 32) | k.dwLowDateTime) + (((uint64_t)u.dwHighDateTime << 32) | u.dwLowDateTime)) / 1e7;
		if (statAt) LOG("loop: %.0f rounds per second, %.1f %% of one core", (g_rounds - statRounds) / (t - statAt), 100 * (cpu - statCpu) / (t - statAt));
		statAt = t; statCpu = cpu; statRounds = g_rounds;
		g_nextStat = t + 60;
		if (g_dropBad || g_dropFlood) { LOG("dropped datagrams: %u bad, %u over the limit", g_dropBad, g_dropFlood); g_dropBad = g_dropFlood = 0; }
		for (int n = 1; n <= 8; n++) if (g_peer[n].outDropped) { LOG("relay queue to %d full: %u packets dropped", n, g_peer[n].outDropped); g_peer[n].outDropped = 0; }
	}
}

static void EOS_CALL onSdkLog(const EOS_LogMessage* m) { LOG("[sdk %s] %s", m->Category ? m->Category : "", m->Message ? m->Message : ""); }

static bool readConfig(const string& path)
{
	FILE* f = nullptr; if (fopen_s(&f, path.c_str(), "rb") || !f) return false;
	char b[1024];
	while (fgets(b, sizeof b, f)) {
		string l = b; while (!l.empty() && isspace((unsigned char)l.back())) l.pop_back();
		if (l.compare(0, 3, "\xEF\xBB\xBF") == 0) l.erase(0, 3);
		size_t e = l.find('='); if (e == string::npos || l[0] == '#' || l[0] == ';') continue;
		string k = l.substr(0, e), v = l.substr(e + 1);
		while (!k.empty() && isspace((unsigned char)k.back())) k.pop_back();
		while (!v.empty() && isspace((unsigned char)v[0])) v.erase(0, 1);
		g_cfg[k] = v;
	}
	fclose(f);
	SecureZeroMemory(b, sizeof b);
	return true;
}

int main(int argc, char** argv)
{
	QueryPerformanceFrequency(&g_freq); QueryPerformanceCounter(&g_t0);
	timeBeginPeriod(1);
	{ // Windows 11 takes the 1 ms timer away from a program without a visible window: keep it, the loop below waits 1 ms per round
		PROCESS_POWER_THROTTLING_STATE ps = {}; ps.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
		ps.ControlMask = 0x4 /* PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION */; ps.StateMask = 0;
		SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &ps, sizeof ps);
	}
	newSession();
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
	// switches: the command line, then NMTEGROOMS_ARGS if --allow-env-args is given (tests switch things on through the game)
	vector<string> args(argv + 1, argv + argc);
	bool envArgs = false; for (auto& a : args) if (a == "--allow-env-args") envArgs = true; // only when the game asks for it
	if (envArgs) {
		char e[1024]; size_t n = 0;
		if (getenv_s(&n, e, sizeof e, "NMTEGROOMS_ARGS") == 0 && n > 1) {
			string v = e; size_t i = 0;
			while (i < v.size()) {
				while (i < v.size() && v[i] == ' ') i++;
				if (i >= v.size()) break;
				string w;
				if (v[i] == '"') { size_t j = v.find('"', i + 1); if (j == string::npos) j = v.size(); w = v.substr(i + 1, j - i - 1); i = j + 1; }
				else { size_t j = v.find(' ', i); if (j == string::npos) j = v.size(); w = v.substr(i, j - i); i = j; }
				args.push_back(w);
			}
		}
	}
	for (size_t i = 0; i < args.size(); i++) {
		const string& a = args[i]; bool more = i + 1 < args.size();
		if (a == "--config" && more) o_config = args[++i];
		else if (a == "--log" && more) o_log = args[++i];
		else if (a == "--identity" && more) o_identityNew = args[++i] == "new";
		else if (a == "--identity-file" && more) o_identityFile = args[++i];
		else if (a == "--test-transport") o_testTransport = true;
		else if (a == "--relay") o_relay = true;
		else if ((a == "--test-lose-network" || a == "--test-lose-network-silent") && more) { sscanf_s(args[++i].c_str(), "%lf:%lf", &o_loseAt, &o_loseFor); o_loseSilent = a.back() == 't'; } // silent: the new address goes unseen
		else if (a == "--test-room" && more) { // <my number>:<port of 1>,<port of 2>,...
			const string v = args[++i]; o_testRoomMe = atoi(v.c_str()); size_t k = v.find(':');
			while (k != string::npos && o_testRoom.size() < 8) { o_testRoom.push_back(atoi(v.c_str() + k + 1)); k = v.find(',', k + 1); }
			if (o_testRoomMe < 1 || o_testRoomMe > (int)o_testRoom.size()) return 2;
			o_testTransport = true; g_meStr = "test" + to_string(o_testRoomMe);
		}
		else if (a == "--test-lose-epic" && more) sscanf_s(args[++i].c_str(), "%lf:%lf", &o_epicAt, &o_epicFor);
		else if (a == "--test-lost-limit" && more) LOST_LIMIT = atof(args[++i].c_str());
		else if (a == "--test-miss-join") o_missJoin = true;
		else if (a == "--test-drop-first-try") o_dropFirstTry = true;
		else if (a == "--test-search") o_testSearch = true;
		else if (a == "--test-mark") o_testMark = true;
		else if (a == "--test-list" && more) o_testList = max(0, min(200, atoi(args[++i].c_str())));
		else if (a == "--open-relay") o_openRelay = true;
		else if (a == "--max" && more) o_max = max(2, min(8, atoi(args[++i].c_str())));
	}
	if (testIdentity() || o_testTransport || o_testSearch) o_testMark = true; // rooms of a test never stand in the list of the players
	if (!o_log.empty()) g_log = _fsopen(o_log.c_str(), "a", _SH_DENYNO); // others may read it while it runs
	LOG("NMTEGRooms start%s%s", o_testTransport ? ", test transport" : "", o_identityNew ? ", new identity" : "");

	WSADATA wd; WSAStartup(MAKEWORD(2, 2), &wd);
	g_ls = openLoopback(&g_helperPort, &g_lev);
	if (g_ls == INVALID_SOCKET) { say("error internal no loopback socket"); return 1; }
	if (o_testTransport) { g_ts = openLoopback(&g_testPort, &g_tev, o_testRoom.empty() ? 0 : o_testRoom[o_testRoomMe - 1]); if (g_ts == INVALID_SOCKET) { say("error internal no loopback socket"); return 1; } }

	InitializeCriticalSection(&g_qcs);
	g_qev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	CloseHandle(CreateThread(nullptr, 0, readerThread, nullptr, 0, nullptr));

	// configuration: --config <path>, else NMTEGRooms.ini next to the exe
	string cfg = o_config;
	if (cfg.empty()) {
		char m[MAX_PATH]; DWORD n = GetModuleFileNameA(nullptr, m, MAX_PATH); string s(m, n);
		size_t sl = s.find_last_of("\\/"); cfg = (sl == string::npos ? string() : s.substr(0, sl + 1)) + "NMTEGRooms.ini";
	}
	bool cfgOk = o_testRoom.empty() && readConfig(cfg); // a test room never starts the Epic library: no sign-in, nothing read or written in the Windows store
	const char* keys[] = { "ProductId", "SandboxId", "DeploymentId", "ClientId", "ClientSecret" };
	for (const char* k : keys) if (g_cfg[k].empty()) cfgOk = false;
	if (!cfgOk) LOG(o_testRoom.empty() ? "configuration missing or incomplete" : "test room without Epic");
	else if (testIdentity() && !redirectStore()) {
		LOG("the Windows store cannot be kept out of a test identity, the helper ends"); say("error internal test identity"); return 3;
	} else {
		if (testIdentity()) LOG("%s, the Windows store is not used", IDENTITY_MARK);
		EOS_InitializeOptions io = {}; io.ApiVersion = EOS_INITIALIZE_API_LATEST; io.ProductName = "NMTEG Rooms"; io.ProductVersion = "1";
		EOS_EResult ir = EOS_Initialize(&io);
		LOG("sdk init: %s", rs(ir));
		EOS_Logging_SetCallback(onSdkLog);
		EOS_Logging_SetLogLevel(EOS_ELogCategory::EOS_LC_ALL_CATEGORIES, EOS_ELogLevel::EOS_LOG_Warning);
		EOS_Platform_Options po = {}; po.ApiVersion = EOS_PLATFORM_OPTIONS_API_LATEST;
		po.ProductId = g_cfg["ProductId"].c_str(); po.SandboxId = g_cfg["SandboxId"].c_str(); po.DeploymentId = g_cfg["DeploymentId"].c_str();
		po.ClientCredentials.ClientId = g_cfg["ClientId"].c_str(); po.ClientCredentials.ClientSecret = g_cfg["ClientSecret"].c_str();
		po.Flags = EOS_PF_DISABLE_OVERLAY | EOS_PF_DISABLE_SOCIAL_OVERLAY;
		po.TaskNetworkTimeoutSeconds = &g_netTimeout;
		P = EOS_Platform_Create(&po);
		if (!P) LOG("platform create failed");
		else {
			C = EOS_Platform_GetConnectInterface(P); L = EOS_Platform_GetLobbyInterface(P);
			EOS_Connect_AddNotifyAuthExpirationOptions ae = {}; ae.ApiVersion = EOS_CONNECT_ADDNOTIFYAUTHEXPIRATION_API_LATEST;
			EOS_Connect_AddNotifyAuthExpiration(C, &ae, nullptr, onAuthExpiration);
			EOS_Connect_AddNotifyLoginStatusChangedOptions ls = {}; ls.ApiVersion = EOS_CONNECT_ADDNOTIFYLOGINSTATUSCHANGED_API_LATEST;
			EOS_Connect_AddNotifyLoginStatusChanged(C, &ls, nullptr, onLoginStatus);
		}
	}

	HANDLE evs[3] = { g_qev, g_lev, g_tev }; DWORD nev = o_testTransport ? 3 : 2;
	while (g_running) {
		WaitForMultipleObjects(nev, evs, FALSE, 1);
		for (;;) {
			string l; bool have = false, eof = false;
			EnterCriticalSection(&g_qcs);
			if (!g_lines.empty()) { l = g_lines.front(); g_lines.pop_front(); have = true; }
			eof = g_eof;
			LeaveCriticalSection(&g_qcs);
			if (have) { command(l); continue; }
			if (eof) { LOG("stdin closed"); g_running = false; }
			break;
		}
		g_rounds++;
		WSAResetEvent(g_lev); if (o_testTransport) WSAResetEvent(g_tev); // before reading: these events stay set by themselves, and the loop then never slept
		pumpGame();
		if (P) EOS_Platform_Tick(P);
		flushPaced();
		pumpTransport();
		if (g_lobbyDirty) refresh();
		timers();
	}

	// end: leave the room so the others see it at once, then shut down
	if (P && g_me && !g_lobbyId.empty() && g_st != St::Idle) {
		static string id; id = g_lobbyId;
		g_leaveDone = false;
		EOS_Lobby_LeaveLobbyOptions o = {}; o.ApiVersion = EOS_LOBBY_LEAVELOBBY_API_LATEST; o.LocalUserId = g_me; o.LobbyId = id.c_str();
		EOS_Lobby_LeaveLobby(L, &o, nullptr, onLeave);
		for (double t = now(); !g_leaveDone && now() - t < 2; Sleep(5)) EOS_Platform_Tick(P);
	}
	if (P) { EOS_Platform_Release(P); EOS_Shutdown(); }
	for (auto& kv : g_cfg) SecureZeroMemory(&kv.second[0], kv.second.size());
	if (testIdentity()) LOG("own identity store: %u read, %u written, %u deleted", g_ownRead, g_ownWritten, g_ownDeleted);
	LOG("NMTEGRooms end");
	if (g_log) fclose(g_log);
	timeEndPeriod(1);
	return 0;
}
