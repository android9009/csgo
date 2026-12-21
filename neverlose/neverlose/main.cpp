#include "neverlose.h"
#include "internal_fixes.h"
#include "embedded_server.h"
#include "startup_log.h"

NTSTATUS NTAPI MainThread(LPVOID lpThreadParameter)
{
	const auto module = static_cast<HMODULE>(lpThreadParameter);
	// Reserve the image's required fixed address before the Rust runtime and
	// game modules have a chance to occupy it.
	startup_log(module, "mapping image at fixed base");
	g_neverlose.map(module);
	startup_log(module, "image mapped; starting embedded server");
	std::string server_error;
	if (!embedded_server::Start(module, server_error))
	{
		startup_log(module, "embedded server failed; releasing image");
		VirtualFree(g_neverlose.base(), 0, MEM_RELEASE);
		OutputDebugStringA("[Server] Embedded backend startup failed: ");
		OutputDebugStringA(server_error.c_str());
		OutputDebugStringA("\n");
		MessageBoxA(nullptr, server_error.c_str(), "Neverlose embedded server", MB_OK | MB_ICONERROR);
		return STATUS_UNSUCCESSFUL;
	}

	startup_log(module, "embedded server ready; waiting for serverbrowser.dll");
	apply_voice_codec_patch();

	while (!GetModuleHandleW(L"serverbrowser.dll"))
		Sleep(100);

	startup_log(module, "fix_dump begin");
	g_neverlose.fix_dump();
	startup_log(module, "fix_dump complete; installing VEH and hooks");
	g_neverlose.set_veh();
	g_neverlose.setup_hooks();
	g_neverlose.spoof();
	startup_log(module, "hooks and spoof initialization complete; starting image entry");

	g_neverlose.entry();
	startup_log(module, "image entry returned");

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
