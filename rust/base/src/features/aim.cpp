#include "aim.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <thread>

#include "cache.h"
#include "log.h"
#include "memory.h"
#include "offsets.h"

namespace aim
{
    std::atomic<bool> g_have_target{ false };
    std::atomic<rust::vector3> g_target{};
    config cfg{};
}

namespace
{
    std::atomic<bool> g_running{ false };
    std::thread worker;

    bool s_key_down = false;
    bool s_toggled = false;
    bool s_silent_broken = false;
    constexpr float deg_per_rad = 57.29577951308232f;

    namespace silent
    {
        struct quat final
        {
            float x{ 0.0f }, y{ 0.0f }, z{ 0.0f }, w{ 1.0f };
        };

        constexpr std::uint64_t body_rotation_candidates[] = { 0x50, 0x18, 0x44, 0x6C };

        inline std::uint64_t g_offset = 0;   
    }

    constexpr float wrap180(float deg)
    {
        while (deg > 180.0f) deg -= 360.0f;
        while (deg < -180.0f) deg += 360.0f;
        return deg;
    }

    static_assert(wrap180(350.0f) == -10.0f);
    static_assert(wrap180(-350.0f) == 10.0f);

    bool key_held(int vk)
    {
        return vk != 0 && (GetAsyncKeyState(vk) & 0x8000) != 0;
    }

    bool mode_active(int mode, int vk, bool focused)
    {
        const bool held = key_held(vk);
        if (held && !s_key_down && focused && mode == 0)
            s_toggled = !s_toggled;
        s_key_down = held;

        if (vk == 0)
            return true;

        switch (mode)
        {
        case 0:  return s_toggled;
        case 1:  return held;
        case 2:  return true;
        case 3:  return !held;
        default: return false;
        }
    }

    float hitbox_offset(int hitbox)
    {
        switch (hitbox)
        {
        case 0:  return 1.62f; // head
        case 1:  return 1.15f; // neck
        case 2:  return 1.00f; // chest
        case 3:  return 0.75f; // stomach
        default: return 0.55f; // pelvis
        }
    }

    bool desired_angles(const rust::vector3& eye, const rust::vector3& target,
                        float& pitch, float& yaw)
    {
        const float dx = target.x - eye.x;
        const float dy = target.y - eye.y;
        const float dz = target.z - eye.z;
        const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!(len > 0.01f) || !std::isfinite(len))
            return false;

        yaw = std::atan2f(dx, dz) * deg_per_rad;
        pitch = -std::asinf(std::clamp(dy / len, -1.0f, 1.0f)) * deg_per_rad;

