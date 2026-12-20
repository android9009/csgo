// DX11-хук (vtable Present/ResizeBuffers) + WndProc (INSERT — меню) + ImGui-рендер.
// База без игровой логики: в Present рисуется только меню.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>

#include "imgui/imgui.h"
#include "imgui/imgui_impl_dx11.h"
#include "imgui/imgui_impl_win32.h"
#include "menu.h"
#include "functions.h"
#include "log.h"
#include "resources/font.h"
#include "features/cache.h"
#include "memory.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace dx11
{
    namespace
    {
        ID3D11Device* g_dev = nullptr;
        ID3D11DeviceContext* g_ctx = nullptr;
        ID3D11RenderTargetView* g_rtv = nullptr;
        HWND g_hwnd = nullptr;
        WNDPROC g_origWnd = nullptr;

        using Present_t = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT);
        using Resize_t = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
        Present_t g_origPresent = nullptr;
        Resize_t g_origResize = nullptr;

        void create_rtv(IDXGISwapChain* sc)
        {
            if (!g_dev || g_rtv) return;
            ID3D11Texture2D* bb = nullptr;
            if (SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb)) && bb)
            {
                g_dev->CreateRenderTargetView(bb, nullptr, &g_rtv);
                bb->Release();
            }
        }

        void release_rtv()
        {
            if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
        }

        // показать/спрятать курсор: жёстко ставим Win32-счётчик + гоним
        // il2cpp Cursor.visible/lockState (иначе Unity каждый кадр прячет
        // и зажимает курсор, и в меню не покопаться)
        void apply_cursor(bool open)
        {
            if (open)
            {
                while (ShowCursor(TRUE) < 0) {}
                ClipCursor(nullptr);
            }
            else
            {
                while (ShowCursor(FALSE) >= 0) {}
            }
            unity_w2s::cursor(open, open ? 0 /*None*/ : 1 /*Locked*/);
        }

        LRESULT CALLBACK wnd_proc(HWND h, UINT m, WPARAM w, LPARAM l)
        {
            if (m == WM_KEYUP && w == VK_INSERT)
            {
                Menu::g_open = !Menu::g_open;
                apply_cursor(Menu::g_open);
                log::f("MENU", "toggle -> %s", Menu::g_open ? "open" : "closed");
                return 0;
            }

            if (Menu::g_open)
            {
                if (ImGui_ImplWin32_WndProcHandler(h, m, w, l))
                    return 0;

                if (m == WM_SETCURSOR)
                {
                    // Unity пытается спрятать курсор — держим видимым
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                    return TRUE;
                }

                switch (m)
                {
                case WM_LBUTTONDOWN: case WM_LBUTTONUP:
                case WM_RBUTTONDOWN: case WM_RBUTTONUP:
                case WM_MBUTTONDOWN: case WM_MBUTTONUP:
                case WM_XBUTTONDOWN: case WM_XBUTTONUP:
                case WM_MOUSEMOVE:   case WM_MOUSEWHEEL:
                case WM_KEYDOWN:     case WM_KEYUP:
                case WM_CHAR:        case WM_SYSKEYDOWN: case WM_SYSKEYUP:
                case WM_INPUT:       // сырые дельты мыши — камера не должна крутиться
                    return 0; // меню открыто — ввод не доходит до игры
                default:
                    break;
                }
            }

            return g_origWnd ? CallWindowProcW(g_origWnd, h, m, w, l)
                             : DefWindowProcW(h, m, w, l);
        }

        void* swap_vtable(IDXGISwapChain* sc)
        {
            return *(void***)sc;
        }

        void patch(void** table, int index, void* fn, void** original)
        {
            DWORD old = 0;
            VirtualProtect(&table[index], sizeof(void*), PAGE_EXECUTE_READWRITE, &old);
            *original = table[index];
            table[index] = fn;
            VirtualProtect(&table[index], sizeof(void*), old, &old);
        }

        HRESULT WINAPI hk_present(IDXGISwapChain* sc, UINT sync, UINT flags)
        {
            if (!g_dev)
            {
                if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&g_dev)) || !g_dev)
                    return g_origPresent(sc, sync, flags);
                g_dev->GetImmediateContext(&g_ctx);

                DXGI_SWAP_CHAIN_DESC desc{};
                sc->GetDesc(&desc);
                g_hwnd = desc.OutputWindow;

                create_rtv(sc);

                IMGUI_CHECKVERSION();
                ImGui::CreateContext();
                ImGui_ImplWin32_Init(g_hwnd);
                ImGui_ImplDX11_Init(g_dev, g_ctx);
                LoadVisualFonts();   // шрифты как во внешнем меню (Verdana + кириллица)
                Menu::ApplyTheme();
                log::f("DX11", "ImGui initialized, hwnd=%p", (void*)g_hwnd);

                if (g_origWnd = (WNDPROC)SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)wnd_proc))
                    log::f("DX11", "wnd_proc hooked");
                else
                    log::f("DX11", "wnd_proc hook FAILED");
            }

            if (g_rtv)
            {
                ImGui_ImplDX11_NewFrame();
                ImGui_ImplWin32_NewFrame();
                ImGui::NewFrame();

                const ImVec2 disp = ImGui::GetIO().DisplaySize;
                func::frame(); // fly/admin/spin/fov (главный поток)
                Menu::RenderEsp(ImGui::GetBackgroundDrawList(), disp.x, disp.y);
                if (Menu::g_open)
                    Menu::RenderMenu(disp.x, disp.y);

                ImGui::Render();
                g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            }

            return g_origPresent(sc, sync, flags);
        }

        HRESULT WINAPI hk_resize(IDXGISwapChain* sc, UINT count, UINT w, UINT h,
                                 DXGI_FORMAT fmt, UINT flags)
        {
            release_rtv();
            const HRESULT r = g_origResize(sc, count, w, h, fmt, flags);
            if (g_dev)
                create_rtv(sc);
            return r;
        }
    }

    void install()
    {
        // ждём GameAssembly (инжект может прийти до полной загрузки)
        for (int i = 0; i < 150 && !GetModuleHandleW(L"GameAssembly.dll"); ++i)
            Sleep(100);

        const HMODULE ga = GetModuleHandleW(L"GameAssembly.dll");
        log::f("BOOT", "GameAssembly %s", ga ? "found" : "NOT FOUND (15s timeout)");

        const bool att = mem.attach(L"RustClient.exe");
        log::f("BOOT", "mem.attach=%d base=0x%llX", att ? 1 : 0,
               (unsigned long long)mem.base());

        cache::start(); // поток кэша: сущности, позиции, view (как во внешнем)
        aim::start();   // рабочий поток аима (memory/silent, cfg из меню)
        log::f("BOOT", "cache+aim threads started");

        WNDCLASSEXW wc{ sizeof(wc) };
        wc.style = CS_CLASSDC;
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"dx11hook_dummy";
        RegisterClassExW(&wc);

        HWND hw = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
                                  0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
        if (!hw)
        {
            UnregisterClassW(wc.lpszClassName, wc.hInstance);
            return;
        }

        DXGI_SWAP_CHAIN_DESC sd{};
        sd.BufferCount = 1;
        sd.BufferDesc.Width = 2;
        sd.BufferDesc.Height = 2;
        sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow = hw;
        sd.SampleDesc.Count = 1;
        sd.Windowed = TRUE;
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

        ID3D11Device* dev = nullptr;
        ID3D11DeviceContext* ctx = nullptr;
        IDXGISwapChain* sc = nullptr;
        D3D_FEATURE_LEVEL fl;

        const HRESULT hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
            D3D11_SDK_VERSION, &sd, &sc, &dev, &fl, &ctx);

        if (SUCCEEDED(hr) && sc)
        {
            void** table = (void**)swap_vtable(sc);
            patch(table, 8, (void*)hk_present, (void**)&g_origPresent);   // Present
            patch(table, 13, (void*)hk_resize, (void**)&g_origResize);    // ResizeBuffers
            log::f("DX11", "hooks installed: Present(idx8)=%s Resize(idx13)=%s",
                   g_origPresent ? "ok" : "FAIL", g_origResize ? "ok" : "FAIL");
            sc->Release();
            dev->Release();
            ctx->Release();
        }
        else
        {
            log::f("DX11", "D3D11CreateDeviceAndSwapChain FAILED hr=0x%08lX",
                   (unsigned long)hr);
        }

        DestroyWindow(hw);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
    }
}
