#pragma once

#include <Windows.h>
#include <cstddef>

// File selection, image decoding, and HTTP happen on an STA worker. Only
// ApplyOnRenderThread touches the native image factory and user-manager handle.
namespace profile_avatar
{
    // Returns one owned reference to this image's native refcounted texture
    // wrapper. A raw IDirect3DTexture9* is never a valid return value here.
    using CreateImageFn = void* (__cdecl*)(const void* encoded_png, size_t bytes);

    // Production defaults to the audited image loader at 0x41592030. Override
    // only for an isolated test runtime or another audited image version.
    void ConfigureNativeImageFactory(CreateImageFn factory);
    bool RequestChoose(HWND owner = nullptr);
    bool ApplyOnRenderThread();
    bool Poll();
    bool IsBusy();
    bool HasError();
    const char* StatusText();
}
