#pragma once
#include "Packet.h"
#include <unordered_map>
#include <string>
#include <vector>

// RoomManager serializes membership, phase and revision. No sockets are owned here.
class Room {
    friend class RoomManager;
    struct Member { uint64_t user, character; uint32_t nextAttack = 0; };
    uint64_t id;
    uint32_t map;
    std::string run;
    std::unordered_map<uint64_t, Member> members;
    DungeonPhase phase = DungeonPhase::Lobby;
    uint32_t revision = 0;
    uint32_t hp = 20;
    // 마지막 유효 공격 때 한 번만 확정. 저장 재시도 중 퇴장해도 원래 명단을 쓴다.
    uint64_t finisher = 0;
    std::vector<std::pair<uint64_t,uint64_t>> payout;

    PKT_DungeonResult View(uint64_t session, DungeonCode result) const;
    void Strike(uint64_t session);
public:
    static constexpr int MAX_PLAYERS = 4;
    static constexpr uint32_t DAMAGE = 10;
    static constexpr uint32_t REWARD = 100;
    Room(uint64_t roomId, uint32_t mapId);
};