        return std::isfinite(pitch) && std::isfinite(yaw);
    }

    bool project(const float* v, const rust::vector3& p, float W, float H,
                 float& ox, float& oy)
    {
        const float x = v[0] * p.x + v[4] * p.y + v[8] * p.z + v[12];
        const float y = v[1] * p.x + v[5] * p.y + v[9] * p.z + v[13];
        const float w = v[3] * p.x + v[7] * p.y + v[11] * p.z + v[15];
        if (w <= 0.001f)
            return false;
        ox = (x / w * 0.5f + 0.5f) * W;
        oy = (0.5f - y / w * 0.5f) * H;
        return true;
    }

    float tick_dt()
    {
        static auto prev = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        const float dt = std::chrono::duration<float>(now - prev).count();
        prev = now;
        return std::clamp(dt, 0.001f, 0.05f);
    }

    float smooth_factor(float dt)
    {
        const float smooth = std::max(1.0f, aim::cfg.smooth);
        return 1.0f - std::exp(-dt * (60.0f / smooth));
    }

    bool write_verified_f32(std::uint64_t address, float value)
    {
        return mem.write<float>(address, value) && mem.read<float>(address) == value;
    }

    void apply_memory(std::uint64_t local, const rust::vector3& target, const rust::vector3& eye,
                      float dt)
    {
        const std::uint64_t input = mem.read<std::uint64_t>(local + off::player::input);
        if (!valid_addr(input))
            return;

        const float pitch = mem.read<float>(input + off::input::pitch);
        const float yaw = mem.read<float>(input + off::input::yaw);
        if (!std::isfinite(pitch) || !std::isfinite(yaw))
            return;
        if (pitch < -90.0f || pitch > 90.0f || std::fabs(yaw) > 360.0f)
            return;

        float want_pitch = 0.0f;
        float want_yaw = 0.0f;
        if (!desired_angles(eye, target, want_pitch, want_yaw))
            return;

        const float d_pitch = want_pitch - pitch;
        const float d_yaw = wrap180(want_yaw - yaw);

        if (!std::isfinite(d_pitch) || !std::isfinite(d_yaw))
            return;

        if (std::fabs(d_pitch) > 90.0f || std::fabs(d_yaw) > 90.0f)
            return;

        if (std::fabs(d_pitch) < 0.05f && std::fabs(d_yaw) < 0.05f)
            return;

        const float factor = smooth_factor(dt);
        const float new_pitch = std::clamp(pitch + d_pitch * factor, -89.0f, 89.0f);
        const float new_yaw = wrap180(yaw + d_yaw * factor);

        if (!std::isfinite(new_pitch) || !std::isfinite(new_yaw))
            return;

        write_verified_f32(input + off::input::pitch, new_pitch);
        write_verified_f32(input + off::input::yaw, new_yaw);
    }
    silent::quat look_rotation(float pitch, float yaw)
    {

        constexpr float d2r = 3.14159265358979f / 180.0f;
        const float sp = std::sin(pitch * d2r), cp = std::cos(pitch * d2r);
        const float sy = std::sin(yaw * d2r), cy = std::cos(yaw * d2r);

        const rust::vector3 fwd{ sy * cp, -sp, cy * cp };
        rust::vector3 right{ fwd.z, 0.0f, -fwd.x };
        const float rl = std::sqrt(right.x * right.x + right.z * right.z);
        if (rl < 1.0e-5f)
            return {};
        right.x /= rl;
        right.z /= rl;

        const rust::vector3 up{
            fwd.y * right.z - fwd.z * right.y,
            fwd.z * right.x - fwd.x * right.z,
            fwd.x * right.y - fwd.y * right.x };

        const float m00 = right.x, m01 = up.x, m02 = fwd.x;
        const float m10 = right.y, m11 = up.y, m12 = fwd.y;
        const float m20 = right.z, m21 = up.z, m22 = fwd.z;

        silent::quat q{};
        const float trace = m00 + m11 + m22;
        if (trace > 0.0f)
        {
            const float s = std::sqrt(trace + 1.0f) * 2.0f;
            q.w = 0.25f * s;
            q.x = (m21 - m12) / s;
            q.y = (m02 - m20) / s;
            q.z = (m10 - m01) / s;
        }
        else if (m00 > m11 && m00 > m22)
        {
            const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
            q.w = (m21 - m12) / s;
            q.x = 0.25f * s;
            q.y = (m01 + m10) / s;
            q.z = (m02 + m20) / s;
        }
        else if (m11 > m22)
        {
            const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
            q.w = (m02 - m20) / s;
            q.x = (m01 + m10) / s;
            q.y = 0.25f * s;
            q.z = (m12 + m21) / s;
        }
        else
        {
            const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
            q.w = (m10 - m01) / s;
            q.x = (m02 + m20) / s;
            q.y = (m12 + m21) / s;
            q.z = 0.25f * s;
        }

        return q;
    }

    bool is_rotation(const silent::quat& q)
    {
        if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) || !std::isfinite(q.w))
            return false;

        const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        return n > 0.9f && n < 1.1f;
    }

    std::uint64_t resolve_eyes(std::uint64_t local)
    {
        const std::uint64_t raw = mem.read<std::uint64_t>(local + off::player::eyes);
        if (valid_addr(raw))
        {
            const std::uint64_t klass = mem.read<std::uint64_t>(raw);
            if (valid_addr(klass) && !rust::class_name_of(klass).empty())
                return raw;
        }

        const std::uint64_t decoded = rust::decrypt_wrapper(raw, rust::unscramble_client_entities);
        return decoded;
    }

    void apply_silent(std::uint64_t local, const rust::vector3& target, const rust::vector3& eye)
    {
        if (s_silent_broken)
            return;

        const std::uint64_t eyes = resolve_eyes(local);
        if (!valid_addr(eyes))
            return;

        float want_pitch = 0.0f;
        float want_yaw = 0.0f;
        if (!desired_angles(eye, target, want_pitch, want_yaw))
            return;

        const silent::quat want = look_rotation(want_pitch, want_yaw);
        if (!is_rotation(want))
            return;

        if (!silent::g_offset)
        {
            for (const std::uint64_t candidate : silent::body_rotation_candidates)
            {
                const silent::quat cur = mem.read<silent::quat>(eyes + candidate);
                if (is_rotation(cur))
                {
                    silent::g_offset = candidate;
                    break;
                }
            }
            if (!silent::g_offset)
                return;
        }

        const std::uint64_t address = eyes + silent::g_offset;

        for (int attempt = 0; attempt < 3; ++attempt)
        {
            if (!mem.write<silent::quat>(address, want))
                return;

            const silent::quat back = mem.read<silent::quat>(address);
            if (std::fabs(back.x - want.x) < 0.01f && std::fabs(back.y - want.y) < 0.01f
                && std::fabs(back.z - want.z) < 0.01f && std::fabs(back.w - want.w) < 0.01f)
            {
                return;
            }
        }

        silent::g_offset = 0;
        s_silent_broken = true;
        log::f("AIM", "silent: write verify FAILED -> disabled for session");
    }
    void tick(const cache::snapshot& snap)
    {
        const float dt = tick_dt();

        const std::uint64_t local = snap.local;
        if (!valid_addr(local))
            return;

        const int sw = GetSystemMetrics(SM_CXSCREEN);
        const int sh = GetSystemMetrics(SM_CYSCREEN);
        if (sw <= 0 || sh <= 0)
            return;

        float view[16]{};
        if (!cache::read_view(view, static_cast<float>(sw) / static_cast<float>(sh)))
            return;

        rust::vector3 eye{};
        if (!cache::read_eye(eye))
        {
            if (!snap.local_entity.has_position)
                return;
            eye = snap.local_entity.position;
            eye.y += 1.6f;
        }

        const float w = static_cast<float>(sw);
        const float h = static_cast<float>(sh);
        const float cx = w * 0.5f;
        const float cy = h * 0.5f;

        const bool silent_mode = (aim::cfg.method == 1);
        const float fov = std::max(0.0f, silent_mode ? aim::cfg.silentFov : aim::cfg.fov);
        const float offset = hitbox_offset(aim::cfg.hitbox);

        const cache::entity* best = nullptr;
        rust::vector3 best_point{};
        float best_dist = fov;

        for (const cache::entity& e : snap.players)
        {
            if (e.is_local || !e.has_position || e.dead)
                continue;

            if (e.sleeping && aim::cfg.ignoreSleep)
                continue;
            if (e.wounded && aim::cfg.ignoreWounded)
                continue;
            if (e.npc && aim::cfg.ignoreNpc)
                continue;
            if (aim::cfg.ignoreTeam && snap.local_entity.team && e.team
                && e.team == snap.local_entity.team)
                continue;

            if (e.max_health > 0.0f && e.health <= 0.0f)
                continue;

            const rust::vector3 point{ e.position.x, e.position.y + offset, e.position.z };

            float sx = 0.0f, sy = 0.0f;
            if (!project(view, point, w, h, sx, sy))
                continue;

            const float dx = sx - cx;
            const float dy = sy - cy;
            const float dist = std::sqrt(dx * dx + dy * dy);
            if (!(dist <= best_dist))
                continue;

            best = &e;
            best_point = point;
            best_dist = dist;
        }

        aim::g_target.store(best_point);
        aim::g_have_target.store(true);

        if (!best)
        {
            aim::g_have_target.store(false);
            return;
        }

        if (aim::cfg.method == 1)
            apply_silent(local, best_point, eye);
        else
            apply_memory(local, best_point, eye, dt);
    }

    void run()
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);

        while (g_running.load(std::memory_order_relaxed))
        {
            const bool focused = cache::game_focused();
            const bool active = aim::cfg.enabled
                && focused
                && mode_active(aim::cfg.keyMode, aim::cfg.key, focused);

            if (active)
            {
                const auto snap = cache::get();
                if (snap && snap->ready)
                    tick(*snap);
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
}

namespace aim
    {
    void start()
    {
        if (g_running.exchange(true))
            return;

        worker = std::thread(run);
        log::f("AIM", "thread started");
    }

    void stop()
    {
        if (!g_running.exchange(false))
            return;

        if (worker.joinable())
            worker.join();
    }

    bool running()
    {
        return g_running.load(std::memory_order_relaxed);
    }
}










