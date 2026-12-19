#include "PacketHandler.h"
#include "AsyncLogger.h"
#include "DBManager.h"
#include "RedisManager.h"
#include "RoomManager.h"
#include <cstring>

PacketHandler& PacketHandler::GetInstance() {
    static PacketHandler instance;
    return instance;
}

void PacketHandler::Handle(std::shared_ptr<Session> session, char* data, size_t size) {
    if (size < sizeof(PacketHeader)) {
        AsyncLogger::GetInstance().LogError(
            "패킷 크기 오류. Size: " + std::to_string(size));
        return;
    }

    PacketHeader header{};
    memcpy(&header, data, sizeof(header));
    if (!session || header.size != size) return;
    switch (header.id) {
    case PacketID::CHARACTER_STAT_INFO: {
        // 1003은 서버 응답 전용. 클라이언트가 보낸 스탯은 저장하지 않는다.
        PacketHeader denied{sizeof(PacketHeader), PacketID::STAT_DENIED};
        session->PostSend(reinterpret_cast<char*>(&denied), sizeof(denied));
        return;
    }
    case PacketID::STAT_QUERY: {
        if (size!=sizeof(PKT_StatQuery)) return;
        PKT_StatQuery request{};
        memcpy(&request, data, sizeof(request));
        OnStatQuery(session,request);
        return;
    }
    case PacketID::ADVENTURE_INFO:
        if (size == sizeof(PKT_Adventure))
            OnAdventureInfo(session, reinterpret_cast<PKT_Adventure*>(data));
        break;
    case PacketID::GUILD_INFO:
        if (size == sizeof(PKT_Guild))
            OnGuildInfo(session, reinterpret_cast<PKT_Guild*>(data));
        break;
    case PacketID::CHARACTER_INFO:
        if (size == sizeof(PKT_Character))
            OnCharacterInfo(session, reinterpret_cast<PKT_Character*>(data));
        break;
    case PacketID::ITEM_DICTIONARY_INFO:
        if (size == sizeof(PKT_ItemDictionary))
            OnItemDictionary(session, reinterpret_cast<PKT_ItemDictionary*>(data));
        break;
    case PacketID::ITEM_INSTANCE_INFO:
        if (size == sizeof(PKT_ItemInstance))
            OnItemInstance(session, reinterpret_cast<PKT_ItemInstance*>(data));
        break;
    case PacketID::INVENTORY_INFO:
        if (size == sizeof(PKT_Inventory))
            OnInventory(session, reinterpret_cast<PKT_Inventory*>(data));
        break;
    case PacketID::AUCTION_INFO:
        if (size == sizeof(PKT_Auction))
            OnAuction(session, reinterpret_cast<PKT_Auction*>(data));
        break;
    case PacketID::ENTER_ROOM:
    case PacketID::LEAVE_ROOM:
    case PacketID::DUNGEON_STATE:
    case PacketID::DUNGEON_HIT:
        OnDungeon(session,header.id,data,size);
        break;
    default:
        AsyncLogger::GetInstance().LogError(
            "알 수 없는 PacketID: " + std::to_string(static_cast<uint16_t>(header.id)));
    }
}

void PacketHandler::OnAdventureInfo(std::shared_ptr<Session> session, PKT_Adventure* packet) {
    AsyncLogger::GetInstance().Log(
        "ADVENTURE_INFO 수신. adventure_id=" + std::to_string(packet->adventure_id) +
        " name=" + std::string(packet->adventure_name, strnlen(packet->adventure_name, sizeof(packet->adventure_name))));
}

void PacketHandler::OnGuildInfo(std::shared_ptr<Session> session, PKT_Guild* packet) {
    AsyncLogger::GetInstance().Log(
        "GUILD_INFO 수신. guild_id=" + std::to_string(packet->guild_id) +
        " name=" + std::string(packet->guild_name, strnlen(packet->guild_name, sizeof(packet->guild_name))));
}

void PacketHandler::OnCharacterInfo(std::shared_ptr<Session> session, PKT_Character* packet) {
    AsyncLogger::GetInstance().Log(
        "CHARACTER_INFO 수신. character_id=" + std::to_string(packet->character_id) +
        " nickname=" + std::string(packet->nickname, strnlen(packet->nickname, sizeof(packet->nickname))));

    if (!DBManager::GetInstance().InsertCharacter(*packet)) {
        AsyncLogger::GetInstance().LogError(
            "CHARACTER_INFO DB 저장 실패. character_id=" + std::to_string(packet->character_id));
    }
}

