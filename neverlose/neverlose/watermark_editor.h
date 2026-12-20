#ifndef FEMBOYLOSE_WATERMARK_EDITOR_H
#define FEMBOYLOSE_WATERMARK_EDITOR_H

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include "nl_imgui.h"
#include "nl_menu.h"

// Extensions to the original watermark, including its original M2 settings
// card, draggable shared-item collection, background, shaders and clipping.
// All callbacks and state below belong to the native render thread.
namespace watermark_editor
{
    inline constexpr uintptr_t ConstructorAddress = 0x413DEB70;
    inline constexpr uintptr_t WidthAddress = 0x4151E690;
    inline constexpr uintptr_t DrawAddress = 0x415166B0;
    inline constexpr uintptr_t LogoSkipAddress = 0x415167EB;
    inline constexpr uintptr_t GapSkipAddress = 0x41516D41;
    inline constexpr uintptr_t LogoMeasureAddress = 0x41516952;
    inline constexpr uintptr_t LogoTextAddress = 0x41516CEA;
    inline constexpr uintptr_t NicknameDrawCopyAddress = 0x41526C1C;
    inline constexpr uintptr_t NicknameWidthCopyAddress = 0x415291E6;
    inline constexpr uint32_t BrandHash = nl_menu::Hash("femboylose_watermark_branding");
    inline constexpr uint32_t NameRowHash = nl_menu::Hash("femboylose_watermark_name");

    struct Callbacks
    {
        const char* (*brand_name)() = nullptr;
        bool* brand_enabled = nullptr;
        int* brand_position = nullptr;
        void (*edited)() = nullptr;
        nl_menu::RenderFn render_name_field = nullptr;
        bool (*menu_open)() = nullptr;
        const char* (*nickname)() = nullptr;
    };

    struct Item
    {
        uintptr_t vtable;
        bool enabled;
        uint8_t reserved05[3];
        void* owner;
        float position;
        bool reserved10;
        uint8_t reserved11[3];
    };
    struct SharedItem
    {
        Item* item;
        void* control;
    };
    struct SharedBlock
    {
        uintptr_t vtable;
        LONG strong;
        LONG weak;
        Item item;
    };
    struct ItemVector
    {
        SharedItem* begin;
        SharedItem* end;
        SharedItem* capacity;
    };
    static_assert(sizeof(Item) == 20 && sizeof(SharedBlock) == 32);
    static_assert(sizeof(SharedItem) == 8 && offsetof(SharedBlock, item) == 12);
    static_assert(sizeof(std::string) == 24, "native labels require the Release x86 MSVC string ABI");

    using InsertFn = SharedItem** (__thiscall*)(ItemVector*, SharedItem**, SharedItem*, const SharedItem*);
    using DeserializeFn = void* (__thiscall*)(Item*, void*);
    using ConstructFn = void* (__thiscall*)(void*);
    using WidthFn = double (__thiscall*)(void*);
    using DrawFn = int (__thiscall*)(void*);
    using HookInstaller = bool (*)(uintptr_t, void*, void**);

    struct Runtime
    {
        InsertFn insert = reinterpret_cast<InsertFn>(0x41523350);
        DeserializeFn deserialize = reinterpret_cast<DeserializeFn>(0x413DBF40);
        uintptr_t item_vtable = 0x42073724;
        uintptr_t control_vtable = 0x42073DE4;
    };
    inline Runtime& NativeRuntime() { static Runtime value; return value; }

    namespace detail
    {
        inline Callbacks host;
        inline uintptr_t item_table[11]{}; // native RTTI locator plus 10 methods
        inline void* constructor_trampoline = nullptr;
        inline void* width_trampoline = nullptr;
        inline void* draw_trampoline = nullptr;
        inline void* watermark = nullptr;
        inline Item* brand = nullptr;
        inline bool installed = false;
        inline bool ready = false; // read by the guarded native code caves
        inline bool native_draw = false;
        inline bool skip_brand = false;
        inline uint8_t* cave = nullptr;

        inline ItemVector* Items(void* owner)
        {
            return reinterpret_cast<ItemVector*>(static_cast<uint8_t*>(owner) + 0x558);
        }

