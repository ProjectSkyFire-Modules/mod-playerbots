/*
* This file is part of Project SkyFire https://www.projectskyfire.org.
* See LICENSE.md file for Copyright information
*/
#ifndef PLAYERBOT_LOOT_SELECTION_H
#define PLAYERBOT_LOOT_SELECTION_H

#include <cstdint>

namespace PlayerbotLoot
{
    template <class Item>
    bool IsTakeableSlot(Item const* item, bool questSlot)
    {
        // Quest loot uses is_blocked for visibility accounting, rather than a pending roll.
        return item && (questSlot || !item->is_blocked);
    }

    template <class Player, class Loot, class CanStore>
    bool HasStorableLoot(Player* player, Loot* loot, CanStore canStore)
    {
        if (!player || !loot || loot->isLooted())
            return false;
        if (loot->gold)
            return true;

        std::uint32_t const slots = loot->GetMaxSlotInLootFor(player);
        for (std::uint32_t slot = 0; slot < slots; ++slot)
        {
            // This resolves the player's own quest/FFA copy and skips copies already taken.
            auto* item = loot->LootItemInSlot(slot, player);
            if (!IsTakeableSlot(item, slot >= loot->items.size()) ||
                (item->needs_quest && !item->AllowedForPlayer(player)))
                continue;
            if (canStore(player, item->itemid, item->count))
                return true;
        }
        return false;
    }
}
#endif
