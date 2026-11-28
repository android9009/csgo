#include "neverlose.h"
#include "internal_fixes.h"
#include "clantag_fix.h"
#include "lag_record.h"
#include "defensive_fix.h"
#include "local_server.h"
#include "native_bt.h"
#include "patch_tab.h"

NTSTATUS NTAPI MainThread(LPVOID lpThreadParameter)
{
	g_neverlose.map((HMODULE)lpThreadParameter);

	while (!GetModuleHandleW(L"serverbrowser.dll"))
		Sleep(100);

	g_neverlose.fix_dump();
	g_neverlose.set_veh();
	g_neverlose.setup_hooks();
	g_neverlose.spoof();

	g_neverlose.entry();

	return STATUS_SUCCESS;
};

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
	if (fdwReason == DLL_PROCESS_ATTACH)
	{
		DisableThreadLibraryCalls(hinstDLL);

		HANDLE hThread;
		NTSTATUS status = NtCreateThreadEx(&hThread, THREAD_ALL_ACCESS, NULL, NtCurrentProcess(), MainThread, hinstDLL, THREAD_CREATE_FLAGS_NONE, 0, 0, 0, NULL);
		if (!NT_SUCCESS(status))
			return FALSE;
		NtClose(hThread);
	}

	else if (fdwReason == DLL_PROCESS_DETACH)
	{
		if (lpvReserved == nullptr)
		{
			shutdown_clantag_fix();
			patch_tab_stop();
			local_server_stop();
			native_bt_revert();
			lag_record_shutdown();
			defensive_fix_uninstall();
			erase_all_hooks();
		}
	}

	return TRUE;
}
