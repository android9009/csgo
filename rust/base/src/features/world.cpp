#include "world.h"

#include "../core/memory.h"
#include "../sdk/offsets.h"
#include "../sdk/rust.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <thread>
#include <vector>
#include <windows.h>

namespace world
{
    namespace
    {

        constexpr std::uint64_t kCycle = 0x40;
        constexpr std::uint64_t kHour = 0x10;
        constexpr std::uint64_t kManualCycle = 0x43E;   
        constexpr std::uint64_t kStaticFields = 0xB8;

        std::atomic<std::uint64_t> g_hour{ 0 };   
        std::atomic<std::uint64_t> g_sky{ 0 };    

        HANDLE g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        std::atomic<bool> g_spin{ false };
        std::thread g_thread;

        std::uint64_t find_sky()
        {
            const std::uint64_t klass = mem.read<std::uint64_t>(mem.base() + off::klass::TODSky);
            if (!valid_addr(klass))
                return 0;

            const std::uint64_t statics = mem.read<std::uint64_t>(klass + kStaticFields);
            if (!valid_addr(statics))
                return 0;

            const std::uint64_t list = mem.read<std::uint64_t>(statics + 0x58);
            if (!valid_addr(list))
                return 0;

            const std::uint64_t items = mem.read<std::uint64_t>(list + 0x10);
            const std::int32_t count = mem.read<std::int32_t>(list + 0x18);
            if (!valid_addr(items) || count <= 0 || count > 64)
                return 0;

            const std::uint64_t sky = mem.read<std::uint64_t>(items + 0x20);
            return valid_addr(sky) ? sky : 0;
        }

        std::uint64_t projectile_list(std::uint64_t instance_slot)
        {
            const std::uint64_t statics = rust::statics(mem.base(), off::klass::ListComponentProjectile);
            if (!statics)
                return 0;
            const std::uint64_t wrapper = mem.read<std::uint64_t>(statics + instance_slot);
            if (!valid_addr(wrapper))
                return 0;

            const std::uint64_t list = mem.read<std::uint64_t>(wrapper + 0x10);
            return valid_addr(list) ? list : 0;
        }

        int thick_one(std::uint64_t list, float value)
        {
            if (!list)
                return 0;

            const std::uint64_t items = mem.read<std::uint64_t>(list + off::projectiles::list_items);
            const std::int32_t count = mem.read<std::int32_t>(list + off::projectiles::list_count);
            if (!valid_addr(items) || count <= 0 || count > 512)
                return 0;

            int written = 0;
            for (std::int32_t i = 0; i < count; ++i)
            {
                const std::uint64_t projectile =
                    mem.read<std::uint64_t>(items + off::projectiles::array_data + (std::uint64_t)i * 8);
                if (!valid_addr(projectile))
                    continue;
                if (mem.write<float>(projectile + off::projectile::thickness, value))
                    ++written;
            }
            return written;
        }

        int apply_thick()
        {
            const float value = thick_on ? thick_value : 0.0f;
            return thick_one(projectile_list(off::projectiles::instance_list), value)
                 + thick_one(projectile_list(0x18), value);
        }


        std::uint64_t camera_native()
        {
            const std::uint64_t statics = rust::statics(mem.base(), off::klass::MainCamera);
            if (!statics)
                return 0;

            const std::uint64_t camera = mem.read<std::uint64_t>(statics + off::camera::camera_object);
            if (!valid_addr(camera))
                return 0;

            const std::uint64_t native = mem.read<std::uint64_t>(camera + off::camera::native_peer);
            return valid_addr(native) ? native : 0;
        }

    }

    void start()
    {
        if (g_spin.exchange(true))
            return;

        g_thread = std::thread([]()
        {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

            std::uint64_t fov_addr = 0;

            while (g_spin.load(std::memory_order_relaxed))
            {
                if (time_on && g_sky.load(std::memory_order_relaxed) == 0 && mem.base())
                {
                    if (const std::uint64_t sky = find_sky())
                    {
                        g_sky.store(sky, std::memory_order_relaxed);
                        g_hour.store(mem.read<std::uint64_t>(sky + kCycle) + kHour,
                                     std::memory_order_relaxed);
                    }
                }

                if (!fov_on && !time_on)
                {
                    fov_addr = 0;
                    WaitForSingleObject(g_wake, 20);
                    continue;
                }

                if (!mem.attached())
                {
                    fov_addr = 0;
                    WaitForSingleObject(g_wake, 5);
                    continue;
                }

                if (fov_on)
                {
                    if (!fov_addr || !mem.write<float>(fov_addr, fov))
                        fov_addr = camera_native() + off::camera::field_of_view;
                }
                else
                {
                    fov_addr = 0;
                }

                if (time_on)
                {
                    const std::uint64_t sky = g_sky.load(std::memory_order_relaxed);
                    const std::uint64_t hour_addr = g_hour.load(std::memory_order_relaxed);
                    if (sky && hour_addr)
                    {

                        mem.write<unsigned char>(sky + kManualCycle, 1);
                        mem.write<float>(hour_addr, hour);

                    }
                }


                apply_thick();

                _mm_pause();
            }
        });
    }

    void stop()
    {
        if (!g_spin.exchange(false))
            return;
        if (g_thread.joinable())
            g_thread.join();
    }
}








