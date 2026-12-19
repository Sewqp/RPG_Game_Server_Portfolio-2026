#include "Room.h"
#include <objbase.h>
#include <stdexcept>
#pragma comment(lib, "ole32.lib")

Room::Room(uint64_t roomId,uint32_t mapId) : id(roomId), map(mapId) {
    // DB 지급 키는 프로세스 재기동으로 재사용될 수 있는 룸 번호와 별개다.
    GUID key{};
    if (FAILED(CoCreateGuid(&key))) throw std::runtime_error("run id allocation");
    static constexpr char hex[]="0123456789abcdef";
    auto bytes=reinterpret_cast<const unsigned char*>(&key);
    for (size_t i=0;i<sizeof(key);++i) {
        run+=hex[bytes[i]>>4];
        run+=hex[bytes[i]&15];
    }
}

PKT_DungeonResult Room::View(uint64_t session, DungeonCode result) const {
    auto it=members.find(session);
    const uint32_t next=it==members.end()?0:it->second.nextAttack;
    const bool paid=phase==DungeonPhase::Clear && next>0;
    return {{sizeof(PKT_DungeonResult), PacketID::DUNGEON_RESULT},result,phase,
        static_cast<uint16_t>(members.size()),map,id,revision,hp,next,paid ? REWARD : 0U};
}

void Room::Strike(uint64_t session) {
    ++members.at(session).nextAttack;
    if(phase==DungeonPhase::Lobby) phase=DungeonPhase::Guard;
    ++revision;
    hp-=DAMAGE;
    if(!hp) {
        phase=DungeonPhase::Boss;
        hp=30;
    }
}
