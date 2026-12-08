#pragma once
#include "skeet/config.hpp"
#include "skeet/skins/browser_inventory.hpp"
#include "skeet/skins/browser_counters.hpp"
#include <algorithm>
#include <array>
#include <optional>
namespace skeet::skins {
// Independent attributes for the same shared inventory item, without changing
// the serialized 20-byte BrowserItem or the legacy team-loadout descriptor.
struct BrowserTeamAttributes {
    std::int32_t definition=0, paint=0, team=0, quality=100, seed=0, stattrak=0, counter=0;
};
using BrowserTeamAttributeList=std::array<BrowserTeamAttributes,256>;
inline constexpr std::uint32_t browser_team_attributes_hash=0x72F78025u;
inline std::optional<std::size_t> find_team_attributes(const BrowserTeamAttributeList& list, int definition, int paint, int team) noexcept {
    if (definition<=0 || paint<0 || (team!=2 && team!=3)) return {};
    for (std::size_t i=0;i<list.size();++i)
        if (list[i].definition==definition && list[i].paint==paint && list[i].team==team) return i;
    return {};
}
inline bool set_team_attributes(BrowserTeamAttributeList& list, const BrowserItem& item, int team, int counter) noexcept {
    if (item.definition<=0 || item.paint<0 || (team!=2 && team!=3)) return false;
    auto index=find_team_attributes(list,item.definition,item.paint,team);
    if (!index) for (std::size_t i=0;i<list.size();++i) if (list[i].definition==0) { index=i; break; }
    if (!index) return false;
    list[*index]={item.definition,item.paint,team,std::clamp(item.quality,0,100),std::clamp(item.seed,0,1000),
                  item.stattrak!=0,std::clamp(counter,0,browser_stattrak_max)};
    return true;
}
// Stage both records before publishing, so a full list cannot leave a half edit.
inline bool set_team_attributes_sides(BrowserTeamAttributeList& list, const BrowserItem& item,
                                      int team, int counter, bool both) noexcept {
    auto next = list;
    if (!set_team_attributes(next, item, team, counter)) return false;
    if (both && !set_team_attributes(next, item, team == 2 ? 3 : 2, counter)) return false;
    list = next;
    return true;
}
inline void remove_team_attributes(BrowserTeamAttributeList& list, int definition, int paint) noexcept {
    for (auto& record:list) if (record.definition==definition && record.paint==paint) record={};
}
inline const BrowserTeamAttributeList* find_team_attributes_config(ConfigLink* registry) noexcept {
    if (!registry) return nullptr;
    auto* link=find_config(*registry,browser_team_attributes_hash);
    if (!link) return nullptr;
    auto* d=static_cast<ConfigDescriptor*>(link);
    if (d->type!=ConfigType::integer_array || d->serialized_size!=sizeof(BrowserTeamAttributeList)) return nullptr;
    return &static_cast<ConfigValue<BrowserTeamAttributeList>*>(d)->value;
}
}
