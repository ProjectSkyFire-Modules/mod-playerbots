/*
* This file is part of Project SkyFire https://www.projectskyfire.org.
* See LICENSE.md file for Copyright information
*/
#include "../src/BotLootSelection.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

struct Player
{
    bool needsQuest = true;
    bool bagSpace = true;
};
struct Item
{
    bool is_blocked;
    bool needs_quest;
    std::uint32_t itemid;
    std::uint32_t count;
    bool AllowedForPlayer(Player const* player) const { return player->needsQuest; }
};
// Supply the core slot API, including null slots for loot already taken by this player.
struct Loot
{
    std::uint32_t gold = 0;
    bool emptied = false;
    std::vector<int> items;
    std::vector<Item*> slots;
    bool isLooted() const { return emptied; }
    std::uint32_t GetMaxSlotInLootFor(Player*) const { return std::uint32_t(slots.size()); }
    Item* LootItemInSlot(std::uint32_t slot, Player*) { return slots.at(slot); }
};

int main()
{
    Player bot;
    auto fits = [](Player* player, std::uint32_t, std::uint32_t) { return player->bagSpace; };
    Item quest{true, true, 60989, 1};
    Item rolled{true, false, 100, 1};
    Item ordinary{false, false, 101, 1};
    Loot corpse;
    corpse.items.resize(1);
    corpse.slots = {nullptr, &quest};
    // The leader emptied ordinary loot; the bot still has its own quest drop.
    assert(PlayerbotLoot::HasStorableLoot(&bot, &corpse, fits));
    assert(PlayerbotLoot::IsTakeableSlot(&quest, true));
    assert(!PlayerbotLoot::IsTakeableSlot(&rolled, false));
    assert(quest.is_blocked && corpse.slots[1] == &quest); // selection does not consume loot

    // A completed/abandoned quest and full bags must not cause repeated corpse visits.
    bot.needsQuest = false;
    assert(!PlayerbotLoot::HasStorableLoot(&bot, &corpse, fits));
    bot.needsQuest = true;
    bot.bagSpace = false;
    assert(!PlayerbotLoot::HasStorableLoot(&bot, &corpse, fits));
    bot.bagSpace = true;

    // Taking the bot's personal copy must stop selecting that corpse.
    corpse.slots[1] = nullptr;
    assert(!PlayerbotLoot::HasStorableLoot(&bot, &corpse, fits));
    corpse.slots = {&rolled};
    assert(!PlayerbotLoot::HasStorableLoot(&bot, &corpse, fits));
    corpse.slots = {&ordinary};
    assert(PlayerbotLoot::HasStorableLoot(&bot, &corpse, fits));
    corpse.slots = {nullptr};
    corpse.gold = 1;
    assert(PlayerbotLoot::HasStorableLoot(&bot, &corpse, fits));
    corpse.emptied = true;
    assert(!PlayerbotLoot::HasStorableLoot(&bot, &corpse, fits));
    assert(!PlayerbotLoot::HasStorableLoot(static_cast<Player*>(nullptr), &corpse, fits));
    assert(!PlayerbotLoot::HasStorableLoot(&bot, static_cast<Loot*>(nullptr), fits));
    std::puts("Bot loot selection regression tests passed.");
}
