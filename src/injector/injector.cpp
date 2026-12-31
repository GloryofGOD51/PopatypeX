// PopatypeX1_injector.exe — находит запущенный процесс Project Zomboid и загружает в
// него PopatypeX1_x64.dll классическим способом CreateRemoteThread + LoadLibraryW.
//
//   PopatypeX1_injector.exe                      внедрить DLL в ProjectZomboid64.exe
//   PopatypeX1_injector.exe --wait [секунды]     ждать запуска игры (по умолчанию 600 с)
//   PopatypeX1_injector.exe --pid <PID>          внедрить в конкретный процесс
//   PopatypeX1_injector.exe --name <exe>         имя процесса (по умолчанию ProjectZomboid64.exe)
//   PopatypeX1_injector.exe --dll <путь>         какая DLL (по умолчанию PopatypeX1_x64.dll рядом с exe)
#include <windows.h>

#include <tlhelp32.h>
#include <wchar.h>
#include <cstdio>

namespace {

// Справка по аргументам командной строки.
void usage() {
    wprintf(L"Использование:\n"
            L"  PopatypeX1_injector.exe                     найти ProjectZomboid64.exe и внедрить DLL\n"
            L"  PopatypeX1_injector.exe --wait [секунды]    ждать запуска игры (по умолчанию 600)\n"
            L"  PopatypeX1_injector.exe --pid <PID>         внедрить в процесс с указанным PID\n"
            L"  PopatypeX1_injector.exe --name <имя.exe>    имя процесса (по умолчанию ProjectZomboid64.exe)\n"
            L"  PopatypeX1_injector.exe --dll <путь>        путь к DLL (по умолчанию PopatypeX1_x64.dll рядом с exe)\n");
}

// Найти процесс по имени exe; pid получает его идентификатор.
bool findProcess(const wchar_t* exeName, DWORD& pid) {
    pid = 0;
    // Снимок списка всех процессов.
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    int count = 0;
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        if (_wcsicmp(pe.szExeFile, exeName) == 0) {  // имя совпало (без учёта регистра)
            ++count;
            if (pid == 0) pid = pe.th32ProcessID;
        }
    }
    CloseHandle(snap);
    if (count > 1) wprintf(L"Найдено %d процесса(ов) %s, используется PID %lu\n", count, exeName, pid);
    return pid != 0;
}

// Загрузить DLL в процесс pid. Возвращает true при успехе.
bool injectDll(DWORD pid, const wchar_t* dllPath) {
    // Открыть процесс с правами, нужными для создания потока и записи памяти.
    HANDLE proc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
                                  PROCESS_VM_WRITE | PROCESS_VM_READ,
                              FALSE, pid);
    if (!proc) {
        wprintf(L"ОШИБКА: OpenProcess(%lu) не удался, код %lu. Запустите инжектор от имени администратора.\n",
                pid, GetLastError());
        return false;
    }

    // DLL 64-битная: в 32-битный процесс её загрузить нельзя.
    BOOL wow64 = FALSE;
    IsWow64Process(proc, &wow64);
    if (wow64) {
        wprintf(L"ОШИБКА: процесс %lu 32-битный, а DLL собрана для x64. Запустите 64-битную версию игры "
                L"(ProjectZomboid64.exe).\n",
                pid);
        CloseHandle(proc);
        return false;
    }

    // Шаг 1. Выделить в целевом процессе память и записать туда полный путь к DLL.
    const SIZE_T bytes = (wcslen(dllPath) + 1) * sizeof(wchar_t);
    void* remotePath = VirtualAllocEx(proc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remotePath) {
        wprintf(L"ОШИБКА: VirtualAllocEx, код %lu\n", GetLastError());
        CloseHandle(proc);
        return false;
    }
    if (!WriteProcessMemory(proc, remotePath, dllPath, bytes, nullptr)) {
        wprintf(L"ОШИБКА: WriteProcessMemory, код %lu\n", GetLastError());
        VirtualFreeEx(proc, remotePath, 0, MEM_RELEASE);
        CloseHandle(proc);
        return false;
    }

    // Шаг 2. Запустить в целевом процессе LoadLibraryW(путь). kernel32.dll лежит по одному
    // адресу во всех процессах сеанса, поэтому наш адрес действителен и там.
    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    const auto loadLibraryW = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(kernel32, "LoadLibraryW"));
    if (!loadLibraryW) {
        wprintf(L"ОШИБКА: GetProcAddress(LoadLibraryW)\n");
        VirtualFreeEx(proc, remotePath, 0, MEM_RELEASE);
        CloseHandle(proc);
        return false;
    }

    // Создать в чужом процессе поток, который выполнит LoadLibraryW(remotePath).
    HANDLE thread = CreateRemoteThread(proc, nullptr, 0, loadLibraryW, remotePath, 0, nullptr);
    if (!thread) {
        wprintf(L"ОШИБКА: CreateRemoteThread, код %lu\n", GetLastError());
        VirtualFreeEx(proc, remotePath, 0, MEM_RELEASE);
        CloseHandle(proc);
        return false;
    }
    WaitForSingleObject(thread, 60000);  // включая DllMain и все DLL_THREAD_ATTACH-уведомления
    DWORD module = 0;
    GetExitCodeThread(thread, &module);
    CloseHandle(thread);
    VirtualFreeEx(proc, remotePath, 0, MEM_RELEASE);
    CloseHandle(proc);

    // Код выхода потока — это HMODULE, который вернул LoadLibraryW (обрезанный до 32 бит;
    // при успехе всё равно не ноль).
    if (module == 0) {
        wprintf(L"ОШИБКА: LoadLibraryW(\"%s\") вернул 0 в целевом процессе.\n", dllPath);
        wprintf(L"Проверьте, что DLL и её зависимости доступны (Visual C++ Runtime не требуется).\n");
        return false;
    }
    wprintf(L"DLL загружена в процесс %lu (HMODULE 0x%08lX).\n", pid, module);
    return true;
}