        inline size_t Count(const ItemVector* items)
        {
            if (!items || !items->begin)
                return 0;
            const uintptr_t first = reinterpret_cast<uintptr_t>(items->begin);
            const uintptr_t last = reinterpret_cast<uintptr_t>(items->end);
            const uintptr_t cap = reinterpret_cast<uintptr_t>(items->capacity);
            if (last < first || cap < last || (last - first) % sizeof(SharedItem)
                || (cap - first) % sizeof(SharedItem) || cap - first > sizeof(SharedItem) * 32)
                return 0;
            return (last - first) / sizeof(SharedItem);
        }

        inline void Notify() { if (host.edited) host.edited(); }
        inline const char* Name()
        {
            const char* text = host.brand_name ? host.brand_name() : nullptr;
            return text && *text ? text : "femboylose";
        }
        inline void* Font(size_t offset)
        {
            const auto io = reinterpret_cast<uintptr_t>(
                reinterpret_cast<nl_imgui::GetIOFn>(nl_imgui::ADDR_GET_IO)());
            if (!io) return nullptr;
            const auto fonts = *reinterpret_cast<const uintptr_t*>(io + 0x98);
            return fonts ? *reinterpret_cast<void**>(fonts + offset) : nullptr;
        }
        inline bool __fastcall Available(Item*, void*) { return true; }
        inline bool __fastcall Enabled(Item* item, void*)
        {
            if (host.brand_enabled) item->enabled = *host.brand_enabled;
            return item->enabled;
        }
        inline uint32_t __fastcall Identity(Item*, void*) { return BrandHash; }
        inline void __fastcall Toggle(Item* item, void*)
        {
            const bool next = !Enabled(item, nullptr);
            item->enabled = next;
            if (host.brand_enabled) *host.brand_enabled = next;
            Notify();
        }
        inline std::string* __fastcall Label(Item*, void*, std::string* out, int)
        {
            // Seven bytes remain in MSVC's 15-byte SSO storage. Native code
            // destroys the result; no heap allocation crosses CRT ownership.
            new (out) std::string("Branding");
            return out;
        }
        inline void* __fastcall Deserialize(Item* item, void*, void* json)
        {
            const bool before = Enabled(item, nullptr);
            void* result = NativeRuntime().deserialize(item, json);
            if (host.brand_enabled) *host.brand_enabled = item->enabled;
            if (before != item->enabled) Notify();
            return result;
        }
        inline void __fastcall DrawBrand(Item*, void*)
        {
            const nl_imgui::ScopedFont font(Font(0x20));
            reinterpret_cast<void (__cdecl*)(const char*)>(0x41CB0090)(Name());
        }
        inline double __fastcall BrandWidth(Item*, void*)
        {
            const nl_imgui::ScopedFont font(Font(0x20));
            return nl_imgui::CalcTextSize(Name()).x;
        }
        using FontMeasureFn = nl_imgui::Vec2* (__thiscall*)(void*, nl_imgui::Vec2*,
            float, float, float, const char*, const char*, const char**, int);
        inline nl_imgui::Vec2* __fastcall MeasureLogo(void* font, void*, nl_imgui::Vec2* out,
            float size, float maximum, float wrap, const char* text, const char* end,
            const char** remaining, int flags)
        {
            if (native_draw) { text = Name(); end = nullptr; }
            return reinterpret_cast<FontMeasureFn>(0x41C57020)(font, out,
                size, maximum, wrap, text, end, remaining, flags);
        }
        inline void __cdecl NativeLogo(const char* text)
        {
            // Keep the original Logo5 front and both tiny LogoBack44 passes.
            reinterpret_cast<void (__cdecl*)(const char*)>(0x41CB0090)(native_draw ? Name() : text);
        }
        using StringCopyFn = nl_menu::NativeString* (__thiscall*)(void*, nl_menu::NativeString*);
        inline nl_menu::NativeString* __fastcall NicknameCopy(void* source, void*, nl_menu::NativeString* out)
        {
            const char* text = ready && host.nickname ? host.nickname() : nullptr;
            if (!text || !*text)
                return reinterpret_cast<StringCopyFn>(0x41D9E9D0)(source, out);
            // Only the native Nickname draw/width temporaries use this adapter.
            // They destroy the result themselves, so use their 15-byte inline
            // storage without allocating across CRTs or splitting UTF-8.
            size_t length = 0;
            while (length < 15 && text[length]) ++length;
            while (length && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80) --length;
            std::memset(out, 0, sizeof(*out));
            std::memcpy(out->buffer, text, length);
            out->length = static_cast<uint32_t>(length);
            out->capacity = 15;
            return out;
        }
        inline bool __fastcall NameField(nl_menu::Node* row, void*)
        {
            return host.render_name_field ? host.render_name_field(row, nullptr) : false;
        }
        inline void Release(void* control)
        {
            if (!control) return;
            auto* counts = static_cast<LONG*>(control);
            if (InterlockedDecrement(counts + 1) == 0)
            {
                auto* table = *reinterpret_cast<uintptr_t**>(control);
                reinterpret_cast<void (__thiscall*)(void*)>(table[0])(control);
                if (InterlockedDecrement(counts + 2) == 0)
                    reinterpret_cast<void (__thiscall*)(void*)>(table[1])(control);
            }
        }

