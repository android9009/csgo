#pragma once
#include <cstdint>
#include <string_view>

namespace off
{
    inline constexpr std::string_view build = "26898638";

    inline constexpr std::uint64_t static_fields = 0xB8;
    inline constexpr std::uint64_t klass_name_ptr = 0x10;

    namespace klass
    {
        inline constexpr std::uint64_t BaseNetworkable = 0xEF94440;
        inline constexpr std::uint64_t LocalPlayer    = 0xEF7D180; 
        inline constexpr std::uint64_t MainCamera     = 0xEEECF60;
        inline constexpr std::uint64_t TODSky         = 0xEFB27E8; 
        inline constexpr std::uint64_t ListComponentProjectile = 0xF146248;
        inline constexpr std::uint64_t PlayerEyes     = 0xEF148E0;
    }

    namespace net
    {

        inline constexpr std::uint64_t wrapper_gate    = 0x14; 
        inline constexpr std::uint64_t wrapper_cipher  = 0x18;
        inline constexpr std::uint64_t buffer          = 0x10;
        inline constexpr std::uint64_t count           = 0x18;
    }

    namespace player
    {
        inline constexpr std::uint64_t model        = 0x4E0;
        inline constexpr std::uint64_t eyes         = 0x5E0;
        inline constexpr std::uint64_t input        = 0x7D0;
        inline constexpr std::uint64_t flags        = 0x6F8;
        inline constexpr std::uint64_t display_name = 0x328;
    }

    namespace player_flags
    {
        inline constexpr std::uint64_t sleeping = 0x10;
        inline constexpr std::uint64_t wounded  = 0x40;
    }

    namespace entity
    {
        inline constexpr std::uint64_t model = 0x1C0;
        inline constexpr std::uint64_t position_lerp = 0x150;
    }

    namespace combat
    {
        inline constexpr std::uint64_t health     = 0x2BC;  
        inline constexpr std::uint64_t max_health = 0x2C0;
        inline constexpr std::uint64_t lifestate  = 0x2B0;  
    }

    namespace pmodel
    {
        inline constexpr std::uint64_t position_candidates[] = { 0x1F8, 0x204, 0x210, 0x24C, 0x4C8 };
    }

    namespace prefab
    {
        inline constexpr std::uint64_t name        = 0x28;
    }

    namespace model
    {
        inline constexpr std::uint64_t bone_transforms = 0x50;
        inline constexpr std::uint64_t bone_arr_count  = 0x18;
        inline constexpr std::uint64_t bone_arr_data   = 0x20;
    }

    namespace bone
    {
        inline constexpr int head   = 0x35;
        inline constexpr int pelvis = 0x00;
    }

    namespace camera
    {
        inline constexpr std::uint64_t camera_object   = 0x78; 
        inline constexpr std::uint64_t native_peer     = 0x10;
        inline constexpr std::uint64_t view_projection = 0x2FC;
        inline constexpr std::uint64_t position        = 0x444;
        inline constexpr std::uint64_t field_of_view   = 0x170;
    }

    namespace input
    {
        inline constexpr std::uint64_t pitch = 0x44;
        inline constexpr std::uint64_t yaw   = 0x48;
    }

    namespace str
    {
        inline constexpr std::uint64_t length = 0x10;
        inline constexpr std::uint64_t chars  = 0x14;
    }

    namespace projectile
    {
        inline constexpr std::uint64_t thickness = 0x3C;
    }

    namespace projectiles
    {
        inline constexpr std::uint64_t instance_list = 0x8;
        inline constexpr std::uint64_t list_items    = 0x10;
        inline constexpr std::uint64_t list_count    = 0x18;
        inline constexpr std::uint64_t array_data    = 0x20;
    }

    inline constexpr wchar_t process_name[] = L"RustClient.exe";
}


