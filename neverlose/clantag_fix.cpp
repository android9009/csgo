#include "clantag_fix.h"
#include "fbl_settings.h"
#include "femboylose_config.h"

#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    // NL keeps the clantag animation as a vector of NLString frames:
    //   begin ptr at 0x42506C04, end ptr at 0x42506C08, 0x18 bytes per frame.
    constexpr uint32_t FRAME_BEGIN_PTR = 0x42506C04;
    constexpr uint32_t FRAME_END_PTR   = 0x42506C08;
    constexpr uint32_t FRAME_STRIDE    = 0x18;
    constexpr size_t   FRAME_TEXT_MAX  = 15;   // NLString SSO capacity
    constexpr uint32_t FRAME_COUNT_MAX = 128;

    // 0x00 / 0x10 / 0x14 offsets inside NLString.
    constexpr uint32_t STRING_BUF_OFF = 0x00;
    constexpr uint32_t STRING_LEN_OFF = 0x10;
    constexpr uint32_t STRING_CAP_OFF = 0x14;

    constexpr uint32_t WATCH_INTERVAL_MS = 1000;

    // Тег по умолчанию (константа из конфига). Рантайм-значение из таба
    // "Patch" важнее: если там выбран пресет, он и применяется.
    const char* const kCustomTag = FBL_CLANTAG;

    const char* active_tag()
    {
        const fbl::settings& cfg = fbl::get();

        if (cfg.clantag > 0 && cfg.clantag < fbl::kClantagCount)
            return fbl::kClantagPresets[cfg.clantag];

        if (kCustomTag && kCustomTag[0] != '\0')
            return kCustomTag;

        return nullptr;
    }

    // Original Neverlose animation, used for restore.
    const char* const kOriginalFrames[] =
    {
        "", "", "|", "|\\", "|\\|",
        "n", "n3", "ne", "ne\\", "ne\\/",
        "nev", "nev3", "neve", "neve|", "neve|2",
        "never", "never|", "never|_", "neverl", "neverl0",
        "neverlo", "neverlo5", "neverlos", "neverlos3",
        "neverlose", "neverlose "
    };
    constexpr uint32_t kOriginalFrameCount =
        static_cast<uint32_t>(sizeof(kOriginalFrames) / sizeof(kOriginalFrames[0]));

    HANDLE         g_thread     = nullptr;
    volatile LONG  g_stop       = 0;
    uint32_t       g_last_begin = 0;

    bool is_user_ptr(uint32_t p)
    {
        return p >= 0x10000u && p <= 0xFFFFFFFFu;
    }

    bool read_u32_safe(uint32_t addr, uint32_t& out)
    {
        __try
        {
            out = *reinterpret_cast<const uint32_t*>(addr);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    bool get_frame_vector(uint32_t& begin, uint32_t& end, uint32_t& count)
    {
        uint32_t b = 0;
        uint32_t e = 0;

        if (!read_u32_safe(FRAME_BEGIN_PTR, b) || !read_u32_safe(FRAME_END_PTR, e))
            return false;

        if (!is_user_ptr(b) || !is_user_ptr(e) || e <= b)
            return false;

        const uint32_t n = (e - b) / FRAME_STRIDE;
        if (n == 0 || n > FRAME_COUNT_MAX)
            return false;

        begin = b;
        end   = e;
        count = n;
        return true;
    }

    // Writes one NLString frame. Keeps the MSVC SSO layout: 16 byte inline
    // buffer, length, capacity = 15.
    bool write_frame_string(uint32_t obj, const char* text, size_t len)
    {
        if (!is_user_ptr(obj))
            return false;

        if (len > FRAME_TEXT_MAX)
            len = FRAME_TEXT_MAX;

        DWORD old_protect = 0;
        auto* target = reinterpret_cast<void*>(obj);

        if (!VirtualProtect(target, FRAME_STRIDE, PAGE_EXECUTE_READWRITE, &old_protect))
            return false;

        __try
        {
            auto* bytes = reinterpret_cast<uint8_t*>(obj);

            for (size_t i = 0; i < 16; ++i)
                bytes[STRING_BUF_OFF + i] = 0;

            for (size_t i = 0; i < len; ++i)
                bytes[STRING_BUF_OFF + i] = static_cast<uint8_t>(text[i]);

            *reinterpret_cast<uint32_t*>(obj + STRING_LEN_OFF) = static_cast<uint32_t>(len);
            *reinterpret_cast<uint32_t*>(obj + STRING_CAP_OFF) = static_cast<uint32_t>(FRAME_TEXT_MAX);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            DWORD ignored = 0;
            VirtualProtect(target, FRAME_STRIDE, old_protect, &ignored);
            return false;
        }

        DWORD ignored = 0;
        VirtualProtect(target, FRAME_STRIDE, old_protect, &ignored);
        FlushInstructionCache(GetCurrentProcess(), target, FRAME_STRIDE);
        return true;
    }

    // "ab" -> "", "", "a", "ab", "ab ", "a"  (padded/truncated to count).
    std::vector<std::string> make_frames(const std::string& tag, uint32_t count)
    {
        std::vector<std::string> frames;
        frames.reserve(count + 8);

        frames.emplace_back("");
        frames.emplace_back("");

        for (size_t i = 1; i <= tag.size() && i <= FRAME_TEXT_MAX; ++i)
            frames.push_back(tag.substr(0, i));

        frames.push_back(tag);
        frames.push_back((tag + " ").substr(0, FRAME_TEXT_MAX));

        for (int i = static_cast<int>(tag.size()) - 1; i >= 1; --i)
            frames.push_back(tag.substr(0, static_cast<size_t>(i)));

        while (frames.size() < count)
            frames.push_back(tag);

        if (frames.size() > count)
            frames.resize(count);

        return frames;
    }

    bool write_frames(const std::vector<std::string>& frames)
    {
        uint32_t begin = 0, end = 0, count = 0;
        if (!get_frame_vector(begin, end, count))
            return false;

        const uint32_t n = frames.size() < count ? static_cast<uint32_t>(frames.size()) : count;

        for (uint32_t i = 0; i < n; ++i)
        {
            const std::string& s = frames[i];
            if (!write_frame_string(begin + i * FRAME_STRIDE, s.c_str(), s.size()))
                return false;
        }

        g_last_begin = begin;
        return true;
    }

    DWORD WINAPI watch_thread(LPVOID)
    {
        unsigned tick = 0;

        for (;;)
        {
            if (InterlockedCompareExchange(&g_stop, 0, 0) != 0)
                break;

            uint32_t begin = 0, end = 0, count = 0;
            if (get_frame_vector(begin, end, count))
            {
                // Re-apply immediately when NL rebuilt the vector, otherwise
                // refresh every few seconds to stay on top of it.
                const bool rebuilt = begin != g_last_begin;

                if (const char* tag = active_tag())
                {
                    if (rebuilt || (tick % 5) == 0)
                        apply_clantag(tag);
                }
            }

            ++tick;
            Sleep(WATCH_INTERVAL_MS);
        }

        return 0;
    }
}

bool clantag_fix_enabled()
{
    return active_tag() != nullptr;
}

bool apply_clantag(const char* tag)
{
    uint32_t begin = 0, end = 0, count = 0;
    if (!get_frame_vector(begin, end, count))
        return false;

    if (tag == nullptr || tag[0] == '\0')
    {
        restore_clantag();
        return true;
    }

    std::string text(tag);
    if (text.size() > FRAME_TEXT_MAX)
        text.resize(FRAME_TEXT_MAX);

    return write_frames(make_frames(text, count));
}

void restore_clantag()
{
    uint32_t begin = 0, end = 0, count = 0;
    if (!get_frame_vector(begin, end, count))
        return;

    for (uint32_t i = 0; i < count; ++i)
    {
        const char* text = i < kOriginalFrameCount ? kOriginalFrames[i] : "";
        write_frame_string(begin + i * FRAME_STRIDE, text, strlen(text));
    }

    g_last_begin = begin;
}

void install_clantag_fix()
{
    // Поток держим всегда: тег можно включить из таба "Patch" уже после старта.
    if (g_thread != nullptr)
        return;

    InterlockedExchange(&g_stop, 0);
    g_thread = CreateThread(nullptr, 0, watch_thread, nullptr, 0, nullptr);
}

void shutdown_clantag_fix()
{
    if (g_thread != nullptr)
    {
        InterlockedExchange(&g_stop, 1);
        WaitForSingleObject(g_thread, 1000);
        CloseHandle(g_thread);
        g_thread = nullptr;
    }

    if (active_tag())
        restore_clantag();
}
