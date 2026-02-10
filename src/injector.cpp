#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>

DWORD FindProcessId(const char *processName)
{
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return 0;

    PROCESSENTRY32 entry;
    entry.dwSize = sizeof(PROCESSENTRY32);

    DWORD pid = 0;
    if (Process32First(snapshot, &entry))
    {
        do
        {
            if (_stricmp(entry.szExeFile, processName) == 0)
            {
                pid = entry.th32ProcessID;
                break;
            }
        } while (Process32Next(snapshot, &entry));
    }

    CloseHandle(snapshot);
    return pid;
}

int main()
{
    printf("[*] MC Overlay Injector\n");
    printf("[*] Searching for Lunar Client...\n");

    DWORD pid = FindProcessId("javaw.exe");
    if (!pid)
        pid = FindProcessId("java.exe");
    if (!pid)
        pid = FindProcessId("lunarclient.exe");

    if (!pid)
    {
        printf("[!] Could not find Lunar Client process.\n");
        printf("[!] Make sure Minecraft is running and in a world.\n");
        printf("Press Enter to exit...\n");
        getchar();
        return 1;
    }

    printf("[+] Found process with PID: %lu\n", pid);

    char dllPath[MAX_PATH];
    GetFullPathNameA("overlay.dll", MAX_PATH, dllPath, NULL);
    printf("[*] DLL path: %s\n", dllPath);

    DWORD attrib = GetFileAttributesA(dllPath);
    if (attrib == INVALID_FILE_ATTRIBUTES)
    {
        printf("[!] overlay.dll not found! Put it in the same folder as inject.exe\n");
        printf("Press Enter to exit...\n");
        getchar();
        return 1;
    }

    HANDLE hProcess = OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION |
            PROCESS_VM_WRITE | PROCESS_VM_READ | PROCESS_QUERY_INFORMATION,
        FALSE, pid);

    if (!hProcess)
    {
        printf("[!] Failed to open process (error %lu). Run as Administrator!\n", GetLastError());
        printf("Press Enter to exit...\n");
        getchar();
        return 1;
    }

    printf("[+] Opened process.\n");

    size_t pathLen = strlen(dllPath) + 1;
    LPVOID remoteMem = VirtualAllocEx(hProcess, NULL, pathLen, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

    if (!remoteMem)
    {
        printf("[!] VirtualAllocEx failed.\n");
        CloseHandle(hProcess);
        printf("Press Enter to exit...\n");
        getchar();
        return 1;
    }

    WriteProcessMemory(hProcess, remoteMem, dllPath, pathLen, NULL);
    printf("[+] Wrote DLL path to target.\n");

    HMODULE hKernel32 = GetModuleHandleA("kernel32.dll");
    FARPROC pLoadLibrary = GetProcAddress(hKernel32, "LoadLibraryA");

    HANDLE hThread = CreateRemoteThread(
        hProcess, NULL, 0,
        (LPTHREAD_START_ROUTINE)pLoadLibrary,
        remoteMem, 0, NULL);

    if (!hThread)
    {
        printf("[!] CreateRemoteThread failed (error %lu).\n", GetLastError());
        VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProcess);
        printf("Press Enter to exit...\n");
        getchar();
        return 1;
    }

    printf("[+] Injection thread created. Waiting...\n");
    WaitForSingleObject(hThread, 10000);

    DWORD exitCode = 0;
    GetExitCodeThread(hThread, &exitCode);

    if (exitCode == 0)
    {
        printf("[!] DLL load failed inside target process.\n");
        printf("[!] Check that overlay.dll is 64-bit and has no missing deps.\n");
    }
    else
    {
        printf("[+] DLL injected successfully! Overlay should appear.\n");
    }

    VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
    CloseHandle(hThread);
    CloseHandle(hProcess);

    printf("Press Enter to exit...\n");
    getchar();
    return 0;
}