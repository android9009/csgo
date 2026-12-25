#define WIN32_LEAN_AND_MEAN
#include "profile_avatar.h"
#include "embedded_avatar.h"
#include <shobjidl.h>
#include <wincodec.h>
#include <winhttp.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <new>
#include <string>
#include <vector>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "winhttp.lib")

namespace profile_avatar
{
    namespace
    {
        using Microsoft::WRL::ComPtr;
        constexpr UINT kAvatarEdge = 256;
        constexpr uint64_t kMaxSourceBytes = 8u * 1024u * 1024u;
        constexpr uint64_t kMaxSourcePixels = 32u * 1024u * 1024u;
        constexpr UINT kMaxSourceEdge = 8192;
        constexpr uintptr_t kUserManagerSlot = 0x4250064C;
        constexpr uintptr_t kImageManagerSlot = 0x424AFD6C;
        constexpr uintptr_t kCreateImage = 0x41592030;
        constexpr size_t kAvatarOffset = 0x84;

        enum class State
        {
            Idle, Choosing, Preparing, Uploading, Ready, Applied, Cancelled,
            ThreadFailed, ChooseFailed, InvalidImage, UploadFailed, RefreshFailed,
            FactoryUnavailable
        };

        void* __cdecl CreateNativePng(const void* bytes, size_t length);

        std::atomic<State> g_state{ State::Idle };
        std::atomic<bool> g_embedded_applied{ false };
        std::atomic<bool> g_busy{ false };
        std::atomic<CreateImageFn> g_factory{ CreateNativePng };
        SRWLOCK g_pending_lock = SRWLOCK_INIT;
        std::vector<uint8_t> g_pending_png;

        struct WorkerContext
        {
            HWND owner;
            HMODULE module;
        };

