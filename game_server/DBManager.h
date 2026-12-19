#pragma once
#ifdef _WIN32
#include <winsock2.h>
#endif
#include <mysql.h>
#include <vector>
#include <utility>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <string>
#include "Packet.h"

class DBManager {
public:
    static DBManager& GetInstance();
    ~DBManager();

    static constexpr int CONNECTION_POOL_SIZE = 10;

    void Init(const std::string& host, const std::string& user,
        const std::string& password, const std::string& schema);

    // [캐릭터]
    bool InsertCharacter(const PKT_Character& pkt);
    bool UpdateCharacterStat(const PKT_CharacterStat& pkt);
    bool LoadOwnedStat(uint64_t user, uint64_t character, PKT_CharacterStat& out);
    bool GrantDungeon(const std::string& run,uint32_t map,
        const std::vector<std::pair<uint64_t,uint64_t>>& party,uint32_t tokens);
    bool SelectCharacter(uint64_t characterId, PKT_Character& outPkt);

    // [인벤토리]
    bool InsertInventory(const PKT_Inventory& pkt);
    bool SelectInventory(uint64_t characterId, std::vector<PKT_Inventory>& outList);

    // [거래소]
    bool InsertAuction(const PKT_Auction& pkt);
    bool UpdateAuctionStatus(uint64_t auctionId, TradeStatus status);
    bool SelectAuction(uint64_t auctionId, PKT_Auction& outPkt);

private:
    DBManager() = default;

    std::string          m_host;
    std::string          m_user;
    std::string          m_password;
    std::string          m_schema;
    std::vector<MYSQL*>       m_connectionPool;
    std::mutex                m_poolLock;
    std::condition_variable   m_poolCondition;

    MYSQL* OpenConnection();
    MYSQL* GetConnection();
    void   ReturnConnection(MYSQL* conn);
};
