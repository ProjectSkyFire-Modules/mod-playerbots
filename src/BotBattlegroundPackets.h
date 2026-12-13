/* This file is part of Project SkyFire. See LICENSE.md. */
#ifndef SF_BOT_BATTLEGROUND_PACKETS_H
#define SF_BOT_BATTLEGROUND_PACKETS_H
#include "ByteBuffer.h"
namespace BotBattlegroundPackets
{
    inline void AreaTrigger(ByteBuffer& packet,uint32 trigger)
    {
        packet<<trigger;packet.WriteBit(false);packet.WriteBit(true);packet.FlushBits();
    }
    inline void Join(ByteBuffer& packet, uint32 type)
    {
        ObjectGuid guid(type);
        packet << uint32(0) << uint32(0); // No blacklist overrides.
        packet.WriteGuidMask(guid,1,7,0,3);
        packet.WriteBit(false); // Solo queue, never alter a human's group.
        packet.WriteGuidMask(guid,4);
        packet.WriteBit(true); // No role-mask field.
        packet.WriteGuidMask(guid,6,2,5);
        packet.FlushBits();
        packet.WriteGuidBytes(guid,7,2,4,5,0,6,3,1);
    }
    inline void Port(ByteBuffer& packet, uint32 slot, bool accept)
    {
        ObjectGuid guid(0);
        packet.WriteBit(accept);packet.FlushBits();
        packet << slot << uint32(0) << uint32(0);
        packet.WriteGuidMask(guid,6,4,2,5,0,1,7,3);packet.FlushBits();
        packet.WriteGuidBytes(guid,2,5,3,0,7,4,6,1);
    }
}
#endif
