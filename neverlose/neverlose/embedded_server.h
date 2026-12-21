#pragma once

#include <Windows.h>
#include <string>

namespace embedded_server
{
    // Pins this DLL for the lifetime of the process, then starts the Rust
    // backend and waits until both loopback listeners have been bound.
    bool Start(HMODULE module, std::string& error);

    // Requests an asynchronous, graceful backend shutdown. Do not wait for the
    // Rust runtime from DllMain; its worker threads are owned by this DLL.
    void Stop() noexcept;
}
