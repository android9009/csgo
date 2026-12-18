#pragma once
#include <cstdint>
#include <string_view>

namespace off
{
    // MyRust240 (Rust devblog 240, Unity 2019.4.22) — вычислено из
    // GameAssembly.dll + global-metadata.dat (rust/myrust/)
    inline constexpr std::string_view build = "240";

    // Il2CppClass: image+0x0, gc_desc+0x8, name+0x10, ... static_fields+0xB8
    // static_fields=0xB8 подтверждён сканом .text (340 хитов [reg+0xB8])
    inline constexpr std::uint64_t static_fields = 0xB8;
    inline constexpr std::uint64_t klass_name_ptr = 0x10;

    namespace klass
    {
        // RVAs usage-слотов metadataUsages (GameAssembly .bss); каждый подтверждён
        // строгим паттерном в .text: mov r64,[rip+var] -> mov r64,[r64+0xB8]
        inline constexpr std::uint64_t BaseNetworkable = 0x2FF92B0; // 47 хитов
        inline constexpr std::uint64_t LocalPlayer    = 0x2FFA950;  // 824 хита
        inline constexpr std::uint64_t MainCamera     = 0x2FFA3F8;  // 152 хита
        inline constexpr std::uint64_t TODSky         = 0x2FFB4A0;  // 7 хитов
        // TODO: класса ListComponentProjectile в мете240 НЕТ (проверено по всем
        // typeDef'ам) — найти holder списка снарядов (Projectile/BaseProjectile
        // statics либо обход через clientEntities) при рантайм-верификации
        inline constexpr std::uint64_t ListComponentProjectile = 0;
        inline constexpr std::uint64_t PlayerEyes     = 0x2FECC40;  // 11 хитов
        // вспомогательные (не обязательны для порта):
        // BasePlayer=0x2FF96F0 (36 хитов), Projectile=0x2FF0BC8 (9 хитов)
    }

    namespace net
    {
        // для240 обфускации сети НЕТ — gate/cipher не используются (bypass)
        inline constexpr std::uint64_t wrapper_gate    = 0x14;
        inline constexpr std::uint64_t wrapper_cipher  = 0x18;
        inline constexpr std::uint64_t buffer          = 0x10; // List<T>::items
        inline constexpr std::uint64_t count           = 0x18; // List<T>::size
    }

    namespace player
    {
        inline constexpr std::uint64_t model        = 0x4A8; // BasePlayer.playerModel
        inline constexpr std::uint64_t eyes         = 0x600; // BasePlayer.eyes
        inline constexpr std::uint64_t input        = 0x4C8; // BasePlayer.input
        inline constexpr std::uint64_t flags        = 0x5F8; // BasePlayer.playerFlags
        inline constexpr std::uint64_t display_name = 0x658; // BasePlayer._displayName (String*)
    }

    namespace player_flags
    {
        // константы C# enum PlayerFlags — стабильны между билдами
        inline constexpr std::uint64_t sleeping = 0x10;
        inline constexpr std::uint64_t wounded  = 0x40;
    }

    namespace entity
    {
        inline constexpr std::uint64_t model = 0x118;        // BaseEntity.model
        inline constexpr std::uint64_t position_lerp = 0x78; // BaseEntity.posLerp (Vector3)
    }

    namespace combat
    {
        inline constexpr std::uint64_t health     = 0x20C; // BaseCombatEntity._health
        inline constexpr std::uint64_t max_health = 0x210; // BaseCombatEntity._maxHealth
        inline constexpr std::uint64_t lifestate  = 0x204; // BaseCombatEntity.lifestate
    }

    namespace pmodel
    {
        // PlayerModel.pos (метадата); одиночный кандидат — поле из метадаты
        inline constexpr std::uint64_t position_candidates[] = { 0x1D8 };
    }

    namespace prefab
    {
        // не используется в src — оставлено для совместимости
        inline constexpr std::uint64_t name        = 0x28;
    }

    namespace model
    {
        inline constexpr std::uint64_t bone_transforms = 0x48; // Model.boneTransforms
        inline constexpr std::uint64_t bone_arr_count  = 0x18; // List.size
        inline constexpr std::uint64_t bone_arr_data   = 0x20; // List.items (data-часть)
        // v24 может оказаться count@0x10/items@0x18 — рантайм-верификация
    }

    namespace bone
    {
        // индексы в массиве костей префаба — VERIFY рантайм (скелет игрока)
        inline constexpr int head   = 0x35;
        inline constexpr int pelvis = 0x00;
    }

    namespace camera
    {
        // MainCamera statics: mainCamera+0x0 (Camera*)
        inline constexpr std::uint64_t camera_object   = 0x0;
        // Unity Object.m_CachedPtr (подтверждено метадатой: Object.m_CachedPtr=0x10)
        inline constexpr std::uint64_t native_peer     = 0x10;
        // нативные смещения Unity Camera (Unity 2019.4) — VERIFY рантайм:
        // view/proj-матрица и позиция читаются с native-объекта
        inline constexpr std::uint64_t view_projection = 0x2FC;
        inline constexpr std::uint64_t position        = 0x444;
        inline constexpr std::uint64_t field_of_view   = 0x170;
    }

    namespace input
    {
        // PlayerInput.bodyAngles (Vector3): x=pitch, y=yaw
        // запасной кандидат при верификации: headAngles@0x58/0x5C
        inline constexpr std::uint64_t pitch = 0x3C;
        inline constexpr std::uint64_t yaw   = 0x40;
    }

    namespace str
    {
        // Il2CppString: len@0x10, chars@0x14 (UTF-16) — совпадает с base
        inline constexpr std::uint64_t length = 0x10;
        inline constexpr std::uint64_t chars  = 0x14;
    }

    namespace projectile
    {
        inline constexpr std::uint64_t thickness = 0x2C; // Projectile.thickness
    }

    namespace projectiles
    {
        // слот в statics holder-а списка (см. klass::ListComponentProjectile TODO)
        inline constexpr std::uint64_t instance_list = 0x8;
        // структура List<T> (стабильна): items@0x10, size@0x18, data-корпус@0x20
        inline constexpr std::uint64_t list_items    = 0x10;
        inline constexpr std::uint64_t list_count    = 0x18;
        inline constexpr std::uint64_t array_data    = 0x20;
    }

    inline constexpr wchar_t process_name[] = L"RustClient.exe";
}

