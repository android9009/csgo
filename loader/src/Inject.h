#pragma once
#include <filesystem>
#include <string>

namespace nl::inject {

struct Result {
    bool ok = false;
    std::string error;
};

// LoadLibraryW inside the target process. Before writing, the target's
// ntdll!NtOpenFile is restored from a clean on-disk copy so a patched stub in
// the game cannot hide the DLL from the loader. Blocks until the remote thread
// finishes (bounded by 30 s).
[[nodiscard]] Result IntoProcess(unsigned long pid, const std::filesystem::path& dllPath);

} // namespace nl::inject
