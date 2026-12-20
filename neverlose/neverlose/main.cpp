#include "neverlose.h"
#include "internal_fixes.h"
#include "embedded_server.h"

NTSTATUS NTAPI MainThread(LPVOID lpThreadParameter)
{
	const auto module = static_cast<HMODULE>(lpThreadParameter);
	std::string server_error;
	if (!embedded_server::Start(module, server_error))
	{
		OutputDebugStringA("[Server] Embedded backend startup failed: ");
		OutputDebugStringA(server_error.c_str());
		OutputDebugStringA("\n");
		MessageBoxA(nullptr, server_error.c_str(), "Neverlose embedded server", MB_OK | MB_ICONERROR);
		return STATUS_UNSUCCESSFUL;
	}

	g_neverlose.map(module);
	apply_voice_codec_patch();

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
			erase_all_hooks();
	}

	return TRUE;
}
