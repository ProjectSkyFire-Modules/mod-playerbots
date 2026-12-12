/*
 * This file is part of Project SkyFire https://www.projectskyfire.org.
 * See LICENSE.md file for Copyright information
 */
#ifndef SKYFIRE_BOT_TRAVEL_POLICY_H
#define SKYFIRE_BOT_TRAVEL_POLICY_H
namespace BotTravel
{
    inline bool Arrived(float dx, float dy, float dz, float tolerance)
    {
        return dx*dx+dy*dy+dz*dz <= tolerance*tolerance;
    }
}
#endif