        inline size_t BrandIndex()
        {
            const auto* items = watermark ? Items(watermark) : nullptr;
            const size_t count = Count(items);
            for (size_t i = 0; i < count; ++i)
                if (items->begin[i].item == brand) return i;
            return count;
        }
        inline void MoveBrand(int requested)
        {
            if (!watermark || !brand) return;
            auto* items = Items(watermark);
            const size_t count = Count(items);
            const size_t index = BrandIndex();
            if (!count || index >= count) return;
            const size_t target = static_cast<size_t>(std::clamp(requested, 0, static_cast<int>(count) - 1));
            SharedItem value = items->begin[index];
            if (target < index)
                for (size_t i = index; i > target; --i) items->begin[i] = items->begin[i - 1];
            else
                for (size_t i = index; i < target; ++i) items->begin[i] = items->begin[i + 1];
            items->begin[target] = value;
        }
        inline void ObserveOrder()
        {
            if (!ready || !host.brand_position) return;
            const size_t index = BrandIndex();
            if (index < Count(Items(watermark)) && *host.brand_position != static_cast<int>(index))
            {
                *host.brand_position = static_cast<int>(index);
                Notify();
            }
        }
        inline bool IsActive(Item* item)
        {
            if (!item) return false;
            auto* table = reinterpret_cast<uintptr_t*>(item->vtable);
            return reinterpret_cast<bool (__thiscall*)(Item*)>(table[4])(item)
                && reinterpret_cast<bool (__thiscall*)(Item*)>(table[0])(item);
        }
        inline size_t ActiveCount(void* owner)
        {
            const auto* items = Items(owner);
            const size_t count = Count(items);
            size_t active = 0;
            for (size_t i = 0; i < count; ++i)
                if (IsActive(items->begin[i].item)) ++active;
            return active;
        }
        inline bool RecoveryVisible(void* owner)
        {
            return !ActiveCount(owner) && host.menu_open && host.menu_open();
        }