// Составляет путь «<папка инжектора>\\<имя файла>» и превращает его в абсолютный.
bool pathNextToExe(const wchar_t* fileName, wchar_t* out, size_t cap) {
    wchar_t exePath[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    wchar_t* slash = wcsrchr(exePath, L'\\');
    if (!slash) return false;
    *(slash + 1) = L'\0';  // отрезаем имя exe, оставляем папку
    if (wcslen(exePath) + wcslen(fileName) + 1 > cap) return false;
    wcscat(exePath, fileName);
    return GetFullPathNameW(exePath, (DWORD)cap, out, nullptr) != 0;
}

}  // namespace

// Точка входа (wmain — версия main с аргументами в «широких» символах).
int wmain(int argc, wchar_t** argv) {
    const wchar_t* processName = L"ProjectZomboid64.exe";  // имя процесса игры по умолчанию
    const wchar_t* dllArg = nullptr;                       // путь к DLL из аргументов
    DWORD pid = 0;
    int waitSeconds = 0;

    // Разбор аргументов командной строки.
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--pid") == 0 && i + 1 < argc) {
            pid = (DWORD)_wcstoui64(argv[++i], nullptr, 10);
        } else if (wcscmp(argv[i], L"--name") == 0 && i + 1 < argc) {
            processName = argv[++i];
        } else if (wcscmp(argv[i], L"--dll") == 0 && i + 1 < argc) {
            dllArg = argv[++i];
        } else if (wcscmp(argv[i], L"--wait") == 0) {
            waitSeconds = 600;  // ждать по умолчанию 10 минут
            if (i + 1 < argc && argv[i + 1][0] >= L'0' && argv[i + 1][0] <= L'9') waitSeconds = (int)_wcstoui64(argv[++i], nullptr, 10);
        } else if (wcscmp(argv[i], L"--help") == 0 || wcscmp(argv[i], L"-h") == 0) {
            usage();
            return 0;
        } else {
            wprintf(L"Неизвестный аргумент: %s\n\n", argv[i]);
            usage();
            return 1;
        }
    }

    // Путь к DLL: из аргумента --dll или рядом с инжектором.
    wchar_t dllPath[MAX_PATH];
    if (dllArg) {
        if (!GetFullPathNameW(dllArg, MAX_PATH, dllPath, nullptr)) {
            wprintf(L"ОШИБКА: неверный путь к DLL: %s\n", dllArg);
            return 1;
        }
    } else if (!pathNextToExe(L"PopatypeX1_x64.dll", dllPath, MAX_PATH)) {
        wprintf(L"ОШИБКА: не удалось определить путь к PopatypeX1_x64.dll\n");
        return 1;
    }
    if (GetFileAttributesW(dllPath) == INVALID_FILE_ATTRIBUTES) {
        wprintf(L"ОШИБКА: файл DLL не найден: %s\n", dllPath);
        return 1;
    }

    // Найти игру: по --pid, по имени, при --wait — ждать её запуска.
    if (pid == 0) {
        if (!findProcess(processName, pid) && waitSeconds > 0) {
            wprintf(L"Ожидание запуска %s (до %d секунд)...\n", processName, waitSeconds);
            for (int waited = 0; waited < waitSeconds && pid == 0; waited += 2) {
                Sleep(2000);
                findProcess(processName, pid);
            }
        }
        if (pid == 0) {
            wprintf(L"ОШИБКА: процесс %s не найден. Запустите игру или укажите --pid/--name.\n", processName);
            return 2;
        }
    }

    wprintf(L"Целевой процесс: %s (PID %lu)\nDLL: %s\n", processName, pid, dllPath);
    return injectDll(pid, dllPath) ? 0 : 3;
}
