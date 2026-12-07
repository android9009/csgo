#include "skeet/hud/simple_owners.hpp"
#include "skeet/hud/window_settings.hpp"
#include "skeet/hud/notifications.hpp"
#include "skeet/hud/extra_indicators.hpp"
#include "skeet/text_metrics.hpp"
#include "skeet/engine/interface_call.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <cstdio>
#include "skeet/misc/reveal_ranks.hpp"
#include <array>
#include <cstddef>
#include <cstring>
#include <new>
#include <stdexcept>

namespace skeet::hud {
namespace {
#if defined(_M_IX86) || defined(__i386__)
#define SIMPLE_MEMBER __thiscall
#define SIMPLE_HUD __fastcall
#else
#define SIMPLE_MEMBER
#define SIMPLE_HUD
#endif
using OwnerEntry = void(SIMPLE_MEMBER*)(void*);
const SimpleHudOwnersContext* process_context = nullptr;
void SIMPLE_MEMBER destroy(void* storage) {
    destroy_simple_hud_owner(storage);
}
void SIMPLE_MEMBER unchanged(void*) {} //433CCE8E is exactly RET
void SIMPLE_MEMBER reset_ping(void* storage) {
    reset_ping_hud_history(storage);
}
void SIMPLE_MEMBER bind_crosshair(void* storage) {
    bind_crosshair_hud_variables(storage);
}
void SIMPLE_HUD draw_ping(void*, ui::RenderQueue*, void*, std::int32_t*);
void SIMPLE_HUD draw_crosshair_owner(void*, ui::RenderQueue*, void*, std::int32_t*);
const std::array<OwnerEntry, 9> ping_primary{
    destroy,   unchanged, unchanged,  unchanged, unchanged,
    unchanged, unchanged, reset_ping, unchanged}; //43472364
const std::array<HudFrameEntry, 1> ping_render{draw_ping}; //434727D0
const std::array<OwnerEntry, 9> crosshair_primary{destroy,   bind_crosshair, unchanged,
                                                  unchanged, unchanged,      unchanged,
                                                  unchanged, unchanged,      unchanged}; //43470660
const std::array<HudFrameEntry, 1> crosshair_render{draw_crosshair_owner}; //4346F878

// No member initializer may touch the HUD cell before its native registrar.
// These are the actual first-slot ABI cells, not portable binding wrappers.
struct NativeHudEndpoint {
    const HudFrameEntry* vtable;
};
struct PingOwner {
    const OwnerEntry* vtable;
    std::uint32_t retained_4;
    NativeHudEndpoint render;
};
struct CrosshairOwner {
    const OwnerEntry* vtable;
    std::uint32_t retained_4;
    NativeHudEndpoint render;
    const void* style_c;
    const void* weapon_mode_10;
};
static_assert(sizeof(void*) == 4, "The native simple HUD owners require Windows x86");
static_assert(sizeof(PingOwner) == ping_hud_native_owner_size && offsetof(PingOwner, render) == 8);
static_assert(sizeof(CrosshairOwner) == crosshair_hud_native_owner_size &&
              offsetof(CrosshairOwner, render) == 8 && offsetof(CrosshairOwner, style_c) == 0xc &&
              offsetof(CrosshairOwner, weapon_mode_10) == 0x10);
static_assert(sizeof(misc::PingSpikeNetworkHistory) == 0x1830);

template <class T> T field(const void* object, std::ptrdiff_t offset) {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof value);
    return value;
}
std::uint32_t offset(std::uint32_t pointer, std::uint32_t key, std::uint32_t mask) {
    const auto& globals = process_context->offsets.globals;
    return *globals.pointers.at(pointer) ^ globals.keys.at(key) ^ mask;
}
void* allocate(std::size_t size) { //complete43387448, exact native size
    const auto memory = process_context->lifecycle.memory;
    auto* raw = memory.allocate(memory.process_heap, 8, size + 0x20);
    if (!raw)
        return nullptr;
    const auto address = reinterpret_cast<std::uintptr_t>(raw);
    const auto header = (address + 15) & ~std::uintptr_t(15);
    const auto displacement = std::uint32_t(header - address), total = std::uint32_t(size + 0x20);
    std::memcpy(reinterpret_cast<void*>(header + 8), &displacement, 4);
    std::memcpy(reinterpret_cast<void*>(header + 12), &total, 4);
    return reinterpret_cast<void*>(header + 16);
}

std::u16string utf16(const char* value) {
    if (!value) return {};
    wchar_t out[256]{};
    if (!MultiByteToWideChar(CP_UTF8,0,value,-1,out,256)) return {};
    return {reinterpret_cast<const char16_t*>(out)};
}
void draw_extra_windows(ui::RenderQueue& q, const SimpleHudOwnersContext& c) {
    const auto size=q.screen();
    if (size.x<160 || size.y<80) return;
    void* engine=c.ping_channel.bindings.engine_client;
    const auto& w=window_settings;
    if (c.watermark.value && !c.suspended) {
        const unsigned options=w.watermark_options ? std::uint32_t(*w.watermark_options) : 0;
        std::u16string line=u"skeet";
        auto append=[&](const std::u16string& text) { if (!text.empty()) { line+=u"  |  "; line+=text; } };
        auto numeric=[](int n) { const auto v=std::to_string(n); return std::u16string(v.begin(),v.end()); };
        void* channel=engine ? engine::invoke<void*>(engine,78) : nullptr;
        if ((options&1) && engine) {
            std::array<std::byte,0x158> info{};
            const auto index=engine::invoke<int>(engine,12);
            if (engine::invoke<bool>(engine,8,index,info.data())) {
                char name[129]{}; std::memcpy(name,info.data()+0x10,128);
                append(utf16(name));
            }
        }
        if ((options&2) && channel) append(utf16(engine::invoke<const char*>(channel,1)));
        if (options&4) append(channel ? u"connected" : u"local");
        if ((options&8) && channel) {
            const float t=engine::invoke<float>(channel,9,0);
            if (std::isfinite(t) && t>=0 && t<10) append(numeric(int(t*1000.f+0.5f))+u" ms");
        }
        static ULONGLONG previous=0, last_update=0; static unsigned frames=0; static int fps=0;
        const auto now=GetTickCount64();
        if (!previous) previous=last_update=now;
        ++frames;
        if (now-last_update>=500) { fps=int(frames*1000ull/(now-last_update)); frames=0; last_update=now; }
        previous=now;
        if ((options&16) && fps>0) append(numeric(fps)+u" fps");
        if ((options&32) && channel) {
            const float loss=engine::invoke<float>(channel,11,0);
            if (std::isfinite(loss) && loss>=0 && loss<=1) append(numeric(int(loss*100.f+0.5f))+u"% loss");
        }
        if ((options&64) && c.ping_channel.feature.interval_per_tick) {
            const float interval=*c.ping_channel.feature.interval_per_tick;
            if (std::isfinite(interval) && interval>0.001f && interval<1) append(numeric(int(1.f/interval+0.5f))+u" tick");
        }
        if (options&128) { SYSTEMTIME t{}; GetLocalTime(&t); char b[16]; std::snprintf(b,sizeof b,"%02u:%02u",t.wHour,t.wMinute); append(utf16(b)); }
        const int width=std::min(size.x-20,std::max(75,ui::measure_text(q,line,0).x+20));
        const int x=size.x-width-10;
        q.outlined_rectangle({x,10,width,24,0xe61b1b1bu},0xff080808u,1);
        q.rectangle({x+1,11,width-2,2,w.watermark_color ? *w.watermark_color : 0xff83b62cu});
        q.text(x+10,17,0xffffffffu,0,width-20,line);
    }
    if (w.logs && *w.logs && !c.suspended) {
        const auto now=std::chrono::steady_clock::now();
        int y=40;
        for (std::size_t i=0;i<notifications.size();++i) {
            const auto& n=notifications[(notification_next+i)%notifications.size()];
            if (n.text.empty()) continue;
            const float age=std::chrono::duration<float>(now-n.time).count();
            if (age<0 || age>=7.f) continue;
            const auto text=utf16(n.text.c_str());
            if (text.empty()) continue;
            const float opacity=std::clamp(std::min(age/0.18f,(7.f-age)/0.15f),0.f,1.f);
            const int alpha=int(opacity*220.f);
            const int width=std::min(size.x-20,std::max(80,ui::measure_text(q,text,0).x+20));
            const auto* chosen=n.kind==NotificationKind::miss ? w.miss_color :
                n.kind==NotificationKind::hit ? w.hit_color : w.purchase_color;
            const auto tint=chosen ? (*chosen & 0x00ffffffu) : 0x002bca9fu;
            q.rectangle({10,y,width,23,(std::uint32_t(alpha*2/5)<<24)|0x00050505u});
            q.rectangle({10,y,2,23,(std::uint32_t(alpha)<<24)|tint});
            q.text(18,y+5,(std::uint32_t(alpha)<<24)|0x00ffffffu,0,width-16,text);
            y+=29;
        }
    }
    if (!w.hotkeys || !*w.hotkeys || !w.descriptors || c.suspended) return;
    struct Key { const char16_t* name; std::uint32_t key, enabled; };
    constexpr Key keys[]{
        {u"Force safe point",0x333C1DBE,0}, {u"Force body aim",0x02F59674,0},
        {u"Double tap",0x67C9986D,0x0889939F}, {u"Duck peek",0xD23ED2A7,0},
        {u"Quick peek",0xEC178029,0x141C9037}, {u"Slow motion",0x7293DE2A,0x4DF394FF},
        {u"On shot anti-aim",0x8F4F3C91,0xB2467427}, {u"Fake peek",0xAE772257,0x8494FC0D},
        {u"Ping spike",0x3C4135FF,0x916F47DA}, {u"Thirdperson",0x3685FCE3,0xD35F8540}};
    struct Row { const char16_t* name; const char16_t* mode; };
    std::array<Row,std::size(keys)> rows{}; int count=0;
    for (const auto& key : keys) {
        auto* link=find_config(*w.descriptors,key.key);
        if (!link) continue;
        auto* descriptor=static_cast<ConfigDescriptor*>(link);
        if (descriptor->type!=ConfigType::hotkey) continue;
        if (key.enabled) {
            auto* e=find_config(*w.descriptors,key.enabled);
            if (!e || static_cast<ConfigDescriptor*>(e)->type!=ConfigType::boolean || !static_cast<BooleanConfig*>(e)->value) continue;
        }
        const auto& binding=static_cast<HotkeyConfig*>(descriptor)->value.binding;
        if (binding.mode==HotkeyMode::always || unsigned(binding.mode)>unsigned(HotkeyMode::inverse_hold)) continue;
        if ((binding.mode==HotkeyMode::hold || binding.mode==HotkeyMode::inverse_hold) && (binding.packed>>2)/32>=c.ping_channel.feature.keys.words.size()) continue;
        if (!hotkey_active(binding,c.ping_channel.feature.keys)) continue;
        rows[count++]={key.name,binding.mode==HotkeyMode::toggle ? u"[toggle]" : binding.mode==HotkeyMode::inverse_hold ? u"[inverse]" : u"[hold]"};
    }
    if (!count) return;
    const int x=12, y=std::max(40,size.y/3), width=190, height=25+count*19;
    q.outlined_rectangle({x,y,width,height,0xe61b1b1bu},0xff080808u,1);
    q.rectangle({x+1,y+1,width-2,2,0xff83b62cu});
    q.text(x+8,y+7,0xffffffffu,0,width-16,u"Hotkeys");
    for (int i=0;i<count;++i) {
        q.text(x+8,y+26+i*19,0xffdededeu,0,width-16,rows[i].name);
        q.text(x+width-8,y+26+i*19,0xffaaaaaau,0x80,0,rows[i].mode);
    }
}
void draw_extra_indicators(ui::RenderQueue& queue, void* local, std::int32_t& cursor,
                           const SimpleHudOwnersContext& context) {
    auto& sample=extra_indicator_state;
    if (field<std::uint8_t>(local, offset(0x43468e78,0x434684e4,0x9d920e35))) {
        sample.reset(); return;
    }
    auto* registry=window_settings.descriptors;
    if (!registry || !sample.valid) return;
    const auto config=[&](std::uint32_t hash, ConfigType type) -> ConfigDescriptor* {
        auto* link=find_config(*registry,hash);
        if (!link) return nullptr;
        auto* result=static_cast<ConfigDescriptor*>(link);
        return result->type==type ? result : nullptr;
    };
    const auto enabled=[&](std::uint32_t hash) {
        auto* d=config(hash,ConfigType::boolean);
        return d && static_cast<BooleanConfig*>(d)->value;
    };
    const auto integer=[&](std::uint32_t hash) {
        auto* d=config(hash,ConfigType::integer);
        return d ? static_cast<IntegerConfig*>(d)->value : 0;
    };
    const auto& input=context.ping_channel.feature.keys;
    const auto active=[&](std::uint32_t hash) {
        auto* d=config(hash,ConfigType::hotkey);
        if (!d) return false;
        const auto& b=static_cast<HotkeyConfig*>(d)->value.binding;
        if (b.mode!=HotkeyMode::always && b.mode!=HotkeyMode::toggle &&
            b.mode!=HotkeyMode::hold && b.mode!=HotkeyMode::inverse_hold) return false;
        if ((b.mode==HotkeyMode::hold || b.mode==HotkeyMode::inverse_hold) &&
            (b.packed>>2)/32>=input.words.size()) return false;
        return hotkey_active(b,input);
    };
    const auto high=window_settings.indicator_color ? *window_settings.indicator_color : 0xff3cc896u;
    const auto low=window_settings.indicator_low_color ? *window_settings.indicator_low_color : 0xff0000ffu;
    const auto mask=std::uint32_t(context.feature_indicators.value);
    if ((mask&1024u) && enabled(0x96C0EF29u) && integer(0x4D6D88C6u)!=0) {
        const auto fraction=std::clamp(sample.desync/57.f,0.f,1.f);
        esp::draw_indicator(context.scripts,queue,cursor,"FAKE",indicator_gradient(low,high,fraction),
                            context.indicator_layout,-1,(mask&4096u) ? fraction : -1.f);
    }
    if ((mask&2048u) && enabled(0xF9BBEC7Bu) && active(0x27D21BD4u)) {
        const auto limit=std::clamp(integer(0xF17FEF11u),1,15);
        const auto fraction=std::clamp(float(sample.choked[0])/float(limit),0.f,1.f);
        char text[80]{};
        if (mask&8192u) std::snprintf(text,sizeof text,"FL");
        else std::snprintf(text,sizeof text,"FL %d - %d - %d - %d - %d",sample.choked[0],sample.choked[1],sample.choked[2],sample.choked[3],sample.choked[4]);
        esp::draw_indicator(context.scripts,queue,cursor,text,indicator_gradient(low,high,fraction),
                            context.indicator_layout,-1,(mask&8192u) ? fraction : -1.f);
    }
}
void SIMPLE_HUD draw_ping(void*, ui::RenderQueue* queue, void* local, std::int32_t* cursor) {
    const auto& context = *process_context;
    draw_extra_windows(*queue, context);
    draw_extra_indicators(*queue, local, *cursor, context);
    if ((std::uint32_t(context.feature_indicators.value) & 128u) && window_settings.descriptors &&
        !field<std::uint8_t>(local, offset(0x43468e78, 0x434684e4, 0x9d920e35))) {
        auto* enabled=find_config(*window_settings.descriptors,0x8494FC0Du);
        auto* key=find_config(*window_settings.descriptors,0xAE772257u);
        if (enabled && key && static_cast<ConfigDescriptor*>(enabled)->type==ConfigType::boolean &&
            static_cast<ConfigDescriptor*>(key)->type==ConfigType::hotkey && static_cast<BooleanConfig*>(enabled)->value) {
            const auto& binding=static_cast<HotkeyConfig*>(key)->value.binding;
            if ((binding.mode==HotkeyMode::always || binding.mode==HotkeyMode::toggle ||
                ((binding.mode==HotkeyMode::hold || binding.mode==HotkeyMode::inverse_hold) &&
                 (binding.packed>>2)/32<context.ping_channel.feature.keys.words.size())) &&
                hotkey_active(binding,context.ping_channel.feature.keys))
                esp::draw_indicator(context.scripts,*queue,*cursor,"FAKE PEEK",0xC8FFFFFFu,context.indicator_layout,-1,-1.0f);
        }
    }

    if (!(std::uint32_t(context.feature_indicators.value) & 4u))
        return;
    if (field<std::uint8_t>(local, offset(0x43468e78, 0x434684e4, 0x9d920e35)))
        return;
    if (!context.ping_channel.feature.active())
        return;
    draw_ping_latency_indicator(*queue, context.scripts, context.ping_channel.feature, *cursor,
                                context.indicator_layout);
}
void SIMPLE_HUD draw_crosshair_owner(void* callback, ui::RenderQueue* queue, void* local,
                                     std::int32_t*) {
    const auto& context = *process_context;
    const auto* owner = reinterpret_cast<const CrosshairOwner*>(
        static_cast<const std::byte*>(callback) - offsetof(CrosshairOwner, render));
    const NativeCrosshairBindings bindings{context.entity_list, owner->style_c,
                                           owner->weapon_mode_10, context.offsets};
    draw_live_crosshair(*queue, context.overlays, bindings, local, context.suspended);
}
#undef SIMPLE_MEMBER
#undef SIMPLE_HUD
} //namespace