        inline bool AddControls(void* owner)
        {
            auto* items = Items(owner);
            const size_t count = Count(items);
            if (!count || count > 6) return false;
            auto* settings = reinterpret_cast<nl_menu::Node*>(static_cast<uint8_t*>(owner) + 0xB0);
            auto* name = nl_menu::CreateCallbackRow(settings, NameRowHash, NameField);
            if (!name) return false;
            // Native setting rows insert their separator before drawing. Put
            // Name first so the following native row gives it its own area;
            // the original rows keep their relative order and ownership.
            if (!nl_menu::MoveBefore(settings, name, settings->children_begin[0])) return false;
            auto* block = static_cast<SharedBlock*>(nl_menu::NativeRuntime().allocate(sizeof(SharedBlock)));
            if (!block) return false;
            std::memset(block, 0, sizeof(*block));
            const uintptr_t* table = reinterpret_cast<uintptr_t*>(NativeRuntime().item_vtable);
            std::memcpy(item_table, table - 1, sizeof(item_table));
            item_table[1 + 0] = reinterpret_cast<uintptr_t>(&Available);
            item_table[1 + 1] = reinterpret_cast<uintptr_t>(&DrawBrand);
            item_table[1 + 2] = reinterpret_cast<uintptr_t>(&BrandWidth);
            item_table[1 + 4] = reinterpret_cast<uintptr_t>(&Enabled);
            item_table[1 + 5] = reinterpret_cast<uintptr_t>(&Toggle);
            item_table[1 + 6] = reinterpret_cast<uintptr_t>(&Identity);
            item_table[1 + 7] = reinterpret_cast<uintptr_t>(&Label);
            item_table[1 + 9] = reinterpret_cast<uintptr_t>(&Deserialize);
            block->vtable = NativeRuntime().control_vtable;
            block->strong = block->weak = 1;
            block->item.vtable = reinterpret_cast<uintptr_t>(item_table + 1);
            block->item.enabled = !host.brand_enabled || *host.brand_enabled;
            block->item.owner = owner;
            block->item.position = (std::numeric_limits<float>::max)();
            SharedItem value{ &block->item, block };
            SharedItem* inserted = nullptr;
            NativeRuntime().insert(items, &inserted, items->begin, &value);
            const bool success = Count(items) == count + 1 && inserted
                && inserted->item == &block->item;
            if (success)
            {
                watermark = owner;
                brand = &block->item;
                MoveBrand(host.brand_position ? *host.brand_position : 0);
            }
            Release(block); // insertion holds the native collection's reference
            return success;
        }

        inline void* __fastcall Constructor(void* owner, void*)
        {
            void* result = reinterpret_cast<ConstructFn>(constructor_trampoline)(owner);
            if (installed)
            {
                // Native constructors finish before any settings traversal.
                __try { ready = AddControls(result); }
                __except (EXCEPTION_EXECUTE_HANDLER) { ready = false; }
            }
            return result;
        }
        inline double ComputeWidth(void* owner)
        {
            ObserveOrder();
            const auto* style = static_cast<const uint8_t*>(
                reinterpret_cast<nl_imgui::GetStyleFn>(nl_imgui::ADDR_GET_STYLE)());
            const float scale = *reinterpret_cast<const float*>(static_cast<uint8_t*>(owner) + 0x24);
            const float padding = *reinterpret_cast<const float*>(style + 0x6A4) * scale;
            const float gap = *reinterpret_cast<const float*>(style + 0xC4)
                + 2.0f * *reinterpret_cast<const float*>(style + 0x48);
            const bool branding = brand && IsActive(brand);
            float result = scale;
            if (branding)
            {
                // Match the native width contract: its outer window contributes
                // the remaining logo padding when sizing the watermark.
                result += padding + *reinterpret_cast<const float*>(0x4205A554)
                    + static_cast<float>(BrandWidth(brand, nullptr));
            }
            const nl_imgui::ScopedFont font(Font(0x2C));
            const auto* items = Items(owner);
            const size_t count = Count(items);
            size_t active = 0;
            for (size_t i = 0; i < count; ++i)
            {
                Item* item = items->begin[i].item;
                if (item == brand || !IsActive(item)) continue;
                const auto* table = reinterpret_cast<const uintptr_t*>(item->vtable);
                const double width = reinterpret_cast<double (__thiscall*)(Item*)>(table[2])(item);
                if (!std::isfinite(width) || width < 0.0) continue;
                if (active++) result += gap;
                else result += 2.0f * padding
                    + (branding ? *reinterpret_cast<const float*>(style + 0x48) : 0.0f);
                result += static_cast<float>(width);
            }
            if (!active && !branding)
            {
                result += 2.0f * padding;
                if (RecoveryVisible(owner)) result += nl_imgui::CalcTextSize("Edit watermark").x;
            }
            return std::isfinite(result) ? (std::max)(result, 1.0f) : 1.0;
        }
        inline double __fastcall Width(void* owner, void*)
        {
            if (!ready || owner != watermark)
                return reinterpret_cast<WidthFn>(width_trampoline)(owner);
            return ComputeWidth(owner);
        }
        inline int InvokeNativeDraw(void* owner, const ItemVector& visible, bool branding)
        {
            // Borrowing changes no shared ownership. The native draw routine
            // only traverses this view; settings/configuration retain the live
            // collection. Finally restores it even if native drawing raises SEH.
            auto* items = Items(owner);
            const ItemVector original = *items;
            const bool previous_draw = native_draw;
            const bool previous_skip = skip_brand;
            int result = 0;
            __try
            {
                *items = visible;
                native_draw = true;
                skip_brand = !branding;
                result = reinterpret_cast<DrawFn>(draw_trampoline)(owner);
            }
            __finally
            {
                *items = original;
                native_draw = previous_draw;
                skip_brand = previous_skip;
            }
            return result;
        }
        inline int DrawBody(void* owner)
        {
            if (!ready || owner != watermark)
                return reinterpret_cast<DrawFn>(draw_trampoline)(owner);
            ObserveOrder();
            SharedItem visible[32]{};
            const auto* items = Items(owner);
            const size_t count = Count(items);
            size_t active = 0;
            for (size_t i = 0; i < count; ++i)
                if (items->begin[i].item != brand && IsActive(items->begin[i].item))
                    visible[active++] = items->begin[i];
            const ItemVector view{ visible, visible + active, visible + active };
            const int result = InvokeNativeDraw(owner, view, brand && IsActive(brand));
            if (RecoveryVisible(owner))
            {
                const nl_imgui::ScopedFont font(Font(0x2C));
                const nl_imgui::ScopedStyleColor color(nl_imgui::COL_TEXT,
                    nl_imgui::GetColorU32(nl_imgui::COL_TEXT, 0.55f, false));
                nl_imgui::Text("Edit watermark");
            }
            return result;
        }
        inline int __fastcall Draw(void* owner, void*)
        {
            return DrawBody(owner);
        }

