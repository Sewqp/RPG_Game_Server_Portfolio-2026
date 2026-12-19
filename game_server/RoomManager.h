#pragma once
#include "Room.h"
#include "Session.h"
#include <memory>
#include <mutex>
#include <unordered_map>
#include <set>

class RoomManager {
    using Ptr=std::shared_ptr<Room>;
    // 모든 색인은 한 임계 구역에서 바꾼다. DB와 소켓 호출은 잠금 밖에서 실행한다.
    mutable std::mutex mutex_;
    uint64_t next_=0;
    std::unordered_map<uint64_t,Ptr> rooms_;
    std::unordered_map<uint32_t,std::set<uint64_t>> vacancies_;
    std::unordered_map<uint64_t,uint64_t> bySession_, byCharacter_;
    RoomManager()=default;
    void RemoveVacancy(const Room&);
    void Drop(uint64_t session, Room&);
public:
    static RoomManager& GetInstance();
    PKT_DungeonResult Enter(Session&,uint64_t user,uint64_t character,uint32_t map);
    PKT_DungeonResult Leave(uint64_t session,uint64_t character,uint32_t map,uint64_t room);
    PKT_DungeonResult Act(uint64_t session,uint64_t room,uint32_t sequence,bool strike);
    void Disconnect(Session&);
    size_t Count() const;
};
