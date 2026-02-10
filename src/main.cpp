#include <windows.h>
#include "overlay.h"
#include "java_bridge.h"

static HMODULE g_hModule = NULL;

DWORD WINAPI MainThread(LPVOID param)
{
    Sleep(3000);

    if (!JavaBridge_Init())
    {
        MessageBoxA(NULL, "Failed to attach to JVM!\nCheck mc_overlay_log.txt",
                    "MC Overlay", MB_OK | MB_ICONERROR);
        FreeLibraryAndExitThread(g_hModule, 1);
        return 1;
    }

    // Overlay_Run blocks until user presses DELETE or END
    Overlay_Run();

    // Cleanup
    JavaBridge_Shutdown();

    // Give a moment for cleanup
    Sleep(200);

    // Unload ourselves from the process
    FreeLibraryAndExitThread(g_hModule, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);
        HANDLE h = CreateThread(NULL, 0, MainThread, NULL, 0, NULL);
        if (h)
            CloseHandle(h);
    }
    return TRUE;
}