        inline bool Read(uintptr_t address, void* bytes, size_t size)
        {
            SIZE_T read = 0;
            return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address), bytes, size, &read)
                && read == size;
        }
        template<size_t N> inline bool Matches(uintptr_t address, const uint8_t (&expected)[N])
        {
            uint8_t actual[N]{};
            return Read(address, actual, N) && std::memcmp(actual, expected, N) == 0;
        }
        inline bool Write(uintptr_t address, const void* bytes, size_t size)
        {
            DWORD protection = 0;
            if (!VirtualProtect(reinterpret_cast<void*>(address), size, PAGE_EXECUTE_READWRITE, &protection)) return false;
            std::memcpy(reinterpret_cast<void*>(address), bytes, size);
            DWORD ignored = 0;
            VirtualProtect(reinterpret_cast<void*>(address), size, protection, &ignored);
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(address), size);
            return true;
        }
        inline void RelativeJump(uint8_t* bytes, uintptr_t source, uintptr_t target)
        {
            bytes[0] = 0xE9;
            const int32_t relative = static_cast<int32_t>(target - source - 5);
            std::memcpy(bytes + 1, &relative, sizeof(relative));
        }

        inline constexpr uint8_t EntryGuard[] = { 0x55,0x89,0xE5,0x53,0x57 };
        inline constexpr uint8_t LogoGuard[] = { 0x8B,0x7C,0x24,0x0C,0xF3,0x0F,0x10,0x47,0x3C };
        inline constexpr uint8_t GapGuard[] = { 0x8B,0x44,0x24,0x0C,0xF3,0x0F,0x10,0x40,0x3C };
        inline constexpr uint8_t MeasureGuard[] = { 0xE8,0xC9,0x06,0x74,0x00 };
        inline constexpr uint8_t TextGuard[] = { 0xE8,0xA1,0x93,0x79,0x00 };
        inline constexpr uint8_t NicknameDrawGuard[] = { 0xE8,0xAF,0x7D,0x87,0x00 };
        inline constexpr uint8_t NicknameWidthGuard[] = { 0xE8,0xE5,0x57,0x87,0x00 };

        inline bool GuardsMatch()
        {
            return Matches(ConstructorAddress, EntryGuard) && Matches(WidthAddress, EntryGuard)
                && Matches(DrawAddress, EntryGuard) && Matches(LogoSkipAddress, LogoGuard)
                && Matches(GapSkipAddress, GapGuard)
                && Matches(LogoMeasureAddress, MeasureGuard) && Matches(LogoTextAddress, TextGuard)
                && Matches(NicknameDrawCopyAddress, NicknameDrawGuard)
                && Matches(NicknameWidthCopyAddress, NicknameWidthGuard);
        }

        inline bool PrepareCaves()
        {
            if (cave) return true;
            cave = static_cast<uint8_t*>(VirtualAlloc(nullptr, 128, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            if (!cave) return false;
            // Both jumps run at the original function's unchanged ESP. They
            // preserve all native shader/clip setup and balanced stack scopes.
            // The native fallback executes the exact displaced instructions
            // when custom-item allocation/registration did not succeed.
            uint8_t logo[] = {
                0x80,0x3D,0,0,0,0,0, 0x74,0x28,
                0x8B,0x7C,0x24,0x14,              // edi = native style
                0xF3,0x0F,0x10,0x47,0x48,         // xmm0 = ItemSpacing.x
                0x0F,0x57,0xC9,                    // xmm1 = 0
                0xF3,0x0F,0x5C,0xC8,              // xmm1 -= xmm0
                0x0F,0x29,0x4C,0x24,0x20,         // width accumulator = -spacing
                0x0F,0x28,0x44,0x24,0x30,
                0x0F,0xC6,0xC0,0,                 // broadcast native rounding
                0x0F,0x29,0x44,0x24,0x30,
                0xE9,0,0,0,0,
                0x8B,0x7C,0x24,0x0C,0xF3,0x0F,0x10,0x47,0x3C,
                0xE9,0,0,0,0
            };
            static_assert(sizeof(logo) == 63);
            const uint32_t flag = reinterpret_cast<uint32_t>(&skip_brand);
            std::memcpy(logo + 2, &flag, sizeof(flag));
            RelativeJump(logo + 44, reinterpret_cast<uintptr_t>(cave + 44), 0x41516CF7);
            RelativeJump(logo + 58, reinterpret_cast<uintptr_t>(cave + 58), LogoSkipAddress + sizeof(LogoGuard));
            std::memcpy(cave, logo, sizeof(logo));

            uint8_t gap[] = {
                0x80,0x3D,0,0,0,0,0, 0x74,0x09,
                0x8B,0x7C,0x24,0x14,
                0xE9,0,0,0,0,
                0x8B,0x44,0x24,0x0C,0xF3,0x0F,0x10,0x40,0x3C,
                0xE9,0,0,0,0
            };
            static_assert(sizeof(gap) == 32);
            std::memcpy(gap + 2, &flag, sizeof(flag));
            RelativeJump(gap + 13, reinterpret_cast<uintptr_t>(cave + 80 + 13), 0x41516D6F);
            RelativeJump(gap + 27, reinterpret_cast<uintptr_t>(cave + 80 + 27), GapSkipAddress + sizeof(GapGuard));
            std::memcpy(cave + 80, gap, sizeof(gap));
            DWORD old = 0;
            if (!VirtualProtect(cave, 128, PAGE_EXECUTE_READ, &old))
            {
                VirtualFree(cave, 0, MEM_RELEASE);
                cave = nullptr;
                return false;
            }
            FlushInstructionCache(GetCurrentProcess(), cave, 128);
            return true;
        }
    }

    inline void Configure(const Callbacks& callbacks) { detail::host = callbacks; }
    inline bool Ready() { return detail::ready; }
    inline void SyncFromSettings()
    {
        if (!detail::ready) return;
        if (detail::host.brand_enabled) detail::brand->enabled = *detail::host.brand_enabled;
        if (detail::host.brand_position) detail::MoveBrand(*detail::host.brand_position);
    }
    inline int ReadPosition()
    {
        return detail::ready ? static_cast<int>(detail::BrandIndex()) : 0;
    }

    inline bool Install(HookInstaller install_hook)
    {
        if (detail::installed) return true;
        if (!install_hook || !detail::GuardsMatch() || !detail::PrepareCaves()) return false;
        if (!detail::constructor_trampoline && !install_hook(ConstructorAddress,
            reinterpret_cast<void*>(&detail::Constructor), &detail::constructor_trampoline)) return false;
        if (!detail::width_trampoline && !install_hook(WidthAddress,
            reinterpret_cast<void*>(&detail::Width), &detail::width_trampoline)) return false;
        if (!detail::draw_trampoline && !install_hook(DrawAddress,
            reinterpret_cast<void*>(&detail::Draw), &detail::draw_trampoline)) return false;
        uint8_t patch[9];
        std::memset(patch, 0x90, sizeof(patch));
        detail::RelativeJump(patch, LogoSkipAddress, reinterpret_cast<uintptr_t>(detail::cave));
        if (!detail::Write(LogoSkipAddress, patch, sizeof(patch))) return false;
        detail::RelativeJump(patch, GapSkipAddress, reinterpret_cast<uintptr_t>(detail::cave + 80));
        if (!detail::Write(GapSkipAddress, patch, sizeof(patch)))
        {
            detail::Write(LogoSkipAddress, detail::LogoGuard, sizeof(detail::LogoGuard));
            return false;
        }
        uint8_t call[5];
        detail::RelativeJump(call, LogoMeasureAddress, reinterpret_cast<uintptr_t>(&detail::MeasureLogo));
        call[0] = 0xE8;
        if (!detail::Write(LogoMeasureAddress, call, sizeof(call)))
        {
            detail::Write(LogoSkipAddress, detail::LogoGuard, sizeof(detail::LogoGuard));
            detail::Write(GapSkipAddress, detail::GapGuard, sizeof(detail::GapGuard));
            return false;
        }
        detail::RelativeJump(call, LogoTextAddress, reinterpret_cast<uintptr_t>(&detail::NativeLogo));
        call[0] = 0xE8;
        if (!detail::Write(LogoTextAddress, call, sizeof(call)))
        {
            detail::Write(LogoMeasureAddress, detail::MeasureGuard, sizeof(detail::MeasureGuard));
            detail::Write(LogoSkipAddress, detail::LogoGuard, sizeof(detail::LogoGuard));
            detail::Write(GapSkipAddress, detail::GapGuard, sizeof(detail::GapGuard));
            return false;
        }
        detail::RelativeJump(call, NicknameDrawCopyAddress, reinterpret_cast<uintptr_t>(&detail::NicknameCopy));
        call[0] = 0xE8;
        if (!detail::Write(NicknameDrawCopyAddress, call, sizeof(call)))
        {
            detail::Write(LogoTextAddress, detail::TextGuard, sizeof(detail::TextGuard));
            detail::Write(LogoMeasureAddress, detail::MeasureGuard, sizeof(detail::MeasureGuard));
            detail::Write(LogoSkipAddress, detail::LogoGuard, sizeof(detail::LogoGuard));
            detail::Write(GapSkipAddress, detail::GapGuard, sizeof(detail::GapGuard));
            return false;
        }
        detail::RelativeJump(call, NicknameWidthCopyAddress, reinterpret_cast<uintptr_t>(&detail::NicknameCopy));
        call[0] = 0xE8;
        if (!detail::Write(NicknameWidthCopyAddress, call, sizeof(call)))
        {
            detail::Write(NicknameDrawCopyAddress, detail::NicknameDrawGuard, sizeof(detail::NicknameDrawGuard));
            detail::Write(LogoTextAddress, detail::TextGuard, sizeof(detail::TextGuard));
            detail::Write(LogoMeasureAddress, detail::MeasureGuard, sizeof(detail::MeasureGuard));
            detail::Write(LogoSkipAddress, detail::LogoGuard, sizeof(detail::LogoGuard));
            detail::Write(GapSkipAddress, detail::GapGuard, sizeof(detail::GapGuard));
            return false;
        }
        detail::installed = true;
        return true;
    }
}

#endif
