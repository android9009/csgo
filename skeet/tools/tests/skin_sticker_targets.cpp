#include "skeet/skins/native_inventory.hpp"
#include <array>
#include <cassert>
#include <cstring>
#include <utility>
using namespace skeet;
using namespace skeet::skins;
static StickerTargets published;
namespace skeet::skins {
void StickerRuntime::update(StickerTargets targets) { published = std::move(targets); }
StickerRuntime::~StickerRuntime() = default;
void WeaponRefresh::invalidate_weapon_models() {}
float WeaponRefresh::current_time() const { return 0; }
void WeaponRefresh::schedule_full_update(float) {}
int WeaponRefresh::agent_team() const { return 2; }
}
struct Random : CounterRandom { int random_integer(int, int) override { return 1; } };
struct Fake { void** table; };
alignas(void*) static std::array<std::byte, 4096> local, weapon, other;
static void* resolve(void*, std::uint32_t handle) {
    return handle == 10 ? weapon.data() : handle == 11 ? other.data() : nullptr;
}
static bool is_weapon(void*) { return true; }
static int local_index(void*) { return 1; }
static bool player_info(void*, int, void* out) {
    const std::uint32_t id[]{123,456}; std::memcpy(static_cast<std::byte*>(out)+8,id,8); return true;
}
template<class T> void put(std::byte* p, int offset, T v) { std::memcpy(p+offset,&v,sizeof(v)); }
int main() {
    std::array<void*, 167> weapon_vtable{}; weapon_vtable[166]=reinterpret_cast<void*>(&is_weapon);
    auto* vtable = weapon_vtable.data(); put(weapon.data(),0,vtable); put(other.data(),0,vtable);
    std::array<void*, 13> engine_vtable{}; engine_vtable[12]=reinterpret_cast<void*>(&local_index); engine_vtable[8]=reinterpret_cast<void*>(&player_info);
    std::array<void*, 5> entity_vtable{}; entity_vtable[4]=reinterpret_cast<void*>(&resolve);
    Fake engine{engine_vtable.data()}, entities{entity_vtable.data()};
    void *ep=&engine, *rp=&entities, *null=nullptr;
    const std::byte* rows=nullptr; const int* counters=nullptr;
    engine::NativeOffsetGlobals offsets; std::array<std::uint32_t, 9> keys{}; int k=0;
    auto bind=[&](unsigned ptr,unsigned mask,unsigned key,unsigned value) {
        offsets.pointers[ptr]=&keys[k++]; offsets.keys[mask]=key^value;
    };
    bind(0x43468E78,0x434684E4,0x9D920E35,0x100);
    bind(0x434688B0,0x4346A518,0x8B5586F6,0x104);
    bind(0x434685D4,0x43467AF4,0xFC3297F7,0x200);
    bind(0x43467150,0x43469220,0x587376B7,0x400);
    bind(0x4346908C,0x43468BA0,0x5C9F0FBB,0x5ea);
    bind(0x43469248,0x4346798C,0x3C1D8AA6,0x700);
    bind(0x43468390,0x434683E4,0xA1493792,0x704);
    bind(0x43468E5C,0x43469334,0x05FB21BA,0x708);
    bind(0x4346A868,0x43468998,0x4A3412EC,0x70c);
    put(local.data(),0x104,2); for (int i=0;i<64;i++) put(local.data(),0x200+i*4,0xffffffffu);
    put(local.data(),0x200,10u); put(local.data(),0x204,11u);
    for (auto* item : {weapon.data(),other.data()}) {
        put(item,0x5ea,std::uint16_t(7)); put(item,0x700,123u); put(item,0x704,456u);
    }
    put(other.data(),0x700,999u); put(other.data(),0x70c,1u);
    ConfigLink registry{}; ConfigValue<BrowserDecals> decals{};
    decals.hash=browser_decals_hash; decals.type=ConfigType::integer_array; decals.serialized_size=sizeof(decals.value);
    append_config_link(registry,decals); assert(set_browser_decal(decals.value,7,44,0,1234));
    WeaponSkinsConfig settings{}; settings.value[7]={1,0,0,100,0,44};
    std::uint8_t full=0,hud=0; float time=0, hud_at=0; const float* time_ptr=&time;
    RefreshBindings::FindHudElement find_hud=nullptr;
    WeaponRefresh refresh({full,time_ptr,hud_at,hud},{ep,rp,0,0,null,null,find_hud,null});
    Random random; NativeInventoryRuntime runtime(settings,{ep,rp,rows,counters,offsets,&registry},random,refresh);
    runtime.prepare_stickers(local.data());
    assert(published.size()==1 && published.at(weapon.data()+0x40c)[0]==1234);
    // Non-weapon delta / empty packet cannot clear the local weapon targets.
    runtime.process(local.data(),0); assert(published.size()==1);
    put(local.data(),0x200,0xffffffffu); runtime.prepare_stickers(local.data()); assert(published.empty());
    put(local.data(),0x200,10u); settings.value[7].enabled=0;
    runtime.prepare_stickers(local.data()); assert(published.empty());
    settings.value[7].enabled=1; runtime.prepare_stickers(nullptr); assert(published.empty());
}