        class ComApartment
        {
            HRESULT result_;
        public:
            ComApartment() : result_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)) {}
            ~ComApartment() { if (SUCCEEDED(result_)) CoUninitialize(); }
            bool valid() const { return SUCCEEDED(result_); }
        };

        class InternetHandle
        {
            HINTERNET handle_;
        public:
            explicit InternetHandle(HINTERNET handle = nullptr) : handle_(handle) {}
            ~InternetHandle() { if (handle_) WinHttpCloseHandle(handle_); }
            operator HINTERNET() const { return handle_; }
            explicit operator bool() const { return handle_ != nullptr; }
            InternetHandle(const InternetHandle&) = delete;
            InternetHandle& operator=(const InternetHandle&) = delete;
        };

        HRESULT ChooseImage(HWND owner, std::wstring& selected)
        {
            ComPtr<IFileOpenDialog> dialog;
            HRESULT result = CoCreateInstance(CLSID_FileOpenDialog, nullptr,
                CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
            if (FAILED(result)) return result;
            FILEOPENDIALOGOPTIONS options = {};
            if (FAILED(result = dialog->GetOptions(&options))) return result;
            if (FAILED(result = dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST
                | FOS_PATHMUSTEXIST | FOS_DONTADDTORECENT | FOS_NOCHANGEDIR))) return result;
            const COMDLG_FILTERSPEC filters[] = {
                { L"Profile images", L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp" },
                { L"All files", L"*.*" }
            };
            if (FAILED(result = dialog->SetFileTypes(static_cast<UINT>(std::size(filters)), filters))) return result;
            if (FAILED(result = dialog->SetTitle(L"Choose profile photo"))) return result;
            if (FAILED(result = dialog->Show(IsWindow(owner) ? owner : nullptr))) return result;
            ComPtr<IShellItem> item;
            if (FAILED(result = dialog->GetResult(&item))) return result;
            PWSTR path = nullptr;
            result = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
            if (SUCCEEDED(result) && path)
            {
                try { selected = path; }
                catch (...) { CoTaskMemFree(path); throw; }
            }
            CoTaskMemFree(path);
            return selected.empty() && SUCCEEDED(result) ? E_FAIL : result;
        }

        bool PrepareImage(const std::wstring& path, std::vector<uint8_t>& png)
        {
            WIN32_FILE_ATTRIBUTE_DATA attributes = {};
            if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes)
                || (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
            const uint64_t bytes = (static_cast<uint64_t>(attributes.nFileSizeHigh) << 32)
                | attributes.nFileSizeLow;
            if (bytes == 0 || bytes > kMaxSourceBytes) return false;

            ComPtr<IWICImagingFactory> factory;
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&factory)))) return false;
            ComPtr<IWICBitmapDecoder> decoder;
            if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                WICDecodeMetadataCacheOnDemand, &decoder))) return false;
            ComPtr<IWICBitmapFrameDecode> frame;
            if (FAILED(decoder->GetFrame(0, &frame))) return false;
            UINT width = 0, height = 0;
            if (FAILED(frame->GetSize(&width, &height)) || width == 0 || height == 0
                || width > kMaxSourceEdge || height > kMaxSourceEdge
                || static_cast<uint64_t>(width) * height > kMaxSourcePixels) return false;

            // Crop before decoding to a fixed GPU size. Keep the image square:
            // its final corner/circle treatment belongs to the native widget.
            const UINT edge = width < height ? width : height;
            WICRect crop = { static_cast<INT>((width - edge) / 2),
                static_cast<INT>((height - edge) / 2), static_cast<INT>(edge), static_cast<INT>(edge) };
            ComPtr<IWICBitmapClipper> clipper;
            if (FAILED(factory->CreateBitmapClipper(&clipper))
                || FAILED(clipper->Initialize(frame.Get(), &crop))) return false;
            ComPtr<IWICBitmapScaler> scaler;
            if (FAILED(factory->CreateBitmapScaler(&scaler))
                || FAILED(scaler->Initialize(clipper.Get(), kAvatarEdge, kAvatarEdge,
                    WICBitmapInterpolationModeFant))) return false;
            ComPtr<IWICFormatConverter> pixels;
            if (FAILED(factory->CreateFormatConverter(&pixels))
                || FAILED(pixels->Initialize(scaler.Get(), GUID_WICPixelFormat32bppBGRA,
                    WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;

            ComPtr<IStream> stream;
            if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) return false;
            ComPtr<IWICBitmapEncoder> encoder;
            if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
                || FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;
            ComPtr<IWICBitmapFrameEncode> output;
            if (FAILED(encoder->CreateNewFrame(&output, nullptr))
                || FAILED(output->Initialize(nullptr))
                || FAILED(output->SetSize(kAvatarEdge, kAvatarEdge))) return false;
            WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
            if (FAILED(output->SetPixelFormat(&format))
                || FAILED(output->WriteSource(pixels.Get(), nullptr))
                || FAILED(output->Commit()) || FAILED(encoder->Commit())) return false;
            STATSTG stat = {};
            if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)) || stat.cbSize.HighPart != 0
                || stat.cbSize.LowPart == 0 || stat.cbSize.LowPart > 1024u * 1024u) return false;
            LARGE_INTEGER beginning = {};
            if (FAILED(stream->Seek(beginning, STREAM_SEEK_SET, nullptr))) return false;
            png.resize(stat.cbSize.LowPart);
            ULONG read = 0;
            return SUCCEEDED(stream->Read(png.data(), static_cast<ULONG>(png.size()), &read))
                && read == png.size();
        }

        bool UploadImage(const std::vector<uint8_t>& png)
        {
            const InternetHandle session(WinHttpOpen(L"NLR/Profile", WINHTTP_ACCESS_TYPE_NO_PROXY,
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
            if (!session) return false;
            const InternetHandle connection(WinHttpConnect(session, L"127.0.0.1", 30031, 0));
            if (!connection) return false;
            const InternetHandle request(WinHttpOpenRequest(connection, L"POST", L"/api/avatar",
                nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0));
            if (!request) return false;
            DWORD disabled = WINHTTP_DISABLE_REDIRECTS;
            if (!WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled))
                || !WinHttpSetTimeouts(request, 800, 800, 2500, 2500)) return false;
            if (!WinHttpSendRequest(request, L"Content-Type: image/png\r\n", static_cast<DWORD>(-1L),
                const_cast<uint8_t*>(png.data()), static_cast<DWORD>(png.size()),
                static_cast<DWORD>(png.size()), 0) || !WinHttpReceiveResponse(request, nullptr)) return false;
            DWORD status = 0, size = sizeof(status);
            return WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)
                && status == 200;
        }

        void Finish(State state)
        {
            g_state.store(state, std::memory_order_release);
            g_busy.store(false, std::memory_order_release);
        }

        void RunWorker(HWND owner)
        {
            try
            {
                const ComApartment apartment;
                if (!apartment.valid()) { Finish(State::ChooseFailed); return; }
                std::wstring path;
                const HRESULT chosen = ChooseImage(owner, path);
                if (chosen == HRESULT_FROM_WIN32(ERROR_CANCELLED)) { Finish(State::Cancelled); return; }
                if (FAILED(chosen)) { Finish(State::ChooseFailed); return; }
                g_state.store(State::Preparing, std::memory_order_release);
                std::vector<uint8_t> png;
                if (!PrepareImage(path, png)) { Finish(State::InvalidImage); return; }
                g_state.store(State::Uploading, std::memory_order_release);
                if (!UploadImage(png)) { Finish(State::UploadFailed); return; }
                AcquireSRWLockExclusive(&g_pending_lock);
                g_pending_png.swap(png);
                ReleaseSRWLockExclusive(&g_pending_lock);
                g_state.store(State::Ready, std::memory_order_release);
            }
            catch (...) { Finish(State::InvalidImage); }
        }

        DWORD WINAPI Worker(LPVOID context)
        {
            const auto data = static_cast<WorkerContext*>(context);
            const HWND owner = data->owner;
            const HMODULE module = data->module;
            delete data;
            RunWorker(owner);
            // Keep executable code alive through the picker/decoder/network
            // work even if an external caller releases its DLL reference.
            // All C++ locals unwind before the atomic release-and-thread-exit.
            if (module) FreeLibraryAndExitThread(module, 0);
            return 0;
        }

        // These outer SEH functions contain no C++ objects requiring unwinding.
        // Null means native initialization has not reached the user manager yet.
        void** NativeAvatarSlot()
        {
            __try
            {
                const uintptr_t manager = *reinterpret_cast<const uintptr_t*>(kUserManagerSlot);
                return manager ? reinterpret_cast<void**>(manager + kAvatarOffset) : nullptr;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
        }

        void* __cdecl CreateNativePng(const void* bytes, size_t length)
        {
            __try
            {
                // The five stack arguments and RET 14h are proven by both
                // the loader and Lua render.load_image caller at 0x41B09555.
                // Its manager registers the native wrapper for GPU upload and
                // cleanup, and returns one reference owned by the caller.
                static const uint8_t prologue[] = { 0x55, 0x89, 0xE5, 0x53, 0x57 };
                if (!bytes || length < 8 || length > 1024u * 1024u
                    || std::memcmp(reinterpret_cast<const void*>(kCreateImage), prologue, sizeof(prologue)) != 0)
                    return nullptr;
                void* manager = *reinterpret_cast<void**>(kImageManagerSlot);
                if (!manager) return nullptr;
                void* image = nullptr;
                using LoadFn = void**(__thiscall*)(void*, void**, const uint8_t*, int, int, int);
                reinterpret_cast<LoadFn>(kCreateImage)(manager, &image,
                    static_cast<const uint8_t*>(bytes), static_cast<int>(length),
                    static_cast<int>(kAvatarEdge), static_cast<int>(kAvatarEdge));
                return image;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
        }

        bool CommitNativeImage(void** slot, const void* bytes, size_t length)
        {
            __try
            {
                const CreateImageFn factory = g_factory.load(std::memory_order_acquire);
                if (!factory || !slot) return false;
                void* next = factory(bytes, length);
                if (!next) return false;
                // The creator supplies one owned reference, transferred into
                // the manager. Queued native draw commands retain their own
                // references, so replacing this one cannot free a queued image.
                void* previous = InterlockedExchangePointer(slot, next);
                if (previous)
                {
                    using ReleaseFn = void(__thiscall*)(void*);
                    const auto table = *reinterpret_cast<uintptr_t**>(previous);
                    reinterpret_cast<ReleaseFn>(table[1])(previous);
                }
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        }
    }

    namespace
    {
        // The menu starts with the loader's picture instead of an empty slot.
        // Runs on the render thread once the native user manager exists; it is
        // silent, so the profile editor keeps showing its idle state.
        bool ApplyEmbeddedAvatar()
        {
            void** slot = NativeAvatarSlot();
            if (!slot) return false; // user manager not constructed yet
            return CommitNativeImage(slot, kProfileAvatarPng, kProfileAvatarPngSize);
        }
    }

    void ConfigureNativeImageFactory(CreateImageFn factory)
    {
        g_factory.store(factory, std::memory_order_release);
    }

    bool RequestChoose(HWND owner)
    {
        if (!g_factory.load(std::memory_order_acquire))
        {
            g_state.store(State::FactoryUnavailable, std::memory_order_release);
            return false;
        }
        bool expected = false;
        if (!g_busy.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) return false;
        g_state.store(State::Choosing, std::memory_order_release);
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(&Worker), &module))
        {
            Finish(State::ThreadFailed);
            return false;
        }
        auto* context = new (std::nothrow) WorkerContext{ owner, module };
        if (!context)
        {
            FreeLibrary(module);
            Finish(State::ThreadFailed);
            return false;
        }
        HANDLE thread = CreateThread(nullptr, 0, Worker, context, 0, nullptr);
        if (!thread)
        {
            delete context;
            FreeLibrary(module);
            Finish(State::ThreadFailed);
            return false;
        }
        CloseHandle(thread);
        return true;
    }

    bool ApplyOnRenderThread()
    {
        if (!g_embedded_applied.load(std::memory_order_acquire)
            && g_state.load(std::memory_order_acquire) == State::Idle
            && !g_busy.load(std::memory_order_acquire))
        {
            if (ApplyEmbeddedAvatar())
                g_embedded_applied.store(true, std::memory_order_release);
            return false;
        }
        if (g_state.load(std::memory_order_acquire) != State::Ready) return false;
        void** slot = NativeAvatarSlot();
        if (!slot) return false;
        std::vector<uint8_t> png;
        AcquireSRWLockExclusive(&g_pending_lock);
        g_pending_png.swap(png);
        ReleaseSRWLockExclusive(&g_pending_lock);
        if (png.empty()) return false;
        const bool applied = CommitNativeImage(slot, png.data(), png.size());
        Finish(applied ? State::Applied : State::RefreshFailed);
        return applied;
    }

    bool Poll() { return ApplyOnRenderThread(); }
    bool IsBusy() { return g_busy.load(std::memory_order_acquire); }

    bool HasError()
    {
        return g_state.load(std::memory_order_acquire) >= State::ThreadFailed;
    }

    const char* StatusText()
    {
        switch (g_state.load(std::memory_order_acquire))
        {
        case State::Choosing: return "Choose a photo...";
        case State::Preparing: return "Preparing photo...";
        case State::Uploading: return "Saving photo...";
        case State::Ready: return "Updating photo...";
        case State::Applied: return "Profile photo updated";
        case State::ThreadFailed: return "Could not open picker. Try again.";
        case State::ChooseFailed: return "Could not open photo. Try again.";
        case State::InvalidImage: return "Use a smaller PNG or JPG.";
        case State::UploadFailed: return "Photo save failed. Try again.";
        case State::RefreshFailed: return "Photo saved. Restart to refresh.";
        case State::FactoryUnavailable: return "Photo editing is unavailable.";
        default: return "";
        }
    }
}
