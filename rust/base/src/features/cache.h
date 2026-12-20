#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "rust.h"

namespace cache
{
    struct entity final
    {
        std::uint64_t address{ 0 };
        std::uint64_t model{ 0 };

        std::string name;
        rust::vector3 position{};
        rust::vector3 velocity{};
        rust::vector3 head{};
        rust::vector3 pelvis{};
        float health{ 0.0f };
        float max_health{ 0.0f };
        float distance{ 0.0f };

        std::uint64_t flags{ 0 };
        bool sleeping{ false };
        bool wounded{ false };
        bool is_local{ false };
        bool has_position{ false };
        bool dead{ false };
        bool npc{ false };          // класс содержит "NPC" (ScientistNPC и т.п.)
        std::uint64_t team{ 0 };    // BasePlayer.currentTeam (битмаска,0 = нет команды)

        int kind{ 0 };
        std::string prefab;
        float distance_to_eye{ 0.0f };
    };

    struct snapshot final
    {
        bool ready{ false };
        std::string status{ "waiting for RustClient.exe" };
        std::string build;

        std::uint64_t game_assembly{ 0 };
        std::uint64_t local{ 0 };
        std::uint64_t sequence{ 0 };

        std::uint64_t camera{ 0 };
        bool has_view{ false };
        float view[16]{};
        std::string rv_diag{ "-" }; // статус view-цепочки для консоли
        int w2s_hits{ 0 };          // тест W2S: сколько игроков попадает в экран
        int w2s_total{ 0 };

        std::size_t scanned{ 0 };
        std::size_t matched{ 0 };

        entity local_entity{};
        std::vector<entity> players;
        std::vector<entity> ores;
        std::vector<entity> projectiles; // cat=5, для world::thick
    };

    std::shared_ptr<const snapshot> get();

    bool game_focused();

    bool capture_ui_foreground();

    bool read_view(float (&view)[16], float aspect);

    bool read_eye(rust::vector3& eye);

    extern std::atomic<int> ore_visible;

    void start();
    void stop();
}


