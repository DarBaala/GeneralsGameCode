// Part of reporter.cpp: what the window tells the player about the end of the game, in plain words.
// Only what the record of the run, the exit code, the events of Windows or the disk really prove is said as a fact; anything that
// is only likely begins with "Похоже" / "It seems". The technical cause stands small below and stays in the report.
#include "standard_maps.h"

struct Facts {
    DWORD code = 0; bool record = false;        // record: the game could write its record of the run
    std::map<ws, ws> kv; ws events, userdata;
    DWORD writeError = 0;                       // why CrashDumps cannot be written, 0 when it can
    ULONGLONG freeMB = ~0ULL;                   // on the disk with CrashDumps
    std::vector<std::pair<unsigned, unsigned>> cards;   // vendor and device of the graphics cards that work
    bool canSend = true;
};
struct Told { const char *id = ""; ws title, advice, label; };

static const wchar_t *const GAME_EXE = L"zh_nmteg64.exe";
static bool has(const ws &s, const wchar_t *part) { return s.find(part) != ws::npos; }
static ws beforeAny(const ws &s, std::initializer_list<const wchar_t *> ends) {
    size_t e = s.size(); for (auto x : ends) e = std::min(e, s.find(x)); return trim(s.substr(0, e));
}
static ws winPath(ws p) { for (auto &c : p) if (c == L'/') c = L'\\'; return p; }
static ws shortName(ws n, size_t most) {    // a name for the window: one line, not endless, nothing private
    n = trim(privacy(n, true)); for (auto &c : n) if (c < 0x20) c = L' ';
    return n.size() > most ? n.substr(0, most - 1) + L"\u2026" : n;
}
// the map of a path: "Maps\Name\Name.map", "Maps\Name\map.ini", "...\Save\Name.map"
static ws mapOf(const ws &path0) {
    const ws path = winPath(path0), low = lower(path); size_t p = low.rfind(L"maps\\");
    if (p != ws::npos && (p == 0 || low[p - 1] == L'\\')) { const ws rest = path.substr(p + 5); const size_t e = rest.find(L'\\'); if (e != ws::npos) return rest.substr(0, e); }
    const ws name = baseName(path);
    return low.size() > 4 && low.compare(low.size() - 4, 4, L".map") == 0 ? name.substr(0, name.size() - 4) : ws();
}
// not one of the maps that Zero Hour or our Contra bring: the player put it there
static bool isOwnMap(const ws &path, const ws &userdata) {
    const ws name = lower(mapOf(path)), low = lower(winPath(path)); if (name.empty()) return false;
    if (!userdata.empty() && low.compare(0, userdata.size() + 5, lower(winPath(addSlash(userdata))) + L"maps\\") == 0) return true;
    for (auto m : STANDARD_MAPS) if (name == m) return false;
    return true;
}
static long long numberAfter(const ws &s, const wchar_t *key) { size_t p = s.find(key); return p == ws::npos ? -1 : _wtoi64(s.c_str() + p + wcslen(key)); }

