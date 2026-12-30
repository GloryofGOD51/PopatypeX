// PopatypeX1_injector.exe - finds the running Project Zomboid process and loads PopatypeX1_x64.dll
// into it with the classic CreateRemoteThread + LoadLibraryW technique.
//
//   PopatypeX1_injector.exe                      inject into ProjectZomboid64.exe
//   PopatypeX1_injector.exe --wait [seconds]     wait for the game to start (default 600 s)
//   PopatypeX1_injector.exe --pid <PID>          inject into a specific process
//   PopatypeX1_injector.exe --name <exe>         process name (default ProjectZomboid64.exe)
//   PopatypeX1_injector.exe --dll <path>         DLL to inject (default PopatypeX1_x64.dll next to the exe)
#include <windows.h>

#include <tlhelp32.h>
#include <wchar.h>
#include <cstdio>

namespace {

void usage() {
    wprintf(L"Использование:\n"
            L"  PopatypeX1_injector.exe                     найти ProjectZomboid64.exe и внедрить DLL\n"
            L"  PopatypeX1_injector.exe --wait [секунды]    ждать запуска игры (по умолчанию 600)\n"
            L"  PopatypeX1_injector.exe --pid <PID>         внедрить в процесс с указанным PID\n"
            L"  PopatypeX1_injector.exe --name <имя.exe>    имя процесса (по умолчанию ProjectZomboid64.exe)\n"
            L"  PopatypeX1_injector.exe --dll <путь>        путь к DLL (по умолчанию PopatypeX1_x64.dll рядом с exe)\n");
}

bool findProcess(const wchar_t* exeName, DWORD& pid) {
    pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    int count = 0;
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        if (_wcsicmp(pe.szExeFile, exeName) == 0) {
            ++count;
            if (pid == 0) pid = pe.th32ProcessID;
        }
    }
    CloseHandle(snap);
    if (count > 1) wprintf(L"Найдено %d процесса(ов) %s, используется PID %lu\n", count, exeName, pid);
    return pid != 0;
}

bool injectDll(DWORD pid, const wchar_t* dllPath) {
    HANDLE proc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
                                  PROCESS_VM_WRITE | PROCESS_VM_READ,
                              FALSE, pid);
    if (!proc) {
        wprintf(L"ОШИБКА: OpenProcess(%lu) не удался, код %lu. Запустите инжектор от имени администратора.\n",
                pid, GetLastError());
        return false;
    }

    BOOL wow64 = FALSE;
    IsWow64Process(proc, &wow64);
    if (wow64) {
        wprintf(L"ОШИБКА: процесс %lu 32-битный, а DLL собрана для x64. Запустите 64-битную версию игры "
                L"(ProjectZomboid64.exe).\n",
                pid);
        CloseHandle(proc);
        return false;
    }

    // 1. Copy the absolute DLL path into the target process.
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

    // 2. Run LoadLibraryW(path) in the target. kernel32.dll has the same base address
    //    in every process of the session, so our address is valid there as well.
    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    const auto loadLibraryW = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(kernel32, "LoadLibraryW"));
    if (!loadLibraryW) {
        wprintf(L"ОШИБКА: GetProcAddress(LoadLibraryW)\n");
        VirtualFreeEx(proc, remotePath, 0, MEM_RELEASE);
        CloseHandle(proc);
        return false;
    }

    HANDLE thread = CreateRemoteThread(proc, nullptr, 0, loadLibraryW, remotePath, 0, nullptr);
    if (!thread) {
        wprintf(L"ОШИБКА: CreateRemoteThread, код %lu\n", GetLastError());
        VirtualFreeEx(proc, remotePath, 0, MEM_RELEASE);
        CloseHandle(proc);
        return false;
    }
    WaitForSingleObject(thread, 60000);  // includes DllMain + all DLL_THREAD_ATTACH callbacks
    DWORD module = 0;
    GetExitCodeThread(thread, &module);
    CloseHandle(thread);
    VirtualFreeEx(proc, remotePath, 0, MEM_RELEASE);
    CloseHandle(proc);

    // The thread exit code is the HMODULE returned by LoadLibraryW (truncated to 32 bits,
    // still non-zero on success).
    if (module == 0) {
        wprintf(L"ОШИБКА: LoadLibraryW(\"%s\") вернул 0 в целевом процессе.\n", dllPath);
        wprintf(L"Проверьте, что DLL и её зависимости доступны (Visual C++ Runtime не требуется).\n");
        return false;
    }
    wprintf(L"DLL загружена в процесс %lu (HMODULE 0x%08lX).\n", pid, module);
    return true;
}

// Builds "<dir of injector>\\<file name>" and converts it to an absolute path.
bool pathNextToExe(const wchar_t* fileName, wchar_t* out, size_t cap) {
    wchar_t exePath[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    wchar_t* slash = wcsrchr(exePath, L'\\');
    if (!slash) return false;
    *(slash + 1) = L'\0';
    if (wcslen(exePath) + wcslen(fileName) + 1 > cap) return false;
    wcscat(exePath, fileName);
    return GetFullPathNameW(exePath, (DWORD)cap, out, nullptr) != 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const wchar_t* processName = L"ProjectZomboid64.exe";
    const wchar_t* dllArg = nullptr;
    DWORD pid = 0;
    int waitSeconds = 0;

    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--pid") == 0 && i + 1 < argc) {
            pid = (DWORD)_wcstoui64(argv[++i], nullptr, 10);
        } else if (wcscmp(argv[i], L"--name") == 0 && i + 1 < argc) {
            processName = argv[++i];
        } else if (wcscmp(argv[i], L"--dll") == 0 && i + 1 < argc) {
            dllArg = argv[++i];
        } else if (wcscmp(argv[i], L"--wait") == 0) {
            waitSeconds = 600;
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