void PacketHandler::OnStatQuery(std::shared_ptr<Session> session, const PKT_StatQuery& q) {
    auto deny = [&] {
        PacketHeader result{sizeof(PacketHeader), PacketID::STAT_DENIED};
        session->PostSend(reinterpret_cast<char*>(&result), sizeof(result));
    };
    auto& cache=RedisManager::GetInstance();
    const uint64_t id=q.character_id;
    uint64_t user=session->m_statUser;
    std::string fingerprint=session->m_loginFingerprint;
    if (!id) return deny();
    if (!user) {
        if (!cache.ConsumeStatTicket(q.ticket,id,user,fingerprint)) return deny();
    } else {
        if (session->m_statCharacter!=id) return deny();
        for (auto b:q.ticket) if (b) return deny();
    }
    PKT_CharacterStat result{};
    if (!DBManager::GetInstance().LoadOwnedStat(user,id,result) ||
        !cache.ReadCurrentStat(user,fingerprint,id,result)) return deny();
    session->m_statUser=user;
    session->m_statCharacter=id;
    session->m_loginFingerprint=fingerprint;
    result.header={sizeof(result),PacketID::CHARACTER_STAT_INFO};
    session->PostSend(reinterpret_cast<char*>(&result),sizeof(result));
}

void PacketHandler::OnItemDictionary(std::shared_ptr<Session> session, PKT_ItemDictionary* packet) {
    AsyncLogger::GetInstance().Log(
        "ITEM_DICTIONARY_INFO 수신. item_dict_id=" + std::to_string(packet->item_dict_id) +
        " name=" + std::string(packet->item_name, strnlen(packet->item_name, sizeof(packet->item_name))));
}

void PacketHandler::OnItemInstance(std::shared_ptr<Session> session, PKT_ItemInstance* packet) {
    AsyncLogger::GetInstance().Log(
        "ITEM_INSTANCE_INFO 수신. item_instance_id=" + std::to_string(packet->item_instance_id) +
        " count=" + std::to_string(packet->count) +
        " enhance=" + std::to_string(packet->enhance_level));
}

void PacketHandler::OnInventory(std::shared_ptr<Session> session, PKT_Inventory* packet) {
    AsyncLogger::GetInstance().Log(
        "INVENTORY_INFO 수신. character_id=" + std::to_string(packet->character_id) +
        " slot=" + std::to_string(packet->slot_index));

    if (!DBManager::GetInstance().InsertInventory(*packet)) {
        AsyncLogger::GetInstance().LogError(
            "INVENTORY_INFO DB 저장 실패. character_id=" + std::to_string(packet->character_id) +
            " slot=" + std::to_string(packet->slot_index));
    }
}

void PacketHandler::OnAuction(std::shared_ptr<Session> session, PKT_Auction* packet) {
    AsyncLogger::GetInstance().Log(
        "AUCTION_INFO 수신. auction_id=" + std::to_string(packet->auction_id) +
        " seller_id=" + std::to_string(packet->seller_id) +
        " price=" + std::to_string(packet->price));

    if (!DBManager::GetInstance().InsertAuction(*packet)) {
        AsyncLogger::GetInstance().LogError(
            "AUCTION_INFO DB 저장 실패. auction_id=" + std::to_string(packet->auction_id));
    }
}

bool PacketHandler::CanPlay(const Session& s,uint64_t character) {
    if(!s.m_statUser || !character || s.m_statCharacter!=character) return false;
    PKT_CharacterStat state{};
    return DBManager::GetInstance().LoadOwnedStat(s.m_statUser,character,state) &&
        RedisManager::GetInstance().ReadCurrentStat(s.m_statUser,s.m_loginFingerprint,character,state) &&
        state.hp>0;
}

void PacketHandler::OnDungeon(std::shared_ptr<Session> s,PacketID kind,const char* data,size_t size){
    auto& rooms=RoomManager::GetInstance();
    auto reply=DungeonError(DungeonCode::Denied);
    if(kind==PacketID::ENTER_ROOM && size==sizeof(PKT_EnterRoom)){
        PKT_EnterRoom q{};
        memcpy(&q,data,size);
        if((q.map_id==1 || q.map_id==27) && CanPlay(*s,q.character_id))
            reply=rooms.Enter(*s,s->m_statUser,q.character_id,q.map_id);
    } else if(kind==PacketID::LEAVE_ROOM && size==sizeof(PKT_LeaveRoom)){
        // 로그아웃한 연결도 자기 방에서 나갈 수 있다.
        PKT_LeaveRoom q{};
        memcpy(&q,data,size);
        reply=rooms.Leave(s->GetId(),q.character_id,q.map_id,q.room_id);
    } else if((kind==PacketID::DUNGEON_HIT || kind==PacketID::DUNGEON_STATE)
              && size==sizeof(PKT_DungeonAction) && CanPlay(*s,s->m_statCharacter)){
        PKT_DungeonAction q{};
        memcpy(&q,data,size);
        reply=rooms.Act(s->GetId(),q.room_id,q.attack_sequence,kind==PacketID::DUNGEON_HIT);
    }
    s->PostSend(reinterpret_cast<char*>(&reply),sizeof(reply));
}
