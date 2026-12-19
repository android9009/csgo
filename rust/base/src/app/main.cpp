#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

#include "features/aim.h"
#include "features/cache.h"
#include "menu/menu.h"
#include "overlay/overlay.h"
#include "sdk/offsets.h"

bool g_menuOpen = false;

namespace
{
    std::atomic<bool> g_consoleRunning{ true };

    void enable_vt()
    {
        HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        if (GetConsoleMode(out, &mode))
            SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }

    void draw_table(const cache::snapshot& snap)
    {
        // весь кадр собираем в одну строку и пишем ОДНИМ fwrite —
        // иначе консоль перерисовывается на каждый printf и мерцает
        std::string out;
        char line[512];
        out += "\x1b[H";

        if (!snap.ready)
        {
            std::snprintf(line, sizeof(line), "\x1b[90m[%s]\x1b[0m\x1b[K\n\x1b[J",
                          snap.status.c_str());
            out += line;
            std::fwrite(out.data(), 1, out.size(), stdout);
            std::fflush(stdout);
            return;
        }

        int orePos = 0;
        for (const auto& o : snap.ores) if (o.has_position) ++orePos;

        std::snprintf(line, sizeof(line),
                      "\x1b[97mmmallocate\x1b[0m  \x1b[90mplayers\x1b[0m %zu"
                      "   \x1b[90mores\x1b[0m %zu (\x1b[90mcached\x1b[0m %d \x1b[90mvisible\x1b[0m %d)"
                      "   \x1b[90mview\x1b[0m %s[%s] w2s %d/%d"
                      "   \x1b[90mlocal\x1b[0m %s   \x1b[90mbuild\x1b[0m %s\x1b[K\n",
                      snap.players.size(), snap.ores.size(), orePos, cache::ore_visible.load(),
                      snap.has_view ? "yes" : "NO", snap.rv_diag.c_str(),
                      snap.w2s_hits, snap.w2s_total,
                      snap.local_entity.name.c_str(),
                      snap.build.empty() ? "-" : snap.build.c_str());
        out += line;

        std::snprintf(line, sizeof(line),
                      "\x1b[90m###  %-24s %9s %9s %9s  %11s %8s\x1b[0m\x1b[K\n",
                      "name", "x", "y", "z", "hp", "dist");
        out += line;

        std::size_t index = 0;
        for (const cache::entity& e : snap.players)
        {
            ++index;

            if (!e.has_position)
            {
                std::snprintf(line, sizeof(line),
                              "\x1b[90m%c%3zu %-24s %9s %9s %9s  %11s %8s\x1b[0m\x1b[K\n",
                              e.is_local ? '*' : ' ', index, e.name.c_str(),
                              "-", "-", "-", "no pos", "-");
                out += line;
                continue;
            }

            char hp[24]{};
            if (e.max_health > 0.0f)
                std::snprintf(hp, sizeof(hp), "%.1f/%.1f", e.health, e.max_health);
            else
                std::snprintf(hp, sizeof(hp), "%.1f", e.health);

            std::snprintf(line, sizeof(line),
                          "%c%3zu %-24s %9.2f %9.2f %9.2f  %11s %8.1f\x1b[K\n",
                          e.is_local ? '*' : ' ', index, e.name.c_str(),
                          e.position.x, e.position.y, e.position.z,
                          hp, e.distance);
            out += line;
        }

        out += "\x1b[J";
        std::fwrite(out.data(), 1, out.size(), stdout);
        std::fflush(stdout);
    }

    void console_loop()
    {
        enable_vt();
        std::printf("\x1b[2J\x1b[H");

        std::uint64_t seen = 0;

        while (g_consoleRunning.load(std::memory_order_relaxed))
        {
            const auto snap = cache::get();

            if (snap && snap->sequence != seen)
            {
                seen = snap->sequence;
                draw_table(*snap);
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

int main()
{
    OverlayConfig cfg;
    cfg.windowTitle = L" ";

    Overlay overlay(cfg);
    if (!overlay.Initialize())
    {
        std::printf("Overlay Initialize failed.\n");
        system("pause");
        return 1;
    }

    Overlay::SetMenuOpen(false);

    cache::start();
    world::start();
    aim::start();

    overlay.SetRenderCallback([](ImDrawList* dl, int w, int h, float fps, bool menuOpen) {
        (void)fps;
        Menu::RenderOverlays(dl, w, h);
        Menu::RenderMenu(menuOpen);
    });

    std::thread console(console_loop);

    overlay.Run();

    g_consoleRunning = false;

    if (console.joinable())
        console.join();

    aim::stop();
    cache::stop();
    return 0;
}
