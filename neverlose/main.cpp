#include "neverlose.h"
#include "internal_fixes.h"
#include "nl_patches.h"
#include "animfix.h"
#include "embedded_server.h"

#include <string>

NTSTATUS NTAPI MainThread(LPVOID lpThreadParameter)
{
	const auto module = static_cast<HMODULE>(lpThreadParameter);

	// Map the image at its fixed base before the Rust runtime spawns worker
	// threads and stacks into the process address space.
	g_neverlose.map(module);

	// Backend lives inside this DLL: the Rust runtime binds 127.0.0.1:30031
	// (HTTP) and 127.0.0.1:30030 (WSS) from here, storage rooted at
	// <CS:GO install>\nl. Start() returns only after both listeners are bound.
	std::string server_error;
	if (!embedded_server::Start(module, server_error))
	{
		VirtualFree(g_neverlose.base(), 0, MEM_RELEASE);
		OutputDebugStringA("[Server] Embedded backend startup failed: ");
		OutputDebugStringA(server_error.c_str());
		OutputDebugStringA("\n");
		MessageBoxA(nullptr, server_error.c_str(), "Neverlose embedded server", MB_OK | MB_ICONERROR);
		return STATUS_UNSUCCESSFUL;
	}

	apply_voice_codec_patch();

	while (!GetModuleHandleW(L"serverbrowser.dll"))
		Sleep(100);

	g_neverlose.fix_dump();
	g_neverlose.set_veh();
	g_neverlose.setup_hooks();
	g_neverlose.spoof();

	g_neverlose.entry();

	// Patches applied to the cheat's own image (defensive timing, record
	// selection). Every site is validated before it is written.
	apply_nl_patches();

	// Native owner of the animation-update hook (see animfix.h).
	install_animfix_hook();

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
			// The module is pinned for the process lifetime, so this only runs on
			// an explicit unload. The embedded server is stopped from the process
			// exit path in setup_hooks.cpp; never wait for it inside DllMain.
			erase_all_hooks();
		}
	}

	return TRUE;
}
