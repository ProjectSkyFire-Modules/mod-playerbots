/* This file is part of Project SkyFire. See LICENSE.md. */
#ifndef SF_BOT_BATTLEGROUND_OBJECTIVES_H
#define SF_BOT_BATTLEGROUND_OBJECTIVES_H
#include "BotBattlegroundTactics.h"
class Player;
namespace BotBattlegroundObjectives
{
    // Called only after the world-thread map-update barrier. Map AIs consume
    // the resulting immutable snapshot; flag/score mutations happen here.
    BotBattlegroundTactics::Plan Build(Player* bot);
    bool Interact(Player* bot,BotBattlegroundTactics::Plan const& plan);
}
#endif
