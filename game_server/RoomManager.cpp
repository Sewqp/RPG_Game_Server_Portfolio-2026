#include "RoomManager.h"
#include "DBManager.h"
#include <algorithm>

RoomManager& RoomManager::GetInstance(){
    static RoomManager manager;
    return manager;
}

size_t RoomManager::Count() const {
    std::lock_guard lock(mutex_);
    return rooms_.size();
}

void RoomManager::RemoveVacancy(const Room& room){
    auto v=vacancies_.find(room.map);
    if(v==vacancies_.end()) return;
    v->second.erase(room.id);
    if(v->second.empty()) vacancies_.erase(v);
}

PKT_DungeonResult RoomManager::Enter(Session& s,uint64_t user,uint64_t character,uint32_t map) {
    std::lock_guard lock(mutex_);
    if(s.m_dungeonClosed || !map || !user || !character) return DungeonError(DungeonCode::Denied);
    const auto sid=s.GetId();
    auto it=bySession_.find(sid);
    if(it!=bySession_.end()){
        const Room& room=*rooms_.at(it->second);
        if(room.map!=map || room.members.at(sid).character!=character)
            return DungeonError(DungeonCode::Occupied);
        return room.View(sid,DungeonCode::Ok);
    }
    if(byCharacter_.contains(character)) return DungeonError(DungeonCode::Occupied);
    auto& available=vacancies_[map];
    if(available.empty()){
        auto id=++next_;
        rooms_.emplace(id,std::make_shared<Room>(id,map));
        available.insert(id);
    }
    Room& room=*rooms_.at(*available.begin());
    room.members.emplace(sid,Room::Member{user,character});
    bySession_.emplace(sid,room.id);
    byCharacter_.emplace(character,sid);
    if(room.members.size()==Room::MAX_PLAYERS) RemoveVacancy(room);
    return room.View(sid,DungeonCode::Ok);
}

void RoomManager::Drop(uint64_t sid,Room& room) {
    byCharacter_.erase(room.members.at(sid).character);
    room.members.erase(sid);
    bySession_.erase(sid);
    if(room.members.empty()){
        RemoveVacancy(room);
        const auto id=room.id;
        rooms_.erase(id);
    } else if(room.phase==DungeonPhase::Lobby) vacancies_[room.map].insert(room.id);
}

PKT_DungeonResult RoomManager::Leave(uint64_t sid,uint64_t character,uint32_t map,uint64_t id){
    std::lock_guard lock(mutex_);
    auto it=bySession_.find(sid);
    if(it==bySession_.end() || it->second!=id) return DungeonError(DungeonCode::NotMember);
    Room& r=*rooms_.at(it->second);
    if(r.map!=map || r.members.at(sid).character!=character) return DungeonError(DungeonCode::Denied);
    auto result=r.View(sid,DungeonCode::Left);
    --result.players;
    Drop(sid,r);
    return result;
}

void RoomManager::Disconnect(Session& s){
    std::lock_guard lock(mutex_);
    s.m_dungeonClosed=true;
    const auto it=bySession_.find(s.GetId());
    if(it!=bySession_.end()) Drop(s.GetId(),*rooms_.at(it->second));
}

PKT_DungeonResult RoomManager::Act(uint64_t sid,uint64_t id,uint32_t sequence,bool strike) {
    std::unique_lock lock(mutex_);
    auto it=bySession_.find(sid);
    if(it==bySession_.end() || id!=it->second) return DungeonError(DungeonCode::NotMember);
    auto r=rooms_.at(id);
    if(!strike || r->phase==DungeonPhase::Clear) return r->View(sid,DungeonCode::Ok);
    if(r->phase==DungeonPhase::Settling) return r->View(sid,DungeonCode::Busy);
    if(sequence!=r->members.at(sid).nextAttack) return r->View(sid,DungeonCode::Stale);
    if(r->phase==DungeonPhase::Lobby) RemoveVacancy(*r);
    if(r->phase!=DungeonPhase::Boss || r->hp>Room::DAMAGE){
        r->Strike(sid);
        return r->View(sid,DungeonCode::Ok);
    }

    // 마지막 타격 시점의 참여 명단을 고정한다. 저장 중 다른 방은 계속 진행할 수 있다.
    if(r->payout.empty()){
        std::vector<std::pair<uint64_t,uint64_t>> party;
        for(const auto& [key,m]:r->members)
            if(key==sid || m.nextAttack>0) party.emplace_back(m.character,m.user);
        std::sort(party.begin(),party.end());
        r->payout=std::move(party);
        r->finisher=sid;
    }
    r->phase=DungeonPhase::Settling;
    lock.unlock();
    bool ok=false;
    try { ok=DBManager::GetInstance().GrantDungeon(r->run,r->map,r->payout,Room::REWARD); }
    catch (...) { ok=false; }
    lock.lock();
    if(!ok){
        r->phase=DungeonPhase::Boss;
        return r->View(sid,DungeonCode::Retry);
    }
    if(auto member=r->members.find(r->finisher);member!=r->members.end())
        ++member->second.nextAttack;
    r->phase=DungeonPhase::Clear;
    ++r->revision;
    r->hp=0;
    return r->View(sid,DungeonCode::Ok);
}
