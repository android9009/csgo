// Точка входа интернал-DLL: ставит DX11-хук в отдельном потоке.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace dx11 { void install(); }

namespace
{
    DWORD WINAPI main_thread(LPVOID)
    {
        dx11::install();
        return 0;
    }
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(mod);
        if (HANDLE th = CreateThread(nullptr, 0, main_thread, nullptr, 0, nullptr))
            CloseHandle(th);
    }
    return TRUE;
}