static Told explain(const Facts &f) {
    auto kv = [&](const wchar_t *k) { auto i = f.kv.find(k); return i == f.kv.end() ? ws() : i->second; };
    const ws reason = kv(L"reason"), where = lower(kv(L"where")), device = kv(L"device"), map = kv(L"map"), watchdog = kv(L"watchdog");
    const bool fatal = lower(kv(L"state")) == L"fatal"; const ws module = where.substr(0, where.find(L'+'));
    const ws send = f.canSend ? T(L" Нажмите «Отправить», и мы найдём причину.", L" Press \"Send\", and we will find the cause.") : L"";
    const ws driver = T(L"Обновите драйвер видеокарты с сайта NVIDIA, AMD или Intel и перезагрузите компьютер.",
                        L"Update the driver of the graphics card from the site of NVIDIA, AMD or Intel and restart the computer.");
    const ws needed = T(L"Нужна видеокарта с поддержкой DirectX 12: NVIDIA GeForce GTX 600 и новее, AMD Radeon HD 7700 и новее, Intel HD Graphics 5500 и новее.",
                        L"The game needs a card with DirectX 12: NVIDIA GeForce GTX 600 or newer, AMD Radeon HD 7700 or newer, Intel HD Graphics 5500 or newer.");
    const ws clean = T(L"Установите чистую Zero Hour 1.04 в новую папку, потом наш патч. Инструкция: t.me/general_nmteg_guide/4",
                       L"Install a clean Zero Hour 1.04 into a new folder, then our patch. Guide: t.me/general_nmteg_guide/4");
    const ws ours = T(L"Скачайте полный установщик нашего патча и установите его ещё раз в ту же папку.", L"Download the full setup of our patch and install it once more into the same folder.");
    const ws likelyGame = T(L"Похоже, это ошибка в самой игре.", L"It seems to be an error in the game itself.") + send;
    auto told = [&](const char *id, const ws &title, const ws &advice) { Told t; t.id = id; t.title = title; t.advice = advice; t.label = T(L"Что происходило перед вылетом?", L"What happened before the crash?"); return t; };
    auto tell = [&](const wchar_t *ru, const wchar_t *en, const ws &name) { return fmt(T(ru, en), shortName(name, 60).c_str()); };
    const ws ownMap = isOwnMap(map, f.userdata) ? shortName(mapOf(map), 40) : ws();

    // ---- the game itself wrote what it was
    if (fatal) {
        // a file: "<cause>: <file>, <more> (<message of the engine>)", see StartProblem.cpp; or only the message "Error parsing INI file '<file>' (Line: ..."
        const wchar_t *const ends[] = {L", perhaps renamed", L", not found: ", L", not read: ", L" (is no archive)", L", foreign rules: ", L" (Error parsing", L" (Uncaught"};
        auto after = [&](const wchar_t *key, ws &rest) {
            if (reason.compare(0, wcslen(key), key) != 0) return false;
            rest = beforeAny(reason.substr(wcslen(key)), {ends[0], ends[1], ends[2], ends[3], ends[4], ends[5], ends[6]}); return true;
        };
        auto archive = [](const ws &s) { return s.substr(0, s.find(L": ")); };
        auto badMap = [&](const ws &path) {
            return told("map", fmt(T(L"В карте «%s» ошибка, игра не может с ней работать.", L"The map \"%s\" has an error, the game cannot work with it."), shortName(mapOf(path), 40).c_str()),
                        T(L"Выберите другую карту или скачайте эту заново.", L"Choose another map, or download this one again."));
        };
        auto damaged = [&](const ws &file, const ws &advice) { return told("file_damaged", tell(L"Файл игры повреждён или изменён: %s.", L"A file of the game is damaged or was changed: %s.", file), advice); };
        ws rest;
        if (after(L"damaged file in the documents: ", rest) || after(L"unreadable file in the documents: ", rest)) {
            if (has(lower(rest), L"\\maps\\") && !mapOf(rest).empty()) return badMap(rest);
            return told("file_user", reason[0] == L'd' ? tell(L"Повреждён файл в вашей папке документов: %s.", L"A file in your documents folder is damaged: %s.", baseName(rest))
                                                       : tell(L"Не удаётся прочитать файл в вашей папке документов: %s.", L"A file in your documents folder cannot be read: %s.", baseName(rest)),
                        T(L"Переименуйте или уберите этот файл и запустите игру снова.", L"Rename or remove this file and start the game again."));
        }
        if (after(L"unreadable game file ", rest))
            return told("file_unreadable", tell(L"Игра не может прочитать свой файл %s.", L"The game cannot read its file %s.", rest),
                        T(L"Проверьте, не заблокировала ли его программа защиты и есть ли у вас права на этот файл, потом запустите игру снова.",
                          L"Check whether a security program blocks it and whether you have the rights to read it, then start the game again."));
        if (after(L"missing game file ", rest) || after(L"missing file: ", rest)) return told("file_missing", tell(L"Не хватает файла игры: %s.", L"A file of the game is missing: %s.", baseName(rest)), clean);
        if (after(L"damaged file of our own archive ", rest)) return damaged(archive(rest), ours);
        if (after(L"foreign loose file ", rest) || after(L"foreign archive ", rest))
            return told("file_foreign", tell(L"Игре мешает посторонний файл: %s.", L"A foreign file disturbs the game: %s.", baseName(archive(rest))),
                        ws(T(L"Похоже, он от другого мода. ", L"It seems to belong to another mod. ")) + clean);
        if (after(L"damaged game file ", rest) || after(L"missing in the game file ", rest) || after(L"damaged or changed file in the game file ", rest)) return damaged(archive(rest), clean);
        if (after(L"damaged or changed loose file ", rest)) return damaged(baseName(rest), clean);
        const wchar_t *const INI = L"Error parsing INI file '";
        if (reason.compare(0, wcslen(INI), INI) == 0) {
            rest = reason.substr(wcslen(INI)); size_t e = rest.find(L"' (Line"); if (e == ws::npos) e = rest.rfind(L'\''); rest = rest.substr(0, e);
            if (isOwnMap(rest, f.userdata) && !mapOf(rest).empty()) return badMap(rest);
            if (!f.userdata.empty() && lower(winPath(rest)).compare(0, f.userdata.size(), lower(winPath(f.userdata))) == 0)
                return told("file_user", tell(L"Повреждён файл в вашей папке документов: %s.", L"A file in your documents folder is damaged: %s.", baseName(rest)),
                            T(L"Переименуйте или уберите этот файл и запустите игру снова.", L"Rename or remove this file and start the game again."));
            return damaged(mapOf(rest).empty() ? baseName(winPath(rest)) : winPath(rest), clean);
        }
        if (has(reason, L"Uncaught Exception during initialization"))
            return told("file_likely", T(L"Игра не смогла запуститься.", L"The game could not start."),
                        ws(T(L"Похоже, каких-то её файлов не хватает или они повреждены. ", L"It seems that some of its files are missing or damaged. ")) + ours);
        if (reason.compare(0, 13, L"memory limit:") == 0 || where == L"memory watch") {
            const ws title = T(L"Игра заняла слишком много памяти и закрылась, чтобы не завис компьютер.", L"The game took too much memory and closed itself before the computer could hang.");
            if (ownMap.empty()) return told("memory_game", title, likelyGame);
            return told("memory_map", title, fmt(T(L"Похоже, дело в карте «%s»: она не из самой игры. Попробуйте другую карту.", L"It seems to be the map \"%s\": it is not one of the game. Try another map."), ownMap.c_str()));
        }
    }
    if (f.code == 0xE0000010) return told("memory_game", T(L"Игра заняла слишком много памяти и закрылась, чтобы не завис компьютер.", L"The game took too much memory and closed itself before the computer could hang."), likelyGame);

    // ---- the memory of the computer
    const long long commit = numberAfter(kv(L"memory"), L"free commit ");
    ws closeOthers = T(L"Закройте другие программы, например браузер, и запустите игру снова.", L"Close other programs, the browser for example, and start the game again.");
    if (!ownMap.empty()) closeOthers += fmt(T(L" Возможно, много памяти занимает карта «%s»: попробуйте другую.", L" The map \"%s\" may take much memory: try another one."), ownMap.c_str());
    if (f.code == 0xC0000017 || (fatal && (has(lower(reason), L"bad allocation") || has(lower(reason), L"out of memory"))))
        return told("memory", T(L"Игре не хватило памяти компьютера.", L"The computer had no memory left for the game."), closeOthers);

    // ---- the graphics card
    if (has(device, L"device removed") || has(reason, L"graphics card was lost")) {
        bool old = !f.cards.empty(); for (auto &c : f.cards) if (!DisplayCards::isTooOld(c.first, c.second)) old = false;
        if (old) return told("card_old", T(L"Видеокарта слишком старая для этой версии игры.", L"The graphics card is too old for this version of the game."),
                             ws(T(L"Она перестала отвечать, и игра закрылась. ", L"It stopped answering, and the game closed. ")) + needed);
        return told("card", T(L"Видеокарта перестала отвечать, и игра закрылась.", L"The graphics card stopped answering, and the game closed."), driver);
    }
    if (fatal && (where == L"direct3d 12 startup" || has(reason, L"D3DFailure")))
        return told("card_start", T(L"Игра не смогла включить DirectX 12 на вашей видеокарте.", L"The game could not start DirectX 12 on your graphics card."), driver + L" " + needed);

    // ---- files the game cannot start without
    if (f.code == 0xC0000135 || f.code == 0xC0000138 || f.code == 0xC0000139 || f.code == 0xC000007B)
        return told("file_dll", T(L"Не хватает файлов игры или они повреждены.", L"Files of the game are missing or damaged."), ours);
    if (f.code == 0xC0000142) return told("file_likely", T(L"Игра не смогла запуститься.", L"The game could not start."),
                                          ws(T(L"Похоже, каких-то её файлов не хватает или они повреждены. ", L"It seems that some of its files are missing or damaged. ")) + ours);

    // ---- from here on nothing is proven to be the cause
    if (!fatal && (f.code == 0xCFFFFFFF || (!watchdog.empty() && !has(watchdog, L"worked again")) || has(f.events, L"Application Hang, event 1002")))
        return told("hang", T(L"Игра зависла и перестала отвечать.", L"The game hung and did not answer any more."), likelyGame);

    const ws because = f.code == 0 ? L"" : T(L"Похоже, игра закрылась из-за этого. ", L"It seems that the game closed because of this. ");
    if (f.writeError == ERROR_DISK_FULL || f.writeError == ERROR_HANDLE_DISK_FULL || f.freeMB < 20) {
        const ws disk = f.userdata.size() > 1 && f.userdata[1] == L':' ? ws(1, (wchar_t)towupper(f.userdata[0])) + L":" : ws();
        return told("disk_full", disk.empty() ? ws(T(L"На диске закончилось место.", L"The disk is full.")) : fmt(T(L"На диске %s закончилось место.", L"The disk %s is full."), disk.c_str()),
                    because + T(L"Освободите несколько гигабайт и запустите игру снова.", L"Free some gigabytes and start the game again."));
    }
    if (f.writeError && !f.record)
        return told("disk_rights", T(L"Windows не даёт игре сохранять файлы в её папку в ваших документах.", L"Windows does not let the game save files in its folder in your documents."),
                    because + T(L"Проверьте права на эту папку. Если запись запрещает программа защиты, разрешите игре сохранять файлы.",
                                L"Check your rights to this folder. If a security program forbids writing, allow the game to save its files."));

    if ((f.code == 1 && !fatal) || f.code == 0x40010004 || f.code == 0xC000013A) {
        Told t = told("outside", T(L"Похоже, игру закрыли извне.", L"It seems that the game was closed from outside."),
                      T(L"Тогда это не ошибка самой игры. Так бывает, если закрыть её через Диспетчер задач или выключить Windows. Отчёт нужен, только если игра перед этим зависла.",
                        L"Then it is no error of the game itself. It happens when it is closed in the Task Manager or when Windows shuts down. A report helps only if the game hung before."));
        t.label = T(L"Игра зависла? Что происходило перед этим?", L"Did the game hang? What happened before?"); return t;
    }
    if ((commit >= 0 && commit < 300) || has(f.events, L"Resource-Exhaustion-Detector, event 2004"))
        return told("memory_likely", T(L"Похоже, игре не хватило памяти компьютера.", L"It seems that the computer had no memory left for the game."), closeOthers);
    static const wchar_t *const DRIVERS[] = {L"nvwgf2", L"nvldumd", L"nvgpucomp", L"nvd3dum", L"amdxc", L"amdxx", L"amdxn", L"atidxx", L"igd12", L"igd10", L"igdumd", L"igdgmm", L"igc64"};
    bool inDriver = has(f.events, L"] Display, event 4101"); for (auto d : DRIVERS) if (module.compare(0, wcslen(d), d) == 0) inDriver = true;
    if (inDriver) return told("card_likely", T(L"Похоже, произошёл сбой в драйвере видеокарты.", L"It seems that the driver of the graphics card failed."), driver);

    // ---- the game: said for sure only when it ended with an error of its own, in its own code or that of Windows
    static const wchar_t *const WINDOWS[] = {L"ntdll.dll", L"kernelbase.dll", L"kernel32.dll", L"ucrtbase.dll", L"vcruntime140", L"msvcp140", L"win32u.dll", L"user32.dll", L"d3d12", L"dxgi.dll"};
    bool known = module.size() < 5 || module.compare(module.size() - 4, 4, L".dll") != 0; for (auto d : WINDOWS) if (module.compare(0, wcslen(d), d) == 0) known = true;
    const bool own = fatal || (f.code & 0xF0000000) == 0xC0000000 || f.code == 3 || f.code == 0xE06D7363 || f.code == 0x80000003;
    const ws title = T(L"Игра закрылась с ошибкой.", L"The game closed with an error.");
    if (own && known) return told("game", title, T(L"Это ошибка в самой игре, компьютер ни при чём.", L"This is an error in the game itself, not in your computer.") + send);
    return told("game_likely", T(L"Игра неожиданно закрылась.", L"The game closed unexpectedly."), likelyGame);
}
