#pragma once
#include <cstdint>
#include <cstddef>
#include <memory>

// [풀에서 대여한 고정 크기 블록 + 실제 데이터 길이를 함께 들고 다니는 래퍼]
// [참조 카운트가 0이 되면 PacketBufferPool로 자동 반납됨]
struct PacketBuffer {
    std::shared_ptr<char[]> buffer;
    size_t size = 0;

    char* data() const { return buffer.get(); }
};

// ---------------------------------------------------------
// 1. Enum 정의
// ---------------------------------------------------------
enum class PacketID : uint16_t {
    ADVENTURE_INFO       = 1000,
    GUILD_INFO           = 1001,
    CHARACTER_INFO       = 1002,
    CHARACTER_STAT_INFO  = 1003,
    ITEM_DICTIONARY_INFO = 1004,
    ITEM_INSTANCE_INFO   = 1005,
    INVENTORY_INFO       = 1006,
    AUCTION_INFO         = 1007,
    ENTER_ROOM           = 1008,
    LEAVE_ROOM           = 1009,
    STAT_QUERY           = 1010,
    STAT_DENIED          = 1011,
    DUNGEON_HIT          = 1012,
    DUNGEON_STATE        = 1013,
    DUNGEON_RESULT       = 1014
};

enum class Status       : uint8_t  { NORMAL = 0, BANNED = 1 };
enum class JobCode      : uint32_t { SLAYER = 1, FIGHTER = 2, GUNNER = 3, MAGE = 4 };
enum class CharacterState : uint32_t { ALIVE = 0, DEAD = 1 };
enum class ItemType     : uint32_t { WEAPON = 100, ARMOR = 200, CONSUMABLE = 300 };
enum class TabType      : uint8_t  { EQUIP = 0, USE = 1 };
enum class TradeStatus  : uint8_t  { PENDING = 0, COMPLETE = 1 };

// ---------------------------------------------------------
// 2. 패킷 구조체 정의 (메모리 1바이트 단위 정렬)
// ---------------------------------------------------------
#pragma pack(push, 1)

// [모든 네트워크 패킷 공통 헤더]
struct PacketHeader {
    uint16_t size;
    PacketID id;
};

// [모험단 네트워크 패킷]
struct PKT_Adventure {
    PacketHeader header;
    uint64_t adventure_id;
    char adventure_name[21];
    Status status;
    char created_at[20];
    char updated_at[20];
};

// [길드 네트워크 패킷]
struct PKT_Guild {
    PacketHeader header;
    uint64_t guild_id;
    char guild_name[31];
    uint32_t guild_level;
    Status status;
    char created_at[20];
    char updated_at[20];
};

// [캐릭터 네트워크 패킷]
struct PKT_Character {
    PacketHeader header;
    uint64_t character_id;
    uint64_t adventure_id;
    uint64_t guild_id; // 0인 경우 소속 없음 — 별도로 처리
    JobCode job_code;
    char nickname[31];
    CharacterState state_code;
    char created_at[20];
    char updated_at[20];
};

// [캐릭터 스탯 네트워크 패킷]
struct PKT_CharacterStat {
    PacketHeader header;
    uint64_t character_id;
    uint32_t level;
    uint32_t hp_max;
    uint32_t hp;
    uint32_t mp_max;
    uint32_t mp;
    Status is_alive;
    uint32_t last_map_id;
};

// [아이템 사전 네트워크 패킷]
struct PKT_ItemDictionary {
    PacketHeader header;
    uint32_t item_dict_id;
    ItemType item_type;
    char item_name[51];
    char description[256];
    char created_at[20];
    char updated_at[20];
};

// [아이템 인스턴스 네트워크 패킷]
struct PKT_ItemInstance {
    PacketHeader header;
    uint64_t item_instance_id;
    uint32_t item_dict_id;
    uint32_t count;
    uint32_t enhance_level;
    char created_at[20];
    char updated_at[20];
};

// [인벤토리 네트워크 패킷]
struct PKT_Inventory {
    PacketHeader header;
    uint64_t character_id;
    TabType tab_type;
    uint32_t slot_index;
    uint64_t item_instance_id;
};

// [거래소 네트워크 패킷]
struct PKT_Auction {
    PacketHeader header;
    uint64_t auction_id;
    uint64_t seller_id;
    uint64_t item_instance_id;
    uint32_t price;
    TradeStatus trade_status;
    char created_at[20];
    char expired_at[20];
};

// [룸 입장 패킷] map_id 기반 룸 배정
struct PKT_EnterRoom {
    PacketHeader header;
    uint64_t character_id;
    uint32_t map_id;
};

// [룸 퇴장 패킷]
struct PKT_LeaveRoom {
    PacketHeader header;
    uint64_t character_id;
    uint32_t map_id;
    uint64_t room_id;
};

// 첫 조회는 인증 서버의 32바이트 일회용 표를 사용한다. 같은 연결의 재조회는 0으로 채운다.
struct PKT_StatQuery {
    PacketHeader header;
    uint64_t character_id;
    uint8_t ticket[32];
};

enum class DungeonCode : uint8_t {
    Ok, Denied, Occupied, NotMember, Stale, Busy, Retry, Left
};
enum class DungeonPhase : uint8_t { Lobby, Guard, Boss, Settling, Clear };
struct PKT_DungeonAction {
    PacketHeader header;
    uint64_t room_id;
    uint32_t attack_sequence; // 방 입장 후 캐릭터별로 0부터 증가
};
struct PKT_DungeonResult {
    PacketHeader header;
    DungeonCode code;
    DungeonPhase phase;
    uint16_t players;
    uint32_t map_id;
    uint64_t room_id;
    uint32_t revision;
    uint32_t enemy_hp;
    uint32_t next_attack;
    uint32_t my_tokens; // 해당 판 지급량. 재조회 시에도 같은 값
};
static_assert(sizeof(PKT_DungeonResult)==36);
inline PKT_DungeonResult DungeonError(DungeonCode reason){
    PKT_DungeonResult result{};
    result.header={sizeof(result),PacketID::DUNGEON_RESULT};
    result.code=reason;
    return result;
}

#pragma pack(pop)

inline bool ValidCharacterStat(uint64_t id, const PKT_CharacterStat& s) {
    // 기존 프로토콜의 is_alive 바이트는 DB와 동일하게 1=생존, 0=사망.
    return id && id == s.character_id && s.level && s.hp_max &&
        s.hp <= s.hp_max && s.mp <= s.mp_max &&
        static_cast<uint8_t>(s.is_alive) == (s.hp > 0 ? 1 : 0);
}
// ---------------------------------------------------------
