#include "neverlose.h"
#include "PEB_SPOOF.h"

void neverlose::spoof_peb()
{
	auto logger = ENTER_LOGGER(logman);

	PVOID fake_peb = NULL;
	SIZE_T fake_peb_size = 0x1000;
	if (!NT_SUCCESS(NtAllocateVirtualMemory(NtCurrentProcess(), &fake_peb, 0, &fake_peb_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)))
		panic("Failed to allocate fake PEB!");

	*((BYTE*)fake_peb + 0xA8) = 0x20;

	logger << "Allocated fake PEB at " << fake_peb << '\n';

	// Patch all 979 `mov reg, fs:[0x30]` instructions directly in-place with
	// `mov reg, fake_peb` (5 bytes) + 1 or 2 NOPs. Eliminates 979 indirect
	// trampoline jumps + 979 separate 4 KB VirtualAlloc pages (~3.9 MB of
	// scattered I-cache/iTLB thrashing in hot render/aimbot loops).
	const DWORD fake_peb_addr = reinterpret_cast<DWORD>(fake_peb);
	for (auto& [address, reg] : g_peb_spoofs)
	{
		auto* p = reinterpret_cast<BYTE*>(address);
		const size_t inst_len = (reg == REG::EAX) ? 6 : 7;
		p[0] = static_cast<BYTE>(0xB8 | static_cast<BYTE>(reg));
		*reinterpret_cast<DWORD*>(p + 1) = fake_peb_addr;
		for (size_t i = 5; i < inst_len; ++i)
			p[i] = 0x90;
	}

	NtFlushInstructionCache(NtCurrentProcess(), baseAddr, imageSize);
};