void bind_simple_hud_owners_context(const SimpleHudOwnersContext& context) {
    if (process_context && process_context != &context)
        throw std::logic_error("Simple HUD callbacks require one stable process context");
    process_context = &context;
}
void initialize_ping_hud_owner() { //whole4347DD87, including its failed-allocation RET
    if (auto* storage = allocate(ping_hud_native_owner_size))
        construct_ping_hud_owner(storage);
}
void initialize_crosshair_hud_owner() { //whole43486BF7, including its failed-allocation RET
    if (auto* storage = allocate(crosshair_hud_native_owner_size))
        construct_crosshair_hud_owner(storage);
}
void construct_ping_hud_owner(void* storage) { //4347DD96..4347DDBA
    auto* owner = ::new (storage) PingOwner;
    owner->vtable = nullptr;
    process_context->lifecycle.append(owner);
    owner->render.vtable = nullptr;
    register_hud_frame(process_context->hud, reinterpret_cast<HudFrameCallback*>(&owner->render));
    owner->render.vtable = ping_render.data();
    owner->vtable = ping_primary.data();
}
void construct_crosshair_hud_owner(void* storage) { //43486C06..43486C2A
    auto* owner = ::new (storage) CrosshairOwner;
    owner->vtable = nullptr;
    process_context->lifecycle.append(owner);
    register_hud_frame(process_context->hud, reinterpret_cast<HudFrameCallback*>(&owner->render));
    owner->style_c = nullptr;
    owner->vtable = crosshair_primary.data();
    owner->render.vtable = crosshair_render.data();
}
void destroy_simple_hud_owner(void* storage) {
    if (!storage)
        return;
    const auto memory = process_context->lifecycle.memory;
    const auto displacement = field<std::uint32_t>(storage, -8);
    memory.free(memory.process_heap, 0, static_cast<std::byte*>(storage) - 16 - displacement);
}
void reset_ping_hud_history(void*) {
    std::memset(&process_context->ping_channel.bindings.history, 0, 0x1830);
}
void bind_crosshair_hud_variables(void* storage) {
    auto& owner = *static_cast<CrosshairOwner*>(storage);
    owner.style_c = misc::find_reveal_ranks_command(process_context->cvar, 0xe95e1c63u);
    owner.weapon_mode_10 = misc::find_reveal_ranks_command(process_context->cvar, 0xb468ad35u);
}
} //namespace skeet::hud
